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

// Aboard a maglev train, a lift or a shuttle (game/trains.h). The player is then simulated in its
// frame: this offset is where they are, their Velocity is relative to the train, and their
// CylindricalPosition only follows.
struct Passenger
{
    int    train = -1;                // none
    double s = 0, t = 0, z = 0;       // game::TrainSystem::Local
};

} // namespace ecs
