#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "world/train_shape.h"
#include "world/tree_models.h"

namespace world {

// The people, pigeons and cars of tools/figures.py, in its order (people.bin's kinds).
enum class Figure : uint8_t { Stand = 0, Sit = 1, Drive = 2, Pigeon = 3, Car = 4, Van = 5,
                              Walk = 6 };
inline constexpr int k_figures = 7;

// Model-local x right, y forward, z up, in the terrain's vertex layout; the vertex alpha says which colour
// a vertex takes (shaders/vs_figure.sc).
struct FigureModel
{
    // One person or body of several: they dress and stand differently, or are another make of car.
    struct Variant
    {
        std::string           name;
        std::vector<TreeMesh> lods;           // nearest first
        std::vector<TreeMesh> glass;          // a car's windows, to blend over it; empty on a LOD without
    };
    std::string          name;
    std::vector<Variant> variants;            // each with as many LODs
    std::vector<float>   lod_bands;           // where each LOD but the last ends, m
    float length = 0, width = 0, height = 0;  // a car's
    std::vector<Seat> seats;                  // a car's: where a person_drive sits, facing +y

    // The variant of that name; -1 for none.
    int variant(std::string_view called) const
    {
        for (size_t k = 0; k < variants.size(); ++k)
            if (variants[k].name == called) return static_cast<int>(k);
        return -1;
    }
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
