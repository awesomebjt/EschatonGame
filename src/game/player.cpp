#include "game/player.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include <entt/entt.hpp>

#include "ecs/components/physics.h"
#include "ecs/components/player.h"
#include "ecs/components/spatial.h"
#include "game/craft.h"
#include "game/hubs.h"
#include "game/ground_seats.h"
#include "game/injury.h"
#include "game/seats.h"
#include "game/street_life.h"
#include "game/trains.h"
#include "physics/character.h"
#include "physics/collision_world.h"
#include "physics/float_body.h"
#include "physics/rotating_frame.h"
#include "render/world_renderer.h"
#include "world/air.h"
#include "world/wrap.h"

namespace game {

namespace {

constexpr double k_step      = 1.0 / 120.0;
constexpr double k_max_frame = 0.25;   // after a hitch, drop time rather than spiral

ecs::CylindricalPosition to_cylindrical(double radius, double x, double y, double alt)
{
    return {radius - alt, world::wrap_x(x) / radius, y};
}

void to_map(const ecs::CylindricalPosition& p, double radius, double& x, double& y, double& alt)
{
    x   = p.theta * radius;
    y   = p.z;
    alt = radius - p.r;
}

} // namespace

entt::entity spawn_player(entt::registry& reg, double radius, double x, double y, double feet_alt)
{
    const entt::entity e = reg.create();
    reg.emplace<ecs::PlayerTag>(e);
    reg.emplace<ecs::PlayerControl>(e);
    reg.emplace<ecs::CylindricalPosition>(e, to_cylindrical(radius, x, y, feet_alt));
    reg.emplace<ecs::Velocity>(e);
    reg.emplace<ecs::CapsuleCollider>(e);
    reg.emplace<ecs::CharacterState>(e);
    reg.emplace<ecs::GravityAffected>(e);
    reg.emplace<ecs::Passenger>(e);
    reg.emplace<ecs::InHub>(e);
    reg.emplace<ecs::InCraft>(e);
    reg.emplace<ecs::Seated>(e);
    reg.emplace<ecs::Floating>(e);
    reg.emplace<ecs::Wingsuit>(e);
    reg.emplace<ecs::Injury>(e);
    reg.emplace<ecs::Swimming>(e);
    return e;
}

void place_player(entt::registry& reg, entt::entity e, double radius, double x, double y, double feet_alt,
                  const TrainSystem* trains, const HubSystem* hubs)
{
    reg.get<ecs::CylindricalPosition>(e) = to_cylindrical(radius, x, y, feet_alt);
    reg.get<ecs::Velocity>(e)            = {};
    reg.get<ecs::CharacterState>(e)      = {};
    reg.get<ecs::Wingsuit>(e)            = {};
    reg.get<ecs::Floating>(e)            = {};
    reg.get<ecs::Swimming>(e)            = {};
    if (auto& hurt = reg.get<ecs::Injury>(e); hurt.down >= 0) hurt.down = -1, hurt.health = 100;
    auto& pax = reg.get<ecs::Passenger>(e);
    pax       = {};
    reg.get<ecs::InHub>(e) = {};
    reg.get<ecs::InCraft>(e) = {};
    reg.get<ecs::Seated>(e)  = {};
    if (hubs && hubs->enabled())
        if (const auto at = hubs->find(x, y, feet_alt)) {
            place_in_hub(reg, e, radius, *hubs, *at);
            return;
        }
    if (!trains || !trains->enabled) return;
    std::vector<int> near;
    trains->near(x, y, feet_alt, trains->clock, 0.0, near);
    for (int k : near) {
        const TrainSystem::Local p = TrainSystem::to_local(trains->state(k, trains->clock), x, y, feet_alt);
        if (trains->holds(k, p)) pax = {k, p.s, p.t, p.z};
    }
}

void place_in_hub(entt::registry& reg, entt::entity e, double radius, const HubSystem& hubs, const DrumPlace& at)
{
    DrumPlace p = at;
    p.alt = std::max(p.alt, 0.02);     // on the floor, not in it
    double x, y, alt;
    hubs.to_map(p, x, y, alt);
    reg.get<ecs::CylindricalPosition>(e) = to_cylindrical(radius, x, y, alt);
    reg.get<ecs::Velocity>(e)            = {};
    reg.get<ecs::CharacterState>(e)      = {};
    reg.get<ecs::Wingsuit>(e)            = {};
    reg.get<ecs::Floating>(e)            = {};
    reg.get<ecs::Swimming>(e)            = {};
    reg.get<ecs::Passenger>(e)           = {};
    reg.get<ecs::InCraft>(e)             = {};
    reg.get<ecs::Seated>(e)              = {};
    reg.get<ecs::InHub>(e)               = {p.hub, p.x, p.y, p.alt};
}

void board_craft(entt::registry& reg, entt::entity e, double radius, const CraftSystem& craft, const CraftPlace& at)
{
    double x, y, alt;
    craft.rider_to_map(at, craft.clock, x, y, alt);
    reg.get<ecs::CylindricalPosition>(e) = to_cylindrical(radius, x, y, alt);
    reg.get<ecs::Velocity>(e)            = {};
    reg.get<ecs::CharacterState>(e)      = {};
    reg.get<ecs::Wingsuit>(e)            = {};
    reg.get<ecs::Floating>(e)            = {};
    reg.get<ecs::Swimming>(e)            = {};
    reg.get<ecs::Passenger>(e)           = {};
    reg.get<ecs::InHub>(e)               = {};
    reg.get<ecs::InCraft>(e)             = {at.craft, at.x, at.y, at.z};
    reg.get<ecs::Seated>(e)              = {};
}

CraftPlace player_craft(const entt::registry& reg, entt::entity e)
{
    const auto& c = reg.get<ecs::InCraft>(e);
    return {c.craft, c.x, c.y, c.z};
}

DrumPlace player_hub(const entt::registry& reg, entt::entity e)
{
    const auto& h = reg.get<ecs::InHub>(e);
    return {h.hub, h.x, h.y, h.alt};
}

void board_train(entt::registry& reg, entt::entity e, double radius, const TrainSystem& trains, int train)
{
    const TrainState s = trains.state(train, trains.clock);
    double x, y, alt;
    const TrainSystem::Local p = trains.aisle(train);
    TrainSystem::to_map(s, p, x, y, alt);
    place_player(reg, e, radius, x, y, alt);
    reg.get<ecs::Passenger>(e) = {train, p.s, p.t, p.z};
}

bool craft_holds_riders(const CraftSystem& craft, int c, double t)
{
    const CraftPose p = craft.pose(c, t);
    if (craft.service(c) != CraftService::Pads) return p.door <= 0;
    return (p.phase == CraftPhase::Back || p.phase == CraftPhase::Axis || p.phase == CraftPhase::Dock) && !p.docked;
}

float sit(entt::registry& reg, entt::entity e, const TrainSystem* trains, const CraftSystem* craft, int seat,
          bool held)
{
    constexpr double k_eye = 0.82;     // m over the cushion: level with the figures' in the next seat
    constexpr double k_feet = 0.30;    // m in front of the seat's middle, on the floor
    const auto& pax    = reg.get<ecs::Passenger>(e);
    auto&       aboard = reg.get<ecs::InCraft>(e);
    if (trains && pax.train >= 0) {
        const auto& seats = trains->seats(pax.train);
        if (seat < 0 || seat >= static_cast<int>(seats.size())) return std::nanf("");
        const world::Seat& q = seats[static_cast<size_t>(seat)];
        const double floor = trains->shape(pax.train).floor + 0.02;
        reg.get<ecs::Passenger>(e) = {pax.train, q.x + k_feet * q.fx, q.y + k_feet * q.fy, floor};
        reg.get<ecs::Seated>(e)    = {seat, static_cast<float>(q.z + k_eye - floor), held};
        reg.get<ecs::Velocity>(e)  = {};
        // Train-local s, t to the map's x, y (TrainSystem::to_map), as a yaw.
        const bool axial = trains->state(pax.train, trains->clock).axial;
        const double dx = axial ? -q.fy : q.fx, dy = axial ? q.fx : q.fy;
        return static_cast<float>(std::atan2(dx, dy));
    }
    if (craft && aboard.craft >= 0) {
        const auto& seats = craft->shape(aboard.craft).seats;
        if (seat < 0 || seat >= static_cast<int>(seats.size())) return std::nanf("");
        const world::Seat& q = seats[static_cast<size_t>(seat)];
        const double floor = craft->shape(aboard.craft).floor + 0.02;
        aboard = {aboard.craft, q.x + k_feet * q.fx, q.y + k_feet * q.fy, floor};
        reg.get<ecs::Seated>(e)   = {seat, static_cast<float>(q.z + k_eye - floor), held};
        reg.get<ecs::Velocity>(e) = {};
        return static_cast<float>(std::atan2(q.fx, q.fy));
    }
    return std::nanf("");
}

float sit_in_berth(entt::registry& reg, entt::entity e, const CraftSystem& craft, const CraftPlace& at, int seat, bool held)
{
    reg.get<ecs::Floating>(e) = {};
    reg.get<ecs::InCraft>(e)  = {at.craft, at.x, at.y, craft.shape(at.craft).floor + 0.02};
    return sit(reg, e, nullptr, &craft, seat, held);
}

float sit_on_ground(entt::registry& reg, entt::entity e, double radius, const GroundSeat& q)
{
    constexpr double k_eye = 1.0, k_feet = 0.30;
    ecs::Seated s{0, static_cast<float>(q.z + k_eye - q.floor)};
    s.ground = true;
    to_map(reg.get<ecs::CylindricalPosition>(e), radius, s.back[0], s.back[1], s.back[2]);
    reg.get<ecs::Seated>(e)   = s;
    reg.get<ecs::Velocity>(e) = {};
    reg.get<ecs::CylindricalPosition>(e) = to_cylindrical(radius, q.x + k_feet * std::sin(q.yaw), q.y + k_feet * std::cos(q.yaw), q.floor);
    return q.yaw;
}

void stand(entt::registry& reg, entt::entity e, const TrainSystem* trains, const CraftSystem* craft, double radius)
{
    auto& seated = reg.get<ecs::Seated>(e);
    if (seated.seat < 0) return;
    // Beside a table there may be no room to stand but where they came from.
    if (seated.ground) reg.get<ecs::CylindricalPosition>(e) = to_cylindrical(radius, seated.back[0], seated.back[1], seated.back[2]);
    auto& pax    = reg.get<ecs::Passenger>(e);
    auto& aboard = reg.get<ecs::InCraft>(e);
    // The aisle runs along a train's middle and a craft's.
    if (trains && pax.train >= 0 && seated.seat < static_cast<int>(trains->seats(pax.train).size())) {
        const world::Seat& q = trains->seats(pax.train)[static_cast<size_t>(seated.seat)];
        pax = {pax.train, q.x, 0.0, trains->shape(pax.train).floor + 0.02};
    } else if (craft && aboard.craft >= 0 && seated.seat < static_cast<int>(craft->shape(aboard.craft).seats.size())) {
        const world::Seat& q = craft->shape(aboard.craft).seats[static_cast<size_t>(seated.seat)];
        aboard = {aboard.craft, 0.0, q.y, craft->shape(aboard.craft).floor + 0.02};
    }
    seated = {};
    reg.get<ecs::Velocity>(e) = {};
    reg.get<ecs::CharacterState>(e) = {};
}

int  player_seat(const entt::registry& reg, entt::entity e) { return reg.get<ecs::Seated>(e).seat; }
void strap_in(entt::registry& reg, entt::entity e)
{
    auto& seated = reg.get<ecs::Seated>(e);
    if (seated.seat >= 0 && !seated.ground) seated.held = seated.strapped = true;
}

bool player_held(const entt::registry& reg, entt::entity e) { return reg.get<ecs::Seated>(e).held; }

Ride player_ride(const entt::registry& reg, entt::entity e)
{
    const auto& p = reg.get<ecs::Passenger>(e);
    return {p.train, p.s, p.t, p.z};
}

std::optional<double> ground_at(const physics::CollisionWorld& world, double x, double y)
{
    if (auto hit = world.raycast_down(x, y, 1e4)) return hit->alt;
    return std::nullopt;
}

bool find_spawn(const physics::CollisionWorld& world, double& x, double& y, double& feet_alt, double search)
{
    // Street level only: roofs, roundabout platforms (1.5 m), bridge decks and the river
    // (3 m down) are all real surfaces, but not where you want to appear.
    constexpr double k_ring = 4.0;
    for (double r = 0; r <= search; r += k_ring) {
        const int n = std::max(1, static_cast<int>(std::ceil(2.0 * std::numbers::pi * r / k_ring)));
        for (int k = 0; k < n; ++k) {
            const double a  = 2.0 * std::numbers::pi * k / n;
            const double px = world::wrap_x(x + r * std::cos(a));
            const double py = y + r * std::sin(a);
            const auto   hit = world.raycast_down(px, py, 1e4);
            if (hit && !hit->building && std::fabs(hit->alt) < 0.5) {
                x        = px;
                y        = py;
                feet_alt = hit->alt + 0.05;
                return true;
            }
        }
    }
    return false;
}

namespace {

// A train's velocity and acceleration, along the map's axes.
physics::Carrier carrier_of(const TrainState& s)
{
    physics::Carrier c;
    c.v[s.axial ? 1 : 0] = static_cast<float>(s.v);
    c.a[s.axial ? 1 : 0] = static_cast<float>(s.a);
    c.v[s.axial ? 0 : 1] = static_cast<float>(s.v_across);     // on a transfer table
    c.a[s.axial ? 0 : 1] = static_cast<float>(s.a_across);
    return c;
}

// For a body that isn't aboard: gathers the trains it could touch, or finds that it is now
// aboard one, or that one has run into it.
float meet_trains(const TrainSystem& trains, double time, physics::CharacterBody& body, float radius, float reach,
                 ecs::Passenger& pax, std::vector<physics::Tri>& out)
{
    static std::vector<int> near;
    float hit = 0;      // m/s
    trains.near(body.x, body.y, body.alt, time, reach, near);
    for (int k : near) {
        const world::TrainShape& shape = trains.shape(k);
        const TrainState         s = trains.state(k, time);
        const TrainSystem::Local p = TrainSystem::to_local(s, body.x, body.y, body.alt);
        const bool moving  = std::fabs(s.v) > 0.5;
        const bool on_roof = p.z > shape.roof - 0.35 && body.v[2] <= 0;
        if (trains.holds(k, p, -0.02) && (on_roof || !moving)) {
            const physics::Carrier c = carrier_of(s);
            for (int i = 0; i < 3; ++i) body.v[i] -= c.v[i];
            pax = {k, p.s, p.t, p.z};
            out.clear();
            return hit;
        }
        if (moving && std::fabs(p.s) < 0.5 * shape.length && std::fabs(p.t) < shape.half_width + radius
            && p.z < shape.roof - 0.35 && p.z + 1.8 > shape.underside) {
            // Its nose takes them at its whole speed; its side only brushes past.
            const bool nose = 0.5 * shape.length - std::fabs(p.s) < 2.0 && p.s * s.v > 0;
            hit = std::max(hit, static_cast<float>(std::fabs(s.v)) * (nose ? 1.0f : 0.2f));
            // Hit. Off to the side it is nearer, carried along a way: at these speeds the capsule
            // can't be left to find its own way out of the hull.
            const double       side = p.t < 0 ? -1.0 : 1.0;
            TrainSystem::Local q    = p;
            q.t = side * (shape.half_width + radius + 0.02);
            TrainSystem::to_map(s, q, body.x, body.y, body.alt);
            const float along = static_cast<float>(0.4 * s.v), aside = static_cast<float>(3.0 * side);
            body.v[0] = s.axial ? -aside : along;
            body.v[1] = s.axial ? along : aside;
            body.v[2] = std::max(body.v[2], 2.0f);
            body.grounded = false;
            continue;
        }
        trains.gather(k, s, body.x, body.y, body.alt, reach, out);
    }
    return hit;
}

} // namespace

bool toggle_suit(entt::registry& reg, entt::entity e, float yaw)
{
    auto& suit = reg.get<ecs::Wingsuit>(e);
    if (suit.on) {
        suit.on = false;
        return false;
    }
    const bool free = reg.get<ecs::Passenger>(e).train < 0 && reg.get<ecs::InHub>(e).hub < 0
                   && reg.get<ecs::InCraft>(e).craft < 0 && reg.get<ecs::Seated>(e).seat < 0;
    if (!free || reg.get<ecs::CharacterState>(e).grounded || reg.get<ecs::Floating>(e).on) return false;
    suit = {true, yaw, 0.0f, 0.0f, 0.0f, 0.0f};
    return true;
}

void launch_suit(entt::registry& reg, entt::entity e, double radius, double x, double y, double feet_alt, float yaw,
                 float speed)
{
    place_player(reg, e, radius, x, y, feet_alt);
    reg.get<ecs::Velocity>(e) = {speed * std::sin(yaw), speed * std::cos(yaw), 0.0f};
    reg.get<ecs::Wingsuit>(e) = {true, yaw, 0.0f, 0.0f, 0.0f, 0.0f};
}

// -- Weightless ---------------------------------------------------------------------------------------------

namespace {

const physics::FloatParams k_float;

// The habitat's own Cartesian frame, H in world/hub.h, as a hub's: that of a hub at map y = 0 facing up the axis.
world::HubFrame habitat_frame(double radius) { return {radius, 0.0, 1}; }

// A direction from H to a hub's frame or back: the same either way.
void turn_over(const double d[3], int inward, double out[3])
{
    out[0] = d[0], out[1] = inward * d[1], out[2] = inward * d[2];
}

// Who floats, in the frame of the end they are nearer.
physics::FloatBody float_body(const entt::registry& reg, entt::entity e, const world::HubFrame& f)
{
    const auto& at = reg.get<ecs::Floating>(e);
    double x, y, alt;
    to_map(reg.get<ecs::CylindricalPosition>(e), f.radius, x, y, alt);
    const world::HubPoint p = f.from_map(x, y, alt);
    const auto&  vel  = reg.get<ecs::Velocity>(e);
    const double l[3] = {vel.x, vel.y, vel.z};
    const world::HubPoint v = f.dir_from_local(l, x);
    physics::FloatBody b;
    b.p[0] = p.x, b.p[1] = p.y, b.p[2] = p.z;
    b.v[0] = v.x, b.v[1] = v.y, b.v[2] = v.z;
    turn_over(at.f, f.inward, b.f);
    turn_over(at.u, f.inward, b.u);
    return b;
}

void store(entt::registry& reg, entt::entity e, const world::HubFrame& f, const physics::FloatBody& b)
{
    double x, y, alt, v[3];
    f.to_map({b.p[0], b.p[1], b.p[2]}, x, y, alt);
    reg.get<ecs::CylindricalPosition>(e) = to_cylindrical(f.radius, x, y, alt);
    f.dir_to_local({b.v[0], b.v[1], b.v[2]}, x, v);
    reg.get<ecs::Velocity>(e) = {static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2])};
}

} // namespace

