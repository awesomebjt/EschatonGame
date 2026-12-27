#include "render/world_renderer.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <cstdio>
#include <cstring>

#include "render/shader.h"
#include "render/surface_textures.h"
#include "world/world_loader.h"
#include "world/wrap.h"

namespace render {

namespace {

// Light column: a plain emissive tube on the axis, as wide and as far from each apex as the
// manifest says (Manifest::column_radius, column_gap).
constexpr int      k_column_segments = 64;
constexpr uint8_t  k_column_rgb[3]   = {255, 246, 222};

// End caps: a latitude/longitude grid per hemisphere. 512 columns keep the chord
// within 8 cm of the sphere at the rim (the rim is under the mountains anyway);
// 128 rows put one every 0.7 degrees, 49 m of arc.
constexpr int k_cap_columns = 512;
constexpr int k_cap_rows    = 128;

// Distance between the grass patches; GRASS_CELL in grass.sh. Divides the circumference.
constexpr double k_grass_cell = 1.0;

// The river's ripple layers: how far each repeats, and which way and how fast it slides
// over the map (m/s). Sizes divide the circumference, so the seam at x = 0 doesn't show;
// opposed directions make the surface work rather than slide. The mean drift is
// spinward, down the river's run.
struct RippleLayer { double size, vx, vy; };
constexpr RippleLayer k_ripples[4] = {
    {25100.0 / 10000.0, 0.24, 0.13},   // 2.5 m
    {25100.0 / 3640.0, -0.20, 0.36},   // 6.9 m
    {25100.0 / 1210.0, 0.58, -0.40},   // 21 m
    {25100.0 / 400.0, 0.90, 0.35},     // 63 m
};

// Roads and pavements (shaders/paving.sh): how far each texture's tile reaches, in metres, rounded in submit to a
// whole number around the circumference. The paving is laid a little larger than life: its joints last further off.
constexpr double k_paving[4] = {4.0, 31.0, 2.2, 2.7};   // asphalt, its slow patches, hexagons, slabs
constexpr const char* k_paving_files[3]    = {"asphalt", "hexagons", "slabs"};
constexpr const char* k_paving_samplers[3] = {"s_asphalt", "s_hexagons", "s_slabs"};

// The plate: ~12 m a texel.
constexpr uint16_t k_plate_w = 2048;
constexpr uint16_t k_plate_h = 2612;

#pragma pack(push, 1)
struct CapVertex
{
    float pos[3];   // map space, y relative to the end
    float nrm[3];   // into the habitat
    float uv[2];    // metres around at the rim, metres of arc from the rim
};
#pragma pack(pop)

bgfx::VertexLayout cap_layout()
{
    bgfx::VertexLayout l;
    l.begin()
        .add(bgfx::Attrib::Position,  3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal,    3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .end();
    return l;
}

// One hemisphere in map space: latitude phi from the rim (0) to the pole (pi/2),
// at axial offset R sin(phi) beyond the end and altitude R (1 - cos phi). The
// cylindrical projection then puts it exactly on the sphere. `beyond` is -1 for
// the cap past y = 0 and +1 for the one past map_h.
// With a `hole` that far from the axis round the pole, for the hub's hatch: the hub's shell closes it.
void build_cap(double radius, double map_w, double beyond, double hole, std::vector<CapVertex>& v,
               std::vector<uint32_t>& idx)
{
    const double half_pi = 0.5 * 3.14159265358979323846;
    for (int r = 0; r <= k_cap_rows; ++r) {
        const double phi = r == k_cap_rows ? half_pi - hole / radius : half_pi * r / k_cap_rows;
        const double s = std::sin(phi), c = std::cos(phi);
        for (int k = 0; k <= k_cap_columns; ++k) {
            const double x = map_w * k / k_cap_columns;
            v.push_back({{static_cast<float>(x), static_cast<float>(beyond * radius * s),
                          static_cast<float>(radius * (1.0 - c))},
                         {0.0f, static_cast<float>(-beyond * s), static_cast<float>(c)},
                         {static_cast<float>(x), static_cast<float>(radius * phi)}});
        }
    }
    const uint32_t stride = k_cap_columns + 1;
    for (uint32_t r = 0; r < k_cap_rows; ++r) {
        for (uint32_t k = 0; k < k_cap_columns; ++k) {
            const uint32_t a = r * stride + k, b = a + 1, c = a + stride, d = c + 1;
            idx.insert(idx.end(), {a, b, d, a, d, c});
        }
    }
}

bgfx::VertexLayout terrain_layout()
{
    bgfx::VertexLayout l;
    l.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal,   3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0,   4, bgfx::AttribType::Uint8, true)
        .end();
    return l;
}

bgfx::VertexLayout building_layout()
{
    bgfx::VertexLayout l;
    l.begin()
        .add(bgfx::Attrib::Position,  3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal,    3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Tangent,   4, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .end();
    return l;
}

bgfx::VertexLayout instance_layout()
{
    bgfx::VertexLayout l;
    l.begin()
        .add(bgfx::Attrib::TexCoord7, 4, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord6, 4, bgfx::AttribType::Float)
        .end();
    return l;
}

template <typename T>
const bgfx::Memory* copy_vector(const std::vector<T>& v)
{
    return bgfx::copy(v.data(), static_cast<uint32_t>(v.size() * sizeof(T)));
}

// Facade modes for fs_building, in u_material.y.
constexpr float k_mode_masonry  = 0;   // walls with real openings: plain masonry
constexpr float k_mode_parallax = 1;   // no openings: windows redrawn, recessed by parallax
constexpr float k_mode_flat     = 2;   // no openings: windows redrawn flat
constexpr float k_mode_glazing  = 3;   // window panes: interior mapping
constexpr float k_mode_interior = 4;   // rooms

// LOD thresholds move this far either side of the band edge, so a building on
// the boundary doesn't flip LOD as the player paces back and forth.
constexpr float k_lod_hysteresis = 0.10f;

// Far buildings in view are copied out of the static buffer if they are less than this share of
// the stretch of it they lie in.
constexpr float k_far_copy_share = 0.5f;

template <typename H>
void destroy_handle(H& h)
{
    if (bgfx::isValid(h)) bgfx::destroy(h);
    h = BGFX_INVALID_HANDLE;
}

} // namespace

void WorldRenderer::add_water(const world::TerrainGroup& g, const std::vector<uint32_t>& wet, std::vector<world::Vertex>& vertices,
                              std::vector<uint32_t>& indices, Group& out) const
{
    std::map<std::pair<int, int>, std::vector<uint32_t>> in;      // by (row, column)
    // The loader has cut every face along the columns' edges (cut_circumferential); the rows' are cut here.
    const auto file = [&](const std::vector<world::Vertex>& poly, const uint32_t* as) {
        double x = 0, y = 0;
        for (const world::Vertex& v : poly) x += v.pos[0], y += v.pos[1];
        const double n = static_cast<double>(poly.size());
        const int col = static_cast<int>(std::floor((g.centre_x + x / n) / m_chunk_x)), row = static_cast<int>(std::floor((g.centre_y + y / n) / m_chunk_y));
        std::vector<uint32_t>& to = in[{row, col}];
        if (as) {
            to.insert(to.end(), as, as + 3);
            return;
        }
        const uint32_t base = static_cast<uint32_t>(vertices.size());
        vertices.insert(vertices.end(), poly.begin(), poly.end());
        for (uint32_t k = 1; k + 1 < poly.size(); ++k) to.insert(to.end(), {base, base + k, base + k + 1});
    };
    std::vector<world::Vertex> tri(3), part, rest;
    for (size_t k = 0; k + 2 < wet.size(); k += 3) {
        for (int a = 0; a < 3; ++a) tri[a] = vertices[wet[k + a]];
        const double lo = std::min({tri[0].pos[1], tri[1].pos[1], tri[2].pos[1]}) + g.centre_y;
        const double hi = std::max({tri[0].pos[1], tri[1].pos[1], tri[2].pos[1]}) + g.centre_y;
        const int    r0 = static_cast<int>(std::floor((lo + 1e-3) / m_chunk_y)), r1 = static_cast<int>(std::floor((hi - 1e-3) / m_chunk_y));
        if (r1 <= r0) {
            file(tri, &wet[k]);
            continue;
        }
        for (int r = r0; r <= r1; ++r) {
            part = tri;
            for (const int side : {0, 1}) {         // what is over the row's near edge, then under its far one
                const float line = static_cast<float>((r + side) * m_chunk_y - g.centre_y), way = side ? -1.0f : 1.0f;
                rest.clear();
                for (size_t q = 0; q < part.size(); ++q) {
                    const world::Vertex& a = part[q];
                    const world::Vertex& b = part[(q + 1) % part.size()];
                    const float da = way * (a.pos[1] - line), db = way * (b.pos[1] - line);
                    if (da >= 0) rest.push_back(a);
                    if ((da >= 0) != (db >= 0)) {
                        world::Vertex v = a;        // water is one colour and faces straight up
                        const float   t = da / (da - db);
                        for (int c = 0; c < 3; ++c) v.pos[c] = a.pos[c] + (b.pos[c] - a.pos[c]) * t;
                        v.pos[1] = line;
                        rest.push_back(v);
                    }
                }
                part.swap(rest);
            }
            if (part.size() >= 3) file(part, nullptr);
        }
    }
    for (const auto& [at, list] : in) {
        double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
        for (const uint32_t k : list)
            for (int a = 0; a < 3; ++a) {
                lo[a] = std::min<double>(lo[a], vertices[k].pos[a]);
                hi[a] = std::max<double>(hi[a], vertices[k].pos[a]);
            }
        const int  col = ((at.second % m_columns) + m_columns) % m_columns;
        const bool inside = at.first >= 0 && at.first < m_rows;
        out.runs.push_back({static_cast<uint32_t>(indices.size()), static_cast<uint32_t>(list.size()), 0,
                            inside ? at.first * m_columns + col : -1, cyl_box_sphere(m_radius, lo, hi)});
        indices.insert(indices.end(), list.begin(), list.end());
    }
}

bool WorldRenderer::create(const world::WorldData& w, const std::string& assets_dir)
{
    const world::Manifest& m = w.manifest;
    m_radius  = m.radius;
    m_map_w   = m.map_w;
    m_map_h   = m.map_h;
    m_chunk_x = m.chunk_x;
    m_chunk_y = m.chunk_y;
    m_columns = m.columns;
    m_rows    = m.rows;
    m_column_radius = m.column_radius;
    m_stats   = {};
    m_bank    = {m.bank_rgb[0], m.bank_rgb[1], m.bank_rgb[2], m.water_z};

    m_terrain_prog  = load_program("vs_terrain.sc", "fs_world.sc");
    m_building_prog = load_program("vs_building.sc", "fs_building.sc");
    m_terrain_mirror_prog  = load_program("vs_terrain_mirror.sc", "fs_world.sc");
    m_building_mirror_prog = load_program("vs_building_mirror.sc", "fs_building.sc");
    u_mirror        = bgfx::createUniform("u_mirror", bgfx::UniformType::Vec4);
    u_mirror_map    = bgfx::createUniform("u_mirrorMap", bgfx::UniformType::Vec4);
    s_mirror        = bgfx::createUniform("s_mirror", bgfx::UniformType::Sampler);
    m_cap_prog      = load_program("vs_endcap.sc", "fs_endcap.sc");
    m_plate_prog          = load_program("vs_plate.sc", "fs_plate.sc");
    m_plate_building_prog = load_program("vs_plate_building.sc", "fs_plate.sc");
    if (!bgfx::isValid(m_terrain_prog) || !bgfx::isValid(m_building_prog) || !bgfx::isValid(m_cap_prog)
        || !bgfx::isValid(m_plate_prog) || !bgfx::isValid(m_plate_building_prog)) {
        destroy();
        return false;
    }

    u_cylinder  = bgfx::createUniform("u_cylinder",  bgfx::UniformType::Vec4);
    u_offset    = bgfx::createUniform("u_offset",    bgfx::UniformType::Vec4);
    u_cam_chunk = bgfx::createUniform("u_camChunk",  bgfx::UniformType::Vec4);
    u_grid      = bgfx::createUniform("u_grid",      bgfx::UniformType::Vec4);
    u_material  = bgfx::createUniform("u_material",  bgfx::UniformType::Vec4);
    u_fog       = bgfx::createUniform("u_fog",       bgfx::UniformType::Vec4, 2);
    u_fog_color = bgfx::createUniform("u_fogColor",  bgfx::UniformType::Vec4);
    u_shadow_uv    = bgfx::createUniform("u_shadowUv",    bgfx::UniformType::Vec4);
    u_cloud_shadow = bgfx::createUniform("u_cloudShadow", bgfx::UniformType::Vec4);
    s_cloud_shadow = bgfx::createUniform("s_cloudShadow", bgfx::UniformType::Sampler);
    u_ring         = bgfx::createUniform("u_ring",        bgfx::UniformType::Vec4);
    u_facade       = bgfx::createUniform("u_facade",      bgfx::UniformType::Vec4);
    u_facades      = bgfx::createUniform("u_facades",     bgfx::UniformType::Vec4, world::k_max_facades);
    u_facade_trim  = bgfx::createUniform("u_facadeTrim",  bgfx::UniformType::Vec4, world::k_max_facades);
    u_palette      = bgfx::createUniform("u_palette",     bgfx::UniformType::Vec4, world::k_mat_count);
    u_tower        = bgfx::createUniform("u_tower",       bgfx::UniformType::Vec4, 3);
    u_light_color  = bgfx::createUniform("u_lightColor",  bgfx::UniformType::Vec4);
    u_column       = bgfx::createUniform("u_column",      bgfx::UniformType::Vec4);
    u_cap          = bgfx::createUniform("u_cap",         bgfx::UniformType::Vec4);
    u_plate        = bgfx::createUniform("u_plate",       bgfx::UniformType::Vec4);
    u_ground       = bgfx::createUniform("u_ground",      bgfx::UniformType::Vec4, 2);
    u_bank         = bgfx::createUniform("u_bank",        bgfx::UniformType::Vec4);
    u_water        = bgfx::createUniform("u_water",       bgfx::UniformType::Vec4, 4);
    s_grass        = bgfx::createUniform("s_grass",       bgfx::UniformType::Sampler);
    s_ripples      = bgfx::createUniform("s_ripples",     bgfx::UniformType::Sampler);
    s_plate        = bgfx::createUniform("s_plate",       bgfx::UniformType::Sampler);
    m_grass        = create_grass_texture();
    m_ripples      = create_ripple_texture();
    s_walls        = bgfx::createUniform("s_walls",       bgfx::UniformType::Sampler);
    m_walls        = load_detail_texture(assets_dir + "/textures/walls/walls.dds", k_wall_layers);
    u_paving       = bgfx::createUniform("u_paving", bgfx::UniformType::Vec4, 4);
    for (int k = 0; k < 3; ++k) {
        s_paving[k] = bgfx::createUniform(k_paving_samplers[k], bgfx::UniformType::Sampler);
        m_paving[k] = load_detail_texture(assets_dir + "/textures/ground/" + k_paving_files[k] + ".dds");
    }
    {
        // Repeats around, clamps along the axis. The mips blur the reflection.
        bgfx::Attachment at[2];
        at[0].init(bgfx::createTexture2D(k_plate_w, k_plate_h, true, 1, bgfx::TextureFormat::RGBA8,
                                         BGFX_TEXTURE_RT | BGFX_SAMPLER_V_CLAMP));
        at[1].init(bgfx::createTexture2D(k_plate_w, k_plate_h, false, 1, bgfx::TextureFormat::D16,
                                         BGFX_TEXTURE_RT_WRITE_ONLY),
                   bgfx::Access::Write, 0, 1, 0, BGFX_ATTACHMENT_NONE);
        m_plate = bgfx::createFrameBuffer(2, at, true);
        m_plate_state = Plate::none;
    }
    {
        const uint8_t zero = 0;
        m_no_shadow = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::R8, 0, bgfx::copy(&zero, 1));
        m_tree_shadow.create();
    }

