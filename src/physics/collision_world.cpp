#include "physics/collision_world.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "world/water.h"
#include "world/world_loader.h"
#include "world/wrap.h"

namespace physics {

namespace {

constexpr double k_cell_target = 32.0;   // m; a capsule query touches 1–4 cells
constexpr int    k_trunk_sides = 8;      // trunks are octagonal prisms (k_trunk_margin wider)

int pack_chunk(int col, int row) { return col | (row << 16); }
int chunk_col(int packed) { return packed & 0xffff; }
int chunk_row(int packed) { return packed >> 16; }

} // namespace

bool CollisionWorld::build(const world::WorldData& w)
{
    const world::Manifest& m = w.manifest;
    m_radius  = m.radius;
    m_map_w   = m.map_w;
    m_map_h   = m.map_h;
    m_chunk_x = m.chunk_x;
    m_chunk_y = m.chunk_y;
    m_columns = m.columns;

    // In y the grid also covers the end rows beyond each end, where the mountains are.
    const double beyond = m.end_rows * m.chunk_y;
    m_y0      = -beyond;
    m_cells_x = std::max(1, static_cast<int>(std::lround(m_map_w / k_cell_target)));
    m_cells_y = std::max(1, static_cast<int>(std::ceil((m_map_h + 2 * beyond) / k_cell_target)));
    m_cell_w  = m_map_w / m_cells_x;   // exact division keeps the x wrap seamless
    m_cell_h  = (m_map_h + 2 * beyond) / m_cells_y;
    m_water   = w.water;

    // -- Gather items ---------------------------------------------------------
    size_t tri_total = 0;
    for (const world::CollisionChunk& c : w.collision) tri_total += c.triangles.size() / 9;
    m_terrain.clear();
    m_terrain.reserve(tri_total * 9);
    m_terrain_chunk.clear();
    m_terrain_chunk.reserve(tri_total);
    m_terrain_surface.clear();
    m_terrain_surface.reserve(tri_total);
    for (const world::CollisionChunk& c : w.collision) {
        const size_t n = c.triangles.size() / 9;
        for (size_t t = 0; t < n; ++t) {
            const uint8_t surface = c.surfaces.size() == n ? c.surfaces[t] : uint8_t{0};
            if (m_water && surface == world::k_surface_water) continue;     // one goes in at it
            m_terrain.insert(m_terrain.end(), c.triangles.begin() + 9 * t, c.triangles.begin() + 9 * (t + 1));
            m_terrain_chunk.push_back(pack_chunk(c.i, c.j));
            m_terrain_surface.push_back(surface);
        }
    }

    m_proto.assign(w.prototypes.size(), {});
    m_proto_box.assign(w.prototypes.size(), {});
    constexpr std::array<float, 4> k_no_extent{1e9f, 1e9f, -1e9f, -1e9f};
    std::vector<std::array<float, 4>> proto_extent(w.prototypes.size(), k_no_extent);   // x0, y0, x1, y1
    auto extend = [](std::array<float, 4>& e, float x, float y) {
        e = {std::min(e[0], x), std::min(e[1], y), std::max(e[2], x), std::max(e[3], y)};
    };
    for (size_t t = 0; t < w.prototypes.size(); ++t) {
        const world::PrototypeMesh& p = w.prototypes[t].collision;
        for (uint32_t index : p.indices) {
            const float* pos = p.vertices[index].pos;
            m_proto[t].insert(m_proto[t].end(), pos, pos + 3);
            extend(proto_extent[t], pos[0], pos[1]);
        }
        const std::vector<float>& tris = m_proto[t];
        for (size_t k = 0; k + 9 <= tris.size(); k += 9) {
            m_proto_box[t].insert(m_proto_box[t].end(),
                                  {std::min({tris[k], tris[k + 3], tris[k + 6]}),
                                   std::min({tris[k + 1], tris[k + 4], tris[k + 7]}),
                                   std::max({tris[k], tris[k + 3], tris[k + 6]}),
                                   std::max({tris[k + 1], tris[k + 4], tris[k + 7]})});
        }
    }

    // The bridges' stonework, the maglev's lines and stations collide as the boxes and triangles
    // the manifest gives for each module.
    m_building_types = m_proto.size();
    m_buildings.clear();
    for (const auto& [block, modules] : {std::pair{&m.bridges, &w.bridges}, std::pair{&m.maglev, &w.maglev},
                                         std::pair{&m.platforms, &w.platforms}, std::pair{&m.props, &w.props},
                                         std::pair{&m.landmarks, &w.landmarks}, std::pair{&m.features, &w.features},
                                         std::pair{&m.lamps, &w.lamps}, std::pair{&m.diners, &w.diners},
                                         std::pair{&m.shops, &w.shops}, std::pair{&m.eateries, &w.eateries},
                                         std::pair{&m.lobbies, &w.lobbies}, std::pair{&m.fronts, &w.fronts},
                                         std::pair{&m.cathedrals, &w.cathedrals}, std::pair{&m.riverwalk, &w.riverwalk},
                                         std::pair{&m.marina, &w.marina}, std::pair{&m.street_signs, &w.street_signs},
                                         std::pair{&m.cellars, &w.cellars}}) {
        if (!*block) continue;
        const size_t first = m_proto.size();
        for (const world::BridgeType& t : (*block)->types) {
            std::vector<float> tris, boxes;
            std::array<float, 4> extent = k_no_extent;
            if (t.name == "table_deck") {      // it moves: TrainSystem::gather_tables
                m_proto.emplace_back();
                m_proto_box.emplace_back();
                proto_extent.push_back(extent);
                continue;
            }
            for (const std::array<float, 6>& b : t.boxes) {
                // Two triangles a side, counter-clockwise from outside; corner k takes the
                // high x, y, z where its bits 0, 1, 2 are set.
                static constexpr int k_faces[6][4] = {{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4},
                                                      {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}};
                auto corner = [&](int k) {
                    return std::array<float, 3>{b[k & 1 ? 3 : 0], b[k & 2 ? 4 : 1], b[k & 4 ? 5 : 2]};
                };
                for (const auto& f : k_faces) {
                    for (const int k : {f[0], f[1], f[2], f[0], f[2], f[3]}) {
                        const auto p = corner(k);
                        tris.insert(tris.end(), p.begin(), p.end());
                        extend(extent, p[0], p[1]);
                    }
                    const auto p = corner(f[0]), q = corner(f[2]);
                    for (int tri = 0; tri < 2; ++tri)
                        boxes.insert(boxes.end(), {std::min(p[0], q[0]), std::min(p[1], q[1]),
                                                   std::max(p[0], q[0]), std::max(p[1], q[1])});
                }
            }
            for (const std::array<float, 9>& t9 : t.tris) {
                tris.insert(tris.end(), t9.begin(), t9.end());
                for (size_t k = 0; k < 9; k += 3) extend(extent, t9[k], t9[k + 1]);
                boxes.insert(boxes.end(), {std::min({t9[0], t9[3], t9[6]}), std::min({t9[1], t9[4], t9[7]}),
                                           std::max({t9[0], t9[3], t9[6]}), std::max({t9[1], t9[4], t9[7]})});
            }
            m_proto.push_back(std::move(tris));
            m_proto_box.push_back(std::move(boxes));
            proto_extent.push_back(extent);
        }
        for (size_t t = 0; t < modules->size(); ++t) {
            for (const world::BridgeInstance& b : (*modules)[t])
                m_buildings.push_back({static_cast<uint16_t>(first + t), static_cast<int16_t>(b.col),
                                       static_cast<int16_t>(b.row), b.x, b.y, b.z, b.rot, std::cos(b.rot),
                                       std::sin(b.rot), b.stretch, b.slope});
        }
    }

    for (size_t t = 0; t < w.buildings.size(); ++t) {
        for (const world::BuildingInstance& b : w.buildings[t]) {
            m_buildings.push_back({static_cast<uint16_t>(t), static_cast<int16_t>(b.col),
                                   static_cast<int16_t>(b.row), b.x, b.y, b.z, b.rot,
                                   std::cos(b.rot), std::sin(b.rot), 1.0f, 0.0f});
        }
    }
    m_trees.clear();
    if (!w.trees.empty()) {
        m_trees.reserve(w.trees.instances.size());
        const size_t S = w.trees.species_count();
        for (int j = 0; j < w.trees.rows; ++j)
            for (int i = 0; i < w.trees.columns; ++i)
                for (size_t s = 0; s < S; ++s) {
                    const world::TreeSpecies& sp = w.trees.species[s];
                    for (uint32_t k = w.trees.first(i, j, s); k < w.trees.end(i, j, s); ++k) {
                        const world::TreeInstance& t = w.trees.instances[k];
                        m_trees.push_back({static_cast<int16_t>(i), static_cast<int16_t>(j), t.x, t.y, t.z,
                                           sp.trunk_radius * k_trunk_margin * t.scale,
                                           sp.collision_height * t.scale});
                    }
                }
    }
    const size_t terrain_count  = m_terrain_chunk.size();
    const size_t building_end   = terrain_count + m_buildings.size();
    if (building_end + m_trees.size() >= 0xffffffffu) {
        std::fprintf(stderr, "collision: too many items for the grid id space\n");
        return false;
    }

    // -- Bucket into the grid (count, then fill) -------------------------------
    // Each item's map-space xy bounds, as (x0, x1, y0, y1); x may run past either
    // end of the map, and the cell range wraps.
    auto terrain_bounds = [&](size_t t, double b[4]) {
        const int    pc = m_terrain_chunk[t];
        const double cx = (chunk_col(pc) + 0.5) * m_chunk_x;
        const double cy = (chunk_row(pc) + 0.5) * m_chunk_y;
        const float* v  = &m_terrain[t * 9];
        b[0] = cx + std::min({v[0], v[3], v[6]});
        b[1] = cx + std::max({v[0], v[3], v[6]});
        b[2] = cy + std::min({v[1], v[4], v[7]});
        b[3] = cy + std::max({v[1], v[4], v[7]});
    };
    auto building_bounds = [&](size_t k, double b[4]) {
        const Building& bd = m_buildings[k];
        const double cx = (bd.chunk_col + 0.5) * m_chunk_x + bd.x;
        const double cy = (bd.chunk_row + 0.5) * m_chunk_y + bd.y;
        // Its shell's own box, turned: a factory is 300 m long from its origin and only 20 m
        // wide, so a circle round the origin would list it in hundreds of cells it isn't in.
        const std::array<float, 4>& e = proto_extent[bd.type];
        const double x0 = e[0] * bd.stretch, x1 = e[2] * bd.stretch;
        const double mx = 0.5 * (x0 + x1), my = 0.5 * (e[1] + e[3]);
        const double hx = 0.5 * (x1 - x0), hy = 0.5 * (e[3] - e[1]);
        const double rx = std::fabs(bd.cos_r) * hx + std::fabs(bd.sin_r) * hy + 0.01;
        const double ry = std::fabs(bd.sin_r) * hx + std::fabs(bd.cos_r) * hy + 0.01;
        const double ox = cx + bd.cos_r * mx - bd.sin_r * my, oy = cy + bd.sin_r * mx + bd.cos_r * my;
        b[0] = ox - rx; b[1] = ox + rx; b[2] = oy - ry; b[3] = oy + ry;
    };
    auto tree_bounds = [&](size_t k, double b[4]) {
        const Tree&  t  = m_trees[k];
        const double cx = (t.chunk_col + 0.5) * m_chunk_x + t.x;
        const double cy = (t.chunk_row + 0.5) * m_chunk_y + t.y;
        b[0] = cx - t.r; b[1] = cx + t.r; b[2] = cy - t.r; b[3] = cy + t.r;
    };
    auto for_cells = [&](const double b[4], auto&& fn) {
        const int x0 = static_cast<int>(std::floor(b[0] / m_cell_w));
        const int x1 = std::min(x0 + m_cells_x - 1, static_cast<int>(std::floor(b[1] / m_cell_w)));
        const int y0 = std::clamp(static_cast<int>(std::floor((b[2] - m_y0) / m_cell_h)), 0, m_cells_y - 1);
        const int y1 = std::clamp(static_cast<int>(std::floor((b[3] - m_y0) / m_cell_h)), 0, m_cells_y - 1);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                fn(static_cast<size_t>(y) * m_cells_x + ((x % m_cells_x) + m_cells_x) % m_cells_x);
    };

    const size_t cell_count = static_cast<size_t>(m_cells_x) * m_cells_y;
    std::vector<uint32_t> counts(cell_count + 1, 0);
    double b[4];
    for (size_t t = 0; t < terrain_count; ++t) {
        terrain_bounds(t, b);
        for_cells(b, [&](size_t c) { ++counts[c]; });
    }
    for (size_t k = 0; k < m_buildings.size(); ++k) {
        building_bounds(k, b);
        for_cells(b, [&](size_t c) { ++counts[c]; });
    }
    for (size_t k = 0; k < m_trees.size(); ++k) {
        tree_bounds(k, b);
        for_cells(b, [&](size_t c) { ++counts[c]; });
    }

    m_cell_start.assign(cell_count + 1, 0);
    for (size_t c = 0; c < cell_count; ++c) m_cell_start[c + 1] = m_cell_start[c] + counts[c];
    m_cells.assign(m_cell_start[cell_count], 0);
    std::vector<uint32_t> fill(m_cell_start.begin(), m_cell_start.end() - 1);
    for (size_t t = 0; t < terrain_count; ++t) {
        terrain_bounds(t, b);
        for_cells(b, [&](size_t c) { m_cells[fill[c]++] = static_cast<uint32_t>(t); });
    }
    for (size_t k = 0; k < m_buildings.size(); ++k) {
        building_bounds(k, b);
        for_cells(b, [&](size_t c) { m_cells[fill[c]++] = static_cast<uint32_t>(terrain_count + k); });
    }
    for (size_t k = 0; k < m_trees.size(); ++k) {
        tree_bounds(k, b);
        for_cells(b, [&](size_t c) { m_cells[fill[c]++] = static_cast<uint32_t>(building_end + k); });
    }

    m_stamp.assign(building_end + m_trees.size(), 0);
    m_query = 0;
    return true;
}

template <typename Fn>
void CollisionWorld::for_each_in_box(double x, double y, double half_x, double half_y, Fn&& fn) const
{
    if (++m_query == 0) {   // stamp wrapped: clear so stale stamps can't match
        std::fill(m_stamp.begin(), m_stamp.end(), 0);
        m_query = 1;
    }
    const int x0 = static_cast<int>(std::floor((x - half_x) / m_cell_w));
    const int x1 = std::min(x0 + m_cells_x - 1, static_cast<int>(std::floor((x + half_x) / m_cell_w)));
    const int y0 = std::clamp(static_cast<int>(std::floor((y - half_y - m_y0) / m_cell_h)), 0, m_cells_y - 1);
    const int y1 = std::clamp(static_cast<int>(std::floor((y + half_y - m_y0) / m_cell_h)), 0, m_cells_y - 1);
    const size_t terrain_count = m_terrain_chunk.size();
    const size_t building_end  = terrain_count + m_buildings.size();
    for (int cy = y0; cy <= y1; ++cy) {
        for (int cx = x0; cx <= x1; ++cx) {
            const size_t c = static_cast<size_t>(cy) * m_cells_x + ((cx % m_cells_x) + m_cells_x) % m_cells_x;
            for (uint32_t k = m_cell_start[c]; k < m_cell_start[c + 1]; ++k) {
                const uint32_t id = m_cells[k];
                if (m_stamp[id] == m_query) continue;
                m_stamp[id] = m_query;
                if (id < terrain_count)     fn(Kind::Terrain, static_cast<size_t>(id));
                else if (id < building_end) fn(Kind::Building, id - terrain_count);
                else                        fn(Kind::Tree, id - building_end);
            }
        }
    }
}

std::optional<Water> CollisionWorld::water(double x, double y) const
{
    world::WaterGrid::Here h;
    if (!m_water || !m_water->at(x, y, h)) return std::nullopt;
    return Water{m_water->level, h.depth, {h.u, h.v}};
}

// The bed's two triangles in cell (i, j) of the water's grid, relative to (ox, oy, oz), given to fn.
template <typename Fn>
static void bed_triangles(const world::WaterGrid& g, int i, int j, double ox, double oy, double oz, Fn&& fn)
{
    const world::WaterGrid::Node* n[4];
    if (!g.corners(i, j, n)) return;
    const float c = static_cast<float>(g.cell);
    const float x = static_cast<float>(world::wrap_dx(i * g.cell - ox)), y = static_cast<float>(j * g.cell - oy);
    const auto  z = [&](int k) { return static_cast<float>(g.level - n[k]->depth * 0.01 - oz); };
    fn(Tri{{x, y, z(0)}, {x + c, y, z(1)}, {x + c, y + c, z(3)}});
    fn(Tri{{x, y, z(0)}, {x + c, y + c, z(3)}, {x, y + c, z(2)}});
}

void CollisionWorld::gather(double ox, double oy, double oz, float half_m, std::vector<Tri>& out) const
{
    if (empty()) return;
    // Worked out in map metres and scaled at the end: round the cylinder they shrink with height.
    const double narrow = std::max(1.0, m_radius - oz) / m_radius;
    const float  half   = static_cast<float>(half_m / std::min(1.0, narrow));
    const size_t first  = out.size();
    for_each_in_box(ox, oy, half, half_m, [&](Kind kind, size_t id) {
        if (kind == Kind::Tree) {
            // An open prism: the walls are all a capsule on the ground can touch.
            const Tree&  tr = m_trees[id];
            const float  dx = static_cast<float>(world::wrap_dx((tr.chunk_col + 0.5) * m_chunk_x + tr.x - ox));
            const float  dy = static_cast<float>((tr.chunk_row + 0.5) * m_chunk_y + tr.y - oy);
            if (std::fabs(dx) > half + tr.r || std::fabs(dy) > half + tr.r) return;
            const float z0 = static_cast<float>(tr.z - 0.3 - oz), z1 = static_cast<float>(tr.z + tr.h - oz);
            const float step = 6.28318531f / k_trunk_sides;
            for (int s = 0; s < k_trunk_sides; ++s) {
                const float ax = dx + tr.r * std::cos(s * step),       ay = dy + tr.r * std::sin(s * step);
                const float bx = dx + tr.r * std::cos((s + 1) * step), by = dy + tr.r * std::sin((s + 1) * step);
                // Outward-facing (counter-clockwise seen from outside).
                out.push_back(Tri{{ax, ay, z0}, {bx, by, z0}, {bx, by, z1}});
                out.push_back(Tri{{ax, ay, z0}, {bx, by, z1}, {ax, ay, z1}});
            }
            return;
        }
        if (kind == Kind::Terrain) {
            const int    pc = m_terrain_chunk[id];
            const float  dx = static_cast<float>(world::wrap_dx((chunk_col(pc) + 0.5) * m_chunk_x - ox));
            const float  dy = static_cast<float>((chunk_row(pc) + 0.5) * m_chunk_y - oy);
            const float  dz = static_cast<float>(-oz);
            const float* v  = &m_terrain[id * 9];
            Tri t{{v[0] + dx, v[1] + dy, v[2] + dz}, {v[3] + dx, v[4] + dy, v[5] + dz},
                  {v[6] + dx, v[7] + dy, v[8] + dz}};
            // Cells are coarse; skip triangles that miss the box in xy.
            if (std::max({t.a[0], t.b[0], t.c[0]}) < -half || std::min({t.a[0], t.b[0], t.c[0]}) > half
                || std::max({t.a[1], t.b[1], t.c[1]}) < -half || std::min({t.a[1], t.b[1], t.c[1]}) > half)
                return;
            out.push_back(t);
            return;
        }
        const Building&           bd  = m_buildings[id];
        const std::vector<float>& p   = m_proto[bd.type];
        const std::vector<float>& box = m_proto_box[bd.type];
        const float dx = static_cast<float>(world::wrap_dx((bd.chunk_col + 0.5) * m_chunk_x + bd.x - ox));
        const float dy = static_cast<float>((bd.chunk_row + 0.5) * m_chunk_y + bd.y - oy);
        const float dz = static_cast<float>(bd.z - oz);
        // The query box in the building's own axes: its centre rotated back, and the
        // half-width grown to cover the rotated square. Most of a courtyard building's
        // hundreds of triangles are rejected here without being transformed.
        const float qx = (bd.cos_r * -dx + bd.sin_r * -dy) / bd.stretch;
        const float qy = -bd.sin_r * -dx + bd.cos_r * -dy;
        const float qh = half * (std::fabs(bd.cos_r) + std::fabs(bd.sin_r)) / std::min(bd.stretch, 1.0f);
        for (size_t k = 0, b = 0; k + 9 <= p.size(); k += 9, b += 4) {
            if (box[b] > qx + qh || box[b + 2] < qx - qh || box[b + 1] > qy + qh || box[b + 3] < qy - qh)
                continue;
            Tri t;
            float* dst[3] = {t.a, t.b, t.c};
            for (int v = 0; v < 3; ++v) {
                const float* s = &p[k + v * 3];
                const float  x = s[0] * bd.stretch;
                dst[v][0] = bd.cos_r * x - bd.sin_r * s[1] + dx;
                dst[v][1] = bd.sin_r * x + bd.cos_r * s[1] + dy;
                dst[v][2] = s[2] + bd.slope * x + dz;
            }
            if (std::max({t.a[0], t.b[0], t.c[0]}) < -half || std::min({t.a[0], t.b[0], t.c[0]}) > half
                || std::max({t.a[1], t.b[1], t.c[1]}) < -half || std::min({t.a[1], t.b[1], t.c[1]}) > half)
                continue;
            out.push_back(t);
        }
    });
    // The bed: at most as far down as it goes anywhere.
    if (m_water && oz - half_m < m_water->level) {
        const int i0 = static_cast<int>(std::floor((ox - half) / m_water->cell)), i1 = static_cast<int>(std::floor((ox + half) / m_water->cell));
        const int j0 = static_cast<int>(std::floor((oy - half_m) / m_water->cell)), j1 = static_cast<int>(std::floor((oy + half_m) / m_water->cell));
        for (int j = j0; j <= j1; ++j)
            for (int i = i0; i <= i1; ++i) bed_triangles(*m_water, i, j, ox, oy, oz, [&](const Tri& t) { out.push_back(t); });
    }
    const float k = static_cast<float>(narrow);
    for (size_t n = first; n < out.size(); ++n) {
        out[n].a[0] *= k;
        out[n].b[0] *= k;
        out[n].c[0] *= k;
    }
}

std::optional<RayHit> CollisionWorld::raycast_down(double x, double y, double from_alt) const
{
    if (empty()) return std::nullopt;
    std::optional<RayHit> best;

    auto test = [&](const Tri& t, bool building, uint8_t surface) {
        // Vertical line through the origin: 2D point-in-triangle, then the plane's z.
        const float e0x = t.b[0] - t.a[0], e0y = t.b[1] - t.a[1];
        const float e1x = t.c[0] - t.a[0], e1y = t.c[1] - t.a[1];
        const float det = e0x * e1y - e0y * e1x;
        if (std::fabs(det) < 1e-6f) return;   // vertical face
        const float px = -t.a[0], py = -t.a[1];
        const float u  = (px * e1y - py * e1x) / det;
        const float v  = (e0x * py - e0y * px) / det;
        if (u < 0 || v < 0 || u + v > 1) return;
        const double z = t.a[2] + u * (t.b[2] - t.a[2]) + v * (t.c[2] - t.a[2]);
        if (z > from_alt + 1e-3) return;
        if (!best || z > best->alt) best = RayHit{z, building, surface};
    };

    for_each_in_box(x, y, 0.01, 0.01, [&](Kind kind, size_t id) {
        if (kind == Kind::Tree) return;   // trunks have no top to stand on
        if (kind == Kind::Terrain) {
            const int    pc = m_terrain_chunk[id];
            const float  dx = static_cast<float>(world::wrap_dx((chunk_col(pc) + 0.5) * m_chunk_x - x));
            const float  dy = static_cast<float>((chunk_row(pc) + 0.5) * m_chunk_y - y);
            const float* v  = &m_terrain[id * 9];
            test(Tri{{v[0] + dx, v[1] + dy, v[2]}, {v[3] + dx, v[4] + dy, v[5]}, {v[6] + dx, v[7] + dy, v[8]}},
                 false, m_terrain_surface[id]);
            return;
        }
        const Building&           bd = m_buildings[id];
        const std::vector<float>& p  = m_proto[bd.type];
        const float dx = static_cast<float>(world::wrap_dx((bd.chunk_col + 0.5) * m_chunk_x + bd.x - x));
        const float dy = static_cast<float>((bd.chunk_row + 0.5) * m_chunk_y + bd.y - y);
        for (size_t k = 0; k + 9 <= p.size(); k += 9) {
            Tri t;
            float* dst[3] = {t.a, t.b, t.c};
            for (int v = 0; v < 3; ++v) {
                const float* s = &p[k + v * 3];
                const float  x = s[0] * bd.stretch;
                dst[v][0] = bd.cos_r * x - bd.sin_r * s[1] + dx;
                dst[v][1] = bd.sin_r * x + bd.cos_r * s[1] + dy;
                dst[v][2] = s[2] + bd.slope * x + bd.z;
            }
            test(t, bd.type < m_building_types, 0);
        }
    });
    if (m_water)
        bed_triangles(*m_water, static_cast<int>(std::floor(x / m_water->cell)), static_cast<int>(std::floor(y / m_water->cell)),
                      x, y, 0.0, [&](const Tri& t) { test(t, false, world::k_surface_water); });
    return best;
}

int CollisionWorld::trees_near(double x, double y, double radius) const
{
    if (empty()) return 0;
    int n = 0;
    for_each_in_box(x, y, radius, radius, [&](Kind kind, size_t id) {
        if (kind != Kind::Tree) return;
        const Tree&  t  = m_trees[id];
        const double dx = world::wrap_dx((t.chunk_col + 0.5) * m_chunk_x + t.x - x);
        const double dy = (t.chunk_row + 0.5) * m_chunk_y + t.y - y;
        n += dx * dx + dy * dy <= radius * radius;
    });
    return n;
}

double flight_floor(const StaticWorld& world, double x, double y)
{
    const auto here = world.water(x, y);
    return here ? here->level - std::max(static_cast<double>(here->depth) - 0.4, -0.5) : 1.5;
}

} // namespace physics