bool player_floating(const entt::registry& reg, entt::entity e) { return reg.get<ecs::Floating>(e).on; }

Look float_look(const entt::registry& reg, entt::entity e, double radius)
{
    const auto& at = reg.get<ecs::Floating>(e);
    const double x = reg.get<ecs::CylindricalPosition>(e).theta * radius;
    double f[3], u[3];
    habitat_frame(radius).dir_to_local({at.f[0], at.f[1], at.f[2]}, x, f);
    habitat_frame(radius).dir_to_local({at.u[0], at.u[1], at.u[2]}, x, u);
    const double yaw = std::atan2(f[0], f[1]), pitch = std::asin(std::clamp(f[2], -1.0, 1.0));
    const double sy = std::sin(yaw), cy = std::cos(yaw), sp = std::sin(pitch), cp = std::cos(pitch);
    return {static_cast<float>(yaw), static_cast<float>(pitch),
            static_cast<float>(std::atan2(u[0] * cy - u[1] * sy, -sp * sy * u[0] - sp * cy * u[1] + cp * u[2]))};
}

void set_float_look(entt::registry& reg, entt::entity e, double radius, float yaw, float pitch)
{
    auto& at = reg.get<ecs::Floating>(e);
    const double x = reg.get<ecs::CylindricalPosition>(e).theta * radius;
    const double sy = std::sin(yaw), cy = std::cos(yaw), sp = std::sin(pitch), cp = std::cos(pitch);
    const double f[3] = {sy * cp, cy * cp, sp}, u[3] = {-sp * sy, -sp * cy, cp};
    const world::HubPoint hf = habitat_frame(radius).dir_from_local(f, x), hu = habitat_frame(radius).dir_from_local(u, x);
    at.f[0] = hf.x, at.f[1] = hf.y, at.f[2] = hf.z;
    at.u[0] = hu.x, at.u[1] = hu.y, at.u[2] = hu.z;
}