    const bgfx::VertexLayout layout = terrain_layout();

    for (const world::TerrainGroup& g : w.groups) {
        if (g.indices.empty()) continue;
        Group out;
        out.centre_x = g.centre_x;
        out.centre_y = g.centre_y;
        std::vector<world::Vertex> vertices = g.vertices;
        std::vector<uint32_t> indices, wet;
        indices.reserve(g.indices.size());
        uint32_t first = 0, dry0 = 0;
        for (const uint32_t end : g.chunk_ends) {
            if (end == first) continue;
            double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
            for (uint32_t k = first; k < end; ++k) {
                for (int a = 0; a < 3; ++a) {
                    const double p = g.vertices[g.indices[k]].pos[a];
                    lo[a] = std::min(lo[a], p);
                    hi[a] = std::max(hi[a], p);
                }
            }
            for (uint32_t k = first; k + 2 < end; k += 3) {
                const uint32_t* f = &g.indices[k];
                std::vector<uint32_t>& to = g.vertices[f[0]].rgba[3] == world::k_surface_water ? wet : indices;
                to.insert(to.end(), f, f + 3);
            }
            // The chunk by the middle of what is in it, which reaches past its edges by a few metres at most.
            const int col = static_cast<int>(std::floor((g.centre_x + 0.5 * (lo[0] + hi[0])) / m_chunk_x));
            const int row = static_cast<int>(std::floor((g.centre_y + 0.5 * (lo[1] + hi[1])) / m_chunk_y));
            const bool inside = col >= 0 && col < m_columns && row >= 0 && row < m_rows;
            const uint32_t at = static_cast<uint32_t>(indices.size());
            out.runs.push_back({dry0, at - dry0, at - dry0, inside ? row * m_columns + col : -1, cyl_box_sphere(m_radius, lo, hi)});
            first = end;
            dry0  = at;
        }
        // The water after all of it, by the chunk it lies in, so that a chunk's can be left out: its faces are filed under
        // the chunk their middle is in, and reach up to 140 m into the next.
        add_water(g, wet, vertices, indices, out);
        out.vb = bgfx::createVertexBuffer(copy_vector(vertices), layout);
        out.ib = bgfx::createIndexBuffer(copy_vector(indices), BGFX_BUFFER_INDEX32);
        m_groups.push_back(std::move(out));
        m_stats.terrain_triangles += g.indices.size() / 3;
    }
    m_stats.terrain_draws = static_cast<uint32_t>(m_groups.size()) + 3;   // + light column, end caps

