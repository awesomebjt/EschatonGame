#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "world/formats.h"

namespace world {

struct HubInterior;

// The hubs' materials, as MATERIALS in tools/forma_hub.py. BuildVertex::tan[3] is 1 + this.
enum HubMaterial : int
{
    k_hub_hull, k_hub_plate, k_hub_deck, k_hub_steel, k_hub_frame, k_hub_hatch, k_hub_lamp,
    k_hub_dark, k_hub_wood, k_hub_fabric, k_hub_paint, k_hub_accent, k_hub_screen, k_hub_plant,
    k_hub_amber,
    k_hub_glass,     // last: drawn blended
    k_hub_materials
};

inline constexpr int k_hub_lods = 4;

// The hangar's bays' moving parts (BAY_PARTS in tools/forma_hub.py), each modelled once, in bay 0
// (the drum frame's +x), shut and at rest: the engine moves them and turns them to each bay. Last, the leaves of
// a berth's doorway at the Heat Works' gallery (GALLERY_PARTS), likewise in the works' frame, of the outer hatch, which
// slide along x, and of the ferry's doorway in the steel wall (FERRY_PARTS), as the bays'.
enum HubBayPart : int { k_bay_leaf_a, k_bay_leaf_b, k_bay_harness, k_bay_gate_a, k_bay_gate_b, k_berth_leaf_a, k_berth_leaf_b,
                      k_hatch_leaf_a, k_hatch_leaf_b, k_lobby_leaf_a, k_lobby_leaf_b, k_bay_parts };
inline constexpr int k_bay_lods = 2;

// A part at one LOD, in hub-local metres (world/hub.h); the glass last in the index list, because
// it is drawn blended.
struct HubMesh
{
    PrototypeMesh mesh;
    uint32_t      solid = 0;   // indices before the glass
};

struct HubModels
{
    std::array<HubMesh, k_hub_lods> shell, drum, spar;   // fixed to the habitat; turning; fixed, beyond it
    std::array<HubMesh, k_hub_lods> works;               // the Heat Works, in a hub's place at the south end
    std::array<std::array<HubMesh, k_bay_lods>, k_bay_parts> bay;   // in the drum's frame; empty if missing
    std::array<std::array<float, 3>, k_hub_materials> colors{};
    std::array<float, k_hub_lods - 1>                 bands{};
    // The furniture, one LOD each, in its own frame (x across, its front toward −y, z up).
    std::vector<std::string>   prop_names;
    std::vector<PrototypeMesh> props;
};

// The hubs' models from `dir` (assets/models/hub/, tools/forma_hub.py). Empty, with a message, if
// they are missing: the hubs are then not drawn.
std::optional<HubModels> load_hub_models(const std::string& dir);

// The furniture of end `end`'s drum laid on its floor (HubInterior), as one mesh in the drum's own
// frame, the drum part's: each piece rigid on the curved floor, as buildings stand, or bent onto it
// vertex by vertex where its prop says so. Empty if that drum has none, or a prop has no model.
std::optional<HubMesh> bake_hub_interior(const HubModels& models, const HubInterior& interior, size_t end, int inward);

} // namespace world
