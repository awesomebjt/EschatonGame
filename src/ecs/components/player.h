#pragma once

#include <cstdint>

#include "physics/character.h"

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

// Next to weightless beside the axis (game::update_player, docs/decisions/0033-weightless.md). While `on`, the
// CylindricalPosition is the eyes', not the feet's, and they face any way: `f` is the way they look and `u` their up,
// in the habitat's own Cartesian frame (H in world/hub.h). The Velocity is along the map's axes at the eyes.
struct Floating
{
    bool   on = false;
    double f[3] = {0, 0, 1};
    double u[3] = {0, 1, 0};
};

// Sitting in a seat of the train (Passenger) or craft (InCraft) the player is aboard: not simulated,
// carried with it, free only to turn their head (game::sit, game::stand). The place in Passenger or InCraft
// is then the feet's, on the floor in front of the seat; `eye` is the eyes' height over that, 1 m over
// the cushion.
struct Seated
{
    int   seat = -1;                  // none
    float eye  = 0;
    bool  held = false;               // put there for a flight, and kept there until it ends
    bool  strapped = false;           // ... held until the craft stands with its door down, whatever flight it is
    // On a seat that stands still (game::GroundSeats): where they stood before, for getting up.
    bool   ground = false;
    double back[3] = {0, 0, 0};       // map x, y, alt
};

// The wingsuit (physics::Suit, docs/decisions/0020-wingsuit-and-injury.md): on only in the air, folded away
// on landing. Heading in radians as the camera's yaw, the stick −1 (dive) … 1 (stalled), bank + right.
struct Wingsuit
{
    bool  on      = false;
    float heading = 0, stick = 0, bank = 0, alpha = 0;
    float canopy  = 0;      // the parachute: 0 packed, 1 open (a jump in the air opens it)
};

// The last time the player hit something hard enough to hurt (game/injury.h), for the screen's red pulse and the
// sound; `count` goes up with each one. And how they are.
struct Injury
{
    int      level = 0;               // game::Hurt
    float    speed = 0;               // m/s lost in the collision
    uint32_t count = 0;
    double   since = 1e9;             // seconds since it
    float    health = 100;            // of 100; at 0 they are out cold
    double   down   = -1;             // seconds they have been; < 0: on their feet
};

// In the river or a lake (physics::SwimParams).
struct Swimming
{
    float wet    = 0;                 // m of water over the feet; 0: none
    physics::Haul haul;               // pulling oneself out over an edge
    bool  on     = false;             // out of their depth: swimming, not wading
    float splash = 0;                 // m/s at which they went in at the surface in the last update; 0: they didn't
    float breath = 1;                 // of a full one; at 0, under water, health goes instead
};

} // namespace ecs
