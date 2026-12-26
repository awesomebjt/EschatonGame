#pragma once

#include <vector>

#include "physics/character.h"
#include "physics/collision_world.h"

namespace physics {

// Someone with next to no weight, beside the axis (docs/decisions/0033-weightless.md). There is no up to stand along,
// so unlike the walking capsule they turn any way they like, and move in a hub's Cartesian frame (world/hub.h).
//
// What collides is a ball about the eyes, the rest of the body folding out of the way: to turn in place never moves
// them, nor swings a leg through a wall. The legs do reach out below the eyes: they take up the speed of a landing, and
// one stands on them, as far as one weighs anything.
struct FloatParams
{
    float radius     = 0.4f;     // m, about the eyes
    float legs       = 1.65f;    // m from the eyes to the soles
    float legs_take  = 20.0f;    // m/s² they brake with
    float arm        = 0.85f;    // m from the shoulders, which are
    float shoulders  = 0.25f;    // m below the eyes
    float push       = 2.5f;     // m/s that pushing off adds
    float push_most  = 5.0f;     // m/s, and no faster than that by pushing
    float friction   = 0.4f;
    float swim       = 0.25f;    // m/s², paddling at the air, which is no more than a way not to be left hanging
    float swim_speed = 0.8f;     // m/s that comes to
};

struct FloatBody
{
    double p[3] = {0, 0, 0};     // the eyes
    double v[3] = {0, 0, 0};     // m/s
    double f[3] = {0, 0, 1};     // the way they look, and the body's up; at right angles
    double u[3] = {0, 1, 0};
    bool   touching = false;     // the last step ended against something, or standing on it
    float  impact   = 0;         // the speed the last step's collisions took away, but for what the legs took
};

// Turns them in place: to their right, upward, and rolling clockwise as they see it, in radians.
void turn_float(FloatBody& body, double right, double up, double roll);

// One fixed step. `spin`: the frame's, rad/s about +z. `air`: the density, kg/m³, of the air, which is at rest in the
// frame. `swim`: which way they paddle, at most 1 long.
void step_float(FloatBody& body, const FloatParams& params, double spin, double air, const double swim[3],
                const StaticWorld& world, double dt, std::vector<Tri>& scratch);

// Whether anything is within arm's reach, or under the feet, to push off: the nearest, or
// what they stand on if that sends them better the way they look. `out`: its direction away from the surface.
bool float_reach(const FloatBody& body, const FloatParams& params, const StaticWorld& world, std::vector<Tri>& scratch,
                 double out[3]);
// Pushes off it: the way they look, as far as that leads away from it, and straight away from it when they face it.
bool push_off(FloatBody& body, const FloatParams& params, const StaticWorld& world, std::vector<Tri>& scratch);

} // namespace physics
