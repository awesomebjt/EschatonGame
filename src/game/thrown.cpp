#include "game/thrown.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <numbers>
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
#include "world/air.h"
#include "world/wrap.h"

namespace game {

namespace {

constexpr double k_max_frame = 0.25;   // after a hitch, drop time rather than spiral, as the player's
constexpr double k_catch_up  = 0.5;    // the most a state told by another game is flown forward to now
constexpr double k_fade      = 0.08;   // s, what is seen easing onto what is
constexpr double k_wait      = 0.4;    // s for another player's game to say it caught one: a slow link's way back and forth
constexpr double k_own_time  = 0.7;    // s that one doesn't meet the other player who threw it, who is drawn late
constexpr double k_face      = 0.26;   // cos 75°: how far aside one may look and still catch

// Shapes: radius m, mass kg, C_D, bounce, friction, rolling, spin loss a second; and the stone is a flat enough one
// to skip on water at up to 23°.
const ThrownSpec k_specs[] = {
    {"stone",      {0.040f, 0.65f,  0.50f, 0.30f, 0.70f, 0.060f, 0.02f, 0.40f}, 22.0f,  10.0f, {{0.42f, 0.41f, 0.39f}, {0.34f, 0.33f, 0.32f}}, 0},
    {"ball",       {0.037f, 0.145f, 0.38f, 0.50f, 0.50f, 0.030f, 0.05f}, 33.0f, 120.0f, {{0.92f, 0.91f, 0.87f}, {0.75f, 0.13f, 0.11f}}, 1},
    {"bouncy",     {0.030f, 0.055f, 0.47f, 0.86f, 0.80f, 0.015f, 0.05f}, 26.0f,  20.0f, {{0.95f, 0.22f, 0.45f}, {0.98f, 0.80f, 0.15f}}, 3},
    {"beach ball", {0.200f, 0.150f, 0.47f, 0.65f, 0.50f, 0.020f, 0.50f}, 11.0f,   6.0f, {{0.95f, 0.95f, 0.93f}, {0.10f, 0.42f, 0.85f}}, 2},
    {"paper",      {0.035f, 0.005f, 0.75f, 0.15f, 0.60f, 0.100f, 2.00f}, 14.0f,  10.0f, {{0.96f, 0.95f, 0.90f}, {0.84f, 0.83f, 0.78f}}, 0},
    // A 28 cm party balloon: 3.4 g of latex round 11.5 litres of helium, 0.254 kg/m3 at this pressure.
    {"balloon",    {0.140f, 0.0063f, 0.47f, 0.60f, 0.40f, 0.020f, 1.00f},  2.0f,   0.0f, {{0.90f, 0.12f, 0.12f}, {0.80f, 0.08f, 0.10f}}, 4},
    // Pouches, soft and nearly dead: 0.2 l of something to drink with a spout, and something to eat.
    {"drink",      {0.075f, 0.21f, 0.90f, 0.22f, 0.70f, 0.100f, 0.30f},  7.0f,   3.0f, {{0.80f, 0.82f, 0.84f}, {0.10f, 0.45f, 0.62f}}, 5},
    {"food",       {0.080f, 0.16f, 0.90f, 0.18f, 0.70f, 0.120f, 0.30f},  7.0f,   3.0f, {{0.78f, 0.77f, 0.72f}, {0.82f, 0.42f, 0.10f}}, 6},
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

// `p` moved by d metres along the local axes (spinward, axial, up; a cabin's own).
void shift(Place& p, const double d[3], const ThrownWorld& w)
{
    if (p.aboard.craft >= 0) {
        p.aboard.x += d[0], p.aboard.y += d[1], p.aboard.z += d[2];
    } else if (p.hub.hub >= 0) {
        const double R = w.hubs->frame(p.hub.hub).radius;
        p.hub.x += d[0] * R / std::max(1.0, R - p.hub.alt), p.hub.y += d[1], p.hub.alt += d[2];
    } else if (p.pax.train >= 0) {
        const bool axial = w.trains->state(p.pax.train, w.clock).axial;
        p.pax.s += axial ? d[1] : d[0], p.pax.t += axial ? -d[0] : d[1], p.pax.z += d[2];
    } else {
        // Along the tangent there, and so in and round: near the axis those are far from the same.
        const double in = p.pos.r - d[2];
        p.pos.theta += std::atan2(d[0], in), p.pos.z += d[1], p.pos.r = std::hypot(d[0], in);
    }
}

// Where that is on the habitat's map now, its vehicle where it is now.
ecs::CylindricalPosition on_map(const Place& p, const ThrownWorld& w)
{
    double x, y, alt;
    if (p.pax.train >= 0) w.trains->rider_to_map(p.pax.train, {p.pax.s, p.pax.t, p.pax.z}, x, y, alt);
    else if (p.aboard.craft >= 0) w.craft->rider_to_map({p.aboard.craft, p.aboard.x, p.aboard.y, p.aboard.z}, w.clock, x, y, alt);
    else if (p.hub.hub >= 0) w.hubs->to_map({p.hub.hub, p.hub.x, p.hub.y, p.hub.alt}, x, y, alt);
    else return p.pos;
    return to_cylindrical(w.frame->radius, x, y, alt);
}

// From a to b in metres along the axes there.
void metres(const ecs::CylindricalPosition& a, const ecs::CylindricalPosition& b, double out[3])
{
    const double turn = std::remainder(b.theta - a.theta, 2.0 * std::numbers::pi);
    if (std::min(a.r, b.r) > 500.0) {
        // Round the floor: from one side of the habitat to the other is a long way, and all of it is x.
        out[0] = turn * b.r;
        out[2] = a.r - b.r;
    } else {
        out[0] = b.r * std::sin(turn);
        out[2] = a.r - b.r * std::cos(turn);
    }
    out[1] = b.z - a.z;
}

// In front of the player and to their right, clear of the near plane; a big thing is held farther out.
void hand(Place& p, float yaw, float pitch, float roll, double eye, float radius, const ThrownWorld& w)
{
    const double fwd = 0.45 + 1.5 * radius, aside = 0.22 + 0.5 * radius, over = -0.16 - 0.6 * radius;
    const double cr = std::cos(roll), sr = std::sin(roll);       // the head's, if they float
    const double right = aside * cr + over * sr, up = over * cr - aside * sr;
    const double cp = std::cos(pitch), sp = std::sin(pitch), sy = std::sin(yaw), cy = std::cos(yaw);
    const double ahead = fwd * cp - up * sp;
    const double d[3] = {ahead * sy + right * cy, ahead * cy - right * sy, eye + fwd * sp + up * cp};
    shift(p, d, w);
}

// A player as something in a ball's way: their capsule, in the frame both are in. It isn't pushed back.
struct Bystander
{
    bool   here = false;
    double x = 0, y = 0, alt = 0;      // the feet
    float  v[3] = {0, 0, 0};
    float  radius = 0.3f, height = 1.8f;
};

// From the nearest point of the capsule's core to the ball's middle, moved on by dt; the distance.
double from_core(const Bystander& who, const physics::BallBody& b, bool wraps, double dt, double out[3])
{
    const double x = b.x + b.v[0] * dt - who.x;
    out[0] = wraps ? world::wrap_dx(x) : x;
    out[1] = b.y + b.v[1] * dt - who.y;
    const double z = b.alt + b.v[2] * dt - who.alt;
    out[2] = z - std::clamp(z, double{who.radius}, double{who.height - who.radius});
    return std::hypot(out[0], out[1], out[2]);
}

// Whether a player looking along `yaw` faces what touches them at d from their core, coming at v. Only sideways: at
// their feet or their chest it is as much in front of them. What comes down on their head is, on whichever side of it:
// the frame carries what one tosses straight up a hand's breadth round.
bool faces(float yaw, const double d[3], const double v[3])
{
    const double look[2] = {std::sin(yaw), std::cos(yaw)};
    const double side = std::hypot(d[0], d[1]);
    if (d[2] > side) return true;
    if (side > 0.1) return (d[0] * look[0] + d[1] * look[1]) / side > k_face;
    const double flat = std::hypot(v[0], v[1]);
    return flat < 0.1 || -(v[0] * look[0] + v[1] * look[1]) / flat > k_face;
}

// Likewise for one who floats, with no up of their own: whether they look toward it, `look` in d's axes.
bool faces_adrift(const double look[3], const double d[3])
{
    const double far = std::hypot(d[0], d[1], d[2]);
    return far < 0.1 || (d[0] * look[0] + d[1] * look[1] + d[2] * look[2]) / far > k_face;
}

// A ball beside the axis is stepped in the hub's Cartesian frame, `out` true, and comes back to the map after. The
// map's axes are a mirror of that frame, so what turns turns the other way in them.
void to_axis(physics::BallBody& b, const world::HubFrame& f, bool out, double& map_x)
{
    const auto turn = [&](float* a, double sign) {
        const double l[3] = {a[0], a[1], a[2]};
        double r[3];
        if (out) {
            const world::HubPoint q = f.dir_from_local(l, map_x);
            r[0] = q.x, r[1] = q.y, r[2] = q.z;
        } else {
            f.dir_to_local({l[0], l[1], l[2]}, map_x, r);
        }
        for (int k = 0; k < 3; ++k) a[k] = static_cast<float>(sign * r[k]);
    };
    if (out) {
        map_x = b.x;
        const world::HubPoint p = f.from_map(b.x, b.y, b.alt);
        b.x = p.x, b.y = p.y, b.alt = p.z;
    } else {
        const world::HubPoint p{b.x, b.y, b.alt};
        f.to_map(p, b.x, b.y, b.alt);
        map_x = b.x;
    }
    turn(b.v, 1.0);
    turn(b.spin, -1.0);
    turn(b.turn, -1.0);
}

// Whether the ball is in the player `on` seconds into the step, and if so, once it has left them after a throw, out of
// them again: kicked.
void meet_player(const Bystander& who, physics::BallBody& b, const physics::BallShape& shape, Thrown& thrown, bool wraps,
                 double on)
{
    double d[3];
    const double dist = who.here ? from_core(who, b, wraps, on, d) : 1e9, need = who.radius + shape.radius;
    if (dist >= need) {
        thrown.clear = true;
        return;
    }
    if (!thrown.clear || dist < 1e-4) return;
    const double n[3] = {d[0] / dist, d[1] / dist, d[2] / dist};
    double vn = 0;
    for (int k = 0; k < 3; ++k) vn += (b.v[k] - who.v[k]) * n[k];
    // Not pushed out by its position, only by its speed: the next step's walls then still count.
    const double want = std::max(1.0, -vn * shape.bounce) + (need - dist) * 10.0;
    if (vn < want)
        for (int k = 0; k < 3; ++k) b.v[k] += static_cast<float>((want - vn) * n[k]);
    thrown.still = 0;
    // Theirs now. Being pushed along is one touch, told as it goes.
    if (thrown.by != k_me || thrown.since > 0.5) thrown.news = ThrownNews::touched;
    else if (thrown.news == ThrownNews::none) thrown.news = ThrownNews::moved;
    thrown.by      = k_me;
    thrown.since   = thrown.wait = 0;
    thrown.waiting = k_nobody;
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
    const entt::entity e = make_thrown(reg, kind);
    reg.get<ecs::CylindricalPosition>(e) = to_cylindrical(radius, x, y, alt);
    reg.get<ecs::Velocity>(e)            = {v[0], v[1], v[2]};
    if (spin) reg.get<ecs::AngularVelocity>(e) = {spin[0], spin[1], spin[2]};
    return e;
}

// Where the player's feet are, or would be under the eyes of one who floats (ecs::Floating).
static Place feet_of(const entt::registry& reg, entt::entity player)
{
    Place p = place_of(reg, player);
    if (player_floating(reg, player)) p.pos.r += k_eye_height;
    return p;
}

// From the player's eyes, with their velocity and `power` of its kind's hardest throw.
static void launch(entt::registry& reg, entt::entity player, entt::entity e, float yaw, float pitch,
                   float power, const CraftSystem* craft)
{
    Thrown&           thrown = reg.get<Thrown>(e);
    const ThrownSpec& spec   = thrown_spec(thrown.kind);
    // The same frame, and the same place in it but at the eyes. From inside the player's own capsule, so that a wall
    // they stand against is still ahead of it.
    const auto&  seated = reg.get<ecs::Seated>(player);
    const double eye    = (seated.seat >= 0 ? seated.eye : k_eye_height) - 0.15;
    Place at = feet_of(reg, player);
    at.pos.r    -= eye;
    at.pax.z    += eye;
    at.hub.alt  += eye;
    at.aboard.z += eye;
    if (at.aboard.craft >= 0 && !craft) at.aboard = {};
    reg.get<ecs::CylindricalPosition>(e) = at.pos;
    reg.get<ecs::Passenger>(e) = at.pax;
    reg.get<ecs::InHub>(e)     = at.hub;
    reg.get<ecs::InCraft>(e)   = at.aboard;

    const float cp = std::cos(pitch), sp = std::sin(pitch), sy = std::sin(yaw), cy = std::cos(yaw);
    // A pouch is let go of before the eyes, not beside them: one wants to see it hang there.
    if (at.aboard.craft >= 0 && static_cast<int>(thrown.kind) >= k_thrown_to_hand) {
        auto& q = reg.get<ecs::InCraft>(e);
        q.x += 0.36 * sy * cp, q.y += 0.36 * cy * cp, q.z += 0.15 + 0.36 * sp;
    }
    const float speed = spec.speed * std::clamp(power, 0.0f, 1.0f);
    const auto& mine  = reg.get<ecs::Velocity>(player);
    reg.get<ecs::Velocity>(e) = {mine.x + speed * sy * cp, mine.y + speed * cy * cp, mine.z + speed * sp};
    // Backspin, as a hand gives it: about the thrower's right, its top coming back toward them.
    const float w = spec.backspin * std::clamp(power, 0.0f, 1.0f);
    reg.get<ecs::AngularVelocity>(e) = {w * cy, -w * sy, 0.0f};
    reg.get<ecs::PhysicsLOD>(e).owed = 0;

    thrown.holder = k_nobody;
    thrown.by     = k_me;
    thrown.age = thrown.since = thrown.still = 0;
    thrown.clear  = false;
    thrown.wait   = 0;
    thrown.waiting = k_nobody;
    thrown.from   = -1;
    thrown.news   = ThrownNews::touched;
}

entt::entity throw_one(entt::registry& reg, entt::entity player, double, ThrownKind kind, float yaw, float pitch,
                       float power, const CraftSystem* craft)
{
    const entt::entity e = make_thrown(reg, kind);
    launch(reg, player, e, yaw, pitch, power, craft);
    return e;
}

entt::entity held_thrown(const entt::registry& reg)
{
    const auto view = reg.view<const Thrown>();
    for (const entt::entity e : view)
        if (view.get<const Thrown>(e).holder == k_me) return e;
    return entt::null;
}

void take_hold(entt::registry& reg, entt::entity e)
{
    Thrown& thrown = reg.get<Thrown>(e);
    moves_at_a_stroke(reg, e);
    thrown.wait   = 0;
    thrown.holder = thrown.by = k_me;
    thrown.since  = thrown.still = 0;
    thrown.news   = ThrownNews::touched;
    reg.get<ecs::PhysicsLOD>(e).owed = 0;
}

void take_new(entt::registry& reg, ThrownKind kind)
{
    if (held_thrown(reg) != entt::null) return;
    Thrown& thrown = reg.get<Thrown>(make_thrown(reg, kind));
    thrown.holder  = thrown.by = k_me;
}

entt::entity thrown_in_view(const entt::registry& reg, int craft, const double eye[3], const double look[3], double reach)
{
    entt::entity best = entt::null;
    double       off  = 0.14;               // m past its own size that the look may miss it by
    for (const auto view = reg.view<const Thrown, const ecs::InCraft>(); const entt::entity e : view) {
        const auto& [thrown, at] = view.get(e);
        if (craft < 0 || at.craft != craft || thrown.holder != k_nobody) continue;
        const double d[3] = {at.x - eye[0], at.y - eye[1], at.z - eye[2]};
        const double along = d[0] * look[0] + d[1] * look[1] + d[2] * look[2];
        if (along <= 0 || along > reach) continue;
        const double miss = std::hypot(d[0] - along * look[0], d[1] - along * look[1], d[2] - along * look[2]) - thrown_spec(thrown.kind).shape.radius;
        if (miss < off) off = miss, best = e;
    }
    return best;
}

void throw_held(entt::registry& reg, entt::entity player, double, float yaw, float pitch, float power,
                const CraftSystem* craft)
{
    const entt::entity e = held_thrown(reg);
    if (e == entt::null) return;
    moves_at_a_stroke(reg, e);
    launch(reg, player, e, yaw, pitch, power, craft);
}

entt::entity make_thrown(entt::registry& reg, ThrownKind kind)
{
    // The oldest makes room, but not out of somebody's hand.
    auto   all = reg.view<Thrown>();
    size_t n   = 0;
    entt::entity oldest = entt::null;
    for (const entt::entity e : all) {
        ++n;
        if (all.get<Thrown>(e).holder != k_nobody) continue;
        if (oldest == entt::null || all.get<Thrown>(e).age > all.get<Thrown>(oldest).age) oldest = e;
    }
    if (n >= k_thrown_max && oldest != entt::null) reg.destroy(oldest);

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

Place place_of(const entt::registry& reg, entt::entity e)
{
    return {reg.get<ecs::CylindricalPosition>(e), reg.get<ecs::Passenger>(e), reg.get<ecs::InHub>(e), reg.get<ecs::InCraft>(e)};
}

void moves_at_a_stroke(entt::registry& reg, entt::entity e)
{
    Thrown& thrown = reg.get<Thrown>(e);
    if (thrown.moved) return;       // twice in a frame: from where it was before the first
    thrown.moved = true;
    thrown.was   = place_of(reg, e);
    const auto& v = reg.get<ecs::Velocity>(e);
    const float go = thrown.holder == k_nobody && thrown.still <= 0 && thrown.waiting == k_nobody ? 1.0f : 0.0f;
    thrown.was_v[0] = go * v.x, thrown.was_v[1] = go * v.y, thrown.was_v[2] = go * v.z;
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
    Place          my_place;
    double         my_eye = k_eye_height;
    bool           adrift = false;
    bool           hand_free = has_player && held_thrown(reg) == entt::null;
    // As the frames may go without saying, below: one of a system that is off is no frame.
    ThrownWorld    world = w;
    world.trains = trains, world.hubs = hubs, world.craft = craft;
    if (has_player) {
        my_place = feet_of(reg, player);
        mine     = my_place.pos;
        adrift   = player_floating(reg, player);
        my_train = reg.get<ecs::Passenger>(player);
        my_hub   = reg.get<ecs::InHub>(player);
        my_craft = reg.get<ecs::InCraft>(player);
        const auto& v = reg.get<ecs::Velocity>(player);
        const auto& c = reg.get<ecs::CapsuleCollider>(player);
        me = {true, 0, 0, 0, {v.x, v.y, v.z}, c.radius, c.height};
        if (const auto& seated = reg.get<ecs::Seated>(player); seated.seat >= 0) my_eye = seated.eye;
    }

    auto view = reg.view<Thrown, ecs::CylindricalPosition, ecs::Velocity, ecs::AngularVelocity, ecs::Orientation,
                         ecs::PhysicsLOD, ecs::Passenger, ecs::InHub, ecs::InCraft>();
    for (const entt::entity e : view) {
        auto [thrown, pos, vel, spin, turn, lod, pax, hub, aboard] = view.get(e);
        const physics::BallShape& shape = thrown_spec(thrown.kind).shape;
        thrown.age   += dt;
        thrown.since += dt;
        thrown.hit    = 0;
        thrown.splash = 0;
        if (thrown.holder != k_nobody) thrown.age = 0;
        if (thrown.age > k_thrown_life) {
            gone.push_back(e);
            continue;
        }
        if (pax.train >= 0 && !trains) pax = {};
        if (hub.hub >= 0 && !hubs) hub = {};
        if (aboard.craft >= 0 && !craft) aboard = {};

        // In a hand, it goes where the hand does.
        const auto carry = [&] {
            const float radius = shape.radius;
            Place at;
            if (thrown.holder == k_me) {
                if (!has_player) return;
                at = my_place;
                hand(at, w.yaw, w.pitch, w.roll, my_eye, radius, world);
            } else {
                const OtherPlayer* who = nullptr;
                if (w.others)
                    for (const OtherPlayer& o : *w.others)
                        if (o.color == thrown.holder) who = &o;
                if (!who) return;
                at = who->feet;
                hand(at, who->yaw, 0.0f, 0.0f, k_eye_height, radius, world);
            }
            pos = at.pos, pax = at.pax, hub = at.hub, aboard = at.aboard;
            vel = {}, spin = {};
            thrown.waiting = k_nobody;
        };
        if (thrown.holder != k_nobody) carry();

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
        if (thrown.from >= 0) {
            lod.owed    = std::clamp(w.clock - thrown.from, 0.0, k_catch_up);     // told late: fly it to now
            thrown.from = -1;
        } else {
            lod.owed = std::min(lod.owed + dt, k_max_frame);
        }

        bool touching = false;
        while (thrown.holder == k_nobody && lod.owed >= h) {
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
            // In the open beside the axis, among what is solid there, in the hub's frame.
            const bool axis = hubs && hubs->has_axis() && pax.train < 0 && hub.hub < 0 && aboard.craft < 0 && pos.r < k_float_in;
            const int  end  = axis ? hubs->axis_end(pos.z) : 0;
            double     at_x = 0, look[3] = {0, 0, 0};
            if (axis) {
                const world::HubFrame& f = hubs->axis_frame(end);
                to_axis(b, f, true, at_x);
                who.here = who.here && adrift;
                if (who.here) {
                    const world::HubPoint q = f.from_map(who.x, who.y, who.alt + k_eye_height), v = f.dir_from_local(
                        std::array<double, 3>{who.v[0], who.v[1], who.v[2]}.data(), who.x);
                    // As far as an arm goes round their head and chest: a ball, in no axes at all.
                    who.radius = 0.5f, who.height = 1.0f;
                    who.x = q.x, who.y = q.y, who.alt = q.z - who.radius;
                    who.v[0] = static_cast<float>(v.x), who.v[1] = static_cast<float>(v.y), who.v[2] = static_cast<float>(v.z);
                    const double cp = std::cos(w.pitch), l[3] = {std::sin(w.yaw) * cp, std::cos(w.yaw) * cp, std::sin(w.pitch)};
                    const world::HubPoint g = f.dir_from_local(l, mine.theta * R);
                    look[0] = g.x, look[1] = g.y, look[2] = g.z;
                }
            }
            const bool wraps = hub.hub < 0 && aboard.craft < 0 && !axis;
            // When in the step it first touches them: a hard throw goes the capsule's radius in one.
            double on = 0.0;
            if (who.here && thrown.clear) {
                double d[3];
                bool   met = false;
                for (int k = 0; k < 4 && !met; ++k) {
                    on  = 0.25 * k * h;
                    met = from_core(who, b, wraps, on, d) < who.radius + shape.radius;
                }
                if (!met) on = 0.0;
                const double come[3] = {b.v[0] - who.v[0], b.v[1] - who.v[1], b.v[2] - who.v[2]};
                if (met && hand_free && (axis ? faces_adrift(look, d) : faces(w.yaw, d, come))) {
                    moves_at_a_stroke(reg, e);
                    // Here and now, part way through the frame: not to be moved on by the whole of it.
                    std::fill(thrown.was_v, thrown.was_v + 3, 0.0f);
                    std::copy(thrown.fade, thrown.fade + 3, thrown.show);
                    thrown.wait   = 0;
                    thrown.holder = thrown.by = k_me;
                    thrown.since  = thrown.still = 0;
                    thrown.news   = ThrownNews::touched;
                    lod.owed      = 0;
                    hand_free     = false;
                    carry();
                    break;
                }
            }
            meet_player(who, b, shape, thrown, wraps, on);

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
                const CabinWorld cabin(craft->shape(aboard.craft), p.door);
                around.world = &cabin;
                physics::step_ball(b, shape, k_cabin, around, physics::MapBounds::of_cabin(), h, scratch, &c);
                const double c1[3] = {b.x, b.y, b.alt};
                if (craft->holds(aboard.craft, c1, 0.05) && !(p.berthed && p.door > 0)) {
                    aboard = {aboard.craft, b.x, b.y, b.alt};
                } else {
                    // Out of the door, onto the drum's floor or the pad; or, with the door shut, lost through a
                    // wall into the habitat. A cabin's axes may run the other way from the map's.
                    const auto along = [&](double k) {
                        for (float* a : {b.v, b.spin}) a[0] *= static_cast<float>(k), a[1] *= static_cast<float>(k);
                    };
                    if (p.docked) {
                        craft->cabin_to_drum(aboard.craft, c1, b.x, b.y, b.alt);
                        along(craft->along_drum(aboard.craft));
                        hub = {craft->hub(), b.x, b.y, b.alt};
                    } else if (p.landed) {
                        craft->cabin_to_map(aboard.craft, c1, b.x, b.y, b.alt);
                        along(craft->along_map(aboard.craft));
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
                hubs->gather_people(hub.hub, b.x, b.y, b.alt, reach, moving);
                around.world = &hubs->collision(hub.hub);
                physics::step_ball(b, shape, hubs->frame(hub.hub), around, physics::MapBounds::of_drum(hubs->wrap(hub.hub)), h,
                                   scratch);
                hub = {hub.hub, b.x, b.y, b.alt};
                const auto in = craft && hub.hub == craft->hub()
                              ? craft->board_drum(b.x, b.y, b.alt - shape.radius, t1) : std::optional<CraftPlace>{};
                if (in) {
                    const float k = static_cast<float>(craft->along_drum(in->craft));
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
            } else if (axis) {
                const world::HubFrame& f = hubs->axis_frame(end);
                // In a craft at the gallery, it goes along when that shuts its door.
                const auto taken = craft ? craft->in_berth(f.inward, b.x, b.y, b.alt, t0, true) : std::optional<CraftPlace>{};
                if (thrown.still >= 0.5 && !taken) {
                    vel = {}, spin = {};
                    continue;
                }
                // The frame turns about its z; what it does to a ball there comes in the carrier, as a cabin's does.
                const double omega = f.inward * w.frame->omega * w.frame->spin, rho = std::max(1e-6, std::hypot(b.x, b.y));
                physics::Carrier c;
                c.a[0]   = static_cast<float>(-omega * omega * b.x);
                c.a[1]   = static_cast<float>(-omega * omega * b.y);
                c.w[2]   = static_cast<float>(omega);
                c.inside = true;
                c.air    = world::Air::density(R - rho, R);
                c.up[0]  = static_cast<float>(-b.x / rho);
                c.up[1]  = static_cast<float>(-b.y / rho);
                c.up[2]  = 0.0f;
                if (taken) {
                    float v[3], s[3];
                    craft->axis_to_cabin(taken->craft, f.inward, t0, b.v, v);
                    craft->axis_to_cabin(taken->craft, f.inward, t0, b.spin, s);
                    std::copy(v, v + 3, b.v);
                    std::copy(s, s + 3, b.spin);
                    aboard = {taken->craft, taken->x, taken->y, taken->z};
                } else {
                    const BesideAxis solid(*hubs, end, craft, t0);
                    around.world = &solid;
                    physics::step_ball(b, shape, k_cabin, around, physics::MapBounds::of_cabin(), h, scratch, &c);
                    to_axis(b, f, false, at_x);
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
                    const float k = static_cast<float>(craft->along_map(in->craft));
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
            thrown.splash = std::max(thrown.splash, b.splash);
            thrown.wet    = b.wet;
            const bool slow = b.touching && std::hypot(b.v[0], b.v[1], b.v[2]) < 0.05f;
            const double was = thrown.still;
            thrown.still = slow ? thrown.still + h : 0.0;
            if (was < 0.5 && thrown.still >= 0.5 && thrown.news == ThrownNews::none) thrown.news = ThrownNews::moved;
            touching = b.touching;
        }
        // Drawn where its vehicle is now, as the player is.
        const Place here{pos, pax, hub, aboard};
        pos = on_map(here, world);
        // Along the map's axes, for what is seen (a cabin's are its own, and too small to matter).
        const float seen[3] = {aboard.craft < 0 ? vel.x : 0, aboard.craft < 0 ? vel.y : 0, aboard.craft < 0 ? vel.z : 0};

        // Whether it has met another player. Their own game says so, which takes a moment to hear of.
        if (thrown.waiting != k_nobody && (thrown.wait -= dt) <= 0) thrown.waiting = k_nobody;
        if (thrown.holder == k_nobody && thrown.still <= 0 && thrown.wait == 0 && w.others)
            for (const OtherPlayer& o : *w.others) {
                if (!o.feet.same_frame(here) || (thrown.by == o.color && thrown.since < k_own_time)) continue;
                const ecs::CylindricalPosition feet = on_map(o.feet, world);
                double d[3];
                metres(feet, pos, d);
                // The way it came in this frame, a hand's breadth at a time.
                const float  go   = std::hypot(seen[0], seen[1], seen[2]);
                const int    n    = 1 + static_cast<int>(go * dt / 0.1);
                const double need = me.radius + shape.radius;
                for (int k = n; k >= 0 && thrown.waiting == k_nobody; --k) {
                    const double back = dt * k / n;
                    const double p[3] = {d[0] - seen[0] * back, d[1] - seen[1] * back, d[2] - seen[2] * back};
                    const double up   = std::clamp(p[2], double{me.radius}, double{me.height - me.radius});
                    if (std::hypot(p[0], p[1], p[2] - up) >= need) continue;
                    thrown.waiting = o.color;
                    thrown.wait    = k_wait;
                    for (int i = 0; i < 3; ++i) thrown.met[i] = static_cast<float>(p[i]);
                }
            }

        // What is seen of it.
        double off[3] = {0, 0, 0}, ahead[3] = {0, 0, 0};
        if (thrown.holder == k_nobody && !touching && thrown.still <= 0)
            for (int i = 0; i < 3; ++i) ahead[i] = seen[i] * lod.owed;
        const OtherPlayer* met = nullptr;
        if (thrown.waiting != k_nobody && w.others)
            for (const OtherPlayer& o : *w.others)
                if (o.color == thrown.waiting) met = &o;
        if (met) {
            const ecs::CylindricalPosition feet = on_map(met->feet, world);
            metres(pos, feet, off);
            for (int i = 0; i < 3; ++i) off[i] += thrown.met[i];
            std::copy(off, off + 3, thrown.fade);
        } else {
            if (thrown.moved) {
                const double go[3] = {thrown.show[0] + thrown.was_v[0] * dt, thrown.show[1] + thrown.was_v[1] * dt,
                                      thrown.show[2] + thrown.was_v[2] * dt};
                // Its place in the open is on the map already; a vehicle has gone on since, and it in it.
                Place was = thrown.was;
                shift(was, go, world);
                metres(pos, on_map(was, world), off);
                const bool far = std::hypot(off[0], off[1], off[2]) > 50.0;
                for (int i = 0; i < 3; ++i) thrown.fade[i] = far ? 0.0f : static_cast<float>(off[i] - ahead[i]);
            } else {
                for (float& c : thrown.fade) c *= static_cast<float>(std::exp(-dt / k_fade));
            }
            for (int i = 0; i < 3; ++i) off[i] = ahead[i] + thrown.fade[i];
        }
        thrown.moved = false;
        std::copy(off, off + 3, thrown.show);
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
        v.x   = (pos.theta + thrown.show[0] / std::max(1.0, pos.r)) * radius;
        v.y   = pos.z + thrown.show[1];
        v.alt = radius - pos.r + thrown.show[2];
        v.holder = thrown.holder;
        std::copy(turn.q, turn.q + 4, v.turn);
        v.v[0] = vel.x, v.v[1] = vel.y, v.v[2] = vel.z;
        v.radius = thrown_spec(thrown.kind).shape.radius;
        v.hit    = thrown.hit;
        v.splash = thrown.splash;
        v.wet    = thrown.wet;
        v.kind   = thrown.kind;
        v.entity = e;
        out.push_back(v);
    }
}

} // namespace game
