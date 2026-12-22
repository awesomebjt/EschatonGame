#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "world/formats.h"

namespace world {

constexpr int k_bridge_lods = 4;

// What a long lattice comes to from afar, where its bars are thinner than a pixel: a ribbon along its
// middle line, as wide as it looks and as dense as it is on average.
struct Lattice
{
    std::array<float, 3> a{}, b{};              // the line's ends, module-local; it runs along x or z
    std::array<float, 2> size{}, solid{};       // along the other two axes, in order: how big it is,
                                                // and how much of that is steel
};

struct BridgeModel
{
    std::string                              name;
    std::array<PrototypeMesh, k_bridge_lods> lods;   // module-local, see BridgeRecord
    std::optional<Lattice>                   lattice;    // drawn in place of the last LOD
};

struct BridgeModels
{
    std::array<float, k_bridge_lods - 1> lod_bands{};      // LOD0..2 band ends, metres; LOD3 beyond
    std::array<float, 3>                 rgb{1, 1, 1};     // the stone
    std::array<float, 3>                 iron{0, 0, 0};    // rails, hangers, lattice (not the bridges')
    std::array<float, 3>                 frame{0, 0, 0};   // painted edges and handrails (the stations')
    std::array<float, 3>                 floor{1, 1, 1};   // paving (likewise)
    std::vector<BridgeModel>             types;            // in the manifest's order
};

// The bridges' stonework modelled by tools/forma_bridges.py, the maglev lines' guideway by
// tools/forma_maglev.py, or their stations and scaffolds by tools/forma_stations.py, from `dir`
// (normally assets/models/{bridges,maglev,stations,scaffold}/): index.json plus lod0..3.glb per module. Every module the world uses must be there; returns nullopt (with
// a message) otherwise: bridges are then bare roadways and the lines aren't drawn, though both
// still collide. `what` names them in messages.
std::optional<BridgeModels> load_bridge_models(const std::string& dir, const std::vector<BridgeType>& types,
                                               const char* what);

} // namespace world
