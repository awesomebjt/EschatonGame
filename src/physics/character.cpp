#include "physics/character.h"

#include <algorithm>
#include <cmath>
#include <optional>

#include "physics/contact.h"
#include "world/air.h"
#include "world/hull.h"
#include "world/wrap.h"

namespace physics {

namespace {

struct Mover
{
    const std::vector<Tri>& tris;
    float                   radius, height, max_slope;

    bool touched_ground  = false;
    V3   ground_normal   = {0, 0, 1};
    bool touched_ceiling = false;

    // Pushes p out of everything it overlaps, deepest first, a few rounds.
    // Walkable surfaces push straight up so standing on a ramp doesn't slide.
    // Steep contacts clip `v` so it slides along walls instead of into them.
    //
    // Ledges up to the height `ledge` (in p's frame, whose origin is where the feet began the
    // step) hold them up too. The capsule's round foot meets an edge at a slant, which alone
    // would count as a wall and push the foot back off, leaving only the lowest kerbs climbable.
    void resolve(V3& p, float v[3], float ledge = -1e9f)
    {
        for (int iter = 0; iter < 6; ++iter) {
            const V3 s0 = p + V3{0, 0, radius};
            const V3 s1 = p + V3{0, 0, height - radius};
            Contact deepest{{0, 0, 0}, 0};
            for (const Tri& t : tris) {
                Contact c;
                if (capsule_triangle(s0, s1, radius, t, c) && c.depth > deepest.depth) deepest = c;
            }
            if (deepest.depth <= 1e-5f) return;

            const V3 n = deepest.normal;
            if (ledge > p.z && n.z > -0.1f && n.z < max_slope) {
                // Look for a walkable top over the whole height of a step, not just where the foot
                // is now: a drop is taken in strides that can carry it past the edge.
                float rise = 0;
                for (const Tri& t : tris) {
                    Contact c;
                    if (!capsule_triangle(s0, s0 + V3{0, 0, ledge - p.z}, radius, t, c) || c.face_z < max_slope
                        || c.point.z < p.z + 1e-4f || c.point.z > ledge)
                        continue;
                    // Straight up until the foot's sphere just rests on the edge.
                    const float dx = s0.x - c.point.x, dy = s0.y - c.point.y;
                    const float dz = std::sqrt(std::max(0.0f, radius * radius - dx * dx - dy * dy));
                    rise = std::max(rise, c.point.z + dz - s0.z);
                }
                if (rise > 1e-5f) {
                    p.z += rise;
                    touched_ground = true;
                    ground_normal  = {0, 0, 1};
                    continue;
                }
            }
            if (n.z >= max_slope) {
                p.z += deepest.depth / n.z;
                touched_ground = true;
                ground_normal  = n;
            } else {
                p = p + n * deepest.depth;
                if (n.z < -0.5f) touched_ceiling = true;
                const V3    vel{v[0], v[1], v[2]};
                const float into = dot(vel, n);
                if (into < 0) {
                    v[0] -= n.x * into;
                    v[1] -= n.y * into;
                    v[2] -= n.z * into;
                }
            }
        }
    }
};

// Where someone swimming at (x, y) toward (dx, dy) could pull themself out: the lowest place to stand within an arm's
// reach ahead that is over the water but no more than `most` above it, with room over it to stand. None: nothing to climb.
std::optional<float> edge_ahead(const StaticWorld& world, const CharacterBody& body, double level, float dx, float dy, float most,
                                const CapsuleShape& shape, float max_slope, std::vector<Tri>& tris)
{
    tris.clear();
    world.gather(body.x, body.y, level, 3.2, tris);     // in metres from there
    // Only when something is in the way: a stroke's length on, there would be no room.
    float still[3] = {0, 0, 0};
    {
        const V3 on{dx * 0.12f, dy * 0.12f, static_cast<float>(body.alt - level)};
        V3       p = on;
        Mover{tris, shape.radius, shape.height, max_slope}.resolve(p, still);
        if (std::hypot(p.x - on.x, p.y - on.y) < 0.04f) return std::nullopt;
    }
    const float ax = dx * (2.0f * shape.radius + 0.15f), ay = dy * (2.0f * shape.radius + 0.15f);
    float best = 1e9f;
    for (const Tri& t : tris) {
        const V3 a{t.a[0], t.a[1], t.a[2]}, b{t.b[0], t.b[1], t.b[2]}, c{t.c[0], t.c[1], t.c[2]};
        const V3 u = b - a, v = c - a;
        const V3 n{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
        const float len = length(n);
        if (len < 1e-8f || std::fabs(n.z) < max_slope * len) continue;
        const float det = u.x * v.y - u.y * v.x, px = ax - a.x, py = ay - a.y;
        const float s = (px * v.y - py * v.x) / det, r = (u.x * py - u.y * px) / det;
        if (s < 0 || r < 0 || s + r > 1) continue;
        const float z = a.z + s * u.z + r * v.z;
        if (z > 0.05f && z <= most) best = std::min(best, z);
    }
    if (best > most) return std::nullopt;
    Mover room{tris, shape.radius, shape.height, max_slope};
    V3    p{ax, ay, best + 0.03f};
    room.resolve(p, still);
    if (std::hypot(p.x - ax, p.y - ay) > 0.12f || p.z > best + 0.2f || room.touched_ceiling) return std::nullopt;
    return best;
}

} // namespace

MapBounds MapBounds::of_habitat(double map_h, double column_gap) { return {world::kMapW, map_h, true, column_gap}; }

namespace {

// The suit's lift and drag coefficients at angle of attack a. Up to the stall a thin wing's: lift in
// proportion to a, and the drag of making it. Past it, blended over 4°, the flow breaks away: lift falls to
// 0.3 sin 2a, under a flat plate's (a stalled body crumples), and drag rises to a plate's, 1.2 sin²a, so
// that a stalled flyer drops.
void suit_coefficients(const SuitParams& p, float a, float& cl, float& cd)
{
    a = std::clamp(a, -0.5f, 1.5f);
    const float attached = p.slope * a;
    const float t = std::clamp((a - p.stall) / 0.07f, 0.0f, 1.0f);
    const float s = t * t * (3.0f - 2.0f * t);
    const float sa = std::sin(a);
    cl = (1.0f - s) * attached + s * 0.3f * std::sin(2.0f * a);
    cd = p.cd0 + (1.0f - s) * p.induced * attached * attached + s * 1.2f * sa * sa;
}

// The angle of attack the stick asks for: forward to the dive, back through the most lift (at 70% of its
// travel) and on into the stall.
float suit_alpha(const SuitParams& p, float stick)
{
    if (stick < 0) return p.trim + stick * (p.trim - p.dive);
    return p.trim + (p.pull - p.trim) * std::min(stick / 0.7f, 1.0f)
         + (p.deep - p.pull) * std::max(0.0f, (stick - 0.7f) / 0.3f);
}

// The stick and the bank follow the keys, and ease back to trim and level when they are let go.
void steer_suit(Suit& suit, const SuitParams& p, float pitch, float bank, float dt)
{
    if (pitch != 0) {
        const bool back = (pitch > 0) != (suit.stick > 0) && suit.stick != 0;
        suit.stick = std::clamp(suit.stick + pitch * p.pitch_rate * (back ? 4.0f : 1.0f) * dt, -1.0f, 1.0f);
    } else {
        suit.stick *= std::exp(-dt / p.settle);
    }
    if (bank != 0)
        suit.bank = std::clamp(suit.bank + bank * p.bank_rate * dt, -p.bank_max, p.bank_max);
    else
        suit.bank *= std::exp(-dt / p.level);
}

} // namespace

void suit_acceleration(Suit& suit, const SuitParams& p, const float u[3], double rho, double out[3])
{
    out[0] = out[1] = out[2] = 0.0;
    suit.alpha = suit_alpha(p, suit.stick);
    const double speed = std::hypot(double{u[0]}, double{u[1]}, double{u[2]});
    if (speed < 0.5) return;
    const double w[3] = {u[0] / speed, u[1] / speed, u[2] / speed};
    // The body lies along the flight; falling straight down, it keeps the heading it had, and the lift
    // then pulls it out along that.
    const double level = std::hypot(double{u[0]}, double{u[1]});
    const double turn  = std::clamp((level - 1.0) / 4.0, 0.0, 1.0);
    if (turn > 0) {
        const double to = std::atan2(double{u[0]}, double{u[1]});
        suit.heading = static_cast<float>(suit.heading + turn * std::remainder(to - suit.heading, 6.283185307179586));
    }
    // The span: the heading's right, at right angles to the flow.
    double r[3] = {std::cos(suit.heading), -std::sin(suit.heading), 0.0};
    const double along = r[0] * w[0] + r[1] * w[1];
    for (int k = 0; k < 3; ++k) r[k] -= along * w[k];
    const double rl = std::hypot(r[0], r[1], r[2]);
    if (rl < 1e-3) return;
    for (double& c : r) c /= rl;
    // Lift at right angles to the flow and the span, toward the back (up, flying level), tilted toward the
    // span by the bank: banked right it pulls the flight round to the right, and holds up less.
    const double l0[3] = {r[1] * w[2] - r[2] * w[1], r[2] * w[0] - r[0] * w[2], r[0] * w[1] - r[1] * w[0]};
    const double cb = std::cos(suit.bank), sb = std::sin(suit.bank);
    float cl, cd;
    suit_coefficients(p, suit.alpha, cl, cd);
    const double q = 0.5 * rho * speed * speed * p.area / p.mass;
    for (int k = 0; k < 3; ++k) out[k] = q * (cl * (cb * l0[k] + sb * r[k]) - cd * w[k]);
}

void step_character(CharacterBody& body, const MoveIntent& intent, const CapsuleShape& shape,
                    const CharacterParams& params, const RotatingFrame& frame,
                    const StaticWorld& world, const MapBounds& bounds, double dt, std::vector<Tri>& scratch,
                    const std::vector<Tri>* moving, const Carrier* carrier)
{
    const float fdt = static_cast<float>(dt);
    const Carrier ride = carrier ? *carrier : Carrier{};
    // What one weighs on the floor, for air control: in a frame that doesn't turn (a craft's cabin, whose
    // weight is all in the carrier) take a g.
    const double  floor_weight = frame.omega > 0 ? frame.omega * frame.omega * frame.radius : 9.81;

    // The air's drag, ½ρ·CdA/m·|u|u against the velocity u through it, with CdA/m taken from the speed
    // it holds a fall to. Solved for the end of the step, so however fast a body is it only slows.
    // The air stands still in this frame, or nearly (the wind aloft): seen from outside it goes round spinward with the
    // habitat, and it is this drag that takes a falling body along. Without it, one who drops from
    // beside the axis keeps that place's few m/s, and the habitat turns under them for ten minutes.
    const double thick = 9.81 / (double{params.fall_speed} * params.fall_speed)
                       * world::Air::density(body.alt, frame.radius) / world::Air::k_atmosphere;
    const float wind = bounds.habitat && !ride.inside ? static_cast<float>(world::Air::wind(body.alt, frame.spin)) : 0.0f;
    const auto  drag = [&] {
        float u[3];
        for (int k = 0; k < 3; ++k) u[k] = body.v[k] + (ride.inside ? 0.0f : ride.v[k]);
        u[0] -= wind;
        const double per_s = thick * std::hypot(double{u[0]}, double{u[1]}, double{u[2]});
        const float  lost  = static_cast<float>(per_s * dt / (1.0 + per_s * dt));
        for (int k = 0; k < 3; ++k) body.v[k] -= u[k] * lost;
    };

    // -- The water ------------------------------------------------------------------
    // Only the habitat has any. Deep enough, one is out of the walker's rules altogether.
    const std::optional<Water> water = carrier ? std::nullopt : world.water(body.x, body.y);
    const SwimParams&          sw    = params.swim;
    const float wet_was = body.wet;
    // Put down with the feet through the bed (a camera close over it let go, a teleport), one stands on it.
    if (water) {
        const double bed = water->level - water->depth;
        if (water->depth > 0 && body.alt < bed - 0.05) body.alt = bed + 0.01;
    }
    body.splash   = 0;
    body.wet      = water ? static_cast<float>(std::clamp(water->level - body.alt, 0.0, double{water->depth})) : 0.0f;
    body.swimming = body.wet > sw.wade;
    if (body.wet > 0 && wet_was <= 0 && !body.grounded) body.splash = -std::min(body.v[2], 0.0f);
    if (body.wet > 0.4f) body.suit.on = false;
    if (body.swimming) body.grounded = false;

    // The suit flies only off the ground; on it, it is folded away.
    if (body.grounded) body.suit.on = false;
    const bool gliding = body.suit.on;
    SuitParams wing = params.suit;
    if (gliding) {
        float& open = body.suit.canopy;
        if (intent.jump && open <= 0) open = 1e-3f;
        if (open > 0) {
            open = std::min(1.0f, open + fdt / Canopy::k_open);
            static constexpr SuitParams k_canopy = Canopy::params();
            const auto to = [&](float SuitParams::*m, float k) { wing.*m += (k_canopy.*m - wing.*m) * k; };
            to(&SuitParams::area, open * open * open);
            for (const auto m : {&SuitParams::cd0, &SuitParams::induced, &SuitParams::slope, &SuitParams::stall, &SuitParams::trim,
                                 &SuitParams::dive, &SuitParams::pull, &SuitParams::deep, &SuitParams::bank_max, &SuitParams::bank_rate})
                to(m, open);
        }
        steer_suit(body.suit, wing, intent.pitch, intent.bank, fdt);
    } else {
        body.suit.canopy = 0;
    }

    // -- Velocity: input, jump, pseudoforces, drag --------------------------------
    // Feet hold against a vehicle speeding up or braking:
    // that pull comes before the input's grip, which then takes all of it out. After it, a
    // passenger standing still would creep.
    double pull[3] = {ride.a[0], ride.a[1], 0};
    if (body.grounded) {
        const float along[3] = {body.v[0] + ride.v[0], body.v[1] + ride.v[1], ride.v[2]};
        frame.acceleration(body.alt, along, pull);
        body.v[0] += static_cast<float>((pull[0] - ride.a[0]) * dt);
        body.v[1] += static_cast<float>((pull[1] - ride.a[1]) * dt);
        drag();
    }
    // Wading is slow, and the slower the deeper.
    const float speed  = (intent.sprint ? params.sprint_speed : params.walk_speed) * (1.0f - 0.6f * std::min(1.0f, body.wet / sw.wade));
    const float want_x = intent.wish_x * speed, want_y = intent.wish_y * speed;
    float       accel  = params.ground_accel * fdt;
    if (!body.grounded) {
        // Steering in the air is a player's convenience, sized for jumps, but it must stay small beside
        // what one weighs. Up by the axis a constant push would be a jet pack: it could hold someone
        // still against the spin, where nothing pulls them down.
        const float along[3] = {body.v[0] + ride.v[0], body.v[1] + ride.v[1], body.v[2] + ride.v[2]};
        double      fall[3];
        frame.acceleration(body.alt, along, fall);
        accel = params.air_accel * fdt * static_cast<float>(std::clamp((ride.a[2] - fall[2]) / floor_weight, 0.0, 1.0));
    }
    const float dx = want_x - body.v[0], dy = want_y - body.v[1];
    const float gap = std::hypot(dx, dy);
    // In the air, only steering acts: braking toward a zero wish would cancel the
    // Coriolis drift that a fall or a long jump is supposed to show.
    const bool steering = !gliding && !body.swimming && (body.grounded || intent.wish_x != 0 || intent.wish_y != 0);
    if (gap > 0 && steering) {
        const float k = std::min(1.0f, accel / gap);
        body.v[0] += dx * k;
        body.v[1] += dy * k;
    }
    bool jumped = false;
    if (intent.jump && body.grounded) {
        body.v[2] = params.jump_speed;
        jumped    = true;
    }
    double a[3];
    const float total[3] = {body.v[0] + ride.v[0], body.v[1] + ride.v[1], body.v[2] + ride.v[2]};
    frame.acceleration(body.alt, total, a);
    a[0] -= pull[0];
    a[1] -= pull[1];
    a[2] -= ride.a[2];      // a vehicle rising sets off with so much more weight, or less
    // In a frame turning with the carrier, the Coriolis of its turn.
    a[0] -= 2.0 * (double{ride.w[1]} * body.v[2] - double{ride.w[2]} * body.v[1]);
    a[1] -= 2.0 * (double{ride.w[2]} * body.v[0] - double{ride.w[0]} * body.v[2]);
    a[2] -= 2.0 * (double{ride.w[0]} * body.v[1] - double{ride.w[1]} * body.v[0]);
    if (gliding) {
        // The suit's lift and drag take the place of a falling body's drag.
        float u[3];
        for (int k = 0; k < 3; ++k) u[k] = body.v[k] + (ride.inside ? 0.0f : ride.v[k]);
        u[0] -= wind;
        double aero[3];
        suit_acceleration(body.suit, wing, u, world::Air::density(body.alt, frame.radius), aero);
        for (int k = 0; k < 3; ++k) a[k] += aero[k];
    }
    if (body.wet > 0) a[2] += floor_weight * std::min(sw.lift, body.wet / sw.afloat);    // Archimedes, by how much of one is under
    for (int k = 0; k < 3; ++k) body.v[k] += static_cast<float>(a[k] * dt);
    if (!body.grounded && !gliding) drag();
    if (body.wet > 0 && !body.grounded) {
        // The water's drag, against the speed through it: square with the speed, and, swimming, as the strokes take hold.
        const float share = std::min(1.0f, body.wet / shape.height);
        const float want  = body.swimming ? (intent.sprint ? sw.sprint : sw.speed) : 0.0f;
        float u[3] = {body.v[0] - water->flow[0], body.v[1] - water->flow[1], body.v[2]};
        const float slow = 1.0f / (1.0f + sw.drag * share * std::hypot(u[0], u[1], u[2]) * fdt);
        const float hold = 1.0f - std::exp(-sw.grip * share * fdt);
        for (int k = 0; k < 3; ++k) {
            u[k] *= slow;
            u[k] += (intent.swim[k] * want - u[k]) * hold;
            body.v[k] = u[k] + (k < 2 ? water->flow[k] : 0.0f);
        }
    }
    // Swimming at the surface against something with an edge not far over the water, one pulls oneself out: up, then in.
    Haul& haul = body.haul;
    if (carrier || !water) haul = {};
    if (haul.left <= 0 && body.swimming && water && body.wet < shape.height) {
        const float push = std::hypot(intent.swim[0], intent.swim[1]);
        if (push > 0.4f) {
            // Against it squarely or at a slant.
            for (const float turn : {0.0f, 0.6f, -0.6f}) {
                if (haul.left > 0) break;
                const float c = std::cos(turn) / push, s = std::sin(turn) / push;
                const float hx = c * intent.swim[0] - s * intent.swim[1], hy = s * intent.swim[0] + c * intent.swim[1];
                if (const auto z = edge_ahead(world, body, water->level, hx, hy, sw.haul, shape, params.max_slope, scratch))
                    haul = {2.5f, water->level + *z, hx, hy};
            }
        }
    }
    if (haul.left > 0) {
        haul.left -= fdt;
        const bool up = body.alt < haul.top + 0.02;
        body.v[0] = haul.dx * (up ? 0.2f : 1.8f);
        body.v[1] = haul.dy * (up ? 0.2f : 1.8f);
        body.v[2] = up ? 1.9f : -0.3f;
        if (body.grounded) haul = {};
    }
    const float v_in[3] = {body.v[0], body.v[1], body.v[2]};

    const double R = frame.radius;
    const V3     d{body.v[0] * fdt, body.v[1] * fdt, body.v[2] * fdt};

    // -- Collide in a small frame around the feet, in local metres ------------------
    const float reach = length(d) + shape.radius + params.step_height + params.snap + 1.0f;
    scratch.clear();
    world.gather(body.x, body.y, body.alt, reach, scratch);
    if (moving) scratch.insert(scratch.end(), moving->begin(), moving->end());

    const bool  was_grounded = body.grounded && !jumped;
    const float horiz        = std::hypot(d.x, d.y);
    struct Attempt
    {
        Mover mover;
        V3    p{0, 0, 0};
        float v[3];
    };
    auto attempt = [&](float step_height) {
        Attempt t{{scratch, shape.radius, shape.height, params.max_slope}, {0, 0, 0}, {body.v[0], body.v[1], body.v[2]}};
        Mover&  mover = t.mover;
        V3&     p     = t.p;

        // Step up first, so the horizontal pass clears anything up to step_height.
        float lift = 0;
        if (step_height > 0) {
            p.z += step_height;
            mover.resolve(p, t.v);
            lift = p.z;
        }

        // Horizontal, in sub-steps of half a radius so fast moves can't tunnel.
        const int hsteps = std::clamp(static_cast<int>(std::ceil(horiz / (0.5f * shape.radius))), 1, 32);
        for (int k = 0; k < hsteps; ++k) {
            p.x += d.x / hsteps;
            p.y += d.y / hsteps;
            mover.resolve(p, t.v);
        }

        // Vertical: undo the lift, apply the frame's own vertical motion, and when
        // walking reach a little further to stay glued to ramps and kerbs.
        const float z_after_horizontal = p.z;
        const float vertical = -lift + d.z;
        const float snap     = was_grounded ? params.snap : 0.0f;
        if (vertical > 0) {
            const int up_steps = std::clamp(static_cast<int>(std::ceil(vertical / (0.5f * shape.radius))), 1, 64);
            for (int k = 0; k < up_steps; ++k) {
                p.z += vertical / up_steps;
                mover.resolve(p, t.v);
            }
        }
        mover.touched_ground = false;
        const float drop = std::max(0.0f, -vertical) + snap;
        if (drop > 0) {
            const int down_steps = std::clamp(static_cast<int>(std::ceil(drop / (0.5f * shape.radius))), 1, 64);
            for (int k = 0; k < down_steps && !mover.touched_ground; ++k) {
                p.z -= drop / down_steps;
                mover.resolve(p, t.v, was_grounded ? params.step_height : -1e9f);
            }
            // Snapping found nothing: walked off an edge. Fall from where free motion
            // would have put us rather than from the bottom of the snap probe.
            if (!mover.touched_ground && snap > 0) {
                p.z = z_after_horizontal + vertical;
                mover.resolve(p, t.v);
            }
        }
        return t;
    };
    Attempt best = attempt(was_grounded && horiz > 0 ? params.step_height : 0.0f);
    // Lifted by a step, the head may be what is stopped: a doorway need only be as high as the
    // capsule. If the way was barred, keep whichever of the two got farther.
    const auto along = [&](const V3& p) { return p.x * d.x + p.y * d.y; };
    if (was_grounded && along(best.p) < 0.9f * horiz * horiz) {
        const Attempt level = attempt(0.0f);
        if (along(level.p) > along(best.p) + 1e-6f) {
            best.p                    = level.p;
            best.mover.touched_ground = level.mover.touched_ground;
            best.mover.ground_normal  = level.mover.ground_normal;
            best.mover.touched_ceiling = level.mover.touched_ceiling;
            std::copy(std::begin(level.v), std::end(level.v), best.v);
        }
    }
    const Mover& mover = best.mover;
    const V3&    p     = best.p;
    std::copy(std::begin(best.v), std::end(best.v), body.v);

    body.grounded = mover.touched_ground && body.v[2] <= 0.0f;
    if (body.grounded) {
        body.v[2] = 0;
        body.ground_normal[0] = mover.ground_normal.x;
        body.ground_normal[1] = mover.ground_normal.y;
        body.ground_normal[2] = mover.ground_normal.z;
    }
    if (mover.touched_ceiling && body.v[2] > 0) body.v[2] = 0;
    body.impact = std::hypot(v_in[0] - body.v[0], v_in[1] - body.v[1], v_in[2] - body.v[2]);
    if (body.grounded) body.suit.on = false;
    body.impact = std::max(body.impact, sw.slap * body.splash);

    // -- Commit -----------------------------------------------------------------
    // Local metres to map metres: circumferential distance scales with radius.
    body.x    = body.x + p.x * (R / std::max(1.0, R - body.alt));
    if (bounds.wrap > 0) body.x -= bounds.wrap * std::floor(body.x / bounds.wrap);
    body.y   += p.y;
    body.alt += p.z;
    if (!bounds.habitat) return;

    // Inside the hull. Between the ends the terrain is the floor; beyond them the
    // mountains are, and the hemispherical caps above the range are a wall. The caps
    // aren't collision geometry, so they act here, on the feet, with a capsule
    // radius to spare.
    const world::HullPush push = world::clamp_to_hull(body.y, body.alt, R, bounds.map_h, shape.radius);
    if (push.moved) {
        const double out = body.v[1] * push.n_y + body.v[2] * push.n_alt;
        if (out > 0) {
            body.v[1] -= static_cast<float>(out * push.n_y);
            body.v[2] -= static_cast<float>(out * push.n_alt);
            body.impact = std::max(body.impact, static_cast<float>(out));
        }
    }
    // Never past the light column, which stops short of the hubs.
    const double ceiling = world::flight_ceiling(body.y, R, bounds.map_h, bounds.column_gap);
    if (body.alt > ceiling) {
        body.alt    = ceiling;
        body.impact = std::max(body.impact, body.v[2]);
        body.v[2]   = std::min(body.v[2], 0.0f);
    }
}

float step_reach(const CharacterBody& body, const CapsuleShape& shape, const CharacterParams& params, double dt)
{
    // The input and a jump can add a few m/s within the step.
    const float v = std::hypot(body.v[0], body.v[1], body.v[2]) + params.jump_speed + 1.0f;
    return v * static_cast<float>(dt) + shape.radius + shape.height + params.step_height + params.snap;
}

float capsule_penetration(const std::vector<Tri>& tris, const CapsuleShape& shape)
{
    const V3 s0{0, 0, shape.radius}, s1{0, 0, shape.height - shape.radius};
    float worst = 0;
    for (const Tri& t : tris) {
        Contact c;
        if (capsule_triangle(s0, s1, shape.radius, t, c)) worst = std::max(worst, c.depth);
    }
    return worst;
}

} // namespace physics
