#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "world/train_shape.h"   // Seat

namespace world {

constexpr int k_craft_lods    = 4;
constexpr int k_craft_accents = 4;

// One of a craft's lights (render::CraftLights): the navigation lights, the anticollision beacons, the strobes
// and the landing light.
struct CraftLight
{
    enum class Kind : uint8_t { Left, Right, Tail, Beacon, Strobe, Landing };
    Kind                 kind = Kind::Left;
    std::array<float, 3> at{};
};

// What there is to know of a passenger craft besides its looks (tools/craft.py), from
// assets/models/craft/index.json. Physics and the timetable use only this. Craft-local metres: x to its
// right, y forward (its nose), z up from its feet, the origin between them in its middle; laid out as map
// space is, so a rider walks in them as anyone does on the map. The materials are the trains'
// (world/train_shape.h), and fs_train draws it.
struct CraftShape
{
    float length = 0, span = 0, height = 0;
    float middle = 0;                       // the middle of its height, which its routes are of
    float floor = 0, ceiling = 0;           // the cabin's
    std::array<float, 6> cabin{};           // x0, y0, z0, x1, y1, z1: where a rider's feet are aboard
    std::array<float, 3> aisle{};           // where Craft.board puts one
    // The door is its front, a ramp hinged at the sill, about x through (y, z) = hinge: shut at 0, down at
    // `open` radians (its far end on the ground), `time` s either way. `door` is its box shut.
    // The ferry's (tools/ferry.py) slides instead, `slide` metres to its right.
    float hinge[2] = {0, 0}, open = 0, slide = 0, door_time = 0;
    std::array<float, 6> door{};
    std::vector<std::array<float, 6>> hull;     // what one outside walks into; the doorway left open
    std::vector<std::array<float, 6>> boxes;    // and one inside
    std::vector<Seat>                 seats;
    // What is in the pocket before a seat (the ferry's): a pouch of something to drink, or to eat; its middle, standing up.
    struct Pouch { int seat = 0; bool food = false; std::array<float, 3> at{}; };
    std::vector<Pouch>                pouches;
    std::vector<CraftLight>           lights;
    std::vector<std::array<float, 2>> ducts;        // each fan's middle (x, y), its radius and heights
    float duct_radius = 0, duct_z[2] = {0, 0};
    std::array<float, k_craft_lods - 1> lod_bands{};
    std::vector<std::array<float, 3>>   colors;     // by world::TrainMaterial
    std::array<std::array<float, 3>, k_craft_accents> accents{};   // one to a north pad, and the gallery's craft
    std::array<std::string, k_craft_lods> body, door_glbs;
};

// Empty, with a message, without a usable index: no craft fly then. The ferry's is one too.
std::optional<CraftShape> load_craft_shape(const std::string& dir);

} // namespace world
