#include "world/water.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

#include "world/formats.h"

namespace world {

bool WaterGrid::at(double x, double y, Here& out) const
{
    const double gx = x / cell, gy = y / cell;
    const int    i = static_cast<int>(std::floor(gx)), j = static_cast<int>(std::floor(gy));
    const Node*  n[4];
    if (!corners(i, j, n)) return false;
    const float fx = static_cast<float>(gx - i), fy = static_cast<float>(gy - j);
    // The cell is cut from its first corner to its last.
    const float w[4] = {1.0f - std::max(fx, fy), std::max(0.0f, fx - fy), std::max(0.0f, fy - fx), std::min(fx, fy)};
    out = {};
    for (int k = 0; k < 4; ++k) {
        out.depth += w[k] * n[k]->depth * 0.01f;
        out.u     += w[k] * n[k]->u * 0.02f;
        out.v     += w[k] * n[k]->v * 0.02f;
    }
    return out.depth > 0;
}

std::shared_ptr<const WaterGrid> load_water(const std::string& world_dir, const Manifest& m)
{
    std::ifstream in(world_dir + "/water.bin", std::ios::binary);
    if (!in || m.water_cell <= 0) return nullptr;
    const std::vector<char> b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    // "WATR", version, nodes a side of a tile, tiles across and along, how many there are; the index; the tiles.
    static_assert(sizeof(WaterGrid::Node) == 4);
    uint32_t head[5] = {};
    if (b.size() >= 24) std::memcpy(head, b.data() + 4, sizeof head);
    const size_t cells = size_t{head[2]} * head[3], per = size_t{head[1]} * head[1], count = head[4];
    auto g = std::make_shared<WaterGrid>();
    g->cell    = m.water_cell;
    g->level   = m.water_z;
    g->tile    = static_cast<int>(head[1]);
    g->tiles_x = static_cast<int>(head[2]);
    g->tiles_y = static_cast<int>(head[3]);
    g->nodes_x = g->tiles_x * g->tile;
    g->nodes_y = g->tiles_y * g->tile;
    if (b.size() < 24 || std::memcmp(b.data(), "WATR", 4) != 0 || head[0] != 1 || head[1] == 0
        || std::fabs(g->nodes_x * g->cell - m.map_w) > 1e-3 || g->nodes_y * g->cell < m.map_h
        || b.size() != 24 + 4 * cells + count * per * sizeof(WaterGrid::Node)) {
        std::fprintf(stderr, "world: water.bin doesn't fit this world; rerun tools/water.py\n");
        return nullptr;
    }
    g->index.resize(cells);
    std::memcpy(g->index.data(), b.data() + 24, 4 * cells);
    for (const uint32_t t : g->index) {
        if (t == ~0u || t < count) continue;
        std::fprintf(stderr, "world: water.bin has a malformed index\n");
        return nullptr;
    }
    g->nodes.resize(count * per);
    std::memcpy(g->nodes.data(), b.data() + 24 + 4 * cells, g->nodes.size() * sizeof(WaterGrid::Node));
    return g;
}

} // namespace world
