#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "world/formats.h"
#include "world/train_shape.h"

namespace world {

// A car at one LOD. BuildVertex::tan is not a tangent here: [0] is how far the vertex moves along
// x when its door is fully open, [1] the side that door is on (+1 the car's left; ±2 for the steps
// under it, which move along y instead), and [3] is 1 + TrainMaterial. The windows come last in the index list, because they are drawn blended.
struct TrainMesh
{
    PrototypeMesh mesh;
    uint32_t      solid = 0;   // indices before the glass
};

struct TrainModels
{
    std::vector<std::array<TrainMesh, k_train_lods>> cars;   // as TrainShape::cars
};

// The cars' glbs from `dir` (normally assets/models/trains/). Empty, with a message, if one is
// missing: the trains then run and collide but aren't drawn.
std::optional<TrainModels> load_train_models(const std::string& dir, const TrainShape& shape);

} // namespace world
