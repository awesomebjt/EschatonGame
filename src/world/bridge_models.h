#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "world/formats.h"

namespace world {

constexpr int k_bridge_lods = 4;

struct BridgeModel
{
    std::string                              name;
    std::array<PrototypeMesh, k_bridge_lods> lods;   // module-local, see BridgeRecord
};

struct BridgeModels
{
    std::array<float, k_bridge_lods - 1> lod_bands{};      // LOD0..2 band ends, metres; LOD3 beyond
    std::array<float, 3>                 rgb{1, 1, 1};     // the stone
    std::vector<BridgeModel>             types;            // in the manifest's order
};

// The bridges' stonework modelled by tools/forma_bridges.py, from `dir` (normally
// assets/models/bridges/): index.json plus lod0..3.glb per module. Every module the world
// uses must be there; returns nullopt (with a message) otherwise, and the bridges are then
// bare roadways (their stone still collides).
std::optional<BridgeModels> load_bridge_models(const std::string& dir, const std::vector<BridgeType>& types);

} // namespace world