void float_turn(entt::registry& reg, entt::entity e, double right, double up, double roll)
{
    auto& at = reg.get<ecs::Floating>(e);
    physics::FloatBody b;
    std::copy(at.f, at.f + 3, b.f);
    std::copy(at.u, at.u + 3, b.u);
    physics::turn_float(b, right, up, roll);
    std::copy(b.f, b.f + 3, at.f);
    std::copy(b.u, b.u + 3, at.u);
}

bool can_push_off(const entt::registry& reg, entt::entity e, const HubSystem& hubs, const CraftSystem* craft)
{
    if (!player_floating(reg, e) || !hubs.has_axis()) return false;
    const int end = hubs.axis_end(reg.get<ecs::CylindricalPosition>(e).z);
    static std::vector<physics::Tri> scratch;
    double n[3];
    return physics::float_reach(float_body(reg, e, hubs.axis_frame(end)), k_float, BesideAxis(hubs, end, craft, craft ? craft->clock : 0.0),
                                scratch, n);
}

std::optional<CraftPlace> floating_in(const entt::registry& reg, entt::entity e, const HubSystem& hubs,
                                      const CraftSystem& craft, bool shut)
{
    if (!player_floating(reg, e) || !hubs.has_axis() || !craft.enabled()) return std::nullopt;
    const world::HubFrame& f = hubs.axis_frame(hubs.axis_end(reg.get<ecs::CylindricalPosition>(e).z));
    double x, y, alt;
    to_map(reg.get<ecs::CylindricalPosition>(e), f.radius, x, y, alt);
    const world::HubPoint p = f.from_map(x, y, alt);
    return craft.in_berth(f.inward, p.x, p.y, p.z, craft.clock, shut);
}

