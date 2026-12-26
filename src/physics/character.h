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

// A wingsuit (docs/decisions/0020-wingsuit-and-injury.md): worn in the air, it turns the fall into a glide
// of about 2.4 : 1 at 38–41 m/s forward and 16 down near the floor. Its lift, ½ρ C_L(α) A |u|², stands at
// right angles to the air's flow past the body, tilted by the bank; its drag runs against it. The air stands
// still in the habitat's frame, so the rotating frame's pseudoforces come on top as for any fall: facing
// anti-spinward one is lighter and glides further, facing spinward one sinks faster.
//
// The flyer holds an angle of attack rather than a body pitch: the stick sets it, and the body lies at it to
// the flow. That is what a real flyer does by feel, and it keeps the glide stable hands-off.
struct SuitParams
{
    float mass       = 85.0f;     // kg, flyer and suit
    float area       = 1.6f;      // m², the suit's planform
    float cd0        = 0.08f;     // drag with no lift: a body in a suit is no wing
    float induced    = 0.5f;      // C_D = cd0 + induced · C_L²; with cd0, a best glide of 2.5
    float slope      = 2.6f;      // dC_L/dα per radian, a wing as long as it is wide
    float stall      = 0.5f;      // rad: past it the flow breaks away, lift falls and drag climbs
    float trim       = 0.115f;    // rad, hands-off
    float dive       = 0.03f;     // rad, the stick full forward
    float pull       = 0.46f;     // rad, at 70% of the stick back: the most lift short of the stall
    float deep       = 0.75f;     // rad, the stick held fully back: stalled
    float pitch_rate = 1.0f;      // the stick's travel a second held, 4 when going back the other way
    float settle     = 0.35f;     // s, its time constant back to trim on release
    float bank_max   = 0.87f;     // rad (50°)
    float bank_rate  = 1.2f;      // rad/s
    float level      = 0.4f;      // s, the time constant back to level on release
};

// The parachute that ends a flight: the same model with a big, slow wing. The suit's numbers go over to these as it opens.
struct Canopy
{
    static constexpr float k_open = 2.2f;     // s to open: the slider holds it back, or it would pull at 15 g
    static constexpr SuitParams params()
    {
        SuitParams p;
        p.area = 13.0f, p.cd0 = 0.15f, p.induced = 0.28f, p.slope = 2.6f;     // glides 2.4 at 10 m/s, sinking 4
        p.stall = 0.55f, p.trim = 0.24f, p.dive = 0.13f, p.pull = 0.46f, p.deep = 0.7f;
        p.bank_max = 0.5f, p.bank_rate = 0.8f;
        return p;
    }
};

struct Suit
{
    bool  on      = false;
    float heading = 0;     // radians, as the camera's yaw: forward is (sin, cos) in (x, y). Follows the
                           // flight's direction, and is kept while falling straight down
    float stick   = 0;     // −1 (dive) … 1 (pulled fully back); 0 is trim
    float bank    = 0;     // radians, + right
    float alpha   = 0;     // the angle of attack of the last step
    float canopy  = 0;     // the parachute: 0 packed, 1 open; a jump in the air opens it
};

// In the water (docs/decisions/0042-water.md): wading to the chest, then swimming, the eyes just over the surface at rest.
// What the body weighs there is how far its lungs' buoyancy falls short, and the water's grip is what the arms and legs
// have on it: a swimmer reaches the speed they stroke for in half a second, relative to the current.
struct SwimParams
{
    float wade    = 1.2f;     // m of water over the feet from which one swims rather than walks
    float afloat  = 1.42f;    // ... at which one floats, at rest
    float lift    = 1.05f;    // the most the water bears of one's weight: all under, one comes up slowly
    float speed   = 2.0f;     // m/s
    float sprint  = 3.2f;
    float grip    = 2.4f;     // 1/s, toward the wished velocity
    float drag    = 0.45f;    // 1/m, of a body falling in at speed: a dive from a bridge stops 3 m down
    float haul    = 1.1f;     // m over the water of the highest edge one can pull oneself out on: a quay, a dock, a boat
    float slap    = 0.4f;     // the share of the speed one goes in at that is felt as a blow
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
    SuitParams suit;
    SwimParams swim;
};

// Pulling oneself out of the water over an edge: up along it to `top`, then in over it.
struct Haul
{
    float  left = 0;          // s until it is given up; 0: not at it
    double top  = 0;          // the edge's altitude
    float  dx = 0, dy = 0;    // the way in
};

// Kinematic character state in map space. Position is the bottom of the capsule;
// velocity is in local metres per second along (spinward, axial, up).
struct CharacterBody
{
    double x = 0, y = 0, alt = 0;
    float  v[3] = {0, 0, 0};
    bool   grounded = false;
    float  ground_normal[3] = {0, 0, 1};
    Suit   suit;
    // The speed the last step lost to what it ran into (m/s): the change of velocity across the
    // collision, so a landing's fall speed, or the part of a speed straight into a wall.
    float  impact = 0;
    // In the habitat's water: how much of it stands over the feet (0: none), whether one swims, and the speed at which
    // the last step went in at the surface.
    float  wet      = 0;
    bool   swimming = false;
    float  splash   = 0;
    Haul   haul;
};

struct MoveIntent
{
    float wish_x = 0, wish_y = 0;   // desired horizontal direction, length <= 1
    bool  sprint = false;
    bool  jump   = false;
    float pitch  = 0;               // the wingsuit's stick: +1 pulls up (S), −1 dives (W)
    float bank   = 0;               // +1 banks right (D), −1 left (A)
    float swim[3] = {0, 0, 0};      // the way one strokes in the water, length <= 1: as one looks, up and down too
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
    // For a ball in a frame of its own beside the axis (physics::AxisWorld): the density of its air, kg/m³ (0: the
    // step's frame says), and which way is up, for what may lie still on something.
    double air   = 0;
    float  up[3] = {0, 0, 1};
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

// The wingsuit's lift and drag per unit mass (m/s²) for a body moving at `u` through the air of density
// `rho`, and the angle of attack it flies at, from its stick. Turns the suit's heading toward the flight's.
void suit_acceleration(Suit& suit, const SuitParams& params, const float u[3], double rho, double out[3]);

// How far around the body a step can touch anything, for gathering `moving`.
float step_reach(const CharacterBody& body, const CapsuleShape& shape, const CharacterParams& params, double dt);

// Deepest overlap of a capsule standing at the origin with any of `tris`; 0 when
// clear. For tests and debugging.
float capsule_penetration(const std::vector<Tri>& tris, const CapsuleShape& shape);

} // namespace physics
