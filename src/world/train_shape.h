#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace world {

constexpr int k_train_lods    = 4;
constexpr int k_train_accents = 3;

// Materials of the train models, in the order of MATERIALS in tools/trains.py; vs_train and
// fs_train tell them apart by number.
enum TrainMaterial : uint8_t
{
    k_train_body = 0, k_train_accent, k_train_dark, k_train_skirt, k_train_rubber,
    k_train_liner, k_train_floor, k_train_seat, k_train_metal, k_train_yellow,
    k_train_lamp, k_train_headlamp, k_train_window, k_train_glass,
    k_train_materials
};

// A sliding door. Car-local metres: x along the car, y to the left of +x, z above the guideway's
// running surface.
struct TrainDoor
{
    float x = 0, half = 0;     // its middle, and half its opening
    float y = 0;               // the leaves' plane, signed: > 0 on the car's left
    float z0 = 0, z1 = 0;
};

// A seat: the middle of its cushion's top, and the way one sitting on it faces (a unit vector in x, y).
// Car-local (or craft-local) metres.
struct Seat
{
    float x = 0, y = 0, z = 0;
    float fx = 1, fy = 0;
};

struct TrainCar
{
    std::string                             name;
    float                                   length = 0;
    std::vector<std::array<float, 6>>       boxes;     // collision: x0, y0, z0, x1, y1, z1
    std::vector<TrainDoor>                  doors;
    std::vector<Seat>                       seats;
    std::array<std::string, k_train_lods>   glbs;
};

struct TrainPlace
{
    int   car    = 0;         // of TrainShape::cars
    float x      = 0;         // the car's middle, from the train's
    bool  turned = false;     // facing the other way
};

// What there is to know of a train besides its looks (tools/trains.py), from
// assets/models/trains/index.json. Physics and the timetable use only this.
struct TrainShape
{
    float length = 0, half_width = 0, floor = 0, roof = 0, underside = 0;
    float track = 0;                                    // a guide beam's distance from its line's middle
    std::vector<TrainCar>                 cars;
    std::vector<TrainPlace>               train;
    std::array<float, k_train_lods - 1>   lod_bands{};
    std::vector<std::array<float, 3>>     colors;       // by TrainMaterial
    std::array<std::array<float, 3>, k_train_accents> accents{};    // of the trains round the cylinder, the
                                                                    // locals along it, the expresses
};

// Empty, with a message, without a usable index: no trains run then.
std::optional<TrainShape> load_train_shape(const std::string& dir);

} // namespace world