bool push_off(entt::registry& reg, entt::entity e, const HubSystem& hubs, const CraftSystem* craft)
{
    if (!player_floating(reg, e) || !hubs.has_axis()) return false;
    const int end = hubs.axis_end(reg.get<ecs::CylindricalPosition>(e).z);
    static std::vector<physics::Tri> scratch;
    physics::FloatBody b = float_body(reg, e, hubs.axis_frame(end));
    if (!physics::push_off(b, k_float, BesideAxis(hubs, end, craft, craft ? craft->clock : 0.0), scratch)) return false;
    store(reg, e, hubs.axis_frame(end), b);
    return true;
}

void queue_jump(entt::registry& reg, entt::entity e) { reg.get<ecs::PlayerControl>(e).jump_queued = true; }

void update_player(entt::registry& reg, entt::entity e, const PlayerInput& input,
                   const physics::CollisionWorld& world, const physics::RotatingFrame& frame,
                   double map_h, double dt, const TrainSystem* trains, const HubSystem* hubs,
                   const CraftSystem* craft, double column_gap, const StreetLife* life)
{
    auto& control = reg.get<ecs::PlayerControl>(e);
    auto& pos     = reg.get<ecs::CylindricalPosition>(e);
    auto& vel     = reg.get<ecs::Velocity>(e);
    auto& state   = reg.get<ecs::CharacterState>(e);
    auto& pax     = reg.get<ecs::Passenger>(e);
    auto& hub     = reg.get<ecs::InHub>(e);
    auto& aboard  = reg.get<ecs::InCraft>(e);
    auto& seated  = reg.get<ecs::Seated>(e);
    auto& suit    = reg.get<ecs::Wingsuit>(e);
    auto& injury  = reg.get<ecs::Injury>(e);
    auto& adrift  = reg.get<ecs::Floating>(e);
    auto& swim    = reg.get<ecs::Swimming>(e);
    const auto& capsule = reg.get<ecs::CapsuleCollider>(e);
    if (trains && !trains->enabled) trains = nullptr;
    if (!trains) pax = {};
    if (hubs && !hubs->enabled()) hubs = nullptr;
    if (!hubs) hub = {};
    if (craft && (!craft->enabled() || !hubs)) craft = nullptr;
    if (!craft) aboard = {};
    if (pax.train < 0 && aboard.craft < 0 && !seated.ground) seated = {};
    // In a craft at the gallery they float, but in a seat; and when it shuts its door to leave it takes them along.
    if (craft && adrift.on) {
        if (const auto in = floating_in(reg, e, *hubs, *craft, true)) {
            const int k = nearest_free_seat(craft->shape(in->craft).seats, craft_key(in->craft), k_craft_riders, in->x, in->y);
            if (k >= 0) sit_in_berth(reg, e, *craft, *in, k, true);
        }
    } else if (craft && aboard.craft >= 0 && seated.seat < 0 && hubs->has_axis()) {
        const CraftPose p = craft->pose(aboard.craft, craft->clock);
        if (p.berthed && p.door > 0) {
            double x, y, alt, d[3];
            craft->rider_to_map({aboard.craft, aboard.x, aboard.y, aboard.z + k_eye_height}, craft->clock, x, y, alt);
            craft->look_from_cabin(aboard.craft, input.yaw, input.gaze, x, craft->clock, d);
            aboard    = {};
            vel       = {};
            pos       = to_cylindrical(frame.radius, x, y, alt);
            adrift.on = true;
            set_float_look(reg, e, frame.radius, static_cast<float>(std::atan2(d[0], d[1])),
                           static_cast<float>(std::asin(std::clamp(d[2], -1.0, 1.0))));
        }
    }
    // A craft flying back to the hub keeps its riders in their seats until it is docked; the gallery's, all the way.
    if (craft && aboard.craft >= 0) {
        if (craft_holds_riders(*craft, aboard.craft, craft->clock)) {
            if (seated.seat < 0) {
                const int k = nearest_free_seat(craft->shape(aboard.craft).seats, craft_key(aboard.craft), k_craft_riders,
                                                aboard.x, aboard.y);
                if (k >= 0) sit(reg, e, nullptr, craft, k, true);
            } else {
                seated.held = true;     // whoever sat down of their own accord too
            }
        } else {
            // Strapped in, they stay so until somewhere to get out; in the bay the door may be down still.
            const CraftPose p = craft->pose(aboard.craft, craft->clock);
            seated.strapped   = seated.strapped && seated.seat >= 0 && !((p.landed || p.berthed) && p.door >= 1);
            seated.held       = seated.strapped;
        }
    }
    // A frame that doesn't turn, for the cabin: its weight and its turning come in its carrier.
    static const physics::RotatingFrame k_cabin{0.0, 1e9, 1.0};

    // Look direction to a map-space wish: forward is (sin yaw, cos yaw) in (x, y),
    // right is (cos yaw, −sin yaw), matching the camera.
    physics::MoveIntent intent;
    const float sy = std::sin(input.yaw), cy = std::cos(input.yaw);
    intent.wish_x = input.forward * sy + input.right * cy;
    intent.wish_y = input.forward * cy - input.right * sy;
    const float len = std::hypot(intent.wish_x, intent.wish_y);
    if (len > 1.0f) {
        intent.wish_x /= len;
        intent.wish_y /= len;
    }
    // Swimming one goes the way one looks. At the surface a look a little down is only a look at the water ahead: from
    // 20° it is a dive.
    {
        const float level = swim.wet < k_eye_height + 0.1f && input.gaze > -0.35f ? 0.0f : 1.0f;
        const float cp = level > 0 ? std::cos(input.gaze) : 1.0f, sp = level * std::sin(input.gaze);
        intent.swim[0] = input.forward * sy * cp + input.right * cy;
        intent.swim[1] = input.forward * cy * cp - input.right * sy;
        intent.swim[2] = input.forward * sp + input.rise;
        const float far = std::hypot(intent.swim[0], intent.swim[1], intent.swim[2]);
        if (far > 1.0f) for (float& c : intent.swim) c /= far;
        if (injury.health <= 0) for (float& c : intent.swim) c = 0;
    }
    swim.splash = 0;
    if (injury.health <= 0) intent.wish_x = intent.wish_y = 0, control.jump_queued = false;
    intent.sprint = input.sprint && injury.health > 25;     // too hurt to run
    intent.pitch  = input.pitch;
    intent.bank   = input.bank;
    float impact  = 0;      // the hardest hit of this frame's steps

    static const physics::CharacterParams k_params;
    static std::vector<physics::Tri>      scratch, moving;   // reused across steps

    control.accumulator = std::min(control.accumulator + dt, k_max_frame);
    if (seated.seat >= 0) {
        // Out of the physics: carried with the seat (below), at rest in it.
        control.accumulator = 0;
        control.jump_queued = false;
        vel = {};
        state.grounded = true;
    }
    while (control.accumulator >= k_step) {
        const double now = trains ? trains->clock : craft ? craft->clock : 0.0;
        const double t0 = now - control.accumulator, t1 = t0 + k_step;
        control.accumulator -= k_step;
        // A press waits for the next step even if this frame was too short to have one.
        intent.jump = control.jump_queued;
        control.jump_queued = false;

        // In the open beside the axis they float: from when their eyes come within k_float_in of it until they have
        // fallen out past k_float_out, where they are upright again.
        const bool open = hubs && hubs->has_axis() && pax.train < 0 && hub.hub < 0 && aboard.craft < 0 && !suit.on;
        if (!open || (adrift.on && pos.r > k_float_out)) {
            if (adrift.on) pos.r += k_eye_height;
            adrift.on = false;
        } else if (!adrift.on && std::fabs(pos.r - k_eye_height) < k_float_in) {
            // The eyes, k_eye_height in from the feet: past the axis if those are nearer to it than that.
            const world::HubFrame h = habitat_frame(frame.radius);
            const double x = pos.theta * frame.radius, l[3] = {vel.x, vel.y, vel.z};
            const world::HubPoint v = h.dir_from_local(l, x);
            double ex, ey, ealt, el[3];
            h.to_map(h.from_map(x, pos.z, frame.radius - pos.r + k_eye_height), ex, ey, ealt);
            h.dir_to_local(v, ex, el);
            pos = to_cylindrical(frame.radius, ex, ey, ealt);
            vel = {static_cast<float>(el[0]), static_cast<float>(el[1]), static_cast<float>(el[2])};
            adrift.on = true;
            set_float_look(reg, e, frame.radius, input.yaw, input.gaze);
        }
        if (adrift.on) {
            const int              end = hubs->axis_end(pos.z);
            const world::HubFrame& h   = hubs->axis_frame(end);
            if (intent.jump) push_off(reg, e, *hubs, craft);
            physics::FloatBody b = float_body(reg, e, h);
            double swim[3];
            const double r[3] = {b.u[1] * b.f[2] - b.u[2] * b.f[1], b.u[2] * b.f[0] - b.u[0] * b.f[2], b.u[0] * b.f[1] - b.u[1] * b.f[0]};
            const double most = std::max(1.0f, std::hypot(input.forward, input.right));
            for (int k = 0; k < 3; ++k) swim[k] = (input.forward * b.f[k] + input.right * r[k]) / most;
            physics::step_float(b, k_float, h.inward * frame.omega * frame.spin,
                                world::Air::density(frame.radius - pos.r, frame.radius), swim, BesideAxis(*hubs, end, craft, t0), k_step,
                                scratch);
            store(reg, e, h, b);
            impact         = std::max(impact, b.impact);
            state.grounded = false;
            continue;
        }

        physics::CharacterBody body;
        to_map(pos, frame.radius, body.x, body.y, body.alt);
        if (hub.hub >= 0) {
            body.x   = hub.x;
            body.y   = hub.y;
            body.alt = hub.alt;
        }
        if (aboard.craft >= 0) {
            body.x   = aboard.x;
            body.y   = aboard.y;
            body.alt = aboard.z;
        }
        body.v[0] = vel.x;
        body.v[1] = vel.y;
        body.v[2] = vel.z;
        body.grounded = state.grounded;
        std::copy(std::begin(state.ground_normal), std::end(state.ground_normal), body.ground_normal);
        // The suit flies only in the habitat's open air.
        if (pax.train >= 0 || hub.hub >= 0 || aboard.craft >= 0) suit.on = false;
        body.suit = {suit.on, suit.heading, suit.stick, suit.bank, suit.alpha, suit.canopy};
        body.wet  = swim.wet;
        body.haul = swim.haul;

        const physics::CapsuleShape shape{capsule.radius, capsule.height};
        moving.clear();
        const float reach0 = physics::step_reach(body, shape, k_params, k_step);
        if (trains && pax.train < 0 && hub.hub < 0 && aboard.craft < 0)
            impact = std::max(impact, meet_trains(*trains, t0, body, capsule.radius, reach0, pax, moving));
        if (aboard.craft >= 0) {
            // In the cabin, its floor's specific force their weight; out of its door into the drum or onto
            // the pad, whichever it stands in.
            const CraftPose p = craft->pose(aboard.craft, t0);
            const double c0[3] = {body.x, body.y, body.alt};
            const physics::Carrier c = craft->carrier(aboard.craft, c0, t0);
            const CabinWorld cabin(craft->shape(aboard.craft), p.door);
            physics::step_character(body, intent, shape, k_params, k_cabin, cabin, physics::MapBounds::of_cabin(),
                                    k_step, scratch, nullptr, &c);
            const double c1[3] = {body.x, body.y, body.alt};
            if (craft->holds(aboard.craft, c1, 0.05)) {
                aboard = {aboard.craft, body.x, body.y, body.alt};
            } else if (p.docked && hub.hub < 0) {
                const float  k = static_cast<float>(craft->along_drum(aboard.craft));
                const float  v[3] = {body.v[0] * k, body.v[1] * k, body.v[2]};
                craft->cabin_to_drum(aboard.craft, c1, body.x, body.y, body.alt);
                std::copy(v, v + 3, body.v);
                hub    = {craft->hub(), body.x, body.y, body.alt};
                aboard = {};
            } else if (p.landed) {
                const float  k = static_cast<float>(craft->along_map(aboard.craft));
                const float  v[3] = {body.v[0] * k, body.v[1] * k, body.v[2]};
                craft->cabin_to_map(aboard.craft, c1, body.x, body.y, body.alt);
                std::copy(v, v + 3, body.v);
                aboard = {};
            } else {
                // Out of a craft in flight (its door is shut: only through a wall): into the habitat.
                const CraftPlace r{aboard.craft, c1[0], c1[1], c1[2]};
                float v[3];
                craft->rider_velocity_to_map(r, body.v, t1, v);
                craft->rider_to_map(r, t1, body.x, body.y, body.alt);
                std::copy(v, v + 3, body.v);
                body.grounded = false;
                aboard = {};
            }
        } else if (hub.hub >= 0) {
            // In the drum's map, with its walls and its spin, and in the hangar the bays' moving parts and
            // the craft standing in them.
            if (craft && hub.hub == craft->hub()) craft->gather_drum(body.x, body.y, body.alt, reach0, t0, moving);
            hubs->gather_people(hub.hub, body.x, body.y, body.alt, reach0, moving);
            physics::step_character(body, intent, shape, k_params, hubs->frame(hub.hub), hubs->collision(hub.hub),
                                    physics::MapBounds::of_drum(hubs->wrap(hub.hub)), k_step, scratch, &moving);
            hub = {hub.hub, body.x, body.y, body.alt};
            const auto in = craft && hub.hub == craft->hub() ? craft->board_drum(body.x, body.y, body.alt, t1)
                                                             : std::optional<CraftPlace>{};
            if (in) {
                const float k = static_cast<float>(craft->along_drum(in->craft));
                body.v[0] *= k;
                body.v[1] *= k;
                aboard = {in->craft, in->x, in->y, in->z};
                hub    = {};
                body.x = in->x;
                body.y = in->y;
                body.alt = in->z;
            } else if (body.alt < -1.0) {
                // Out through an open trap door, into the habitat under the drum.
                const DrumPlace at{hub.hub, body.x, body.y, body.alt};
                float v[3];
                hubs->velocity_to_map(at, body.v, v);
                hubs->to_map(at, body.x, body.y, body.alt);
                std::copy(v, v + 3, body.v);
                body.grounded = false;
                hub = {};
            }
        } else if (trains && pax.train >= 0) {
            // The step in the train's frame, then along with the train.
            const TrainState s0 = trains->state(pax.train, t0), s1 = trains->state(pax.train, t1);
            TrainSystem::to_map(s0, {pax.s, pax.t, pax.z}, body.x, body.y, body.alt);
            const float reach = physics::step_reach(body, shape, k_params, k_step);
            trains->gather(pax.train, s0, body.x, body.y, body.alt, reach, moving);
            physics::Carrier c = carrier_of(s1);
            c.inside = pax.z < trains->shape(pax.train).roof - 0.35;      // and not on its roof, in the wind
            physics::step_character(body, intent, shape, k_params, frame, world, map_h, k_step, scratch, &moving, &c,
                                    column_gap);
            const TrainSystem::Local p = TrainSystem::to_local(s0, body.x, body.y, body.alt);
            TrainSystem::to_map(s1, p, body.x, body.y, body.alt);
            if (trains->holds(pax.train, p, 0.05)) {
                pax = {pax.train, p.s, p.t, p.z};
            } else {
                for (int k = 0; k < 3; ++k) body.v[k] += c.v[k];
                pax = {};
            }
        } else {
            if (craft) craft->gather_map(body.x, body.y, body.alt, reach0, t0, moving);
            if (life) {
                // A car that has run into them throws them aside; the cars near them are solid.
                impact = std::max(impact, life->meet(t0, body, capsule.radius));
                life->gather(body.x, body.y, body.alt, reach0, t0, moving);
            }
            const double slid = trains ? trains->gather_tables(body.x, body.y, body.alt, t0, k_step, reach0, moving) : 0.0;
            physics::step_character(body, intent, shape, k_params, frame, world, map_h, k_step, scratch, &moving,
                                    nullptr, column_gap);
            if (body.grounded) body.x += slid;      // along with a transfer table's deck under their feet
            if (const auto in = craft ? craft->board_map(body.x, body.y, body.alt, t1) : std::nullopt) {
                const float k = static_cast<float>(craft->along_map(in->craft));
                body.v[0] *= k;
                body.v[1] *= k;
                aboard = {in->craft, in->x, in->y, in->z};
            }
        }

        if (hub.hub < 0 && aboard.craft < 0) pos = to_cylindrical(frame.radius, body.x, body.y, body.alt);
        vel = {body.v[0], body.v[1], body.v[2]};
        impact = std::max(impact, body.impact);
        const bool open_air = pax.train < 0 && hub.hub < 0 && aboard.craft < 0;
        swim.wet    = open_air ? body.wet : 0.0f;
        swim.on     = open_air && body.swimming;
        swim.haul   = open_air ? body.haul : physics::Haul{};
        swim.splash = std::max(swim.splash, body.splash);
        suit = {body.suit.on && pax.train < 0 && hub.hub < 0 && aboard.craft < 0, body.suit.heading,
                body.suit.stick, body.suit.bank, body.suit.alpha, body.suit.canopy};
        state.grounded = body.grounded;
        std::copy(std::begin(body.ground_normal), std::end(body.ground_normal), state.ground_normal);
    }
    // A hit hard enough to hurt. One collision can take a few steps to stop the body (a bounce, a slide
    // into a corner): within half a second of a hurt only a worse one counts.
    injury.since += dt;
    if (swim.wet > k_eye_height) {
        swim.breath = std::max(0.0f, swim.breath - static_cast<float>(dt) / k_breath_time);
        if (swim.breath <= 0 && injury.down < 0) {
            injury.health = std::max(0.0f, injury.health - k_drown_rate * static_cast<float>(dt));
            injury.since  = std::max(0.5, std::min(injury.since, 1.0));
            if (injury.health <= 0) injury.down = 0;
        }
    } else {
        swim.breath = std::min(1.0f, swim.breath + k_breathe * static_cast<float>(dt) / k_breath_time);
    }
    if (const Hurt h = hurt_of(impact); h != Hurt::none && (injury.since > 0.5 || int(h) > injury.level)) {
        injury.level = static_cast<int>(h);
        injury.speed = impact;
        injury.since = 0;
        ++injury.count;
        injury.health = std::max(0.0f, injury.health - k_hurt_cost[injury.level]);
        if (injury.health <= 0 && injury.down < 0) {
            injury.down = 0;
            suit = {};
        }
    }
    if (injury.down >= 0) injury.down += dt;
    else if (injury.since > k_heal_after) injury.health = std::min(100.0f, injury.health + k_heal_rate * static_cast<float>(dt));
    // The steps end up to one short of now, and in that time a train goes half a metre: a
    // passenger is drawn where the train is now, or the car would shiver around them.
    if (trains && pax.train >= 0) {
        double x, y, alt;
        trains->rider_to_map(pax.train, {pax.s, pax.t, pax.z}, x, y, alt);
        pos = to_cylindrical(frame.radius, x, y, alt);
    }
    // Likewise in a craft, and in a drum, which turns 0.27 rad/s on the habitat: 13 m/s at the floor.
    if (aboard.craft >= 0) {
        double x, y, alt;
        craft->rider_to_map({aboard.craft, aboard.x, aboard.y, aboard.z}, craft->clock, x, y, alt);
        pos = to_cylindrical(frame.radius, x, y, alt);
    }
    if (hub.hub >= 0) {
        double x, y, alt;
        hubs->to_map({hub.hub, hub.x, hub.y, hub.alt}, x, y, alt);
        pos = to_cylindrical(frame.radius, x, y, alt);
    }
}