    // -- Buildings --------------------------------------------------------------
    // Instancing needs no caps check: bgfx's renderer baseline guarantees it on
    // every backend (BGFX_CAPS_INSTANCING was removed upstream for that reason).
    const world::PrototypeIndex& pi = w.proto_index;
    m_lod_max.clear();
    m_lod_openings.clear();
    for (const world::LodBand& b : pi.lod_bands) {
        m_lod_max.push_back(b.max_distance);
        m_lod_openings.push_back(b.openings);
    }
    m_interior_max = pi.interior_max_distance;
    m_facade       = {pi.bay, pi.window_w, pi.window_h, pi.window_sill};
    m_recess       = pi.recess;
    std::copy(std::begin(pi.tower), std::end(pi.tower), m_tower.begin());
    // Without facades in the manifest there is one: the building material, with the
    // models' own trim.
    m_facades.fill({m.building_rgb[0], m.building_rgb[1], m.building_rgb[2], world::k_finish_regolith});
    m_facade_trim.fill({w.material_rgb[world::k_mat_trim][0], w.material_rgb[world::k_mat_trim][1],
                        w.material_rgb[world::k_mat_trim][2], 0});
    for (size_t k = 0; k < std::min(m.facades.size(), m_facades.size()); ++k) {
        const world::Facade& f = m.facades[k];
        m_facades[k]     = {f.rgb[0], f.rgb[1], f.rgb[2], static_cast<float>(f.finish)};
        m_facade_trim[k] = {f.trim[0], f.trim[1], f.trim[2], 0};
    }
    for (size_t k = 0; k < m_palette.size(); ++k)
        m_palette[k] = {w.material_rgb[k][0], w.material_rgb[k][1], w.material_rgb[k][2], 0};
    // The near ring must reach past every band but the last (plus hysteresis);
    // beyond it everything is the last LOD anyway.
    const float ring_reach =
        m_lod_max.size() > 1 ? m_lod_max[m_lod_max.size() - 2] * (1 + k_lod_hysteresis) : 0;
    m_ring = static_cast<int>(std::ceil(ring_reach / std::min(m_chunk_x, m_chunk_y)));
    m_ring = std::min(m_ring, (m_columns - 1) / 2);   // never wrap onto itself

    {
        const bgfx::VertexLayout blayout     = building_layout();
        const size_t             lod_count   = m_lod_max.size();
        for (size_t t = 0; t < w.buildings.size(); ++t) {
            BuildingType bt;
            bt.lods.resize(lod_count);
            for (size_t l = 0; l < lod_count; ++l) {
                for (uint16_t part = 0; part < world::k_part_count; ++part) {
                    const world::PrototypeMesh& p = w.prototypes[t].lods[l][part];
                    if (p.empty()) continue;
                    Mesh& out     = bt.lods[l][part];
                    out.vb        = bgfx::createVertexBuffer(copy_vector(p.vertices), blayout);
                    out.ib        = bgfx::createIndexBuffer(copy_vector(p.indices), BGFX_BUFFER_INDEX32);
                    out.triangles = static_cast<uint32_t>(p.indices.size() / 3);
                }
            }
            bt.height   = m.building_types[t].height;
            bt.centre_z = 0.5f * bt.height;
            for (const auto& lod : w.prototypes[t].lods) {
                for (uint16_t part = 0; part < world::k_part_count; ++part) {
                    for (const world::BuildVertex& v : lod[part].vertices) {
                        const float dz = v.pos[2] - bt.centre_z;
                        bt.radius = std::max(bt.radius, std::sqrt(v.pos[0] * v.pos[0] + v.pos[1] * v.pos[1] + dz * dz));
                    }
                }
            }
            // vs_building sinks the base ring to meet the curving floor.
            bt.radius += static_cast<float>(bt.radius * bt.radius / (2.0 * m_radius)) + 0.1f;
            if (m.building_types[t].factory) {
                for (const auto& corner : m.building_types[t].plot) {
                    bt.half_front = std::max(bt.half_front, corner[0]);
                    bt.depth      = std::max(bt.depth, corner[1]);
                }
            }
            bt.count = static_cast<uint32_t>(w.buildings[t].size());
            if (bt.count) {
                m_stats.building_instances += bt.count;
                ++m_stats.building_draws;
            }
            m_types.push_back(std::move(bt));
        }
    }

