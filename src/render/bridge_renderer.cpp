#include "render/bridge_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "render/culling.h"
#include "render/shader.h"
#include "render/surface_textures.h"
#include "world/wrap.h"

namespace render {

namespace {

// As the buildings' (world_renderer.cpp): a module on a band's edge keeps its LOD while the
// player paces back and forth.
constexpr float k_lod_hysteresis = 0.10f;

template <typename H>
void destroy_handle(H& h)
{
    if (bgfx::isValid(h)) bgfx::destroy(h);
    h = BGFX_INVALID_HANDLE;
}

template <typename T>
const bgfx::Memory* copy_vector(const std::vector<T>& v)
{
    return bgfx::copy(v.data(), static_cast<uint32_t>(v.size() * sizeof(T)));
}

} // namespace

bool BridgeRenderer::create(const world::Manifest& m, std::vector<std::vector<world::BridgeInstance>> modules,
                            const world::BridgeModels& models)
{
    m_radius  = m.radius;
    m_map_w   = m.map_w;
    m_map_h   = m.map_h;
    m_chunk_x = m.chunk_x;
    m_chunk_y = m.chunk_y;
    m_columns = m.columns;
    m_bands   = models.lod_bands;
    m_stone   = {models.rgb[0],  models.rgb[1],  models.rgb[2],  0, models.floor[0], models.floor[1], models.floor[2], 0,
                 models.iron[0], models.iron[1], models.iron[2], 0, models.frame[0], models.frame[1], models.frame[2], 0};
    for (int k = 0; k < world::k_palette; ++k)
        for (int c = 0; c < 4; ++c) m_palette[static_cast<size_t>(4 * k + c)] = models.palette[static_cast<size_t>(k)][static_cast<size_t>(c)];
    m_accented = models.accented;
    for (size_t k = 0; k < world::k_accents; ++k)
        for (size_t c = 0; c < 4; ++c) m_accents[4 * k + c] = models.accents[k][c];
    m_stats   = {};
    if (modules.empty() || modules.size() != models.types.size()) return false;

    m_prog = load_program("vs_bridge.sc", "fs_building.sc");
    if (!bgfx::isValid(m_prog)) return false;

    u_cylinder     = bgfx::createUniform("u_cylinder",    bgfx::UniformType::Vec4);
    u_cam_chunk    = bgfx::createUniform("u_camChunk",    bgfx::UniformType::Vec4);
    u_grid         = bgfx::createUniform("u_grid",        bgfx::UniformType::Vec4);
    u_material     = bgfx::createUniform("u_material",    bgfx::UniformType::Vec4);
    u_fog          = bgfx::createUniform("u_fog",         bgfx::UniformType::Vec4, 2);
    u_fog_color    = bgfx::createUniform("u_fogColor",    bgfx::UniformType::Vec4);
    u_shadow_uv    = bgfx::createUniform("u_shadowUv",    bgfx::UniformType::Vec4);
    u_cloud_shadow = bgfx::createUniform("u_cloudShadow", bgfx::UniformType::Vec4);
    s_cloud_shadow = bgfx::createUniform("s_cloudShadow", bgfx::UniformType::Sampler);
    s_walls        = bgfx::createUniform("s_walls",       bgfx::UniformType::Sampler);
    u_light_color  = bgfx::createUniform("u_lightColor",  bgfx::UniformType::Vec4);
    u_stone        = bgfx::createUniform("u_stone",       bgfx::UniformType::Vec4, 4);
    u_palette      = bgfx::createUniform("u_palette",     bgfx::UniformType::Vec4, world::k_palette);
    u_accents      = bgfx::createUniform("u_accents",     bgfx::UniformType::Vec4, world::k_accents);
    u_spin         = bgfx::createUniform("u_spin",        bgfx::UniformType::Vec4);
    const uint8_t zero = 0;
    m_no_cloud = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::R8, 0, bgfx::copy(&zero, 1));
    m_shade.create();

