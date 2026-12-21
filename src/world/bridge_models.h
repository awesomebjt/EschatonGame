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
    std::array<float, 3>                 iron{0, 0, 0};    // rails and hangers (the maglev's only)
    std::vector<BridgeModel>             types;            // in the manifest's order
};

// The bridges' stonework modelled by tools/forma_bridges.py, or the maglev lines' guideway by
// tools/forma_maglev.py, from `dir` (normally assets/models/bridges/ and maglev/): index.json
// plus lod0..3.glb per module. Every module the world uses must be there; returns nullopt (with
// a message) otherwise: bridges are then bare roadways and the lines aren't drawn, though both
// still collide. `what` names them in messages.
std::optional<BridgeModels> load_bridge_models(const std::string& dir, const std::vector<BridgeType>& types,
                                               const char* what);

} // namespace world