    // Our own copy of the instances, a chunk's together, so that what is in view copies out in
    // runs. World data keeps its order: others index into it.
    const size_t chunk_count = static_cast<size_t>(m_columns) * m_rows;
    auto chunk_of = [&](const world::BuildingInstance& b) {
        return static_cast<size_t>(b.row) * m_columns + static_cast<size_t>(b.col);
    };
    m_instances.clear();
    m_chunk_start.clear();
    for (const auto& list : w.buildings) {
        std::vector<uint32_t> start(chunk_count + 1, 0);
        for (const world::BuildingInstance& b : list) ++start[chunk_of(b) + 1];
        for (size_t c = 0; c < chunk_count; ++c) start[c + 1] += start[c];
        std::vector<uint32_t>                fill(start.begin(), start.end() - 1);
        std::vector<world::BuildingInstance> sorted(list.size());
        for (const world::BuildingInstance& b : list) sorted[fill[chunk_of(b)]++] = b;
        if (!sorted.empty())
            m_types[m_instances.size()].instances = bgfx::createVertexBuffer(copy_vector(sorted), instance_layout());
        m_instances.push_back(std::move(sorted));
        m_chunk_start.push_back(std::move(start));
    }
    m_chunk_bounds.assign(chunk_count, {});
    for (size_t c = 0; c < chunk_count; ++c) {
        // Centred on the middle of the buildings' own spheres' centres, and wide enough for each.
        double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
        auto each = [&](auto&& f) {
            for (size_t t = 0; t < m_instances.size(); ++t)
                for (uint32_t k = m_chunk_start[t][c]; k < m_chunk_start[t][c + 1]; ++k)
                    f(m_types[t], m_instances[t][k]);
        };
        bool any = false;
        each([&](const BuildingType& bt, const world::BuildingInstance& b) {
            const double p[3] = {b.x, b.y, b.z + bt.centre_z};
            for (int a = 0; a < 3; ++a) {
                lo[a] = std::min(lo[a], p[a]);
                hi[a] = std::max(hi[a], p[a]);
            }
            any = true;
        });
        if (!any) continue;
        CylSphere& s = m_chunk_bounds[c];
        s = {0.5 * (lo[0] + hi[0]), 0.5 * (lo[1] + hi[1]), 0.5 * (lo[2] + hi[2]), 0};
        each([&](const BuildingType& bt, const world::BuildingInstance& b) {
            float p[3];
            cyl_position(m_radius, s.z, b.x - s.x, b.y - s.y, b.z + bt.centre_z, p);
            s.radius = std::max(s.radius, std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]) + bt.radius);
        });
    }
    m_lod.clear();
    for (const auto& list : m_instances)
        m_lod.emplace_back(list.size(), static_cast<uint8_t>(m_lod_max.size() - 1));
    m_near.assign(m_instances.size(),
                  std::vector<std::vector<world::BuildingInstance>>(m_lod_max.size()));
    m_near_doors = m_near;
    m_near_interior.assign(m_instances.size(), {});

    // Light column, authored directly in map space: X sweeps the full circumference
    // (so the projection wraps it into a tube), Z puts it column_radius off the axis.
    // Past each end it stops column_gap short of the apex, closed by a flat disc (Z up to
    // the radius, where every X is the same point on the axis); with no gap it runs on until it
    // meets the cap.
    std::vector<world::Vertex>   cv;
    std::vector<uint32_t>        ci;
    const double r_col = m_column_radius;
    m_column_reach = std::min(m_radius - m.column_gap, std::sqrt(m_radius * m_radius - r_col * r_col));
    const float  z     = static_cast<float>(m_radius - r_col);
    const float  ends[2] = {static_cast<float>(-m_column_reach), static_cast<float>(m_map_h + m_column_reach)};
    const float  axis  = static_cast<float>(m_radius);
    const auto   put   = [&](float x, float y, float h, float ny, float nz) {
        cv.push_back({{x, y, h}, {0.0f, ny, nz}, {k_column_rgb[0], k_column_rgb[1], k_column_rgb[2], world::k_surface_plain}});
    };
    // Per segment edge (the column is drawn without culling, so winding doesn't matter): the
    // tube's two ends, then each disc's rim and centre.
    for (int k = 0; k <= k_column_segments; ++k) {
        const float x = static_cast<float>(m_map_w * k / k_column_segments);
        put(x, ends[0], z, 0.0f, -1.0f);
        put(x, ends[1], z, 0.0f, -1.0f);
        put(x, ends[0], z, -1.0f, 0.0f);
        put(x, ends[0], axis, -1.0f, 0.0f);
        put(x, ends[1], z, 1.0f, 0.0f);
        put(x, ends[1], axis, 1.0f, 0.0f);
        if (k > 0) {
            const uint32_t b = static_cast<uint32_t>(6 * (k - 1)), n = b + 6;
            ci.insert(ci.end(), {b, n, b + 1, b + 1, n, n + 1});
            ci.insert(ci.end(), {b + 2, b + 3, n + 2, n + 2, b + 3, n + 3});
            ci.insert(ci.end(), {b + 4, n + 4, b + 5, b + 5, n + 4, n + 5});
        }
    }
    m_column_vb = bgfx::createVertexBuffer(copy_vector(cv), layout);
    m_column_ib = bgfx::createIndexBuffer(copy_vector(ci), BGFX_BUFFER_INDEX32);

    const bgfx::VertexLayout clayout = cap_layout();
    for (int side = 0; side < 2; ++side) {
        std::vector<CapVertex> v;
        std::vector<uint32_t>  idx;
        double hole = 0;
        if (m.hubs)
            for (const world::HubEnd& e : m.hubs->ends)
                if (!e.works && (e.inward < 0) == (side == 1)) hole = m.hubs->shell_radius - 5.0;
        build_cap(m_radius, m_map_w, side == 0 ? -1.0 : 1.0, hole, v, idx);
        m_cap_vb[side] = bgfx::createVertexBuffer(copy_vector(v), clayout);
        m_cap_ib[side] = bgfx::createIndexBuffer(copy_vector(idx), BGFX_BUFFER_INDEX32);
        m_stats.terrain_triangles += idx.size() / 3;
    }
    return true;
}

void WorldRenderer::destroy()
{
    for (Group& g : m_groups) {
        destroy_handle(g.vb);
        destroy_handle(g.ib);
    }
    m_groups.clear();
    for (BuildingType& t : m_types) {
        for (auto& lod : t.lods) {
            for (Mesh& mesh : lod) {
                destroy_handle(mesh.vb);
                destroy_handle(mesh.ib);
            }
        }
        destroy_handle(t.instances);
    }
    m_types.clear();
    m_instances.clear();
    m_chunk_start.clear();
    m_chunk_bounds.clear();
    m_lod.clear();
    m_near.clear();
    m_near_doors.clear();
    m_near_interior.clear();
    destroy_handle(m_column_vb);
    destroy_handle(m_column_ib);
    for (int side = 0; side < 2; ++side) {
        destroy_handle(m_cap_vb[side]);
        destroy_handle(m_cap_ib[side]);
    }
    destroy_handle(m_terrain_prog);
    destroy_handle(m_building_prog);
    destroy_handle(m_cap_prog);
    destroy_handle(m_terrain_mirror_prog);
    destroy_handle(m_building_mirror_prog);
    destroy_handle(u_mirror);
    destroy_handle(u_mirror_map);
    destroy_handle(s_mirror);
    destroy_handle(u_light_color);
    destroy_handle(u_column);
    destroy_handle(u_cap);
    destroy_handle(u_cylinder);
    destroy_handle(u_offset);
    destroy_handle(u_cam_chunk);
    destroy_handle(u_grid);
    destroy_handle(u_material);
    destroy_handle(u_fog);
    destroy_handle(u_fog_color);
    destroy_handle(u_shadow_uv);
    destroy_handle(u_cloud_shadow);
    destroy_handle(s_cloud_shadow);
    destroy_handle(u_ring);
    destroy_handle(u_facade);
    destroy_handle(u_facades);
    destroy_handle(u_facade_trim);
    destroy_handle(m_plate_prog);
    destroy_handle(m_plate_building_prog);
    destroy_handle(u_plate);
    destroy_handle(u_ground);
    destroy_handle(u_bank);
    destroy_handle(u_water);
    destroy_handle(s_grass);
    destroy_handle(s_ripples);
    destroy_handle(s_plate);
    destroy_handle(m_grass);
    destroy_handle(s_walls);
    destroy_handle(m_walls);
    destroy_handle(u_paving);
    for (int k = 0; k < 3; ++k) {
        destroy_handle(s_paving[k]);
        destroy_handle(m_paving[k]);
    }
    destroy_handle(m_ripples);
    destroy_handle(m_plate);   // and its textures
    m_plate_state = Plate::none;
    destroy_handle(u_palette);
    destroy_handle(u_tower);
    destroy_handle(m_no_shadow);
    m_tree_shadow.destroy();
}

