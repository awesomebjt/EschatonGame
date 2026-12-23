#include "world/facades.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <vector>

#include "world/world_loader.h"
#include "world/wrap.h"

namespace world {

namespace {

constexpr float k_block_gap = 8.0f;   // m between plots: over the 4 m alley, under the 14 m street

struct Plot
{
    double            x, y;       // centre, map metres
    float             p[4][2];    // corners from the centre
    float             radius;
    bool              alone;      // a block of its own: a skyscraper or a factory
    int               use;        // which finishes it draws from (world::Facade::use)
    BuildingInstance* building;
};

float point_segment2(const float q[2], const float a[2], const float b[2], float ox, float oy)
{
    const float px = q[0] - ox - a[0], py = q[1] - oy - a[1];
    const float dx = b[0] - a[0], dy = b[1] - a[1];
    const float len2 = dx * dx + dy * dy;
    const float t = len2 > 0 ? std::clamp((px * dx + py * dy) / len2, 0.0f, 1.0f) : 0.0f;
    const float ex = px - dx * t, ey = py - dy * t;
    return ex * ex + ey * ey;
}

// Whether two plots come within k_block_gap; (dx, dy) is b's centre from a's. The
// closest points of two convex outlines that don't cross include a corner of one.
bool within_gap(const Plot& a, const Plot& b, float dx, float dy)
{
    constexpr float gap2 = k_block_gap * k_block_gap;
    for (int c = 0; c < 4; ++c) {
        for (int e = 0; e < 4; ++e) {
            if (point_segment2(a.p[c], b.p[e], b.p[(e + 1) & 3], dx, dy) <= gap2
                || point_segment2(b.p[c], a.p[e], a.p[(e + 1) & 3], -dx, -dy) <= gap2)
                return true;
        }
    }
    return false;
}

uint32_t find_root(std::vector<uint32_t>& parent, uint32_t k)
{
    while (parent[k] != k) {
        parent[k] = parent[parent[k]];
        k = parent[k];
    }
    return k;
}

float hash01(int32_t x, int32_t y)
{
    uint32_t h = static_cast<uint32_t>(x) * 0x9E3779B1u ^ static_cast<uint32_t>(y) * 0x85EBCA77u;
    h ^= h >> 15; h *= 0x2C1B3C6Du;
    h ^= h >> 12; h *= 0x297A2D39u;
    h ^= h >> 15;
    return static_cast<float>(h >> 8) / static_cast<float>(1u << 24);
}

} // namespace

size_t assign_facades(WorldData& w)
{
    const Manifest& m = w.manifest;
    if (m.facades.size() < 2) return 0;

    std::vector<Plot> plots;
    float max_radius = 0;
    for (size_t t = 0; t < w.buildings.size(); ++t) {
        const auto& corner = m.building_types[t].plot;
        for (BuildingInstance& b : w.buildings[t]) {
            const float c = std::cos(b.rot), s = std::sin(b.rot);
            Plot p{};
            float mx = 0, my = 0;
            for (int k = 0; k < 4; ++k) {
                p.p[k][0] = c * corner[k][0] - s * corner[k][1];
                p.p[k][1] = s * corner[k][0] + c * corner[k][1];
                mx += 0.25f * p.p[k][0];
                my += 0.25f * p.p[k][1];
            }
            for (auto& q : p.p) {
                q[0] -= mx;
                q[1] -= my;
                p.radius = std::max(p.radius, std::hypot(q[0], q[1]));
            }
            p.x = wrap_x((b.col + 0.5) * m.chunk_x + b.x + mx);
            p.y = (b.row + 0.5) * m.chunk_y + b.y + my;
            p.use   = m.building_types[t].factory ? k_use_factory : m.building_types[t].tower ? k_use_tower : k_use_city;
            p.alone = p.use != k_use_city;
            p.building = &b;
            max_radius = std::max(max_radius, p.radius);
            plots.push_back(p);
        }
    }
    if (plots.empty()) return 0;

    // Grid of cells no narrower than the farthest two centres can be and still touch.
    const double reach = 2.0 * max_radius + k_block_gap;
    const int    nx = std::max(3, static_cast<int>(m.map_w / reach));
    const int    ny = std::max(1, static_cast<int>(m.map_h / reach));
    auto cell_x = [&](double x) { return std::min(nx - 1, static_cast<int>(x / m.map_w * nx)); };
    auto cell_y = [&](double y) { return std::clamp(static_cast<int>(y / m.map_h * ny), 0, ny - 1); };
    std::vector<uint32_t> start(static_cast<size_t>(nx) * ny + 1, 0), order(plots.size());
    for (const Plot& p : plots) ++start[static_cast<size_t>(cell_y(p.y)) * nx + cell_x(p.x) + 1];
    std::partial_sum(start.begin(), start.end(), start.begin());
    {
        std::vector<uint32_t> fill(start.begin(), start.end() - 1);
        for (uint32_t k = 0; k < plots.size(); ++k)
            order[fill[static_cast<size_t>(cell_y(plots[k].y)) * nx + cell_x(plots[k].x)]++] = k;
    }

    // Union-find; the lowest index of a block is its root.
    std::vector<uint32_t> parent(plots.size());
    std::iota(parent.begin(), parent.end(), 0u);
    for (uint32_t a = 0; a < plots.size(); ++a) {
        const Plot& pa = plots[a];
        const int   ca = cell_x(pa.x), ra = cell_y(pa.y);
        for (int r = std::max(0, ra - 1); r <= std::min(ny - 1, ra + 1); ++r) {
            for (int dc = -1; dc <= 1; ++dc) {
                const size_t cell = static_cast<size_t>(r) * nx + (ca + dc + nx) % nx;
                for (uint32_t k = start[cell]; k < start[cell + 1]; ++k) {
                    const uint32_t b = order[k];
                    if (b <= a) continue;
                    const Plot& pb = plots[b];
                    if (pa.alone || pb.alone) continue;
                    const float dx = static_cast<float>(wrap_dx(pb.x - pa.x));
                    const float dy = static_cast<float>(pb.y - pa.y);
                    const float far = pa.radius + pb.radius + k_block_gap;
                    if (dx * dx + dy * dy > far * far) continue;
                    const uint32_t root_a = find_root(parent, a), root_b = find_root(parent, b);
                    if (root_a == root_b || !within_gap(pa, pb, dx, dy)) continue;
                    parent[std::max(root_a, root_b)] = std::min(root_a, root_b);
                }
            }
        }
    }

    // Shares are of the finishes with the same use: the city's, the factories', the towers'. A use
    // with none of its own (an older world's towers) takes the city's.
    float total[3] = {0, 0, 0};
    for (const Facade& f : m.facades) total[f.use] += f.share;
    size_t blocks = 0;
    for (uint32_t k = 0; k < plots.size(); ++k) {
        const uint32_t root = find_root(parent, k);
        if (root != k) {   // roots come first, so theirs is already set
            plots[k].building->facade = plots[root].building->facade;
            continue;
        }
        ++blocks;
        const int use = total[plots[k].use] > 0 ? plots[k].use : k_use_city;
        float  pick = total[use] * hash01(static_cast<int32_t>(plots[k].x), static_cast<int32_t>(plots[k].y));
        size_t chosen = 0;
        for (size_t f = 0; f < m.facades.size(); ++f) {
            if (m.facades[f].use != use) continue;
            chosen = f;
            if (pick < m.facades[f].share) break;
            pick -= m.facades[f].share;
        }
        plots[k].building->facade = static_cast<float>(chosen);
    }
    return blocks;
}

} // namespace world
