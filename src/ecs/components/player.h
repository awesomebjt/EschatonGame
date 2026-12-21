#pragma once

namespace ecs {

struct PlayerTag {};

// Per-player controller state that isn't physics: the fixed-step accumulator and
// a jump press waiting for the next step.
struct PlayerControl
{
    double accumulator = 0;
    bool   jump_queued = false;
};

// Aboard a maglev train (game/trains.h). The player is then simulated in the train's frame:
// this offset is where they are, their Velocity is relative to the train, and their
// CylindricalPosition only follows.
struct Passenger
{
    int    train = -1;        // none
    double x = 0, y = 0;      // map metres from the train's middle
};

} // namespace ecs
