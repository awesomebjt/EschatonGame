#pragma once

#include <cstddef>
#include <string>

namespace world {

struct WorldData;

// The detailed LOD0 building exteriors modelled in Forma (tools/forma_buildings.py),
// loaded from `dir` (normally assets/models/buildings/): index.json plus one
// lod0.glb per type. Each replaces that type's (LOD 0, exterior) prototype mesh;
// glazing, door glazing, interiors, collision and every coarser LOD stay as
// prototypes.bin has them, because the models are built from the same plan.
//
// Optional by design: a missing directory, a type the index doesn't list, or a
// model that fails to load or no longer matches the manifest's catalogue (name
// or height) keeps the prototypes.bin greybox for that type, with a message.
//
// Also fills world.material_rgb for the materials the models use beyond the facade.
struct BuildingModelResult
{
    size_t loaded    = 0;   // types now drawn from a model at LOD0
    size_t triangles = 0;   // in those models, summed over types
};

BuildingModelResult load_building_models(const std::string& dir, WorldData& world);

} // namespace world
