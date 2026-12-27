#pragma once

#include <cstdint>
#include <optional>

#include "game/hubs.h"

namespace game {

class CraftSystem;

// The opening scene's flight, the player's first one down from the hub with Thad Martin beside them
// (docs/story/01-the-flight-down.md): which of the timetable's, and where they sit. It is an ordinary flight; only the
// clock is set to it.
struct Opening
{
    int    craft    = -1;
    int    seat     = -1;       // the player's, at a window
    int    his_seat = -1;       // beside it, on the aisle
    double out      = 0;        // the trains' clock when the fans take it out: the scene's 0 s
    double start    = 0;        // ... and when the player stands at its gate
    HubSystem::Spawn gate;      // where, facing it
};

// A flight to `pad` that is under way round noon of a day `day` s long, in a craft with a pair of seats of which the
// timetable's riders have only the one on the aisle: he is that rider, so nothing else has to know of him. The player
// has `lead` s from the gate until then.
std::optional<Opening> plan_opening(const CraftSystem& craft, const HubSystem& hubs, int pad, double day, double lead);

// His looks: a seed that gives a figure the suit, sitting or standing (render::FigureRenderer picks the variant by it,
// vs_figure the colours: black, with grey hair). Walking it would be another: 169 has the suit in every pose, and red hair.
inline constexpr uint8_t k_thad_martin = 38;

} // namespace game
