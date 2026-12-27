#pragma once

#include <optional>

#include <entt/entity/fwd.hpp>

namespace physics { class CollisionWorld; struct RotatingFrame; }
namespace render { struct CameraPos; }

namespace game {

class TrainSystem;
class HubSystem;
class CraftSystem;
struct GroundSeat;
class StreetLife;
struct DrumPlace;
struct CraftPlace;

inline constexpr double k_eye_height = 1.65;   // m above the feet

struct PlayerInput
{
    float forward = 0, right = 0;   // -1..1
    float yaw     = 0;              // radians; 0 looks along +Y (map)
    bool  sprint  = false;
    float pitch   = 0;              // the wingsuit's: +1 pulls up, −1 dives
    float bank    = 0;              // +1 right
    float gaze    = 0;              // the look's pitch, radians: how one is turned who starts to float, and swims
    float rise    = 0;              // swimming: +1 up, −1 down, whatever way one looks
};

// Map-space snapshot of the player, feet position. Aboard a train the velocity is relative
// to it.
struct PlayerView
{
    double x = 0, y = 0, alt = 0;
    float  v[3] = {0, 0, 0};
    bool   grounded = false;
    bool   suit = false;            // the wingsuit is on
    float  canopy = 0;              // ... and its parachute, 0 packed to 1 open
    bool   floating = false;        // next to weightless; x, y and alt are then k_eye_height outward from the eyes
    float  heading = 0, bank = 0, alpha = 0, stick = 0;
    float  wet = 0;                 // m of water over the feet
    bool   swimming = false;
    bool   under = false;           // ... with their eyes under it too
    float  breath = 1;              // 1 full to 0 none
    float  splash = 0;              // m/s at which they went in, in the last update
};

entt::entity spawn_player(entt::registry& reg, double radius, double x, double y, double feet_alt);

// Moves the player to (x, y, feet_alt) at rest; in a train, if there is one there, at rest in it, and
// in a hub's drum likewise.
void place_player(entt::registry& reg, entt::entity e, double radius, double x, double y, double feet_alt,
                  const TrainSystem* trains = nullptr, const HubSystem* hubs = nullptr);

// Puts the player at rest in a hub's drum, there.
void place_in_hub(entt::registry& reg, entt::entity e, double radius, const HubSystem& hubs, const DrumPlace& at);

// The drum the player is in, and where in it; hub −1 for none.
DrumPlace player_hub(const entt::registry& reg, entt::entity e);

// Puts the player in a craft's cabin, standing at `at`; and where they are aboard one (craft −1: none).
void board_craft(entt::registry& reg, entt::entity e, double radius, const CraftSystem& craft, const CraftPlace& at);
CraftPlace player_craft(const entt::registry& reg, entt::entity e);

// Puts the player in a train's aisle.
void board_train(entt::registry& reg, entt::entity e, double radius, const TrainSystem& trains, int train);

// The train the player is in or on, and where: TrainSystem::Local. −1 for none.
struct Ride { int train = -1; double s = 0, t = 0, z = 0; };
Ride player_ride(const entt::registry& reg, entt::entity e);

// Sits the player in seat `seat` of the train or craft they are aboard (TrainSystem::seats,
// CraftShape::seats), carried with it and out of the physics until `stand`. `held`: they may not stand up
// until the flight is over. Returns the yaw that faces the seat's way: map yaw in a train, the cabin's in a
// craft. False-y (NaN) if they aren't aboard anything with that seat.
float sit(entt::registry& reg, entt::entity e, const TrainSystem* trains, const CraftSystem* craft, int seat,
          bool held = false);
// Likewise for one who floats, into a seat of a craft standing at the gallery that they are in.
float sit_in_berth(entt::registry& reg, entt::entity e, const CraftSystem& craft, const CraftPlace& at, int seat,
                   bool held = false);
// Onto a seat that stands still; the way one then looks.
float sit_on_ground(entt::registry& reg, entt::entity e, double radius, const GroundSeat& seat);
// Up from the seat, standing in the aisle beside it; at the gallery they float from there (update_player).
void stand(entt::registry& reg, entt::entity e, const TrainSystem* trains, const CraftSystem* craft, double radius);
// Keeps a player who sits in a craft there until it stands on a pad or at the gallery with its door down.
void strap_in(entt::registry& reg, entt::entity e);
// The seat the player sits in (−1: none), and whether they are held in it.
int  player_seat(const entt::registry& reg, entt::entity e);
bool player_held(const entt::registry& reg, entt::entity e);
// Whether a craft at time t is on a flight that keeps its riders in their seats: from leaving its pad until
// it is docked in its bay. Back near the axis its riders weigh next to nothing while the cabin rolls to
// match the drum, and a walker there isn't simulated well enough to stay inside it. To or from the gallery, whenever
// its door is shut.
bool craft_holds_riders(const CraftSystem& craft, int c, double t);

// Nearest street-level spot to (x, y): a terrain hit (not a roof, platform or
// monument) within `search` metres, searched in rings outward.
std::optional<double> ground_at(const physics::CollisionWorld& world, double x, double y);
bool find_spawn(const physics::CollisionWorld& world, double& x, double& y, double& feet_alt,
                double search = 400.0);

// Pushes off, floating.
void queue_jump(entt::registry& reg, entt::entity e);

// Floating beside the axis (ecs::Floating): the look, as a camera has it at the eyes, with its roll (+ the up leaning
// right); turning in place, by so many radians to one's own right, upward and clockwise; and looking somewhere outright,
// with the axis overhead.
struct Look { float yaw = 0, pitch = 0, roll = 0; };
bool player_floating(const entt::registry& reg, entt::entity e);
Look float_look(const entt::registry& reg, entt::entity e, double radius);
void float_turn(entt::registry& reg, entt::entity e, double right, double up, double roll);
void set_float_look(entt::registry& reg, entt::entity e, double radius, float yaw, float pitch);
// Whether something is within arm's reach of one who floats, or under their feet; and pushing off it, the way they
// look as far as that leads away from it.
bool can_push_off(const entt::registry& reg, entt::entity e, const HubSystem& hubs, const CraftSystem* craft = nullptr);
bool push_off(entt::registry& reg, entt::entity e, const HubSystem& hubs, const CraftSystem* craft = nullptr);
// The craft at the gallery whose cabin one who floats is in, and where in it their eyes are; `shut`: its door is, too.
std::optional<CraftPlace> floating_in(const entt::registry& reg, entt::entity e, const HubSystem& hubs,
                                      const CraftSystem& craft, bool shut = false);

// Q: puts the wingsuit on, facing `yaw` (the camera's) until the flight has a direction of its own, or takes
// it off. It goes on only in the air of the habitat (not standing, in a train, a drum or a craft); touching
// the ground takes it off. Returns whether it is on.
bool toggle_suit(entt::registry& reg, entt::entity e, float yaw);

// Puts the player in the air at (x, y, feet_alt) in the wingsuit, flying along `yaw` at `speed` m/s, level.
// For the console's Player.fly and the checks.
void launch_suit(entt::registry& reg, entt::entity e, double radius, double x, double y, double feet_alt, float yaw,
                 float speed);

// PlayerMovementSystem + PhysicsSystem for the player: runs fixed 120 Hz steps
// of the capsule controller for the time elapsed. `trains->clock` is the time at the end of it.
//
// Aboard a train the player is simulated in its frame (ecs::Passenger), so standing still in a
// car at 500 km/h is standing still. Trains they aren't aboard are obstacles; one that is
// moving and reaches them throws them off the track. In a hub's drum they are simulated in its map
// (ecs::InHub), with its walls and its spin, and `hubs->clock` places them in the habitat after; through
// an open trap door they fall out of it. Aboard a craft (ecs::InCraft) they are simulated in its cabin; they
// board one standing in a bay or on a pad by walking in at its door, and leave it the same way.
// In the open within k_float_in of the axis they weigh next to nothing, and float (physics::step_float), among what
// `hubs` says is solid there.
// `column_gap` is how far short of each apex the light column stops: beyond it one may rise to the axis.
void update_player(entt::registry& reg, entt::entity e, const PlayerInput& input,
                   const physics::CollisionWorld& world, const physics::RotatingFrame& frame,
                   double map_h, double dt, const TrainSystem* trains = nullptr, const HubSystem* hubs = nullptr,
                   const CraftSystem* craft = nullptr, double column_gap = 0, const StreetLife* life = nullptr);

PlayerView player_view(const entt::registry& reg, entt::entity e, double radius);

// Camera position at the player's eyes: aboard a craft, up the cabin's up.
render::CameraPos player_eye(const entt::registry& reg, entt::entity e, double radius,
                             const CraftSystem* craft = nullptr);

} // namespace game
