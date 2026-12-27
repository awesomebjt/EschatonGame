#pragma once

#include <cstdint>
#include <vector>

#include <entt/entity/fwd.hpp>

#include "ecs/components/player.h"
#include "ecs/components/spatial.h"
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
enum class ThrownKind : uint8_t { stone, ball, bouncy, beach_ball, paper, balloon, drink, food, count };
// The first of them are always to hand (game/toolbox.h); a pouch one has to take from somewhere.
inline constexpr int k_thrown_to_hand = static_cast<int>(ThrownKind::drink);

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

// Whose hand a thing is in, or who touched it last: a net::PlayerColor, or
inline constexpr int8_t k_nobody = -1;
inline constexpr int8_t k_me     = 100;   // this game's player, whatever their colour

// Where something is, in the frame it is in: the components that say so for a player and for a thrown thing. `pos`
// counts in the open habitat only.
struct Place
{
    ecs::CylindricalPosition pos;
    ecs::Passenger           pax;
    ecs::InHub               hub;
    ecs::InCraft             aboard;
    bool same_frame(const Place& o) const
    {
        return pax.train == o.pax.train && hub.hub == o.hub.hub && aboard.craft == o.aboard.craft;
    }
};

// Another player of the session, where they are drawn.
struct OtherPlayer
{
    int8_t color = 0;
    Place  feet;
    float  yaw = 0;        // in their frame's axes
};

// What a thing has to tell the session (game/thrown_link.h).
enum class ThrownNews : uint8_t { none, moved, touched };

// One of them, as a component. Where it is and what frame it moves in are the player's components: a
// CylindricalPosition in the habitat, and a Passenger, InHub or InCraft that says whose frame its Velocity is in.
struct Thrown
{
    ThrownKind kind  = ThrownKind::ball;
    double     age   = 0;        // s
    double     still = 0;        // s it has lain still for: past half a second it is out of the physics
    bool       clear = false;    // has left whoever threw it, who is in its way from then on
    float      hit   = 0;        // the hardest it hit something in the last update, m/s
    float      splash = 0;       // ... and the speed it went into the water at, or skipped off it
    float      wet   = 0;        // the share of it under water

    int8_t     holder = k_nobody;           // whose hand it is in, where it goes with them and has no physics
    int8_t     by     = k_me;               // who touched it last
    double     since  = 0;                  // s since they did
    ThrownNews news   = ThrownNews::touched;
    double     from   = -1;                 // the clock's time its state is of, just told by another game; < 0: now

    // What is seen of it, apart from where it is. It is drawn `show` off its place (m along the local axes): ahead by
    // the time not stepped yet, and by whatever a correction or a catch moved it at a stroke, which then fades.
    float      show[3] = {0, 0, 0}, fade[3] = {0, 0, 0};
    bool       moved   = false;             // at a stroke, from `was`, where it was seen, going at was_v
    Place      was;
    float      was_v[3] = {0, 0, 0};
    // It met another player, whose own game rules on whether they caught it; until its word comes, or for so long (s),
    // it is seen to stay where it met them, `met` from their feet.
    double     wait    = 0;
    int8_t     waiting = k_nobody;
    float      met[3]  = {0, 0, 0};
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

// The one in the player's hand, or null.
entt::entity held_thrown(const entt::registry& reg);
// Puts a new one into the player's empty hand; or one that is somewhere already.
void take_new(entt::registry& reg, ThrownKind kind);
void take_hold(entt::registry& reg, entt::entity e);
// The one in the player's own cabin that they look at, `eye` and `look` in its axes, within `reach`; or null.
entt::entity thrown_in_view(const entt::registry& reg, int craft, const double eye[3], const double look[3], double reach);
// Throws that one, as throw_one does; with no power it is let go of.
void throw_held(entt::registry& reg, entt::entity player, double radius, float yaw, float pitch, float power,
                const CraftSystem* craft = nullptr);

// Puts one in the habitat at map (x, y, alt) with velocity v there.
entt::entity spawn_thrown(entt::registry& reg, double radius, ThrownKind kind, double x, double y, double alt,
                          const float v[3], const float spin[3] = nullptr);

// ThrownSystem: steps every one of them for the time since the last call, each in its frame. In the habitat they
// meet the world, trains, craft and cars; in a car, a drum or a cabin its inside, and through an open door they
// go from one to the other. The systems' clocks are at the end of the time, as for update_player.
//
// One that meets the player while they face it is caught: it is in their hand, to throw again. With their hand full
// or their back to it, it bounces off them.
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
    float                          yaw = 0, pitch = 0;    // the way the player looks, in their frame
    float                          roll = 0;              // and how far their head is over to the right, if they float
    const std::vector<OtherPlayer>* others = nullptr;     // of the session
};
void update_thrown(entt::registry& reg, entt::entity player, const ThrownWorld& world, double dt);

size_t clear_thrown(entt::registry& reg);

// For the session's side of them: a new one with all its components, and "it is seen to be here still", before its
// state is changed at a stroke.
entt::entity make_thrown(entt::registry& reg, ThrownKind kind);
Place place_of(const entt::registry& reg, entt::entity e);
void moves_at_a_stroke(entt::registry& reg, entt::entity e);

// What is drawn: its middle on the habitat's map and its turn in the local axes there.
struct ThrownView
{
    double       x = 0, y = 0, alt = 0;
    float        turn[4] = {0, 0, 0, 1};
    float        v[3] = {0, 0, 0};       // in its frame
    float        radius = 0, hit = 0;
    float        splash = 0, wet = 0;
    int8_t       holder = k_nobody;
    ThrownKind   kind = ThrownKind::ball;
    entt::entity entity{};
};
void thrown_views(const entt::registry& reg, double radius, std::vector<ThrownView>& out);

} // namespace game
