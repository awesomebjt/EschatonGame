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

// In a hub's drum (game/hubs.h). As in a train, the player is simulated in its frame, here its own
// map (world::DrumMap): this is where they are, their Velocity is relative to the drum, and their
// CylindricalPosition only follows, carried round with it.
struct InHub
{
    int    hub = -1;                  // none
    double x = 0, y = 0, alt = 0;     // game::DrumPlace
};

// Aboard a passenger craft (game/craft.h). As in a train, the player is simulated in its frame, here its
// cabin's metres (x right, y forward, z up from its feet): this is where they are, their Velocity is
// relative to the cabin, and their CylindricalPosition only follows. The cabin turns as the craft does;
// its floor's specific force is their weight.
struct InCraft
{
    int    craft = -1;                // none
    double x = 0, y = 0, z = 0;       // game::CraftPlace
};

} // namespace ecs
