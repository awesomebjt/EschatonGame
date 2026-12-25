#include "game/thrown.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <string>

#include <entt/entt.hpp>

#include "ecs/components/physics.h"
#include "ecs/components/player.h"
#include "ecs/components/spatial.h"
#include "game/craft.h"
#include "game/hubs.h"
#include "game/player.h"
#include "game/street_life.h"
#include "game/trains.h"
#include "world/wrap.h"

namespace game {

namespace {

constexpr double k_max_frame = 0.25;   // after a hitch, drop time rather than spiral, as the player's

// Shapes: radius m, mass kg, C_D, bounce, friction, rolling, spin loss a second.
const ThrownSpec k_specs[] = {
    {"stone",      {0.040f, 0.65f,  0.50f, 0.30f, 0.70f, 0.060f, 0.02f}, 22.0f,  10.0f, {{0.42f, 0.41f, 0.39f}, {0.34f, 0.33f, 0.32f}}, 0},
    {"ball",       {0.037f, 0.145f, 0.38f, 0.50f, 0.50f, 0.030f, 0.05f}, 33.0f, 120.0f, {{0.92f, 0.91f, 0.87f}, {0.75f, 0.13f, 0.11f}}, 1},
    {"bouncy",     {0.030f, 0.055f, 0.47f, 0.86f, 0.80f, 0.015f, 0.05f}, 26.0f,  20.0f, {{0.95f, 0.22f, 0.45f}, {0.98f, 0.80f, 0.15f}}, 3},
    {"beach ball", {0.200f, 0.150f, 0.47f, 0.65f, 0.50f, 0.020f, 0.50f}, 11.0f,   6.0f, {{0.95f, 0.95f, 0.93f}, {0.10f, 0.42f, 0.85f}}, 2},
    {"paper",      {0.035f, 0.005f, 0.75f, 0.15f, 0.60f, 0.100f, 2.00f}, 14.0f,  10.0f, {{0.96f, 0.95f, 0.90f}, {0.84f, 0.83f, 0.78f}}, 0},
    // A 28 cm party balloon: 3.4 g of latex round 11.5 litres of helium, 0.254 kg/m3 at this pressure.
    {"balloon",    {0.140f, 0.0063f, 0.47f, 0.60f, 0.40f, 0.020f, 1.00f},  2.0f,   0.0f, {{0.90f, 0.12f, 0.12f}, {0.80f, 0.08f, 0.10f}}, 4},
};
static_assert(std::size(k_specs) == static_cast<size_t>(ThrownKind::count));

ecs::CylindricalPosition to_cylindrical(double radius, double x, double y, double alt)
{
    return {radius - alt, world::wrap_x(x) / radius, y};
}

physics::Carrier carrier_of(const TrainState& s)
{
    physics::Carrier c;
    c.v[s.axial ? 1 : 0] = static_cast<float>(s.v);
    c.a[s.axial ? 1 : 0] = static_cast<float>(s.a);
    c.v[s.axial ? 0 : 1] = static_cast<float>(s.v_across);
    c.a[s.axial ? 0 : 1] = static_cast<float>(s.a_across);
    c.inside = true;
    return c;
}

// In a car, and not on its roof.
bool in_car(const TrainSystem& trains, int train, const TrainSystem::Local& p, double slack = 0)
{
    return trains.holds(train, p, slack) && p.z < trains.shape(train).roof - 0.1;
}

entt::entity make(entt::registry& reg, ThrownKind kind)
{
    // The oldest makes room.
    auto   all    = reg.view<Thrown>();
    size_t n      = 0;
    entt::entity oldest = entt::null;
    for (const entt::entity e : all) {
        ++n;
        if (oldest == entt::null || all.get<Thrown>(e).age > all.get<Thrown>(oldest).age) oldest = e;
    }
    if (n >= k_thrown_max) reg.destroy(oldest);

    const entt::entity e = reg.create();
    reg.emplace<Thrown>(e).kind = kind;
    reg.emplace<ecs::CylindricalPosition>(e);
    reg.emplace<ecs::Velocity>(e);
    reg.emplace<ecs::AngularVelocity>(e);
    reg.emplace<ecs::Orientation>(e);
    reg.emplace<ecs::PhysicsLOD>(e);
    reg.emplace<ecs::GravityAffected>(e);
    reg.emplace<ecs::Passenger>(e);
    reg.emplace<ecs::InHub>(e);
    reg.emplace<ecs::InCraft>(e);
    return e;
}

// The player as something in a ball's way: their capsule, in the frame both are in. It isn't pushed back.
struct Bystander
{
    bool   here = false;
    double x = 0, y = 0, alt = 0;      // the feet
    float  v[3] = {0, 0, 0};
    float  radius = 0.3f, height = 1.8f;
};

// Whether the ball is in the player, and if so, once it has left them after a throw, out of them again: kicked.
void meet_player(const Bystander& who, physics::BallBody& b, const physics::BallShape& shape, Thrown& thrown, bool wraps)
{
    if (!who.here) {
        thrown.clear = true;
        return;
    }
    const double dx = wraps ? world::wrap_dx(b.x - who.x) : b.x - who.x, dy = b.y - who.y, dz = b.alt - who.alt;
    const double up = std::clamp(dz, double{who.radius}, double{who.height - who.radius});
    const double dist = std::hypot(dx, dy, dz - up), need = who.radius + shape.radius;
    if (dist >= need) {
        thrown.clear = true;
        return;
    }
    if (!thrown.clear || dist < 1e-4) return;
    const double n[3] = {dx / dist, dy / dist, (dz - up) / dist};
    double vn = 0;
    for (int k = 0; k < 3; ++k) vn += (b.v[k] - who.v[k]) * n[k];
    // Not pushed out by its position, only by its speed: the next step's walls then still count.
    const double want = std::max(1.0, -vn * shape.bounce) + (need - dist) * 10.0;
    if (vn < want)
        for (int k = 0; k < 3; ++k) b.v[k] += static_cast<float>((want - vn) * n[k]);
    thrown.still = 0;
}

} // namespace

const ThrownSpec& thrown_spec(ThrownKind kind) { return k_specs[static_cast<size_t>(kind)]; }

ThrownKind thrown_kind(const char* name)
{
    std::string want = name;
    std::replace(want.begin(), want.end(), '_', ' ');
    size_t k = 0;
    while (k < std::size(k_specs) && want != k_specs[k].name) ++k;
    return static_cast<ThrownKind>(k);
}

entt::entity spawn_thrown(entt::registry& reg, double radius, ThrownKind kind, double x, double y, double alt,
                          const float v[3], const float spin[3])
{
    const entt::entity e = make(reg, kind);
    reg.get<ecs::CylindricalPosition>(e) = to_cylindrical(radius, x, y, alt);
    reg.get<ecs::Velocity>(e)            = {v[0], v[1], v[2]};
    if (spin) reg.get<ecs::AngularVelocity>(e) = {spin[0], spin[1], spin[2]};
    return e;
}

entt::entity throw_one(entt::registry& reg, entt::entity player, double radius, ThrownKind kind, float yaw, float pitch,
                       float power, const CraftSystem* craft)
{
    const ThrownSpec& spec = thrown_spec(kind);
    const entt::entity e   = make(reg, kind);
    // The same frame, and the same place in it but at the eyes. From inside the player's own capsule, so that a wall
    // they stand against is still ahead of it.
    const auto&  seated = reg.get<ecs::Seated>(player);
    const double eye    = (seated.seat >= 0 ? seated.eye : k_eye_height) - 0.15;
    auto pos    = reg.get<ecs::CylindricalPosition>(player);
    auto pax    = reg.get<ecs::Passenger>(player);
    auto hub    = reg.get<ecs::InHub>(player);
    auto aboard = reg.get<ecs::InCraft>(player);
    pos.r      -= eye;
    pax.z      += eye;
    hub.alt    += eye;
    aboard.z   += eye;
    if (aboard.craft >= 0 && !craft) aboard = {};
    reg.get<ecs::CylindricalPosition>(e) = pos;
    reg.get<ecs::Passenger>(e) = pax;
    reg.get<ecs::InHub>(e)     = hub;
    reg.get<ecs::InCraft>(e)   = aboard;

    const float cp = std::cos(pitch), sp = std::sin(pitch), sy = std::sin(yaw), cy = std::cos(yaw);
    const float speed = spec.speed * std::clamp(power, 0.0f, 1.0f);
    const auto& mine  = reg.get<ecs::Velocity>(player);
    reg.get<ecs::Velocity>(e) = {mine.x + speed * sy * cp, mine.y + speed * cy * cp, mine.z + speed * sp};
    // Backspin, as a hand gives it: about the thrower's right, its top coming back toward them.
    const float w = spec.backspin * std::clamp(power, 0.0f, 1.0f);
    reg.get<ecs::AngularVelocity>(e) = {w * cy, -w * sy, 0.0f};
    return e;
}

size_t clear_thrown(entt::registry& reg)
{
    auto view = reg.view<Thrown>();
    const size_t n = view.size();
    reg.destroy(view.begin(), view.end());
    return n;
}

void update_thrown(entt::registry& reg, entt::entity player, const ThrownWorld& w, double dt)
{
    if (!w.collision || !w.frame) return;
    const double R = w.frame->radius;
    const TrainSystem* trains = w.trains && w.trains->enabled ? w.trains : nullptr;
    const HubSystem*   hubs   = w.hubs && w.hubs->enabled() ? w.hubs : nullptr;
    const CraftSystem* craft  = w.craft && w.craft->enabled() && hubs ? w.craft : nullptr;
    static const physics::RotatingFrame k_cabin{0.0, 1e9, 1.0};     // as the player's (update_player)
    static std::vector<physics::Tri>         scratch, moving;
    static std::vector<physics::MovingRange> ranges;
    static std::vector<int>                  near;
    static std::vector<entt::entity>         gone;
    gone.clear();

    const bool has_player = player != entt::null && reg.valid(player);
    ecs::CylindricalPosition mine;
    ecs::Passenger my_train;
    ecs::InHub     my_hub;
    ecs::InCraft   my_craft;
    Bystander      me;
    if (has_player) {
        mine     = reg.get<ecs::CylindricalPosition>(player);
        my_train = reg.get<ecs::Passenger>(player);
        my_hub   = reg.get<ecs::InHub>(player);
        my_craft = reg.get<ecs::InCraft>(player);
        const auto& v = reg.get<ecs::Velocity>(player);
        const auto& c = reg.get<ecs::CapsuleCollider>(player);
        me = {true, 0, 0, 0, {v.x, v.y, v.z}, c.radius, c.height};
    }

    auto view = reg.view<Thrown, ecs::CylindricalPosition, ecs::Velocity, ecs::AngularVelocity, ecs::Orientation,
                         ecs::PhysicsLOD, ecs::Passenger, ecs::InHub, ecs::InCraft>();
    for (const entt::entity e : view) {
        auto [thrown, pos, vel, spin, turn, lod, pax, hub, aboard] = view.get(e);
        const physics::BallShape& shape = thrown_spec(thrown.kind).shape;
        thrown.age += dt;
        thrown.hit  = 0;
        if (thrown.age > k_thrown_life) {
            gone.push_back(e);
            continue;
        }
        if (pax.train >= 0 && !trains) pax = {};
        if (hub.hub >= 0 && !hubs) hub = {};
        if (aboard.craft >= 0 && !craft) aboard = {};

        // Which tier: by the straight line to the player.
        double away = 0;
        if (has_player) {
            const double a = pos.theta - mine.theta;
            away = std::hypot(pos.r * std::cos(a) - mine.r, pos.r * std::sin(a), pos.z - mine.z);
        }
        lod.tier = away < k_tier_reach[0] ? 0 : away < k_tier_reach[1] ? 1 : 2;
        const double h = k_tier_step[lod.tier];
        // One that lies still stays so until something reaches it.
        const bool same = pax.train == my_train.train && hub.hub == my_hub.hub && aboard.craft == my_craft.craft;
        lod.owed = std::min(lod.owed + dt, k_max_frame);

        while (lod.owed >= h) {
            const double t0 = w.clock - lod.owed, t1 = t0 + h;
            lod.owed -= h;

            physics::BallBody b;
            std::copy(&vel.x, &vel.x + 3, b.v);
            std::copy(&spin.x, &spin.x + 3, b.spin);
            std::copy(turn.q, turn.q + 4, b.turn);
            b.x   = pos.theta * R;
            b.y   = pos.z;
            b.alt = R - pos.r;
            Bystander who = me;
            who.here = has_player && same;
            who.x    = mine.theta * R;
            who.y    = mine.z;
            who.alt  = R - mine.r;
            if (hub.hub >= 0) {
                b.x = hub.x, b.y = hub.y, b.alt = hub.alt;
                who.x = my_hub.x, who.y = my_hub.y, who.alt = my_hub.alt;
            } else if (aboard.craft >= 0) {
                b.x = aboard.x, b.y = aboard.y, b.alt = aboard.z;
                who.x = my_craft.x, who.y = my_craft.y, who.alt = my_craft.z;
            } else if (pax.train >= 0) {
                // Beside each other in the car, at whatever moment: both by their places in it.
                TrainSystem::to_map(trains->state(pax.train, t0), {pax.s, pax.t, pax.z}, b.x, b.y, b.alt);
                TrainSystem::to_map(trains->state(pax.train, t0), {my_train.s, my_train.t, my_train.z}, who.x, who.y, who.alt);
            }
            meet_player(who, b, shape, thrown, hub.hub < 0 && aboard.craft < 0);

            const float reach = physics::ball_reach(b, shape, h);
            moving.clear();
            ranges.clear();
            physics::BallWorld around;
            around.moving = &moving;
            around.ranges = &ranges;

            if (aboard.craft >= 0) {
                const CraftPose p = craft->pose(aboard.craft, t0);
                const double c0[3] = {b.x, b.y, b.alt};
                const physics::Carrier c = craft->carrier(aboard.craft, c0, t0);
                const CabinWorld cabin(craft->shape(), p.door);
                around.world = &cabin;
                physics::step_ball(b, shape, k_cabin, around, physics::MapBounds::of_cabin(), h, scratch, &c);
                const double c1[3] = {b.x, b.y, b.alt};
                if (craft->holds(c1, 0.05)) {
                    aboard = {aboard.craft, b.x, b.y, b.alt};
                } else {
                    // Out of the door, onto the drum's floor or the pad; or, with the door shut, lost through a
                    // wall into the habitat. A cabin's axes may run the other way from the map's.
                    const auto along = [&](double k) {
                        for (float* a : {b.v, b.spin}) a[0] *= static_cast<float>(k), a[1] *= static_cast<float>(k);
                    };
                    if (p.docked) {
                        craft->cabin_to_drum(aboard.craft, c1, b.x, b.y, b.alt);
                        along(craft->along_drum());
                        hub = {craft->hub(), b.x, b.y, b.alt};
                    } else if (p.landed) {
                        craft->cabin_to_map(aboard.craft, c1, b.x, b.y, b.alt);
                        along(craft->along_map());
                    } else {
                        const CraftPlace r{aboard.craft, c1[0], c1[1], c1[2]};
                        float v[3];
                        craft->rider_velocity_to_map(r, b.v, t1, v);
                        craft->rider_to_map(r, t1, b.x, b.y, b.alt);
                        std::copy(v, v + 3, b.v);
                    }
                    aboard = {};
                }
            } else if (hub.hub >= 0) {
                if (craft && hub.hub == craft->hub()) craft->gather_drum(b.x, b.y, b.alt, reach, t0, moving);
                around.world = &hubs->collision(hub.hub);
                physics::step_ball(b, shape, hubs->frame(hub.hub), around, physics::MapBounds::of_drum(hubs->wrap(hub.hub)), h,
                                   scratch);
                hub = {hub.hub, b.x, b.y, b.alt};
                const auto in = craft && hub.hub == craft->hub()
                              ? craft->board_drum(b.x, b.y, b.alt - shape.radius, t1) : std::optional<CraftPlace>{};
                if (in) {
                    const float k = static_cast<float>(craft->along_drum());
                    for (float* a : {b.v, b.spin}) a[0] *= k, a[1] *= k;
                    aboard = {in->craft, in->x, in->y, in->z + shape.radius};
                    hub    = {};
                } else if (b.alt < -1.0 || !hubs->within(hub.hub, b.y)) {
                    // Through a trap door, or along the axis out of the glass end.
                    const DrumPlace at{hub.hub, b.x, b.y, b.alt};
                    float v[3];
                    hubs->velocity_to_map(at, b.v, v);
                    hubs->to_map(at, b.x, b.y, b.alt);
                    std::copy(v, v + 3, b.v);
                    hub = {};
                }
            } else if (pax.train >= 0) {
                // In a car: only its own boxes, which stand still in its frame. What goes by outside can't come in.
                const TrainState s0 = trains->state(pax.train, t0), s1 = trains->state(pax.train, t1);
                trains->gather(pax.train, s0, b.x, b.y, b.alt, reach, moving);
                const physics::Carrier c = carrier_of(s1);
                physics::step_ball(b, shape, *w.frame, around, physics::MapBounds::of_cabin(), h, scratch, &c);
                const TrainSystem::Local p = TrainSystem::to_local(s0, b.x, b.y, b.alt);
                TrainSystem::to_map(s1, p, b.x, b.y, b.alt);
                if (in_car(*trains, pax.train, p, 0.05)) {
                    pax = {pax.train, p.s, p.t, p.z};
                } else {
                    for (int k = 0; k < 3; ++k) b.v[k] += c.v[k];
                    pax = {};
                }
            } else {
                // The habitat's open air.
                if (trains) {
                    trains->near(b.x, b.y, b.alt, t0, reach + 1.0, near);
                    for (const int k : near) {
                        const TrainState s = trains->state(k, t0);
                        ranges.push_back({static_cast<uint32_t>(moving.size()), {0, 0, 0}});
                        trains->gather(k, s, b.x, b.y, b.alt, reach + static_cast<float>(std::fabs(s.v) * h), moving);
                        const physics::Carrier c = carrier_of(s);
                        ranges.push_back({static_cast<uint32_t>(moving.size()), {c.v[0], c.v[1], c.v[2]}});
                    }
                }
                if (w.life) w.life->gather(b.x, b.y, b.alt, reach + static_cast<float>(14.0 * h), t0, moving, &ranges);
                ranges.push_back({static_cast<uint32_t>(moving.size()), {0, 0, 0}});
                if (craft) craft->gather_map(b.x, b.y, b.alt, reach, t0, moving);
                // One lying still is only touched by what moves.
                bool touched = thrown.still < 0.5;
                for (const physics::MovingRange& r : ranges) touched |= r.v[0] != 0 || r.v[1] != 0 || r.v[2] != 0;
                if (!touched) {
                    vel = {}, spin = {};
                    continue;
                }
                around.world         = w.collision;
                around.column_radius = w.column_radius;
                physics::step_ball(b, shape, *w.frame, around, physics::MapBounds::of_habitat(w.map_h, w.column_gap), h, scratch);
                if (trains) {
                    // In at an open door.
                    trains->near(b.x, b.y, b.alt, t1, 0.0, near);
                    for (const int k : near) {
                        const TrainState s = trains->state(k, t1);
                        const TrainSystem::Local p = TrainSystem::to_local(s, b.x, b.y, b.alt);
                        if (!in_car(*trains, k, p, -0.05)) continue;
                        const physics::Carrier c = carrier_of(s);
                        for (int i = 0; i < 3; ++i) b.v[i] -= c.v[i];
                        pax = {k, p.s, p.t, p.z};
                        break;
                    }
                }
                if (const auto in = craft ? craft->board_map(b.x, b.y, b.alt - shape.radius, t1) : std::nullopt) {
                    const float k = static_cast<float>(craft->along_map());
                    for (float* a : {b.v, b.spin}) a[0] *= k, a[1] *= k;
                    aboard = {in->craft, in->x, in->y, in->z + shape.radius};
                    pax    = {};
                }
            }

            if (hub.hub < 0 && aboard.craft < 0) pos = to_cylindrical(R, b.x, b.y, b.alt);
            std::copy(b.v, b.v + 3, &vel.x);
            std::copy(b.spin, b.spin + 3, &spin.x);
            std::copy(b.turn, b.turn + 4, turn.q);
            thrown.hit = std::max(thrown.hit, b.impact);
            const bool slow = b.touching && std::hypot(b.v[0], b.v[1], b.v[2]) < 0.05f;
            thrown.still = slow ? thrown.still + h : 0.0;
        }
        // Drawn where its vehicle is now, as the player is.
        if (pax.train >= 0) {
            double x, y, alt;
            trains->rider_to_map(pax.train, {pax.s, pax.t, pax.z}, x, y, alt);
            pos = to_cylindrical(R, x, y, alt);
        } else if (aboard.craft >= 0) {
            double x, y, alt;
            craft->rider_to_map({aboard.craft, aboard.x, aboard.y, aboard.z}, w.clock, x, y, alt);
            pos = to_cylindrical(R, x, y, alt);
        } else if (hub.hub >= 0) {
            double x, y, alt;
            hubs->to_map({hub.hub, hub.x, hub.y, hub.alt}, x, y, alt);
            pos = to_cylindrical(R, x, y, alt);
        }
        if (!std::isfinite(pos.r) || !std::isfinite(pos.theta) || !std::isfinite(pos.z) || pos.r > R + 50.0)
            gone.push_back(e);      // through the floor, or worse: not to be left falling for ever
    }
    reg.destroy(gone.begin(), gone.end());
}

void thrown_views(const entt::registry& reg, double radius, std::vector<ThrownView>& out)
{
    out.clear();
    auto view = reg.view<const Thrown, const ecs::CylindricalPosition, const ecs::Velocity, const ecs::Orientation>();
    for (const entt::entity e : view) {
        const auto& [thrown, pos, vel, turn] = view.get(e);
        ThrownView v;
        v.x   = pos.theta * radius;
        v.y   = pos.z;
        v.alt = radius - pos.r;
        std::copy(turn.q, turn.q + 4, v.turn);
        v.v[0] = vel.x, v.v[1] = vel.y, v.v[2] = vel.z;
        v.radius = thrown_spec(thrown.kind).shape.radius;
        v.hit    = thrown.hit;
        v.kind   = thrown.kind;
        v.entity = e;
        out.push_back(v);
    }
}

} // namespace game