    bgfx::VertexLayout layout;   // world::BuildVertex, as the buildings
    layout.begin()
        .add(bgfx::Attrib::Position,  3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal,    3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Tangent,   4, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .end();
    for (size_t t = 0; t < modules.size(); ++t) {
        Type out;
        float z0 = 0, z1 = 0, r2 = 0, stretch = 1;
        for (const world::BridgeInstance& b : modules[t]) stretch = std::max(stretch, b.stretch);
        for (size_t l = 0; l < world::k_bridge_lods; ++l) {
            const world::PrototypeMesh& p = models.types[t].lods[l];
            for (const world::BuildVertex& v : p.vertices) {
                z0 = std::min(z0, v.pos[2]);
                z1 = std::max(z1, v.pos[2]);
                const float x = v.pos[0] * stretch;
                r2 = std::max(r2, x * x + v.pos[1] * v.pos[1]);
            }
            out.lods[l].vb        = bgfx::createVertexBuffer(copy_vector(p.vertices), layout);
            out.lods[l].ib        = bgfx::createIndexBuffer(copy_vector(p.indices), BGFX_BUFFER_INDEX32);
            out.lods[l].triangles = static_cast<uint32_t>(p.indices.size() / 3);
            // The models have their materials in order, so the glass is a run at the end.
            const auto glass = [&](size_t index) {
                return static_cast<int>(p.vertices[p.indices[index]].tan[3] + 0.5f) == 1 + world::k_glass;
            };
            size_t solid = p.indices.size();
            while (solid > 0 && glass(solid - 1)) --solid;
            out.lods[l].solid = static_cast<uint32_t>(solid);
            if (solid < p.indices.size() && !bgfx::isValid(m_glass)) m_glass = load_program("vs_bridge.sc", "fs_pane.sc");
        }
        out.mid    = 0.5f * (z0 + z1);
        // The sloping ends of a ramp reach a little further: 12% of half a span.
        out.radius = std::sqrt(1.02f * r2 + 0.25f * (z1 - z0) * (z1 - z0)) + 1.0f;
        out.instances = std::move(modules[t]);
        out.lod.assign(out.instances.size(), world::k_bridge_lods - 1);
        m_types.push_back(std::move(out));
    }
    return true;
}

void BridgeRenderer::index_chunks()
{
    int lo = 0, hi = 0;
    bool any = false;
    for (const Type& t : m_types)
        for (const world::BridgeInstance& b : t.instances) {
            const int row = static_cast<int>(b.row);
            lo  = any ? std::min(lo, row) : row;
            hi  = any ? std::max(hi, row) : row;
            any = true;
        }
    m_row0 = lo;
    m_rows = hi - lo + 1;
    const size_t cells = static_cast<size_t>(m_columns) * m_rows;
    m_cell.assign(cells, 0.0f);
    for (Type& t : m_types) {
        if (t.moves) continue;
        t.first.assign(cells + 1, 0);
        t.order.resize(t.instances.size());
        const auto cell = [&](const world::BridgeInstance& b) {
            const int col = ((static_cast<int>(b.col) % m_columns) + m_columns) % m_columns;
            return static_cast<size_t>(col) * m_rows + (static_cast<int>(b.row) - m_row0);
        };
        for (const world::BridgeInstance& b : t.instances) ++t.first[cell(b) + 1];
        for (size_t c = 0; c < cells; ++c) t.first[c + 1] += t.first[c];
        std::vector<uint32_t> fill(t.first.begin(), t.first.end() - 1);
        for (size_t k = 0; k < t.instances.size(); ++k) t.order[fill[cell(t.instances[k])]++] = static_cast<uint32_t>(k);
        for (const world::BridgeInstance& b : t.instances) {
            float& reach = m_cell[cell(b)];
            reach = std::max(reach, std::hypot(b.x, b.y, b.z + t.mid) + t.radius * std::max(1.0f, b.stretch));
        }
    }
}

void BridgeRenderer::spin(size_t type, float z)
{
    if (type >= m_types.size()) return;
    Type& t = m_types[type];
    t.spin_z = z;
    // A wheel's rim is a circle about the axis already; its spokes and cars stay inside the one sphere at
    // any angle, but its height range is about z now.
    t.radius += std::fabs(t.mid - z);
    t.mid = z;
}

void BridgeRenderer::shade_covers(const world::Manifest& m, const world::BridgeManifest& block,
                                  const std::vector<std::vector<world::BridgeInstance>>& modules,
                                  const world::BridgeModels& models, std::vector<ShadeCover>& out, float underside)
{
    for (size_t t = 0; t < modules.size() && t < models.types.size() && t < block.types.size(); ++t) {
        for (const std::array<float, 6>& r : block.types[t].shade) {
            const float mx = 0.5f * (r[0] + r[2]), my = 0.5f * (r[1] + r[3]), h = 0.5f * (r[2] - r[0]);
            for (const world::BridgeInstance& b : modules[t]) {
                const float c = std::cos(b.rot), s = std::sin(b.rot);
                out.push_back({(b.col + 0.5) * m.chunk_x + b.x + c * mx * b.stretch - s * my,
                               (b.row + 0.5) * m.chunk_y + b.y + s * mx * b.stretch + c * my, h * b.stretch * c,
                               h * b.stretch * s, 0.5f * (r[3] - r[1]), b.z + r[4], b.z + r[5]});
            }
        }
        // A bridge's approaches stand on the ground.
        if (underside <= 0) continue;
        if (models.types[t].name != "span" && models.types[t].name != "long") continue;
        float hx = 0, hy = 0;
        for (const world::BuildVertex& v : models.types[t].lods.back().vertices) {
            hx = std::max(hx, v.pos[0]);
            hy = std::max(hy, v.pos[1]);
        }
        for (const world::BridgeInstance& b : modules[t]) {
            const float h = hx * b.stretch;
            out.push_back({(b.col + 0.5) * m.chunk_x + b.x, (b.row + 0.5) * m.chunk_y + b.y,
                           h * std::cos(b.rot), h * std::sin(b.rot), hy,
                           b.z - underside - b.slope * h, b.z - underside + b.slope * h});
        }
    }
}

void BridgeRenderer::destroy()
{
    for (Type& t : m_types)
        for (Mesh& mesh : t.lods) {
            destroy_handle(mesh.vb);
            destroy_handle(mesh.ib);
        }
    m_types.clear();
    destroy_handle(m_prog);
    destroy_handle(m_glass);
    destroy_handle(m_mirror_prog);
    destroy_handle(u_mirror);
    for (bgfx::UniformHandle* h : {&u_cylinder, &u_cam_chunk, &u_grid, &u_material, &u_fog, &u_fog_color,
                                   &u_shadow_uv, &u_cloud_shadow, &s_cloud_shadow, &s_walls, &u_light_color, &u_stone, &u_palette, &u_accents,
                                   &u_spin})
        destroy_handle(*h);
    destroy_handle(m_no_cloud);
    m_shade.destroy();
}

void BridgeRenderer::submit(bgfx::ViewId view, const CameraPos& cam_in, const float view_proj[16], bool reversed_z,
                            const FogParams& fog, const LightParams& light, const CloudShadowBinding& cloud,
                            const TreeShadowBinding& shade, bgfx::TextureHandle walls, const Mirrored* mirrored)
{
    if (!mirrored) m_stats = {};
    if (!enabled || !ready()) return;
    if (mirrored && !bgfx::isValid(m_mirror_prog)) {
        m_mirror_prog = load_program("vs_bridge_mirror.sc", "fs_building.sc");
        u_mirror      = bgfx::createUniform("u_mirror", bgfx::UniformType::Vec4);
        if (!bgfx::isValid(m_mirror_prog)) return;
    }
    const float far = mirrored ? (this->far > 0 ? std::min(this->far, mirrored->reach) : mirrored->reach) : this->far;
    // Where the middle of something at altitude z is seen.
    const auto  seen = [&](double z) { return mirrored ? 2.0 * mirrored->level - z : z; };

    CameraPos cam = cam_in;
    cam.x = world::wrap_x(cam.x);
    float planes[4][4];
    frustum_planes(view_proj, planes);
    std::array<float, world::k_bridge_lods - 1> finer, coarser;   // squared distances to step at
    for (size_t e = 0; e < m_bands.size(); ++e) {
        finer[e]   = m_bands[e] * (1 - k_lod_hysteresis);
        coarser[e] = m_bands[e] * (1 + k_lod_hysteresis);
        finer[e] *= finer[e];
        coarser[e] *= coarser[e];
    }

    if (m_rows == 0) index_chunks();
    // With `far`, only the chunks within reach of the camera: columns c0 .. c1 (wrapping), rows r0 .. r1.
    int c0 = 0, c1 = m_columns - 1, r0 = 0, r1 = m_rows - 1;
    if (far > 0) {
        const double reach = far + 0.5 * std::max(m_chunk_x, m_chunk_y);
        c0 = static_cast<int>(std::floor((cam.x - reach) / m_chunk_x));
        c1 = static_cast<int>(std::floor((cam.x + reach) / m_chunk_x));
        if (c1 - c0 + 1 > m_columns) c0 = 0, c1 = m_columns - 1;
        r0 = std::max(0, static_cast<int>(std::floor((cam.y - reach) / m_chunk_y)) - m_row0);
        r1 = std::min(m_rows - 1, static_cast<int>(std::floor((cam.y + reach) / m_chunk_y)) - m_row0);
    }
    // Of those, the ones that hold anything and reach into the circle and into view.
    m_near.clear();
    for (int c = c0; c <= c1; ++c)
        for (int r = r0; r <= r1; ++r) {
            const size_t at   = static_cast<size_t>(((c % m_columns) + m_columns) % m_columns) * m_rows + r;
            const float  size = m_cell[at];
            if (size <= 0) continue;
            const double dx = world::wrap_dx((c + 0.5) * m_chunk_x - cam.x);
            const double dy = (r + m_row0 + 0.5) * m_chunk_y - cam.y;
            float p[3];
            cyl_position(m_radius, cam.alt, dx, dy, seen(0.0), p);
            const float reach = far + size;
            if (far > 0 && p[0] * p[0] + p[1] * p[1] + p[2] * p[2] > reach * reach) continue;
            if (sphere_visible(planes, p, size)) m_near.push_back(at);
        }
    for (Type& t : m_types) {
        for (auto& b : t.bucket) b.clear();
        const auto visit = [&](size_t k) {
            const world::BridgeInstance& b = t.instances[k];
            const double dx = world::wrap_dx((b.col + 0.5) * m_chunk_x + b.x - cam.x);
            const double dy = (b.row + 0.5) * m_chunk_y + b.y - cam.y;
            float p[3];
            cyl_position(m_radius, cam.alt, dx, dy, seen(b.z + t.mid), p);
            const float d2  = p[0] * p[0] + p[1] * p[1] + p[2] * p[2];
            if (far > 0 && d2 > far * far) return;
            if (mirrored) {
                if (sphere_visible(planes, p, t.radius)) t.bucket[d2 < m_bands[2] * m_bands[2] ? 2 : 3].push_back(b);
                return;
            }
            uint8_t&    lod = t.lod[k];
            while (lod > 0 && d2 < finer[lod - 1u]) --lod;
            while (lod < m_bands.size() && d2 > coarser[lod]) ++lod;
            if (sphere_visible(planes, p, t.radius)) t.bucket[lod].push_back(b);
        };
        if (t.moves) {
            for (size_t k = 0; k < t.instances.size(); ++k) visit(k);
            continue;
        }
        for (const size_t at : m_near)
            for (uint32_t k = t.first[at]; k < t.first[at + 1]; ++k) visit(t.order[k]);
    }

    const float cylinder[4] = {static_cast<float>(m_radius), static_cast<float>(cam.alt), 0, 0};
    float fog_u[8], fog_color[4], light_color[4], cam_chunk[4];
    haze_uniform(fog, light, m_radius, fog_u);
    haze_color(fog, light, fog_color);
    light.color(light_color);
    chunk_uniform(cam.x, cam.y, m_chunk_x, m_chunk_y, cam_chunk);
    const bool   has_cloud = bgfx::isValid(cloud.texture) && cloud.strength > 0;
    const double su = (cam.x - cloud.offset_x) / m_map_w;
    const double sv = (cam.y - cloud.offset_y) / m_map_h;
    const float shadow_uv[4] = {static_cast<float>(su - std::floor(su)), static_cast<float>(sv - std::floor(sv)),
                                static_cast<float>(1.0 / m_map_w), static_cast<float>(1.0 / m_map_h)};
    const float cloud_k[4]   = {has_cloud ? cloud.strength : 0.0f, static_cast<float>(cam.y),
                                static_cast<float>(m_map_h), 0};
    const float grid[4]      = {static_cast<float>(m_chunk_x), static_cast<float>(m_chunk_y),
                                static_cast<float>(m_columns), 0.0f};
    const float material[4]  = {static_cast<float>(std::fmod(time, 3600.0)), 0, 0, 1};   // fs_building's masonry mode, with the palette's own light
    const uint64_t state = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_MSAA
                         | (mirrored ? BGFX_STATE_CULL_CCW : BGFX_STATE_CULL_CW)
                         | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS);
    // Glass: over what is behind it, and no depth, so that panes behind one another all show.
    const uint64_t glass = (state & ~(BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z))
                         | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA);

    for (const Type& t : m_types) {
        for (size_t l = 0; l < world::k_bridge_lods; ++l) {
            const auto&        list   = t.bucket[l];
            const uint32_t     n      = static_cast<uint32_t>(list.size());
            constexpr uint16_t stride = sizeof(world::BridgeInstance);
            if (n == 0 || bgfx::getAvailInstanceDataBuffer(n, stride) < n) continue;
            bgfx::InstanceDataBuffer idb;
            bgfx::allocInstanceDataBuffer(&idb, n, stride);
            std::memcpy(idb.data, list.data(), static_cast<size_t>(n) * stride);
            const Mesh& mesh = t.lods[l];
            for (int pass = 0; pass < 2; ++pass) {
                const uint32_t count = pass ? 3 * mesh.triangles - mesh.solid : mesh.solid;
                if (count == 0 || (pass && (mirrored || !bgfx::isValid(m_glass)))) continue;
                bgfx::setUniform(u_cylinder, cylinder);
                bgfx::setUniform(u_cam_chunk, cam_chunk);
                bgfx::setUniform(u_grid, grid);
                bgfx::setUniform(u_material, material);
                bgfx::setUniform(u_fog, fog_u, 2);
                bgfx::setUniform(u_fog_color, fog_color);
                bgfx::setUniform(u_light_color, light_color);
                bgfx::setUniform(u_stone, m_stone.data(), 4);
                bgfx::setUniform(u_palette, m_palette.data(), world::k_palette);
                const float spin[4] = {t.spin_z >= 0 ? 1.0f : 0.0f, t.spin_z, m_accented ? 1.0f : 0.0f, 0};
                bgfx::setUniform(u_accents, m_accents.data(), world::k_accents);
                bgfx::setUniform(u_spin, spin);
                bgfx::setUniform(u_shadow_uv, shadow_uv);
                bgfx::setUniform(u_cloud_shadow, cloud_k);
                bgfx::setTexture(0, s_cloud_shadow, has_cloud ? cloud.texture : m_no_cloud);
                bgfx::setTexture(k_wall_stage, s_walls, walls);
                m_shade.bind(shade, cam, shadow_uv, m_map_w, m_map_h);
                bgfx::setVertexBuffer(0, mesh.vb);
                bgfx::setIndexBuffer(mesh.ib, pass ? mesh.solid : 0, count);
                bgfx::setInstanceDataBuffer(&idb);
                bgfx::setState(pass ? glass : state);
                if (mirrored) {
                    const float mirror[4] = {mirrored->level, 0, 0, 0};
                    bgfx::setUniform(u_mirror, mirror);
                }
                bgfx::submit(view, mirrored ? m_mirror_prog : pass ? m_glass : m_prog);
                if (!mirrored) ++m_stats.draws;
            }
            if (mirrored) continue;
            m_stats.drawn[l]  += n;
            m_stats.triangles += uint64_t{t.lods[l].triangles} * n;
        }
    }
}

} // namespace render
