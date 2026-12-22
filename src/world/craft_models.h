#pragma once

#include <array>
#include <optional>
#include <string>

#include "world/craft_shape.h"
#include "world/train_models.h"

namespace world {

// The craft's body and its door at each LOD, as the trains' cars are (TrainMesh: glass last). The door
// is drawn shut and turned about its hinge.
struct CraftModels
{
    std::array<TrainMesh, k_craft_lods> body, door;
};

// From `dir` (assets/models/craft/). Empty, with a message, if a glb is missing: the craft then fly and
// collide but aren't drawn.
std::optional<CraftModels> load_craft_models(const std::string& dir, const CraftShape& shape);

} // namespace world
