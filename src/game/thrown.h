#pragma once

#include <cstdint>
#include <vector>

#include <entt/entity/fwd.hpp>

#include "physics/free_body.h"

namespace physics { class CollisionWorld; struct RotatingFrame; }

namespace game {

class TrainSystem;
class HubSystem;
class CraftSystem;
class StreetLife;

// The things one can throw. What the habitat does to a throw shows best in different ones: a stone goes nearly as
// in a vacuum, the rotating frame's curve plain; a ball's spin bends it too; paper and the beach ball are mostly
// air drag; the balloon weighs less than its air and rises to the axis.
enum class ThrownKind : uint8_t { stone, ball, bouncy, beach_ball, paper, balloon, count };

struct ThrownSpec
{
    const char*        name;
    physics::BallShape shape;
    float              speed;     // m/s, as hard as one can throw it
    float              backspin;  // rad/s at that speed
    float              rgb[2][3]; // its two colours
    int                pattern;   // render::Ball::pattern
};

const ThrownSpec& thrown_spec(ThrownKind kind);
// The kind of that name (spaces or underscores), or `count` if there is none.
ThrownKind thrown_kind(const char* name);

// One of them, as a component. Where it is and what frame it moves in are the player's components: a
// CylindricalPosition in the habitat, and a Passenger, InHub or InCraft that says whose frame its Velocity is in.
struct Thrown
{
    ThrownKind kind  = ThrownKind::ball;
    double     age   = 0;        // s
    double     still = 0;        // s it has lain still for: past half a second it is out of the physics
    bool       clear = false;    // has left whoever threw it, who is in its way from then on
    float      hit   = 0;        // the hardest it hit something in the last update, m/s
};

// How near a body is to the player (root CLAUDE.md, "Physics LOD"), and how long its steps are.
enum class PhysicsTier : int { near, middle, far };
inline constexpr double k_tier_step[3]  = {1.0 / 120.0, 1.0 / 30.0, 1.0 / 10.0};   // s
inline constexpr double k_tier_reach[2] = {200.0, 2000.0};                         // m

inline constexpr size_t k_thrown_max  = 128;     // the oldest goes when another is thrown
inline constexpr double k_thrown_life = 900.0;   // s; a fall from the axis takes four minutes

// Throws one from the player's eyes, along (yaw, pitch) as the camera has them (in a craft, the cabin's), at `power`
// (0..1) of the kind's hardest throw, on top of the player's own velocity and in the frame they are in.
entt::entity throw_one(entt::registry& reg, entt::entity player, double radius, ThrownKind kind, float yaw, float pitch,
                       float power, const CraftSystem* craft = nullptr);

// Puts one in the habitat at map (x, y, alt) with velocity v there.
entt::entity spawn_thrown(entt::registry& reg, double radius, ThrownKind kind, double x, double y, double alt,
                          const float v[3], const float spin[3] = nullptr);

// ThrownSystem: steps every one of them for the time since the last call, each in its frame. In the habitat they
// meet the world, trains, craft and cars; in a car, a drum or a cabin its inside, and through an open door they
// go from one to the other. The systems' clocks are at the end of the time, as for update_player.
struct ThrownWorld
{
    const physics::CollisionWorld* collision = nullptr;
    const physics::RotatingFrame*  frame     = nullptr;
    double                         map_h = 0, column_gap = 0, column_radius = 0;
    double                         clock  = 0;            // s: the trains', the drums' and the craft's
    const TrainSystem*             trains = nullptr;
    const HubSystem*               hubs   = nullptr;
    const CraftSystem*             craft  = nullptr;
    const StreetLife*              life   = nullptr;
};
void update_thrown(entt::registry& reg, entt::entity player, const ThrownWorld& world, double dt);

size_t clear_thrown(entt::registry& reg);

// What is drawn: its middle on the habitat's map and its turn in the local axes there.
struct ThrownView
{
    double       x = 0, y = 0, alt = 0;
    float        turn[4] = {0, 0, 0, 1};
    float        v[3] = {0, 0, 0};       // in its frame
    float        radius = 0, hit = 0;
    ThrownKind   kind = ThrownKind::ball;
    entt::entity entity{};
};
void thrown_views(const entt::registry& reg, double radius, std::vector<ThrownView>& out);

} // namespace game
