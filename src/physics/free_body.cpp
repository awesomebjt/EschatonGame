#include "physics/free_body.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "world/air.h"
#include "world/hull.h"

namespace physics {

namespace {

struct D3
{
    double x, y, z;
};

D3     operator+(D3 a, D3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
D3     operator-(D3 a, D3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
D3     operator*(D3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double dot(D3 a, D3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
D3     cross(D3 a, D3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double length(D3 a) { return std::sqrt(dot(a, a)); }
D3     load(const float* p) { return {p[0], p[1], p[2]}; }

// Closest point on triangle abc to p (Ericson, Real-Time Collision Detection 5.1.5).
D3 closest_on_triangle(D3 p, D3 a, D3 b, D3 c)
{
    const D3 ab = b - a, ac = c - a, ap = p - a;
    const double d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return a;
    const D3 bp = p - b;
    const double d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return b;
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return d1 - d3 > 0 ? a + ab * (d1 / (d1 - d3)) : a;
    const D3 cp = p - c;
    const double d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return c;
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return d2 - d6 > 0 ? a + ac * (d2 / (d2 - d6)) : a;
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) {
        const double e = (d4 - d3) + (d5 - d6);
        return e > 0 ? b + (c - b) * ((d4 - d3) / e) : b;
    }
    const double sum = va + vb + vc;
    if (sum <= 0) return a;
    return a + ab * (vb / sum) + ac * (vc / sum);
}

constexpr double k_touch = 5e-4;   // m: closer than this is touching
constexpr double k_water = 1000.0; // kg/m³
constexpr double k_wet_step = 1.0 / 120.0;     // s, the longest step in water

double volume(const BallShape& s) { return 4.0 / 3.0 * std::numbers::pi * s.radius * s.radius * s.radius; }
double section(const BallShape& s) { return std::numbers::pi * s.radius * s.radius; }

struct Hit
{
    bool   any = false;
    double t   = 1;             // the share of the way gone when it touched
    D3     n{0, 0, 1};          // out of the surface
    D3     vs{0, 0, 0};         // the surface's velocity
};

struct Near
{
    D3     a, b, c;
    D3     n;               // its face's normal, either way
    D3     vs{0, 0, 0};
};

// The first of `near` that a sphere of radius r meets, going from p along d in dt seconds, by conservative
// advancement: at each point every triangle says how far one can surely go, and the least of them is gone.
// `gone`: seconds since the triangles were where they are listed.
Hit sweep(const std::vector<Near>& near, D3 p, D3 d, double r, double dt, double gone)
{
    Hit    hit;
    double t = 0;
    for (int k = 0; k < 64; ++k) {
        double step = 1.0 - t;
        for (const Near& q : near) {
            const D3     rel   = d - q.vs * dt;            // the path as the surface sees it
            const double speed = length(rel);
            if (speed < 1e-12) continue;
            const D3     at   = p - q.vs * gone + rel * t;
            const D3     off  = at - closest_on_triangle(at, q.a, q.b, q.c);
            const double dist = length(off);
            const double gap  = dist - r;
            // Going away or along: a straight path never comes back to a flat face it has turned from.
            const double into = dist > 1e-9 ? -dot(rel, off) / dist : 0.0;
            if (into <= 1e-9 * speed) continue;
            if (gap <= k_touch) {
                D3 n = off * (1.0 / dist);
                // Rolling over a floor in pieces, the next piece's edge is met a hair before its face, at a
                // slant, and would trip the ball. If the ball lies clear on the face's own plane, that is what
                // it is on.
                const double lean = dot(n, q.n);
                if (std::fabs(lean) > 0.9 && dist * std::fabs(lean) >= r - k_touch) {
                    n = q.n * (lean < 0 ? -1.0 : 1.0);
                    if (dot(rel, n) >= -1e-9 * speed) continue;
                }
                hit.any = true;
                hit.t   = t;
                hit.n   = n;
                hit.vs  = q.vs;
                return hit;
            }
            step = std::min(step, std::max(gap - 0.5 * k_touch, 0.25 * k_touch) / speed);
        }
        t += step;
        if (t >= 1.0) return hit;
    }
    // Grazing something so nearly along it that it never quite touched: stop here for this step.
    hit.t = t;
    return hit;
}

// The part of a collision that isn't simply back: friction at the point it touches, up to what grips. It takes
// speed along the surface into spin, and spin into speed, until the ball rolls. A solid ball's inertia, 2/5 m r².
// Returns whether it stays on the surface rather than bouncing off.
bool bounce(D3& v, D3& w, const Hit& h, const BallShape& s, double dead, double& impact)
{
    const D3     rel = v - h.vs;
    const double vn  = dot(rel, h.n);
    if (vn >= 0) return vn < 1e-6;     // at rest on it, or on its way off
    impact = std::max(impact, -vn);
    const double e  = -vn > dead ? s.bounce : 0.0;
    const double jn = -(1.0 + e) * vn;                       // per unit mass
    const D3     arm  = h.n * -double{s.radius};
    const D3     slip = rel - h.n * vn + cross(w, arm);      // the touching point's speed along the surface
    const double fast = length(slip);
    v = v + h.n * jn;
    if (fast > 1e-9) {
        const double jt  = std::min(s.friction * jn, fast * 2.0 / 7.0);
        const D3     dir = slip * (-1.0 / fast);
        v = v + dir * jt;
        w = w + cross(arm, dir) * (jt / (0.4 * s.radius * s.radius));
    }
    return e == 0.0;
}

void turn_by(float q[4], D3 w, double dt)
{
    const double a = length(w) * dt;
    if (a < 1e-9) return;
    const D3     u = w * (std::sin(0.5 * a) / (a / dt));
    const double c = std::cos(0.5 * a);
    const double x = q[0], y = q[1], z = q[2], s = q[3];
    double r[4] = {c * x + u.x * s + u.y * z - u.z * y, c * y - u.x * z + u.y * s + u.z * x,
                   c * z + u.x * y - u.y * x + u.z * s, c * s - u.x * x - u.y * y - u.z * z};
    const double n = 1.0 / std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2] + r[3] * r[3]);
    for (int k = 0; k < 4; ++k) q[k] = static_cast<float>(r[k] * n);
}

} // namespace

float ball_reach(const BallBody& body, const BallShape& shape, double dt)
{
    const float v = std::hypot(body.v[0], body.v[1], body.v[2]);
    return static_cast<float>((v + 12.0 * dt + 1.0) * dt) + shape.radius + 0.05f;
}

double ball_fall_speed(const BallShape& s, const RotatingFrame& frame, double alt)
{
    const double rho  = world::Air::density(alt, frame.radius);
    const double g    = frame.omega * frame.omega * (frame.radius - alt);
    const double down = (s.mass - rho * volume(s)) * g;
    return std::copysign(std::sqrt(std::fabs(down) / (0.5 * rho * s.drag * section(s))), down);
}

// The share of a ball of radius r that is under, its middle `down` metres below the surface.
static double under(double down, double r)
{
    const double h = std::clamp(down / r + 1.0, 0.0, 2.0);
    return 0.25 * h * h * (3.0 - h);
}

void step_ball(BallBody& body, const BallShape& shape, const RotatingFrame& frame, const BallWorld& around,
               const MapBounds& bounds, double dt, std::vector<Tri>& scratch, const Carrier* carrier)
{
    body.splash = 0;
    const std::optional<Water> water = around.world && !carrier ? around.world->water(body.x, body.y) : std::nullopt;
    const double sink = water ? water->level - body.alt : -1e9;       // m of its middle under the surface
    const bool   wet  = sink > -shape.radius;
    if (dt > k_wet_step * 1.01 && water && sink > -shape.radius - std::fabs(body.v[2]) * dt - 0.1) {
        const int n = static_cast<int>(std::ceil(dt / k_wet_step));
        float impact = 0, splash = 0;
        for (int k = 0; k < n; ++k) {
            // `moving` is where it was as the first began, and near enough for a hundredth of a second.
            step_ball(body, shape, frame, around, bounds, dt / n, scratch, carrier);
            impact = std::max(impact, body.impact), splash = std::max(splash, body.splash);
        }
        body.impact = impact, body.splash = splash;
        return;
    }
    const Carrier ride = carrier ? *carrier : Carrier{};
    const double  R    = frame.radius;
    const double  rho  = ride.air > 0 ? ride.air : world::Air::density(body.alt, R);
    const double  mf   = rho * volume(shape);          // the air it takes the place of
    const double  displaced = wet ? k_water * volume(shape) * under(sink, shape.radius) : 0.0;     // ... and the water
    const double  inertia = shape.mass + 0.5 * (mf + displaced);       // a sphere drags half of that along as it speeds up
    const D3      w0   = load(body.spin);

    // The wind aloft: drag and lift are against the velocity through it.
    const D3 blow{carrier || !bounds.habitat ? 0.0 : world::Air::wind(body.alt), 0.0, 0.0};

    // What a body moving at v has done to it by the frame alone, `o` metres from where the step begins, where the
    // outward pull has turned a little too. Without a carrier the turning of the local axes round the cylinder isn't in it: the move below does that exactly,
    // at the axis too, where v²/r would blow up.
    const auto frame_pull = [&](D3 v, D3 o) -> D3 {
        const double alt = body.alt + o.z;
        if (!carrier) {
            const double w = frame.omega * frame.spin;
            return {2.0 * w * v.z + frame.omega * frame.omega * o.x, 0.0, -2.0 * w * v.x - frame.omega * frame.omega * (R - alt)};
        }
        const float total[3] = {static_cast<float>(v.x) + ride.v[0], static_cast<float>(v.y) + ride.v[1],
                                static_cast<float>(v.z) + ride.v[2]};
        double a[3];
        frame.acceleration(alt, total, a);
        return D3{a[0] - ride.a[0], a[1] - ride.a[1], a[2] - ride.a[2]} - cross(load(ride.w), v) * 2.0;
    };
    // Archimedes: the air presses on it as on the air that would be there, which is at rest in the frame. So what
    // floats rises away from the floor, toward the axis, and in a braking train goes to the back.
    const D3 buoyancy = frame_pull({0, 0, 0}, {0, 0, 0}) * -mf;
    // A spinning ball throws the air aside and is pushed the other way: C_L from S = rω/u (Sawicki et al., 2003).
    const auto lift = [&](D3 v) -> D3 {
        const D3     side  = cross(w0, v);
        const double speed = length(v), across = length(side);
        if (across < 1e-9 || speed < 1e-6) return {0, 0, 0};
        const double s  = shape.radius * across / (speed * speed);
        const double cl = s / (2.32 * s + 0.4);
        return side * (0.5 * rho * section(shape) * cl * speed * speed / across);
    };
    // The water bears it up by what is under as the step goes on, or a light ball would trample itself out of it.
    const D3 borne = wet ? frame_pull({0, 0, 0}, {0, 0, 0}) * -(k_water * volume(shape)) : D3{0, 0, 0};
    const auto accel = [&](D3 v, D3 o) -> D3 {
        D3 f = frame_pull(v, o) * shape.mass + buoyancy + lift(v - blow) * (wet ? 1.0 - under(sink, shape.radius) : 1.0);
        if (wet) f = f + borne * under(sink - o.z, shape.radius);
        return f * (1.0 / inertia);
    };
    // Drag alone has an exact answer, dv/dt = −k|v|v, whatever the step; half of it before the rest and half after.
    // Water's is against the current, and takes away a little of a slow bobbing too, which goes off as waves.
    const double k   = 0.5 * rho * shape.drag * section(shape) / inertia;
    const double kw  = wet ? 0.5 * k_water * std::max(0.47f, shape.drag) * section(shape) * under(sink, shape.radius) / inertia : 0.0;
    const D3     run = wet ? D3{water->flow[0], water->flow[1], 0.0} : D3{0, 0, 0};
    const double bob = wet ? std::exp(-2.0 * displaced / inertia * 0.5 * dt) : 1.0;
    const auto drag = [&](D3 v) -> D3 {
        v = v * (1.0 / (1.0 + k * length(v) * 0.5 * dt));
        if (!wet) return v;
        const D3 u = v + blow - run;
        return u * (bob / (1.0 + kw * length(u) * 0.5 * dt)) + run - blow;
    };

    const D3 v0 = load(body.v);
    const D3 v1 = drag(v0 - blow) + blow;
    const D3 vm = v1 + accel(v1, {0, 0, 0}) * (0.5 * dt);
    D3       v  = v0;                                                        // as the step goes on
    D3       dv = drag(v1 + accel(vm, v1 * (0.5 * dt)) * dt - blow) + blow - v0;           // what the whole of it adds
    D3       w  = w0 * std::exp(-shape.spin_loss * dt);
    const D3 d  = (v0 + dv * 0.5) * dt;

    // -- What is near ------------------------------------------------------------------------
    const float reach = std::max(ball_reach(body, shape, dt), static_cast<float>(length(d)) + shape.radius + 0.05f);
    scratch.clear();
    if (around.world) around.world->gather(body.x, body.y, body.alt, reach, scratch);
    static thread_local std::vector<Near> near;
    near.clear();
    const auto take = [&](const Tri& t, D3 vs) {
        // What is farther off than it goes in the step, any way it may bounce, can't be met; `vs` is how much
        // farther the surface comes.
        const double far = length(d) + shape.radius + 0.01, go[3] = {vs.x * dt, vs.y * dt, vs.z * dt};
        for (int c = 0; c < 3; ++c)
            if (std::max({t.a[c], t.b[c], t.c[c]}) + std::max(go[c], 0.0) < -far
                || std::min({t.a[c], t.b[c], t.c[c]}) + std::min(go[c], 0.0) > far)
                return;
        const D3 a = load(t.a), b = load(t.b), c = load(t.c);
        const D3     n    = cross(b - a, c - a);
        const double area = length(n);
        if (area < 1e-9) return;
        near.push_back({a, b, c, n * (1.0 / area), vs});
    };
    for (const Tri& t : scratch) take(t, {0, 0, 0});
    if (around.moving) {
        size_t range = 0;
        const size_t n = around.ranges ? around.ranges->size() : 0;
        for (size_t i = 0; i < around.moving->size(); ++i) {
            while (range < n && i >= (*around.ranges)[range].end) ++range;
            take((*around.moving)[i], range < n ? load((*around.ranges)[range].v) : D3{0, 0, 0});
        }
    }

    // -- Move, bouncing ------------------------------------------------------------------------
    D3     p{0, 0, 0};
    double impact = 0, left = 1.0;
    // Slower than the weight makes it in a step or two, nothing comes back up: it lies still instead of trembling.
    const double weight = length(accel({0, 0, 0}, {0, 0, 0}));
    const double dead   = std::max(0.25, 2.5 * weight * dt);
    body.touching = false;
    D3 up{0, 0, 0};
    for (int bounces = 0; bounces < 6 && left > 1e-6 && !near.empty(); ++bounces) {
        // Something has moved into it, or it was put there: out by the shortest way.
        for (const Near& q : near) {
            const D3     off  = p - (closest_on_triangle(p, q.a, q.b, q.c) + q.vs * ((1.0 - left) * dt));
            const double dist = length(off);
            if (dist < shape.radius && dist > 1e-6) p = p + off * ((shape.radius - dist) / dist);
        }
        const D3  way = (v + dv * (0.5 * left)) * (left * dt);
        const Hit h   = sweep(near, p, way, shape.radius, left * dt, (1.0 - left) * dt);
        p = p + way * h.t;
        if (!h.any) break;
        // At the speed it has as it touches. With the whole step's pull in it already, every bounce would give
        // back a little that the ball never fell for, and small ones would never end.
        v     = v + dv * (left * h.t);
        left *= 1.0 - h.t;
        if (bounce(v, w, h, shape, dead, impact) && dot(dv, h.n) < 0) {
            // Lying on it: the surface bears what is left of the pull into it, and grips by as much.
            const D3 into = h.n * dot(dv, h.n);
            v  = v + into * left;
            dv = dv - into;
            bounce(v, w, h, shape, 1e9, impact);
        }
        if (dot(h.n, load(ride.up)) > 0.5) {
            body.touching = true;
            up = h.n;
        }
    }
    v = v + dv * left;
    if (near.empty()) p = d;
    if (body.touching) {
        // Rolling costs a little: the ball and the ground both give.
        const double speed = length(v), lost = shape.rolling * std::max(0.0, weight * dot(up, load(ride.up))) * dt;
        const double keep  = speed > lost ? 1.0 - lost / speed : 0.0;
        v = v * keep;
        w = w * keep;
    }
    // Down to the surface: it goes in, or if it is fast and nearly level bounces off, slower each time.
    if (water && !wet && p.z < sink + shape.radius && v.z < 0) {
        const double fast = std::hypot(v.x - water->flow[0], v.y - water->flow[1]);
        const double steepest = shape.skip > 0 ? double{shape.skip} : 0.314 / std::sqrt(shape.mass / (k_water * volume(shape)));
        body.splash = static_cast<float>(-v.z);
        if (fast > 4.0 && -v.z < fast * std::tan(std::min(1.0, steepest))) {
            const double keep = 0.82;
            v = {water->flow[0] + (v.x - water->flow[0]) * keep, water->flow[1] + (v.y - water->flow[1]) * keep, -v.z * 0.62 + 0.15};
            p.z = sink + shape.radius + 1e-4;
        }
    }
    if (wet) {
        w = w * std::exp(-3.0 * displaced / inertia * dt);
        // Rolled along by what it floats on.
        body.touching = body.touching && sink > 0;
    }
    body.wet = water ? static_cast<float>(under(sink - p.z, shape.radius)) : 0.0f;
    turn_by(body.turn, w, dt);
    body.impact = static_cast<float>(impact);

    // -- To the map ------------------------------------------------------------------------------
    body.y += p.y;
    if (carrier) {
        body.x   += p.x * (R / std::max(1.0, R - body.alt));
        body.alt += p.z;
    } else {
        // The step was along the tangent where it began. Round the axis, that is a turn and a change of radius,
        // and the local axes turn with it (which is the v²/r of a curved floor, exactly).
        const double r0 = R - body.alt, across = p.x, inward = r0 - p.z;
        const double r1 = std::max(1e-6, std::hypot(across, inward));
        const double turn = std::atan2(across, inward);
        const double c = std::cos(turn), s = std::sin(turn);
        body.x  += R * turn;
        body.alt = R - r1;
        v = {v.x * c + v.z * s, v.y, v.z * c - v.x * s};
        w = {w.x * c + w.z * s, w.y, w.z * c - w.x * s};
    }
    if (bounds.wrap > 0) body.x -= bounds.wrap * std::floor(body.x / bounds.wrap);
    if (bounds.habitat) {
        // The caps, and the light column: neither is in the collision world.
        const world::HullPush push = world::clamp_to_hull(body.y, body.alt, R, bounds.map_h, shape.radius);
        if (push.moved) {
            const D3     n{0.0, -push.n_y, -push.n_alt};
            double       at = 0;
            Hit          h;
            h.n = n;
            bounce(v, w, h, shape, dead, at);
            body.impact = std::max(body.impact, static_cast<float>(at));
        }
        const double from_apex = R + std::min(body.y, bounds.map_h - body.y);    // m in from the nearer apex
        const double clear     = around.column_radius + shape.radius;
        if (around.column_radius > 0 && from_apex > bounds.column_gap && R - body.alt < clear) {
            body.alt = R - clear;
            Hit    h;
            double at = 0;
            h.n = {0, 0, -1};
            bounce(v, w, h, shape, dead, at);
            body.impact = std::max(body.impact, static_cast<float>(at));
        }
    }
    body.v[0] = static_cast<float>(v.x);
    body.v[1] = static_cast<float>(v.y);
    body.v[2] = static_cast<float>(v.z);
    body.spin[0] = static_cast<float>(w.x);
    body.spin[1] = static_cast<float>(w.y);
    body.spin[2] = static_cast<float>(w.z);
}

} // namespace physics