void WorldRenderer::submit_buildings(bgfx::ViewId view, const Mesh& mesh, const bgfx::InstanceDataBuffer* near,
                                     bgfx::VertexBufferHandle far, uint32_t far_first, uint32_t far_count,
                                     float mode, uint64_t state, bool mirrored) const
{
    // A far draw from the static buffer has the near ring's chunks in it, and skips them in the
    // shader; the draws from a transient buffer are given only what they should draw.
    const float ring[4]     = {static_cast<float>(m_ring), near ? 0.0f : 1.0f, 0, 0};
    const float material[4] = {0, mode, m_recess, 0};
    bgfx::setUniform(u_ring, ring);
    bgfx::setUniform(u_material, material);
    bgfx::setUniform(u_facade, m_facade.data());
    bgfx::setUniform(u_facades, m_facades.data(), world::k_max_facades);
    bgfx::setUniform(u_facade_trim, m_facade_trim.data(), world::k_max_facades);
    bgfx::setUniform(u_palette, m_palette.data(), world::k_mat_count);
    bgfx::setUniform(u_tower, m_tower.data(), 3);
    bgfx::setTexture(k_wall_stage, s_walls, m_walls);
    bgfx::setVertexBuffer(0, mesh.vb);
    bgfx::setIndexBuffer(mesh.ib);
    if (near) bgfx::setInstanceDataBuffer(near);
    else      bgfx::setInstanceDataBuffer(far, far_first, far_count);
    bgfx::setState(state);
    bgfx::submit(view, mirrored ? m_building_mirror_prog : m_building_prog);
}

void WorldRenderer::update_plate(bgfx::ViewId view)
{
    if (m_plate_state != Plate::none) {
        m_plate_state = Plate::ready;
        return;
    }
    if (!bgfx::isValid(m_plate)) return;
    m_plate_state = Plate::drawn;

    // The highest surface wins: depth rises with altitude, whatever the backend's range.
    constexpr uint64_t state = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z
                             | BGFX_STATE_DEPTH_TEST_GREATER;
    bgfx::setViewName(view, "plate");
    bgfx::setViewFrameBuffer(view, m_plate);
    bgfx::setViewRect(view, 0, 0, k_plate_w, k_plate_h);
    bgfx::setViewClear(view, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x6B7066ff, 0.0f, 0);
    // v = y / map_h must read back the row it was drawn to, whichever end the backend
    // counts a render target's rows from.
    const float plate[4] = {static_cast<float>(1.0 / m_map_w), static_cast<float>(1.0 / m_map_h),
                            bgfx::getCaps()->originBottomLeft ? 1.0f : -1.0f, 0};
    const float grid[4]  = {static_cast<float>(m_chunk_x), static_cast<float>(m_chunk_y), 0, 0};
    for (const Group& g : m_groups) {
        const float offset[4] = {static_cast<float>(g.centre_x), static_cast<float>(g.centre_y), 0, 0};
        bgfx::setUniform(u_plate, plate);
        bgfx::setUniform(u_offset, offset);
        bgfx::setUniform(u_bank, m_bank.data());
        bgfx::setVertexBuffer(0, g.vb);
        bgfx::setIndexBuffer(g.ib);
        bgfx::setState(state);
        bgfx::submit(view, m_plate_prog);
    }
    for (const BuildingType& t : m_types) {
        if (!t.count) continue;
        const Mesh& mesh = t.lods.back()[world::k_part_exterior];
        bgfx::setUniform(u_plate, plate);
        bgfx::setUniform(u_grid, grid);
        bgfx::setUniform(u_facades, m_facades.data(), world::k_max_facades);
        bgfx::setUniform(u_palette, m_palette.data(), world::k_mat_count);
        bgfx::setVertexBuffer(0, mesh.vb);
        bgfx::setIndexBuffer(mesh.ib);
        bgfx::setInstanceDataBuffer(t.instances, 0, t.count);
        bgfx::setState(state);
        bgfx::submit(view, m_plate_building_prog);
    }
}

void WorldRenderer::prepare(const CameraPos& cam_in)
{
    CameraPos cam = cam_in;
    cam.x = world::wrap_x(cam.x);
    Frame& f = m_frame;
    f.cam = cam;
    const float cylinder[4] = {static_cast<float>(m_radius), static_cast<float>(cam.alt), 0, 0};
    std::copy(cylinder, cylinder + 4, f.cylinder);
    haze_uniform(fog, light, m_radius, f.fog);
    haze_color(fog, light, f.fog_color);
    // Shadow uv at the camera, taken modulo 1 in double so the per-vertex offset
    // added in the shader stays small.
    const bool  has_shadow = bgfx::isValid(cloud_shadow.texture) && cloud_shadow.strength > 0;
    f.shadow = has_shadow ? cloud_shadow.texture : m_no_shadow;
    const double su = (cam.x - cloud_shadow.offset_x) / m_map_w;
    const double sv = (cam.y - cloud_shadow.offset_y) / m_map_h;
    const float shadow_uv[4] = {static_cast<float>(su - std::floor(su)), static_cast<float>(sv - std::floor(sv)),
                                static_cast<float>(1.0 / m_map_w), static_cast<float>(1.0 / m_map_h)};
    // y, z: the camera's map y and the map length, so fs_world can drop the shadow
    // beyond the ends (the map repeats along the axis; the clouds don't).
    const float shadow_k[4]  = {has_shadow ? cloud_shadow.strength : 0.0f, static_cast<float>(cam.y),
                                static_cast<float>(m_map_h), 0};
    std::copy(shadow_uv, shadow_uv + 4, f.shadow_uv);
    std::copy(shadow_k, shadow_k + 4, f.shadow_k);
    light.color(f.light_color);

    // Where the camera is on the ground's patterns, split into whole cells and the rest
    // in double, so the shaders only ever add small floats to it.
    auto& ground = f.ground;
    auto& water  = f.water;
    auto& paving = f.paving;
    {
        // grass.sh's honeycomb: map metres skewed so its patches sit at whole numbers.
        const double qx = (cam.x - cam.y * 0.57735026918962576) / k_grass_cell;
        const double qy = cam.y * 1.1547005383792515 / k_grass_cell;
        const double around = std::round(m_map_w / k_grass_cell);
        const double cx = std::floor(qx), cy = std::floor(qy);
        ground[0][0] = static_cast<float>(cx - around * std::floor(cx / around));
        ground[0][1] = static_cast<float>(cy);
        ground[0][2] = static_cast<float>(qx - cx);
        ground[0][3] = static_cast<float>(qy - cy);
        ground[1][0] = static_cast<float>(cam.x);
        ground[1][1] = static_cast<float>(cam.y);
        ground[1][2] = static_cast<float>(m_map_w);
        ground[1][3] = static_cast<float>(m_map_h);
        for (int k = 0; k < 4; ++k) {
            const RippleLayer& r = k_ripples[k];
            const double u = (cam.x - r.vx * time) / r.size, v = (cam.y - r.vy * time) / r.size;
            water[k / 2][2 * (k % 2)]     = static_cast<float>(u - std::floor(u));
            water[k / 2][2 * (k % 2) + 1] = static_cast<float>(v - std::floor(v));
            water[2][k] = static_cast<float>(1.0 / r.size);
        }
        for (int k = 0; k < 4; ++k) {
            const double per_m = std::round(m_map_w / k_paving[k]) / m_map_w;
            // The asphalt's slow patches (1) are turned a quarter, so that they don't line up with the grain.
            const double u = (k == 1 ? cam.y : cam.x) * per_m, v = (k == 1 ? cam.x : cam.y) * per_m;
            paving[k][0] = static_cast<float>(u - std::floor(u));
            paving[k][1] = static_cast<float>(v - std::floor(v));
            paving[k][2] = paving[k][3] = static_cast<float>(per_m);
        }
        water[3][0] = static_cast<float>(m_column_radius);
        water[3][1] = m_plate_state == Plate::ready ? static_cast<float>(m_map_w / k_plate_w) : 0.0f;
        water[3][2] = water[3][3] = 0;
    }
}

