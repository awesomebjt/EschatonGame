#include "game/player.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include <entt/entt.hpp>

#include "ecs/components/physics.h"
#include "ecs/components/player.h"
#include "ecs/components/spatial.h"
#include "game/trains.h"
#include "physics/character.h"
#include "physics/collision_world.h"
#include "physics/rotating_frame.h"
#include "render/world_renderer.h"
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
    return e;
}

void place_player(entt::registry& reg, entt::entity e, double radius, double x, double y, double feet_alt,
                  const TrainSystem* trains)
{
    reg.get<ecs::CylindricalPosition>(e) = to_cylindrical(radius, x, y, feet_alt);
    reg.get<ecs::Velocity>(e)            = {};
    reg.get<ecs::CharacterState>(e)      = {};
    auto& pax = reg.get<ecs::Passenger>(e);
    pax       = {};
    if (!trains || !trains->enabled) return;
    std::vector<int> near;
    trains->near(x, y, feet_alt, trains->clock, 0.0, near);
    for (int k : near) {
        const TrainSystem::Local p = TrainSystem::to_local(trains->state(k, trains->clock), x, y, feet_alt);
        if (trains->holds(k, p)) pax = {k, p.s, p.t, p.z};
    }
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

// A train's velocity and acceleration, along the axes of a body at map x.
physics::Carrier carrier_of(const TrainState& s, double x)
{
    physics::Carrier c;
    if (s.vertical) {       // straight up the scaffold, which near the axis isn't quite up for everyone
        const double phi = world::wrap_dx(x - s.anchor) / s.radius;
        const double way[3] = {std::sin(phi), 0.0, std::cos(phi)};
        for (int k = 0; k < 3; ++k) {
            c.v[k] = static_cast<float>(s.v * way[k]);
            c.a[k] = static_cast<float>(s.a * way[k]);
        }
        return c;
    }
    c.v[s.axial ? 1 : 0] = static_cast<float>(s.v);
    c.a[s.axial ? 1 : 0] = static_cast<float>(s.a);
    return c;
}

// For a body that isn't aboard: gathers the trains it could touch, or finds that it is now
// aboard one, or that one has run into it.
void meet_trains(const TrainSystem& trains, double time, physics::CharacterBody& body, float radius, float reach,
                 ecs::Passenger& pax, std::vector<physics::Tri>& out)
{
    static std::vector<int> near;
    trains.near(body.x, body.y, body.alt, time, reach, near);
    for (int k : near) {
        const world::TrainShape& shape = trains.shape(k);
        const TrainState         s = trains.state(k, time);
        const TrainSystem::Local p = TrainSystem::to_local(s, body.x, body.y, body.alt);
        const bool moving  = std::fabs(s.v) > 0.5;
        const bool on_roof = p.z > shape.roof - 0.35 && body.v[2] <= 0;
        if (trains.holds(k, p, -0.02) && (on_roof || !moving)) {
            const physics::Carrier c = carrier_of(s, body.x);
            for (int i = 0; i < 3; ++i) body.v[i] -= c.v[i];
            pax = {k, p.s, p.t, p.z};
            out.clear();
            return;
        }
        // (Nothing reaches an elevator or a tram on its way: they run in a shaft and a cage.)
        if (moving && !s.rigid && std::fabs(p.s) < 0.5 * shape.length && std::fabs(p.t) < shape.half_width + radius
            && p.z < shape.roof - 0.35 && p.z + 1.8 > shape.underside) {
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
        trains.gather(k, s, false, body.x, body.y, body.alt, reach, out);
    }
    trains.gather_gates(time, false, body.x, body.y, body.alt, reach, out);
}

} // namespace

void queue_jump(entt::registry& reg, entt::entity e) { reg.get<ecs::PlayerControl>(e).jump_queued = true; }

void update_player(entt::registry& reg, entt::entity e, const PlayerInput& input,
                   const physics::CollisionWorld& world, const physics::RotatingFrame& frame,
                   double map_h, double dt, const TrainSystem* trains)
{
    auto& control = reg.get<ecs::PlayerControl>(e);
    auto& pos     = reg.get<ecs::CylindricalPosition>(e);
    auto& vel     = reg.get<ecs::Velocity>(e);
    auto& state   = reg.get<ecs::CharacterState>(e);
    auto& pax     = reg.get<ecs::Passenger>(e);
    const auto& capsule = reg.get<ecs::CapsuleCollider>(e);
    if (trains && !trains->enabled) trains = nullptr;
    if (!trains) pax = {};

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
    intent.sprint = input.sprint;

    static const physics::CharacterParams k_params;
    static std::vector<physics::Tri>      scratch, moving;   // reused across steps

    control.accumulator = std::min(control.accumulator + dt, k_max_frame);
    while (control.accumulator >= k_step) {
        const double t0 = trains ? trains->clock - control.accumulator : 0.0, t1 = t0 + k_step;
        control.accumulator -= k_step;
        // A press waits for the next step even if this frame was too short to have one.
        intent.jump = control.jump_queued;
        control.jump_queued = false;

        physics::CharacterBody body;
        to_map(pos, frame.radius, body.x, body.y, body.alt);
        body.v[0] = vel.x;
        body.v[1] = vel.y;
        body.v[2] = vel.z;
        body.grounded = state.grounded;
        std::copy(std::begin(state.ground_normal), std::end(state.ground_normal), body.ground_normal);

        const physics::CapsuleShape shape{capsule.radius, capsule.height};
        moving.clear();
        if (trains && pax.train < 0)
            meet_trains(*trains, t0, body, capsule.radius, physics::step_reach(body, shape, k_params, k_step), pax,
                        moving);
        if (trains && pax.train >= 0) {
            // The step in the train's frame, then along with the train.
            const TrainState s0 = trains->state(pax.train, t0), s1 = trains->state(pax.train, t1);
            TrainSystem::to_map(s0, {pax.s, pax.t, pax.z}, body.x, body.y, body.alt);
            const float reach = physics::step_reach(body, shape, k_params, k_step);
            trains->gather(pax.train, s0, true, body.x, body.y, body.alt, reach, moving);
            trains->gather_gates(t0, true, body.x, body.y, body.alt, reach, moving);
            physics::Carrier c = carrier_of(s1, body.x);
            c.inside = pax.z < trains->shape(pax.train).roof - 0.35;      // and not on its roof, in the wind
            physics::step_character(body, intent, shape, k_params, frame, world, map_h, k_step, scratch, &moving, &c);
            const TrainSystem::Local p = TrainSystem::to_local(s0, body.x, body.y, body.alt);
            TrainSystem::to_map(s1, p, body.x, body.y, body.alt);
            if (trains->holds(pax.train, p, 0.05)) {
                pax = {pax.train, p.s, p.t, p.z};
            } else {
                for (int k = 0; k < 3; ++k) body.v[k] += c.v[k];
                pax = {};
            }
        } else {
            physics::step_character(body, intent, shape, k_params, frame, world, map_h, k_step, scratch, &moving);
        }

        pos = to_cylindrical(frame.radius, body.x, body.y, body.alt);
        vel = {body.v[0], body.v[1], body.v[2]};
        state.grounded = body.grounded;
        std::copy(std::begin(body.ground_normal), std::end(body.ground_normal), state.ground_normal);
    }
    // The steps end up to one short of now, and in that time a train goes half a metre: a
    // passenger is drawn where the train is now, or the car would shiver around them.
    if (trains && pax.train >= 0) {
        double x, y, alt;
        trains->rider_to_map(pax.train, {pax.s, pax.t, pax.z}, x, y, alt);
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
    return v;
}

render::CameraPos player_eye(const entt::registry& reg, entt::entity e, double radius)
{
    const PlayerView v = player_view(reg, e, radius);
    return {v.x, v.y, v.alt + k_eye_height};
}

} // namespace game
