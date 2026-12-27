#include "world/world_loader.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <thread>

#include "world/wrap.h"

namespace world {

namespace {

// Chunks per terrain group: 5 × 4 chunks ≈ 2.5 × 2 km, 160 groups for the cylinder.
constexpr int k_group_cols = 5;
constexpr int k_group_rows = 4;

// A chord of arc length L sags L² / 8R below the cylinder: 25 m → 2 cm at R ≈ 4 km.
constexpr double k_max_chord = 25.0;

Vertex lerp_at_x(const Vertex& p, const Vertex& q, float x)
{
    const float t = (x - p.pos[0]) / (q.pos[0] - p.pos[0]);
    Vertex v = p;   // these faces are flat-shaded (the smooth ones are never cut)
    v.pos[0] = x;
    v.pos[1] = p.pos[1] + (q.pos[1] - p.pos[1]) * t;
    v.pos[2] = p.pos[2] + (q.pos[2] - p.pos[2]) * t;
    // One colour a face, but on the river's banks it is a pattern running along them.
    for (int k = 0; k < 3; ++k)
        v.rgba[k] = static_cast<uint8_t>(std::lround(p.rgba[k] + (q.rgba[k] - p.rgba[k]) * t));
    return v;
}

// Sutherland–Hodgman against one vertical line; `keep_above` keeps x >= line.
void clip_x(const std::vector<Vertex>& in, float line, bool keep_above, std::vector<Vertex>& out)
{
    out.clear();
    const size_t n = in.size();
    for (size_t k = 0; k < n; ++k) {
        const Vertex& p = in[k];
        const Vertex& q = in[(k + 1) % n];
        const bool p_in = keep_above ? p.pos[0] >= line : p.pos[0] <= line;
        const bool q_in = keep_above ? q.pos[0] >= line : q.pos[0] <= line;
        if (p_in) out.push_back(p);
        if (p_in != q_in) out.push_back(lerp_at_x(p, q, line));
    }
}

void emit_fan(const std::vector<Vertex>& poly, float ox, float oy, std::vector<Vertex>& vout,
              std::vector<uint32_t>& iout)
{
    if (poly.size() < 3) return;
    const uint32_t base = static_cast<uint32_t>(vout.size());
    for (Vertex v : poly) {
        v.pos[0] += ox;
        v.pos[1] += oy;
        vout.push_back(v);
    }
    for (uint32_t k = 1; k + 1 < poly.size(); ++k) {
        iout.push_back(base);
        iout.push_back(base + k);
        iout.push_back(base + k + 1);
    }
}

// Replaces each vertex's alpha with its TerrainSurface, by the palette colours the
// exporter wrote. The hills' grass is tinted per vertex, so hills.py marks it instead; so
// does the exporter the river's banks, which carry their slab pattern, and paths.py its paths.
// cx, cy: the chunk's centre on the map.
void tag_surfaces(const Manifest& m, double cx, double cy, std::vector<Vertex>& vertices)
{
    // Where the streets follow the map's axes, slabs can too; the works may reach past the map's width.
    const auto on_grid = [&](double x, double y) {
        for (const auto* rects : {&m.strips, &m.works})
            for (const std::array<double, 4>& r : *rects)
                if (y >= r[1] && y <= r[3] && std::abs(wrap_dx(x - 0.5 * (r[0] + r[2]))) <= 0.5 * (r[2] - r[0])) return true;
        return false;
    };
    const auto is = [](const std::optional<std::array<uint8_t, 3>>& rgb, const Vertex& v) {
        return rgb && std::equal(rgb->begin(), rgb->end(), v.rgba);
    };
    constexpr uint8_t k_hill_alpha  = 254;   // HILL_ALPHA in tools/hills.py
    constexpr uint8_t k_bank_alpha  = 253;   // BANK_ALPHA in tools/export_chunks.py
    constexpr uint8_t k_dirt_alpha  = 252;   // DIRT_ALPHA in tools/paths.py
    constexpr uint8_t k_paved_alpha = 251;   // PAVED_ALPHA
    constexpr uint8_t k_shore_alpha = 250;   // SHORE_ALPHA in tools/export_chunks.py: the lakes' beaches
    constexpr uint8_t k_walk_alpha  = 248;   // WALK_ALPHA in tools/riverwalk.py; its LID_ALPHA is the ground's own colour,
    constexpr uint8_t k_quay_alpha  = 247;   // so paved as that is, and its STONE_ALPHA carries the banks' pattern
    for (Vertex& v : vertices) {
        const bool hill = v.rgba[3] == k_hill_alpha;
        v.rgba[3] = v.rgba[3] == k_bank_alpha || v.rgba[3] == k_quay_alpha ? k_surface_bank
                  : v.rgba[3] == k_dirt_alpha || v.rgba[3] == k_shore_alpha ? k_surface_dirt
                  : v.rgba[3] == k_paved_alpha || v.rgba[3] == k_walk_alpha ? k_surface_paved
                  : hill || std::equal(m.park_rgb, m.park_rgb + 3, v.rgba) ? k_surface_grass
                  : std::equal(m.water_rgb, m.water_rgb + 3, v.rgba)       ? k_surface_water
                  : is(m.road_rgb, v)                                      ? k_surface_road
                  : !is(m.ground_rgb, v)                                   ? k_surface_plain
                  : on_grid(cx + v.pos[0], cy + v.pos[1])                  ? k_surface_slabs
                                                                            : k_surface_hexagons;
    }
}

// Deterministic [0, 1) from a building's chunk and slot, for per-instance tint.
float hash01(uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t h = a * 0x9E3779B1u ^ b * 0x85EBCA77u ^ c * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du;
    h ^= h >> 12; h *= 0x297A2D39u;
    h ^= h >> 15;
    return static_cast<float>(h >> 8) / static_cast<float>(1u << 24);
}

} // namespace

double terrain_facet(double chunk_x)
{
    return chunk_x / std::ceil(chunk_x / k_max_chord);
}

void cut_circumferential(const ChunkData& chunk, double cut_origin, double step, float ox, float oy,
                         std::vector<Vertex>& vout, std::vector<uint32_t>& iout)
{
    const std::vector<Vertex>&   v   = chunk.vertices;
    const std::vector<uint32_t>& idx = chunk.indices;
    const size_t tri_count = idx.size() / 3;

    std::vector<Vertex> poly, slab, tmp;
    size_t t = 0;
    while (t < tri_count) {
        // The exporter fan-triangulates each convex face as (base, base+k, base+k+1);
        // regrouping the fan recovers the face so it can be clipped as a polygon.
        const uint32_t a = idx[t * 3];
        poly.assign({v[a], v[idx[t * 3 + 1]], v[idx[t * 3 + 2]]});
        uint32_t last = idx[t * 3 + 2];
        ++t;
        while (t < tri_count && idx[t * 3] == a && idx[t * 3 + 1] == last) {
            last = idx[t * 3 + 2];
            poly.push_back(v[last]);
            ++t;
        }

        float xmin = poly[0].pos[0], xmax = xmin;
        for (const Vertex& p : poly) {
            xmin = std::min(xmin, p.pos[0]);
            xmax = std::max(xmax, p.pos[0]);
        }

        // Lines strictly inside the face; a face touching a line at an edge is not cut.
        constexpr double eps = 1e-3;
        const double k0 = std::floor((xmin + eps - cut_origin) / step) + 1.0;
        const double k1 = std::ceil((xmax - eps - cut_origin) / step) - 1.0;
        if (k1 < k0) {
            emit_fan(poly, ox, oy, vout, iout);
            continue;
        }

        float lo = -INFINITY;
        for (double k = k0; k <= k1 + 0.5; k += 1.0) {
            const float hi = static_cast<float>(cut_origin + k * step);
            clip_x(poly, hi, /*keep_above=*/false, tmp);
            if (std::isfinite(lo)) clip_x(tmp, lo, /*keep_above=*/true, slab);
            else slab.swap(tmp);
            emit_fan(slab, ox, oy, vout, iout);
            lo = hi;
        }
        clip_x(poly, lo, /*keep_above=*/true, slab);
        emit_fan(slab, ox, oy, vout, iout);
    }
}

// bridges.bin or one of its like, as instances by module type.
static bool load_modules(const std::string& dir, const Manifest& m, const BridgeManifest& block,
                         std::vector<std::vector<BridgeInstance>>& out, std::vector<std::vector<uint16_t>>* numbers = nullptr)
{
    const auto file = load_bridge_file(dir + "/" + block.file);
    if (!file) return false;
    out.resize(block.types.size());
    if (numbers) numbers->resize(block.types.size());
    for (const BridgeRecord& b : *file) {
        if (b.type >= out.size() || b.i < 0 || b.i >= m.columns || b.j < -m.end_rows || b.j >= m.rows + m.end_rows) {
            std::fprintf(stderr, "world: %s has a malformed module\n", block.file.c_str());
            return false;
        }
        out[b.type].push_back({b.x, b.y, b.z, b.rot, static_cast<float>(b.i), static_cast<float>(b.j),
                               b.stretch, b.slope});
        if (numbers) (*numbers)[b.type].push_back(b.bridge);
    }
    return true;
}

std::optional<WorldData> load_world(const std::string& dir)
{
    auto manifest = load_manifest(dir + "/manifest.json");
    if (!manifest) return std::nullopt;

    WorldData w;
    w.manifest = std::move(*manifest);
    const Manifest& m = w.manifest;
    for (auto& rgb : w.material_rgb)
        for (size_t k = 0; k < 3; ++k) rgb[k] = m.building_rgb[k];

    auto index = load_prototype_index(dir + "/prototypes.json");
    if (!index) return std::nullopt;
    w.proto_index = std::move(*index);
    const size_t type_count = m.building_types.size();
    const size_t lod_count  = w.proto_index.lod_bands.size();
    w.prototypes.resize(type_count);
    for (BuildingPrototype& p : w.prototypes) p.lods.resize(lod_count);

    // The interior file is 8 MB and loads with the rest; split it out to a lazy,
    // evictable load once chunks stream.
    for (const std::string* file : {&w.proto_index.shell_file, &w.proto_index.interior_file,
                                    &w.proto_index.collision_file}) {
        auto protos = load_prototypes(dir + "/" + *file);
        if (!protos) return std::nullopt;
        for (PrototypeMesh& p : *protos) {
            if (p.type >= type_count || p.lod >= lod_count || p.part >= k_part_count) {
                std::fprintf(stderr, "world: %s has an unexpected mesh (type %u, lod %u, part %u)\n",
                             file->c_str(), p.type, p.lod, p.part);
                return std::nullopt;
            }
            BuildingPrototype& bp = w.prototypes[p.type];
            if (p.part == k_part_collision) bp.collision = std::move(p);
            else                            bp.lods[p.lod][p.part] = std::move(p);
        }
    }
    for (size_t t = 0; t < type_count; ++t) {
        const BuildingPrototype& bp = w.prototypes[t];
        bool ok = !bp.collision.empty();
        for (const auto& lod : bp.lods) ok = ok && !lod[k_part_exterior].empty();
        if (!ok) {
            std::fprintf(stderr,
                         "world: prototypes lack an exterior LOD or collision mesh for type %zu\n", t);
            return std::nullopt;
        }
    }

    // Bucket the manifest's chunk list into groups. Rows run from -end_rows (the
    // terrain beyond y = 0) to rows + end_rows; groups count from the first.
    const int row0  = -m.end_rows;
    const int nrows = m.rows + 2 * m.end_rows;
    const int gcols = (m.columns + k_group_cols - 1) / k_group_cols;
    const int grows = (nrows + k_group_rows - 1) / k_group_rows;
    std::vector<std::vector<const ChunkEntry*>> members(static_cast<size_t>(gcols * grows));
    for (const ChunkEntry& c : m.chunks)
        members[static_cast<size_t>(((c.j - row0) / k_group_rows) * gcols + c.i / k_group_cols)]
            .push_back(&c);

    w.groups.resize(members.size());
    for (int gj = 0; gj < grows; ++gj) {
        for (int gi = 0; gi < gcols; ++gi) {
            const int c0 = gi * k_group_cols, c1 = std::min(m.columns, c0 + k_group_cols);
            const int r0 = row0 + gj * k_group_rows, r1 = std::min(row0 + nrows, r0 + k_group_rows);
            TerrainGroup& g = w.groups[static_cast<size_t>(gj * gcols + gi)];
            g.centre_x = 0.5 * (c0 + c1) * m.chunk_x;
            g.centre_y = 0.5 * (r0 + r1) * m.chunk_y;
        }
    }

    const double step = terrain_facet(m.chunk_x);
    const double cut_origin = -0.5 * m.chunk_x;   // a chunk's left edge, in chunk-local X

    std::vector<std::vector<std::vector<BuildingInstance>>> group_buildings(
        members.size(), std::vector<std::vector<BuildingInstance>>(type_count));
    std::vector<std::vector<Monument>> group_monuments(members.size());
    w.collision.resize(m.chunks.size());
    std::atomic<size_t> next{0};
    std::atomic<bool>   failed{false};

    auto worker = [&] {
        for (size_t gidx; (gidx = next.fetch_add(1)) < members.size() && !failed;) {
            TerrainGroup& g = w.groups[gidx];
            for (const ChunkEntry* e : members[gidx]) {
                auto chunk = load_chunk(dir + "/" + e->file);
                if (!chunk || chunk->header.i != e->i || chunk->header.j != e->j) {
                    if (chunk) std::fprintf(stderr, "world: %s header disagrees with manifest\n",
                                            e->file.c_str());
                    failed = true;
                    return;
                }
                const double cx = (e->i + 0.5) * m.chunk_x;
                const double cy = (e->j + 0.5) * m.chunk_y;
                tag_surfaces(m, cx, cy, chunk->vertices);
                cut_circumferential(*chunk, cut_origin, step,
                                    static_cast<float>(cx - g.centre_x),
                                    static_cast<float>(cy - g.centre_y), g.vertices, g.indices);
                g.chunk_ends.push_back(static_cast<uint32_t>(g.indices.size()));

                CollisionChunk& col = w.collision[static_cast<size_t>(e - m.chunks.data())];
                col.i = e->i;
                col.j = e->j;
                col.triangles.reserve(chunk->indices.size() * 3);
                for (uint32_t index : chunk->indices) {
                    const float* pos = chunk->vertices[index].pos;
                    col.triangles.insert(col.triangles.end(), pos, pos + 3);
                }
                // A face is one surface throughout (flat-shaded, or all hill grass), so its first vertex says which.
                col.surfaces.reserve(chunk->indices.size() / 3);
                for (size_t k = 0; k + 2 < chunk->indices.size(); k += 3)
                    col.surfaces.push_back(chunk->vertices[chunk->indices[k]].rgba[3]);

                for (size_t k = 0; k < chunk->buildings.size(); ++k) {
                    const BuildingInst& b = chunk->buildings[k];
                    if (b.type >= type_count) {
                        std::fprintf(stderr, "world: %s has unknown building type %u\n",
                                     e->file.c_str(), b.type);
                        failed = true;
                        return;
                    }
                    group_buildings[gidx][b.type].push_back(
                        {b.x, b.y, b.z, b.rot, static_cast<float>(e->i), static_cast<float>(e->j),
                         hash01(static_cast<uint32_t>(e->i), static_cast<uint32_t>(e->j),
                                static_cast<uint32_t>(k)),
                         0.0f});
                }
                // Monuments are already baked into the terrain mesh; the table says
                // where they are (their night lights, scripted landmarks later).
                // (cx, cy, the chunk's centre, from above.)
                for (const MonumentInst& mi : chunk->monuments)
                    group_monuments[gidx].push_back({cx + mi.x, cy + mi.y, mi.z,
                                                     static_cast<uint8_t>(std::min<uint16_t>(mi.size, 2))});
            }
        }
    };

    const unsigned thread_count = std::max(1u, std::thread::hardware_concurrency());
    std::vector<std::thread> threads;
    for (unsigned k = 0; k < thread_count; ++k) threads.emplace_back(worker);
    for (std::thread& th : threads) th.join();
    if (failed) return std::nullopt;

    // Bridges, maglev lines and stations: optional too (older worlds lack their blocks).
    if ((m.bridges && !load_modules(dir, m, *m.bridges, w.bridges))
        || (m.maglev && !load_modules(dir, m, *m.maglev, w.maglev))
        || (m.platforms && !load_modules(dir, m, *m.platforms, w.platforms))
        || (m.props && !load_modules(dir, m, *m.props, w.props))
        || (m.diners && !load_modules(dir, m, *m.diners, w.diners))
        || (m.shops && !load_modules(dir, m, *m.shops, w.shops))
        || (m.eateries && !load_modules(dir, m, *m.eateries, w.eateries))
        || (m.lobbies && !load_modules(dir, m, *m.lobbies, w.lobbies))
        || (m.fronts && !load_modules(dir, m, *m.fronts, w.fronts))
        || (m.cellars && !load_modules(dir, m, *m.cellars, w.cellars))
        || (m.cathedrals && !load_modules(dir, m, *m.cathedrals, w.cathedrals))
        || (m.riverwalk && !load_modules(dir, m, *m.riverwalk, w.riverwalk))
        || (m.marina && !load_modules(dir, m, *m.marina, w.marina))
        || (m.landmarks && !load_modules(dir, m, *m.landmarks, w.landmarks))
        || (m.features && !load_modules(dir, m, *m.features, w.features))
        || (m.lamps && !load_modules(dir, m, *m.lamps, w.lamps))
        || (m.street_signs && !load_modules(dir, m, *m.street_signs, w.street_signs, &w.sign_names)))
        return std::nullopt;

    w.water = load_water(dir, m);       // optional too

    // Trees: optional (worlds planted before them have no trees block).
    if (m.trees) {
        auto file = load_tree_file(dir + "/" + m.trees->file);
        if (!file) return std::nullopt;
        const size_t S = m.trees->species.size();
        if (file->species != S || file->columns != static_cast<uint32_t>(m.columns)
            || file->rows != static_cast<uint32_t>(m.rows)) {
            std::fprintf(stderr, "world: %s doesn't match the manifest (species or chunk grid)\n",
                         m.trees->file.c_str());
            return std::nullopt;
        }
        TreeSet& ts = w.trees;
        ts.species = m.trees->species;
        ts.columns = m.columns;
        ts.rows    = m.rows;
        const size_t chunk_count = static_cast<size_t>(m.columns) * m.rows;
        ts.start.assign(chunk_count * S + 1, 0);
        ts.instances.resize(file->trees.size());
        constexpr float k_tau = 6.28318530717958647692f;
        std::vector<std::pair<uint32_t, uint32_t>> order;   // (species << 24 | rank hash, index)
        for (size_t c = 0; c < chunk_count; ++c) {
            const uint32_t b = file->offsets[c], e = file->offsets[c + 1];
            const int i = static_cast<int>(c % m.columns), j = static_cast<int>(c / m.columns);
            order.clear();
            for (uint32_t k = b; k < e; ++k) {
                const uint32_t sp   = file->trees[k].kind & 0x7f;
                const uint32_t rank = static_cast<uint32_t>(hash01(static_cast<uint32_t>(c), k, 0x7EE5u) * 16777215.0f);
                order.push_back({(sp << 24) | rank, k});
                ++ts.start[c * S + sp + 1];
            }
            std::sort(order.begin(), order.end());
            for (size_t n = 0; n < order.size(); ++n) {
                const TreeRecord& r = file->trees[order[n].second];
                TreeInstance& t = ts.instances[b + n];
                t.x      = static_cast<float>((r.x / 65535.0 - 0.5) * m.chunk_x);
                t.y      = static_cast<float>((r.y / 65535.0 - 0.5) * m.chunk_y);
                t.z      = file->version >= 2 ? r.z * 0.01f : (r.kind & 0x80) ? m.trees->island_z : 0.0f;
                t.rot    = r.rot * (k_tau / 65536.0f);
                t.col    = static_cast<float>(i);
                t.row    = static_cast<float>(j);
                t.scale  = 0.5f + r.scale / 255.0f;
                t.spread = 1.0f;
            }
        }
        for (size_t k = 0; k < chunk_count * S; ++k) ts.start[k + 1] += ts.start[k];
    }

    // Merge in group order so the result is deterministic regardless of scheduling.
    w.buildings.resize(type_count);
    for (size_t gidx = 0; gidx < members.size(); ++gidx) {
        for (size_t t = 0; t < type_count; ++t) {
            auto& src = group_buildings[gidx][t];
            w.buildings[t].insert(w.buildings[t].end(), src.begin(), src.end());
        }
        w.monuments.insert(w.monuments.end(), group_monuments[gidx].begin(), group_monuments[gidx].end());
    }
    w.monument_count = w.monuments.size();
    return w;
}

} // namespace world