void WorldRenderer::bind_light() const
{
    const Frame& f = m_frame;
    bgfx::setUniform(u_cylinder, f.cylinder);
    bgfx::setUniform(u_fog, f.fog, 2);
    bgfx::setUniform(u_fog_color, f.fog_color);
    bgfx::setUniform(u_shadow_uv, f.shadow_uv);
    bgfx::setUniform(u_cloud_shadow, f.shadow_k);
    bgfx::setTexture(0, s_cloud_shadow, f.shadow);
    bgfx::setUniform(u_light_color, f.light_color);
    m_tree_shadow.bind(tree_shadow, f.cam, f.shadow_uv, m_map_w, m_map_h);
}

void WorldRenderer::bind_surfaces() const
{
    const Frame& f = m_frame;
    bgfx::setUniform(u_ground, f.ground, 2);
    bgfx::setUniform(u_bank, m_bank.data());
    bgfx::setUniform(u_water, f.water, 4);
    bgfx::setTexture(3, s_grass, m_grass);
    bgfx::setUniform(u_paving, f.paving, 4);
    for (uint8_t k = 0; k < 3; ++k) bgfx::setTexture(6 + k, s_paving[k], m_paving[k]);
    bgfx::setTexture(4, s_ripples, m_ripples);
    bgfx::setTexture(5, s_plate, m_plate_state == Plate::ready ? bgfx::getTexture(m_plate) : m_no_shadow);
    // Not while it is being drawn.
    const bool  mirrors = bgfx::isValid(mirror) && !m_mirroring;
    const float none[4] = {0, 0, 0, 0};
    bgfx::setUniform(u_mirror_map, mirrors ? mirror_map : none);
    bgfx::setTexture(11, s_mirror, mirrors ? mirror : m_no_shadow);
}

void WorldRenderer::bind_ground(const CameraPos& cam)
{
    prepare(cam);
    bind_light();
    bind_surfaces();
}

void WorldRenderer::submit_mirror(bgfx::ViewId view, const CameraPos& cam_in, const Sight& view_proj, bool reversed_z,
                                  float level, float reach)
{
    prepare(cam_in);
    const CameraPos& cam = m_frame.cam;
    m_mirroring = true;
    // A sphere as it lies in the mirror: as far below the surface as it is above it.
    auto in_view = [&](double dx, double dy, double z, float radius) {
        float p[3];
        cyl_position(m_radius, cam.alt, dx, dy, 2.0 * level - z, p);
        return p[0] * p[0] + p[1] * p[1] + p[2] * p[2] < (reach + radius) * (reach + radius) && view_proj.sees(p, radius);
    };
    // Mirrored, so what faced the eye is wound the other way.
    const uint64_t state = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_CULL_CCW
                         | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS);
    const float mirror[4] = {level, 0, 0, 0}, lit[4] = {0, 0, 0, 0};

    for (const Group& g : m_groups) {
        const double gx = world::wrap_dx(g.centre_x - cam.x), gy = g.centre_y - cam.y;
        const float  offset[4] = {static_cast<float>(gx), static_cast<float>(gy), 0, 0};
        for (const Group::Run& r : g.runs) {
            if (!r.dry || !in_view(gx + r.bounds.x, gy + r.bounds.y, r.bounds.z, r.bounds.radius)) continue;
            bind_light();
            bind_surfaces();
            bgfx::setUniform(u_mirror, mirror);
            bgfx::setUniform(u_material, lit);
            bgfx::setUniform(u_offset, offset);
            bgfx::setVertexBuffer(0, g.vb);
            bgfx::setIndexBuffer(g.ib, r.first, r.dry);
            bgfx::setState(state);
            bgfx::submit(view, m_terrain_mirror_prog);
        }
    }

    float cam_chunk[4];
    chunk_uniform(cam.x, cam.y, m_chunk_x, m_chunk_y, cam_chunk);
    const float grid[4] = {static_cast<float>(m_chunk_x), static_cast<float>(m_chunk_y), static_cast<float>(m_columns), 0};
    const int   col = static_cast<int>(cam_chunk[0]), row = static_cast<int>(cam_chunk[1]);
    const int   ring = static_cast<int>(std::ceil(reach / std::min(m_chunk_x, m_chunk_y)));
    m_far_chunks.clear();
    for (int r = std::max(row - ring, 0); r <= std::min(row + ring, m_rows - 1); ++r)
        for (int dc = -ring; dc <= ring; ++dc) {
            const uint32_t   chunk = static_cast<uint32_t>(r * m_columns + ((col + dc) % m_columns + m_columns) % m_columns);
            const CylSphere& s     = m_chunk_bounds[chunk];
            if (s.radius >= 0 && in_view(dc * m_chunk_x - cam_chunk[2] + s.x, (r - row) * m_chunk_y - cam_chunk[3] + s.y, s.z, s.radius))
                m_far_chunks.push_back({chunk, chunk + 1});
        }
    const size_t lod  = m_lod_max.size() - 1;
    const float  mode = m_lod_openings[lod] ? k_mode_masonry : k_mode_flat;
    for (size_t t = 0; t < m_types.size(); ++t) {
        const std::vector<uint32_t>& start = m_chunk_start[t];
        uint32_t n = 0;
        for (const auto& [chunk, end] : m_far_chunks) n += start[end] - start[chunk];
        constexpr uint16_t stride = sizeof(world::BuildingInstance);
        if (n == 0 || bgfx::getAvailInstanceDataBuffer(n, stride) < n) continue;
        bgfx::InstanceDataBuffer idb;
        bgfx::allocInstanceDataBuffer(&idb, n, stride);
        uint8_t* to = idb.data;
        for (const auto& [chunk, end] : m_far_chunks) {
            const size_t bytes = size_t{start[end] - start[chunk]} * stride;
            if (bytes) std::memcpy(to, &m_instances[t][start[chunk]], bytes);
            to += bytes;
        }
        bind_light();
        bgfx::setUniform(u_mirror, mirror);
        bgfx::setUniform(u_cam_chunk, cam_chunk);
        bgfx::setUniform(u_grid, grid);
        submit_buildings(view, m_types[t].lods[lod][world::k_part_exterior], &idb, BGFX_INVALID_HANDLE, 0, 0, mode, state, true);
    }
    m_mirroring = false;
}

