#pragma once

#include <vector>

#include "physics/collision_world.h"
#include "physics/rotating_frame.h"

namespace physics {

// Upright capsule: the segment runs from radius to height − radius above the feet.
struct CapsuleShape
{
    float radius = 0.3f;
    float height = 1.8f;
};

struct CharacterParams
{
    float step_height  = 0.35f;   // ledges climbed without jumping
    float snap         = 0.3f;    // how far the feet follow the ground down when walking
    float max_slope    = 0.7071f; // cos of the steepest walkable slope (45°)
    float walk_speed   = 4.0f;    // m/s
    float sprint_speed = 8.0f;
    float jump_speed   = 5.0f;    // ~1.3 m apex at 1 g
    float ground_accel = 40.0f;   // m/s² toward the wished velocity
    float air_accel    = 4.0f;    // steering in the air, at the weight one has on the floor
    float fall_speed   = 55.0f;   // m/s, where drag stops a fall speeding up in Earth's air at 1 g: a
                                  // skydiver lying flat. Here, at 1.5 atm, it comes to 42 at the floor
};

// Kinematic character state in map space. Position is the bottom of the capsule;
// velocity is in local metres per second along (spinward, axial, up).
struct CharacterBody
{
    double x = 0, y = 0, alt = 0;
    float  v[3] = {0, 0, 0};
    bool   grounded = false;
    float  ground_normal[3] = {0, 0, 1};
};

struct MoveIntent
{
    float wish_x = 0, wish_y = 0;   // desired horizontal direction, length <= 1
    bool  sprint = false;
    bool  jump   = false;
};

// A vehicle the character rides in or on: the step is then taken in its frame, with the
// body's velocity relative to it and the body's position where it is as the step begins. The
// caller moves the body along with the vehicle afterwards.
struct Carrier
{
    float v[3] = {0, 0, 0};   // its velocity and acceleration along (spinward, axial, up), local m/s
    float a[3] = {0, 0, 0};
    // Its spin, where the step's frame turns with it (a craft's cabin, game/craft.h): the body's
    // Coriolis there is −2 w × v. Given in the step's axes as they are written, so for axes that are a
    // mirror (the map's, the cabin's) it is the true spin turned round.
    float w[3] = {0, 0, 0};
    bool  inside = false;     // the air around the body goes along with it
};

// Where the map a character moves in wraps, and what bounds it besides what it collides with: in the
// habitat the hull (beyond each end the cap is a wall) and the light column overhead, which stops short
// of the hubs; in a hub's drum (world::DrumMap) or a craft's cabin nothing but its walls, which are in its
// StaticWorld.
struct MapBounds
{
    double wrap    = 0;       // x wraps at this; 0: it doesn't
    double map_h   = 0;       // the habitat's length, for its hull
    bool   habitat = true;
    double column_gap = 0;    // how far short of each apex the light column stops (world::flight_ceiling)

    static MapBounds of_habitat(double map_h, double column_gap = 0);
    static MapBounds of_drum(double wrap) { return {wrap, 0.0, false, 0.0}; }
    // A craft's cabin (game/craft.h): no wrap, nothing but its walls.
    static MapBounds of_cabin() { return {0.0, 0.0, false, 0.0}; }
};

// One fixed step of a kinematic capsule: input acceleration, rotating-frame
// pseudoforces, the drag of the air (world::Air, which turns with the habitat), then move-and-slide against the static world in three passes
// (step up, horizontal, down with ground snap). `scratch` is reused storage. `moving` are
// further triangles to collide with, relative to the body's position in local metres: vehicles,
// which the world doesn't hold.
void step_character(CharacterBody& body, const MoveIntent& intent, const CapsuleShape& shape,
                    const CharacterParams& params, const RotatingFrame& frame,
                    const StaticWorld& world, const MapBounds& bounds, double dt, std::vector<Tri>& scratch,
                    const std::vector<Tri>* moving = nullptr, const Carrier* carrier = nullptr);

// In the habitat.
inline void step_character(CharacterBody& body, const MoveIntent& intent, const CapsuleShape& shape,
                           const CharacterParams& params, const RotatingFrame& frame,
                           const CollisionWorld& world, double map_h, double dt, std::vector<Tri>& scratch,
                           const std::vector<Tri>* moving = nullptr, const Carrier* carrier = nullptr,
                           double column_gap = 0)
{
    step_character(body, intent, shape, params, frame, world, MapBounds::of_habitat(map_h, column_gap), dt, scratch,
                   moving, carrier);
}

// How far around the body a step can touch anything, for gathering `moving`.
float step_reach(const CharacterBody& body, const CapsuleShape& shape, const CharacterParams& params, double dt);

// Deepest overlap of a capsule standing at the origin with any of `tris`; 0 when
// clear. For tests and debugging.
float capsule_penetration(const std::vector<Tri>& tris, const CapsuleShape& shape);

} // namespace physics
