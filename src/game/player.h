#pragma once

#include <optional>

#include <entt/entity/fwd.hpp>

namespace physics { class CollisionWorld; struct RotatingFrame; }
namespace render { struct CameraPos; }

namespace game {

class TrainSystem;

inline constexpr double k_eye_height = 1.65;   // m above the feet

struct PlayerInput
{
    float forward = 0, right = 0;   // -1..1
    float yaw     = 0;              // radians; 0 looks along +Y (map)
    bool  sprint  = false;
};

// Map-space snapshot of the player, feet position. Aboard a train the velocity is relative
// to it.
struct PlayerView
{
    double x = 0, y = 0, alt = 0;
    float  v[3] = {0, 0, 0};
    bool   grounded = false;
};

entt::entity spawn_player(entt::registry& reg, double radius, double x, double y, double feet_alt);

// Moves the player to (x, y, feet_alt) at rest; in a train, if there is one there, at rest in it.
void place_player(entt::registry& reg, entt::entity e, double radius, double x, double y, double feet_alt,
                  const TrainSystem* trains = nullptr);

// Puts the player in a train's aisle.
void board_train(entt::registry& reg, entt::entity e, double radius, const TrainSystem& trains, int train);

// The train (or elevator, or tram) the player is in or on, and where: TrainSystem::Local. −1 for none.
struct Ride { int train = -1; double s = 0, t = 0, z = 0; };
Ride player_ride(const entt::registry& reg, entt::entity e);

// Nearest street-level spot to (x, y): a terrain hit (not a roof, platform or
// monument) within `search` metres, searched in rings outward.
std::optional<double> ground_at(const physics::CollisionWorld& world, double x, double y);
bool find_spawn(const physics::CollisionWorld& world, double& x, double& y, double& feet_alt,
                double search = 400.0);

void queue_jump(entt::registry& reg, entt::entity e);

// PlayerMovementSystem + PhysicsSystem for the player: runs fixed 120 Hz steps
// of the capsule controller for the time elapsed. `trains->clock` is the time at the end of it.
//
// Aboard a train the player is simulated in its frame (ecs::Passenger), so standing still in a
// car at 500 km/h is standing still. Trains they aren't aboard are obstacles; one that is
// moving and reaches them throws them off the track.
void update_player(entt::registry& reg, entt::entity e, const PlayerInput& input,
                   const physics::CollisionWorld& world, const physics::RotatingFrame& frame,
                   double map_h, double dt, const TrainSystem* trains = nullptr);

PlayerView player_view(const entt::registry& reg, entt::entity e, double radius);

// Camera position at the player's eyes.
render::CameraPos player_eye(const entt::registry& reg, entt::entity e, double radius);

} // namespace game