void WorldRenderer::submit(bgfx::ViewId view, const CameraPos& cam_in, const Sight& view_proj, bool reversed_z)
{
    CameraPos cam = cam_in;
    cam.x = world::wrap_x(cam.x);

    // Whether a sphere is in view, given its centre's offset from the camera around and along.
    auto in_view = [&](double dx, double dy, double z, float radius) {
        if (!culling) return true;
        float p[3];
        cyl_position(m_radius, cam.alt, dx, dy, z, p);
        return view_proj.sees(p, radius);
    };

    const uint64_t state = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z
                         | BGFX_STATE_MSAA
                         | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS);

    prepare(cam);
    const float lit[4]      = {0, 0, 0, 0};
    float glow[3];
    light.glow(glow);
    const float emissive[4] = {1, glow[0], glow[1], glow[2]};

    // -- Terrain groups ------------------------------------------------------
    m_stats.terrain_draws = 3;   // the light column and the end caps, below
    m_stats.terrain_drawn = 0;
    for (const Group& g : m_groups) {
        const double gx = world::wrap_dx(g.centre_x - cam.x), gy = g.centre_y - cam.y;
        // One draw, from the first chunk in view to the last: the few between that aren't
        // cost less than another draw's worth of uniforms. Only where a chunk's water is left out is it broken off.
        const float offset[4] = {static_cast<float>(gx), static_cast<float>(gy), 0, 0};
        uint32_t    first = UINT32_MAX, end = 0;
        const auto  flush = [&] {
            if (first < end) {
                ++m_stats.terrain_draws;
                m_stats.terrain_drawn += (end - first) / 3;
                bind_light();
                bind_surfaces();
                bgfx::setUniform(u_material, lit);
                bgfx::setUniform(u_offset, offset);
                bgfx::setVertexBuffer(0, g.vb);
                bgfx::setIndexBuffer(g.ib, first, end - first);
                bgfx::setState(state | BGFX_STATE_CULL_CW);
                bgfx::submit(view, m_terrain_prog);
            }
            first = UINT32_MAX;
        };
        for (const Group::Run& r : g.runs) {
            const bool elsewhere = r.dry < r.count && r.chunk >= 0 && !water_elsewhere.empty() && water_elsewhere[r.chunk];
            const bool seen = in_view(gx + r.bounds.x, gy + r.bounds.y, r.bounds.z, r.bounds.radius);
            if (seen) {
                first = std::min(first, r.first);
                end   = r.first + (elsewhere ? r.dry : r.count);
            }
            if (elsewhere) flush();
        }
        flush();
    }

    // -- Light column (seen from below, from inside the tube's sweep: no culling)
    {
        const float offset[4] = {static_cast<float>(world::wrap_dx(-cam.x)),
                                 static_cast<float>(-cam.y), 0, 0};
        bind_light();
        bind_surfaces();
        bgfx::setUniform(u_material, emissive);
        bgfx::setUniform(u_offset, offset);
        bgfx::setVertexBuffer(0, m_column_vb);
        bgfx::setIndexBuffer(m_column_ib);
        bgfx::setState(state);
        bgfx::submit(view, m_terrain_prog);
    }

    // -- End caps (from inside a convex hull every face looks inward: no culling) --
    {
        const float column[4] = {static_cast<float>(m_radius - cam.alt),
                                 static_cast<float>(-m_column_reach - cam.y),
                                 static_cast<float>(m_map_h + m_column_reach - cam.y),
                                 static_cast<float>(m_column_radius)};
        const float cap[4] = {static_cast<float>(m_map_w), static_cast<float>(m_radius), 0, 0};
        for (int side = 0; side < 2; ++side) {
            const float offset[4] = {static_cast<float>(world::wrap_dx(-cam.x)),
                                     static_cast<float>((side == 0 ? 0.0 : m_map_h) - cam.y), 0, 0};
            bind_light();
            bgfx::setUniform(u_offset, offset);
            bgfx::setUniform(u_column, column);
            bgfx::setUniform(u_cap, cap);
            bgfx::setVertexBuffer(0, m_cap_vb[side]);
            bgfx::setIndexBuffer(m_cap_ib[side]);
            bgfx::setState(state);
            bgfx::submit(view, m_cap_prog);
        }
    }

    // -- Buildings ------------------------------------------------------------
    const double col = std::floor(cam.x / m_chunk_x);
    const double row = std::floor(cam.y / m_chunk_y);
    const float cam_chunk[4] = {static_cast<float>(col), static_cast<float>(row),
                                static_cast<float>(cam.x - (col + 0.5) * m_chunk_x),
                                static_cast<float>(cam.y - (row + 0.5) * m_chunk_y)};
    const float grid[4] = {static_cast<float>(m_chunk_x), static_cast<float>(m_chunk_y),
                           static_cast<float>(m_columns), 0};

    // Uniforms every building draw shares; bgfx clears them after each submit.
    auto bind_common = [&] {
        bind_light();
        bgfx::setUniform(u_cam_chunk, cam_chunk);
        bgfx::setUniform(u_grid, grid);
    };
    const uint64_t culled   = state | BGFX_STATE_CULL_CW;
    const size_t   lod_last = m_lod_max.size() - 1;
    m_stats.building_draws     = 0;
    m_stats.far_instances      = 0;
    m_stats.near_instances     = 0;
    m_stats.building_triangles = 0;

    // Far: every chunk in view outside the near ring, at the last LOD.
    m_far_chunks.clear();
    for (int r = 0; r < m_rows; ++r) {
        const double oy = (r - row) * m_chunk_y - cam_chunk[3];
        for (int c = 0; c < m_columns; ++c) {
            const uint32_t   chunk = static_cast<uint32_t>(r * m_columns + c);
            const CylSphere& s     = m_chunk_bounds[chunk];
            if (s.radius < 0) continue;
            // As vs_building wraps it, so the two agree on which chunks the ring has.
            double dc = c - col;
            dc -= m_columns * std::floor(dc / m_columns + 0.5);
            if (std::fabs(dc) <= m_ring && std::fabs(r - row) <= m_ring) continue;
            if (in_view(dc * m_chunk_x - cam_chunk[2] + s.x, oy + s.y, s.z, s.radius)) {
                // Neighbours' instances lie together in every type's list, so runs of chunks
                // are looked up once a type rather than chunk by chunk.
                if (!m_far_chunks.empty() && m_far_chunks.back().second == chunk) ++m_far_chunks.back().second;
                else m_far_chunks.push_back({chunk, chunk + 1});
            }
        }
    }
    for (size_t t = 0; t < m_types.size(); ++t) {
        const BuildingType& bt = m_types[t];
        if (!bt.count) continue;
        const std::vector<uint32_t>& start = m_chunk_start[t];
        uint32_t                     n     = 0;
        m_far_runs.clear();
        for (const auto& [chunk, chunk_end] : m_far_chunks) {
            const uint32_t b = start[chunk], e = start[chunk_end];
            if (b == e) continue;
            if (!m_far_runs.empty() && m_far_runs.back().second == b) m_far_runs.back().second = e;
            else                                                      m_far_runs.push_back({b, e});
            n += e - b;
        }
        if (n == 0) continue;
        const Mesh&        mesh   = bt.lods[lod_last][world::k_part_exterior];
        const float        mode   = m_lod_openings[lod_last] ? k_mode_masonry : k_mode_flat;
        constexpr uint16_t stride = sizeof(world::BuildingInstance);
        bind_common();
        // Copying them out and having the GPU fetch them costs about as much as drawing a few
        // out of view, so where most of the stretch they lie in is in view (looking along the
        // axis), it is drawn as it is from the static buffer; likewise if there is no room.
        const uint32_t first = m_far_runs.front().first, span = m_far_runs.back().second - first;
        if (n < k_far_copy_share * span && bgfx::getAvailInstanceDataBuffer(n, stride) >= n) {
            bgfx::InstanceDataBuffer idb;
            bgfx::allocInstanceDataBuffer(&idb, n, stride);
            uint8_t* to = idb.data;
            for (const auto& [b, e] : m_far_runs) {
                std::memcpy(to, &m_instances[t][b], size_t{e - b} * stride);
                to += size_t{e - b} * stride;
            }
            submit_buildings(view, mesh, &idb, BGFX_INVALID_HANDLE, 0, 0, mode, culled);
        } else {
            submit_buildings(view, mesh, nullptr, bt.instances, first, span, mode, culled);
        }
        m_stats.far_instances += n;
        ++m_stats.building_draws;
    }

    // Near: per-instance LOD for every chunk in the ring.
    for (auto& per_type : m_near)
        for (auto& bucket : per_type) bucket.clear();
    for (auto& per_type : m_near_doors)
        for (auto& bucket : per_type) bucket.clear();
    for (auto& bucket : m_near_interior) bucket.clear();

    float lo2[8], hi2[8];   // squared thresholds to step finer / coarser, per band edge
    const uint8_t edges = static_cast<uint8_t>(std::min<size_t>(lod_last, 8));
    for (uint8_t e = 0; e < edges; ++e) {
        lo2[e] = m_lod_max[e] * (1 - k_lod_hysteresis);
        hi2[e] = m_lod_max[e] * (1 + k_lod_hysteresis);
        lo2[e] *= lo2[e];
        hi2[e] *= hi2[e];
    }
    const float interior2 = m_interior_max * m_interior_max;

    for (int dr = -m_ring; dr <= m_ring; ++dr) {
        const int r = static_cast<int>(row) + dr;
        if (r < 0 || r >= m_rows) continue;
        for (int dc = -m_ring; dc <= m_ring; ++dc) {
            const int    c     = ((static_cast<int>(col) + dc) % m_columns + m_columns) % m_columns;
            const size_t chunk = static_cast<size_t>(r) * m_columns + static_cast<size_t>(c);
            // Camera to chunk centre, in the same whole-chunk steps the shader uses.
            const double ox = dc * m_chunk_x - cam_chunk[2];
            const double oy = dr * m_chunk_y - cam_chunk[3];
            const CylSphere& s = m_chunk_bounds[chunk];
            if (s.radius < 0 || !in_view(ox + s.x, oy + s.y, s.z, s.radius)) continue;
            for (size_t t = 0; t < m_types.size(); ++t) {
                const BuildingType& bt = m_types[t];
                for (uint32_t k = m_chunk_start[t][chunk]; k < m_chunk_start[t][chunk + 1]; ++k) {
                    const world::BuildingInstance& b = m_instances[t][k];
                    if (!in_view(ox + b.x, oy + b.y, b.z + bt.centre_z, bt.radius)) continue;
                    float dx = static_cast<float>(ox + b.x);
                    float dy = static_cast<float>(oy + b.y);
                    if (bt.depth > 0) {
                        // A long shed: to the nearest point of its footprint, in its own axes.
                        const float cr = std::cos(b.rot), sr = std::sin(b.rot);
                        const float px = -cr * dx - sr * dy, py = sr * dx - cr * dy;   // the camera
                        dx = px - std::clamp(px, -bt.half_front, bt.half_front);
                        dy = py - std::clamp(py, 0.0f, bt.depth);
                    }
                    // To the nearest height of the building: a skyscraper's top is as close to a
                    // camera flying past it as its street door is to one walking by.
                    const float dz = static_cast<float>(
                        std::clamp<double>(cam.alt, b.z, b.z + bt.height) - cam.alt);
                    const float d2 = dx * dx + dy * dy + dz * dz;

                    uint8_t& lod = m_lod[t][k];
                    while (lod > 0 && d2 < lo2[lod - 1]) --lod;
                    while (lod < edges && d2 > hi2[lod]) ++lod;
                    m_near[t][lod].push_back(b);
                    // Door panes would seal the doorway the player walks through; where the
                    // real interior is drawn there is something to see instead.
                    if (d2 < interior2) m_near_interior[t].push_back(b);
                    else                m_near_doors[t][lod].push_back(b);
                }
            }
        }
    }

    auto upload = [](const std::vector<world::BuildingInstance>& list, bgfx::InstanceDataBuffer& idb) {
        const uint32_t n      = static_cast<uint32_t>(list.size());
        const uint16_t stride = sizeof(world::BuildingInstance);
        if (n == 0 || bgfx::getAvailInstanceDataBuffer(n, stride) < n) return false;
        bgfx::allocInstanceDataBuffer(&idb, n, stride);
        std::memcpy(idb.data, list.data(), list.size() * stride);
        return true;
    };

    for (size_t t = 0; t < m_types.size(); ++t) {
        const BuildingType& bt = m_types[t];
        for (size_t l = 0; l < m_near[t].size(); ++l) {
            const auto& list = m_near[t][l];
            bgfx::InstanceDataBuffer idb;
            if (!upload(list, idb)) continue;
            const auto& lod = bt.lods[l];
            const float mode = m_lod_openings[l] ? k_mode_masonry
                             : (l > 0 && m_lod_openings[l - 1]) ? k_mode_parallax : k_mode_flat;
            bind_common();
            submit_buildings(view, lod[world::k_part_exterior], &idb, BGFX_INVALID_HANDLE, 0, 0, mode,
                             culled);
            uint64_t tris = lod[world::k_part_exterior].triangles;
            ++m_stats.building_draws;
            // Panes face out, so culling keeps them out of the way from inside.
            if (m_lod_openings[l] && bgfx::isValid(lod[world::k_part_glazing].vb)) {
                bind_common();
                submit_buildings(view, lod[world::k_part_glazing], &idb, BGFX_INVALID_HANDLE, 0, 0,
                                 k_mode_glazing, culled);
                tris += lod[world::k_part_glazing].triangles;
                ++m_stats.building_draws;
            }
            m_stats.near_instances     += static_cast<uint32_t>(list.size());
            m_stats.building_triangles += tris * list.size();

            const Mesh&                 doors = lod[world::k_part_door_glazing];
            const auto&                 shut  = m_near_doors[t][l];
            bgfx::InstanceDataBuffer    didb;
            if (m_lod_openings[l] && bgfx::isValid(doors.vb) && upload(shut, didb)) {
                bind_common();
                submit_buildings(view, doors, &didb, BGFX_INVALID_HANDLE, 0, 0, k_mode_glazing, culled);
                m_stats.building_triangles += uint64_t{doors.triangles} * shut.size();
                ++m_stats.building_draws;
            }
        }

        // Interiors: you are inside the surface, so draw both sides.
        const Mesh& interior = bt.lods[0][world::k_part_interior];
        bgfx::InstanceDataBuffer idb;
        if (bgfx::isValid(interior.vb) && upload(m_near_interior[t], idb)) {
            bind_common();
            submit_buildings(view, interior, &idb, BGFX_INVALID_HANDLE, 0, 0, k_mode_interior, state);
            m_stats.building_triangles += uint64_t{interior.triangles} * m_near_interior[t].size();
            ++m_stats.building_draws;
        }
    }
}

} // namespace render
