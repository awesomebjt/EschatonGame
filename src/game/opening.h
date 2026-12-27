#pragma once

#include <cstdint>
#include <optional>

namespace world { struct CraftShape; }

namespace game {

class CraftSystem;

// The player's first flight from the hub, with Thad Martin beside them (docs/story/01-the-flight-down.md). Which one is the
// player's choice, and so is the seat: he takes the one next to it. It is an ordinary flight; nothing is changed but that nobody
// rides beside a free seat until then (rider_in's `pairs`).
struct Opening
{
    int    craft    = -1;
    int    seat     = -1;       // the player's
    int    his_seat = -1;       // beside it
    double out      = 0;        // the trains' clock when the fans take it out: the scene's 0 s
    double seated   = 0;        // ... and when he is in his seat
    bool   walks    = true;     // having walked aboard before that; or he is there after a moment's dark
};

// The flight that a craft standing in its bay makes next, with the player in `seat`; none if it isn't in a bay, or that seat has
// none beside it. He sets out at once if there is time before the gate shuts.
std::optional<Opening> join_flight(const CraftSystem& craft, int which, int seat, double clock);

// He needs this long, s, from beyond the gate to any seat, and the gate shuts this long before the fans take the craft out.
inline constexpr double k_his_walk   = 13.0;
inline constexpr double k_gate_shuts = 24.0;

// Where he is on his way to his seat, in craft-local metres: up the ramp, along the aisle, and down into it.
struct HisWalk
{
    bool   sits = false;
    double x = 0, y = 0, z = 0;     // his feet, or once he sits, the cushion under him
    double fx = 0, fy = 1;          // facing
    double stride = 0;              // rad through it, as a walker's (vs_figure)
};
HisWalk his_walk(const world::CraftShape& shape, const Opening& o, double clock);

// His looks: the crowd's black suit, and the seed that gives him grey hair with it (render::FigureInstance).
inline constexpr uint8_t     k_thad_martin = 38;
inline constexpr const char* k_his_look    = "suit";

} // namespace game
