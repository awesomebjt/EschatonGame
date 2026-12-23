#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "world/train_shape.h"
#include "world/tree_models.h"

namespace world {

// The low-polygon people, pigeons and cars of tools/figures.py, in its order (people.bin's kinds).
enum class Figure : uint8_t { Stand = 0, Sit = 1, Drive = 2, Pigeon = 3, Car = 4, Van = 5 };
inline constexpr int k_figures = 6;

// Model-local x right, y forward, z up, in the terrain's vertex layout; the vertex alpha says which colour
// a vertex takes (shaders/vs_figure.sc).
struct FigureModel
{
    std::string           name;
    std::vector<TreeMesh> lods;               // nearest first
    std::vector<float>    lod_bands;          // where each but the last ends, m
    float length = 0, width = 0, height = 0;  // a car's
    std::vector<Seat> seats;                  // a car's: where a person_drive sits, facing +y
};

struct FigureModels
{
    std::array<FigureModel, k_figures> models;
    float wing_root = 0.035f;
    const FigureModel& operator[](Figure f) const { return models[static_cast<size_t>(f)]; }
};

// index.json and the glbs in `dir` (normally assets/models/figures/). Nullopt, with a message, if any is
// missing: then no one is drawn.
std::optional<FigureModels> load_figure_models(const std::string& dir);

} // namespace world
