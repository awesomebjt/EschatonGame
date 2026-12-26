#pragma once

#include <cstdint>
#include <vector>

#include "physics/character.h"
#include "physics/collision_world.h"
#include "physics/rotating_frame.h"

namespace physics {

// What a thrown or floating thing is, as far as its flight goes: a ball (docs/decisions/0025-thrown-objects.md).
struct BallShape
{
    float radius      = 0.05f;   // m
    float mass        = 0.2f;    // kg, with whatever gas is inside it
    float drag        = 0.47f;   // C_D of its cross-section: a smooth sphere's
    float bounce      = 0.5f;    // the share of the speed into a surface that comes back
    float friction    = 0.5f;    // Coulomb's, on what it touches
    float rolling     = 0.02f;   // the share of its weight that holds it back as it rolls
    float spin_loss   = 0.05f;   // per second: how the air slows its spin
    float skip        = 0.0f;    // the steepest it may meet water and bounce off it, radians; 0: a ball's of its density
};

struct BallBody
{
    double x = 0, y = 0, alt = 0;      // its middle, map metres (or a drum's map's, or a cabin's metres)
    float  v[3]    = {0, 0, 0};        // local m/s along (spinward, axial, up), as a character's
    float  spin[3] = {0, 0, 0};        // rad/s about the same axes
    float  turn[4] = {0, 0, 0, 1};     // which way round it is, a quaternion in the same axes
    bool   touching = false;           // the last step ended or passed against something that holds it up
    float  impact   = 0;               // the hardest it hit anything in the last step, m/s into the surface
    float  wet      = 0;               // the share of it under water as the step ended
    float  splash   = 0;               // the speed, m/s, at which it went in at the surface, or skipped off it, in the step
};

// The triangles from the last range's `end` (or 0) up to this one's move at v. For `moving` below: a ball is far
// smaller than what a train goes in a step, so where a surface is isn't enough.
struct MovingRange
{
    uint32_t end = 0;
    float    v[3] = {0, 0, 0};
};

struct BallWorld
{
    const StaticWorld*              world  = nullptr;   // null: only `moving`
    const std::vector<Tri>*         moving = nullptr;   // relative to the ball's middle as the step begins
    const std::vector<MovingRange>* ranges = nullptr;   // what of it moves; the rest stands still
    double                          column_radius = 0;  // the light column's, solid (the habitat only); 0: none
};

// One step of a ball: the rotating frame's pseudoforces, the air's drag, lift (Magnus) and buoyancy, and what it
// bounces off. The air stands still in the frame (world::Air), so what counts is the velocity relative to that:
// a ball "at rest" in a fall from the axis is in a wind of ωr to anyone outside, and the air carries it along.
//
// The motion is right to second order in dt and the drag never overshoots, so `dt` may be a hundredth of a second
// near the player and a tenth far off. The path is swept against every triangle, so no speed tunnels.
//
// In the habitat's water (StaticWorld::water) the water bears it up by what of it is under, drags at it a thousand
// times as hard and takes it along with the current: what is lighter than water floats. Something fast and nearly
// level bounces off the surface: a skipping stone. Long steps are cut into short ones there, or a float would leap.
//
// `carrier` is as step_character's: the step is then in a vehicle's frame, whose air goes with it.
void step_ball(BallBody& body, const BallShape& shape, const RotatingFrame& frame, const BallWorld& around,
               const MapBounds& bounds, double dt, std::vector<Tri>& scratch, const Carrier* carrier = nullptr);

// How far round its middle a step can touch anything, for gathering `moving`.
float ball_reach(const BallBody& body, const BallShape& shape, double dt);

// The speed at which drag balances its weight (less what the air bears) at `alt`; upward for what floats.
double ball_fall_speed(const BallShape& shape, const RotatingFrame& frame, double alt);

} // namespace physics
