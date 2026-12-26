#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "world/formats.h"

namespace world {

constexpr int k_bridge_lods = 4;
// Colours a module set may name beyond the buildings' five materials (glTF materials p0 .. p15), for what
// isn't stone or iron: the statues' bronze, the rides' paint, the stadium's seats.
constexpr int k_palette = 18;     // the last two a tube's phosphors (tools/forma_tubes.py)

// Colours of which each instance of a set that lists `accents` in its index.json takes one, for the palette's
// first two (p0 and p1): the shops' signs. Which one is in its heading (vs_bridge).
constexpr int k_accents = 8;

constexpr int k_glass = 5 + k_palette;  // the material `glass`, past the palette: drawn blended, after the rest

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
};

struct BridgeModels
{
    std::array<float, k_bridge_lods - 1> lod_bands{};      // LOD0..2 band ends, metres; LOD3 beyond
    std::array<float, 3>                 rgb{1, 1, 1};     // the stone
    std::array<float, 3>                 iron{0, 0, 0};    // rails and hangers (not the bridges')
    std::array<float, 3>                 frame{0, 0, 0};   // painted edges and handrails (the stations')
    std::array<float, 3>                 floor{1, 1, 1};   // paving (likewise)
    std::array<std::array<float, 4>, k_palette> palette{};  // index.json's "palette", if it has one; the fourth
                                                            // number is the colour's own light (0 if not given)
    bool                                 accented = false;
    std::array<std::array<float, 4>, k_accents> accents{};
    std::vector<BridgeModel>             types;            // in the manifest's order
};

// The bridges' stonework modelled by tools/forma_bridges.py, the maglev lines' guideway by
// tools/forma_maglev.py, or their stations by tools/forma_stations.py, from `dir`
// (normally assets/models/{bridges,maglev,stations}/): index.json plus lod0..3.glb per module. Every module the world uses must be there; returns nullopt (with
// a message) otherwise: bridges are then bare roadways and the lines aren't drawn, though both
// still collide. `what` names them in messages.
std::optional<BridgeModels> load_bridge_models(const std::string& dir, const std::vector<BridgeType>& types,
                                               const char* what);

} // namespace world
