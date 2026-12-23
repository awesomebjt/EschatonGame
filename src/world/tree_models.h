#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "world/formats.h"

namespace world {

constexpr int k_tree_lods = 4;

// One LOD of one tree, tree-local (x, y horizontal, z up, origin where the trunk
// meets the ground), in the terrain's vertex layout. rgba: rgb is the colour; a is
// the material and ambient occlusion: below 128 bark (occlusion a / 127), from 128
// foliage (occlusion (a - 128) / 127).
struct TreeMesh
{
    std::vector<Vertex>   vertices;
    std::vector<uint32_t> indices;
};

struct TreeModel
{
    std::string                         name;
    std::array<TreeMesh, k_tree_lods>   lods;
    float height = 0, crown_radius = 0, crown_bottom = 0;   // as modelled, scale 1
};

struct TreeModels
{
    std::array<float, k_tree_lods - 1> lod_bands{};   // LOD0..2 band ends, metres; LOD3 beyond
    std::vector<TreeModel>             species;       // in the manifest's species order
};

// One mesh of every primitive of a glb with positions, normals and COLOR_0 (as the trees' and figures'
// are). glTF is Y-up; the model's local axes are Z-up, so local = (x, -z, y), as for the buildings.
std::optional<TreeMesh> load_vertex_color_glb(const std::string& path);

// The trees modelled by tools/forma_trees.py, from `dir` (normally
// assets/models/trees/): index.json plus lod0..3.glb per species. Every species
// the world plants must be there; returns nullopt (with a message) otherwise, and
// the world then has no trees drawn (they still collide).
std::optional<TreeModels> load_tree_models(const std::string& dir, const std::vector<TreeSpecies>& species);

} // namespace world
