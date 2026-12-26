#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace world {

struct Manifest;

// How deep the river and the lakes are and how the river runs (tools/water.py, world/water.bin): a grid of nodes
// `cell` metres apart over the whole floor, kept in square tiles only where there is water. Between nodes it is
// linear over two triangles a cell, the same for what one swims over and what is drawn.
struct WaterGrid
{
    // A node as the file has it. Past the water's edge the depth goes on below 0, so that where it crosses 0 between
    // two nodes is where the edge is.
    struct Node
    {
        int16_t depth;      // cm under the surface; k_none: nothing is said here
        int8_t  u, v;       // the current along map x and y, 1/50 m/s
    };
    static constexpr int16_t k_none = -32768;

    struct Here
    {
        float depth = 0;            // m
        float u = 0, v = 0;         // m/s
    };

    double cell  = 4;
    float  level = -3;              // the surface's altitude, the same everywhere
    int    tile  = 25;              // nodes a side
    int    tiles_x = 0, tiles_y = 0;
    int    nodes_x = 0, nodes_y = 0;
    std::vector<uint32_t> index;    // by tile, row by row; ~0: no tile
    std::vector<Node>     nodes;    // tile * tile a tile, row by row

    // Node i along x, which wraps, and j along y; null where nothing is said.
    const Node* node(int i, int j) const
    {
        if (j < 0 || j >= nodes_y) return nullptr;
        i %= nodes_x;
        if (i < 0) i += nodes_x;
        const uint32_t t = index[static_cast<size_t>(j / tile) * tiles_x + i / tile];
        if (t == ~0u) return nullptr;
        const Node& n = nodes[(static_cast<size_t>(t) * tile + j % tile) * tile + i % tile];
        return n.depth == k_none ? nullptr : &n;
    }
    // The corners of cell (i, j): (i, j), (i+1, j), (i, j+1), (i+1, j+1). False if it has no water in it.
    bool corners(int i, int j, const Node* n[4]) const
    {
        for (int k = 0; k < 4; ++k)
            if (!(n[k] = node(i + (k & 1), j + (k >> 1)))) return false;
        return n[0]->depth > 0 || n[1]->depth > 0 || n[2]->depth > 0 || n[3]->depth > 0;
    }
    // False where there is no water.
    bool at(double x, double y, Here& out) const;
};

// Null if the world has none (it is older than this: its water is a flat solid floor), or if the file doesn't fit it,
// which is said.
std::shared_ptr<const WaterGrid> load_water(const std::string& world_dir, const Manifest& m);

} // namespace world