PlayerView player_view(const entt::registry& reg, entt::entity e, double radius)
{
    PlayerView v;
    to_map(reg.get<ecs::CylindricalPosition>(e), radius, v.x, v.y, v.alt);
    const auto& vel = reg.get<ecs::Velocity>(e);
    v.v[0] = vel.x;
    v.v[1] = vel.y;
    v.v[2] = vel.z;
    v.grounded = reg.get<ecs::CharacterState>(e).grounded;
    v.floating = player_floating(reg, e);
    if (v.floating) v.alt -= k_eye_height;     // from the eyes, to where feet would be
    const auto& suit = reg.get<ecs::Wingsuit>(e);
    v.suit    = suit.on;
    v.heading = suit.heading;
    v.bank    = suit.bank;
    v.alpha   = suit.alpha;
    v.stick   = suit.stick;
    v.canopy  = suit.on ? suit.canopy : 0.0f;
    const auto& swim = reg.get<ecs::Swimming>(e);
    v.wet      = swim.wet;
    v.swimming = swim.on;
    v.under    = swim.wet > k_eye_height;
    v.breath   = swim.breath;
    v.splash   = swim.splash;
    return v;
}

render::CameraPos player_eye(const entt::registry& reg, entt::entity e, double radius, const CraftSystem* craft)
{
    const auto& in = reg.get<ecs::InCraft>(e);
    const auto& seated = reg.get<ecs::Seated>(e);
    const double height = seated.seat >= 0 ? seated.eye : k_eye_height;
    if (craft && in.craft >= 0) {
        render::CameraPos eye;
        craft->rider_to_map({in.craft, in.x, in.y, in.z + height}, craft->clock, eye.x, eye.y, eye.alt);
        return eye;
    }
    const PlayerView v = player_view(reg, e, radius);
    return {v.x, v.y, v.alt + height};
}

} // namespace game
