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

struct TrainCar
{
    std::string                             name;
    float                                   length = 0;
    std::vector<std::array<float, 6>>       boxes;     // collision: x0, y0, z0, x1, y1, z1
    std::vector<TrainDoor>                  doors;
    std::vector<std::array<float, 3>>       buttons;   // to call an elevator or a tram, or send it: x, y, z
    std::array<std::string, k_train_lods>   glbs;
};

struct TrainPlace
{
    int   car    = 0;         // of TrainShape::cars
    float x      = 0;         // the car's middle, from the train's
    bool  turned = false;     // facing the other way
};

// What there is to know of a train besides its looks (tools/trains.py), or of an elevator or a tram
// (tools/lifts.py), from the index.json in assets/models/{trains,elevator,tram}/. Physics and the
// timetable use only this.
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
    // The car that is no part of the train but the gate of a landing, beside it on its left: the
    // elevators' and trams'. −1 for none. It stands at gate_at along the train, by the doors it
    // opens onto; on the right it is turned about its own middle, still there.
    int   gate    = -1;
    float gate_at = 0;
};

// Empty, with a message, without a usable index: no trains run then.
std::optional<TrainShape> load_train_shape(const std::string& dir);

} // namespace world
