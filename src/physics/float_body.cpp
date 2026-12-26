#include "physics/float_body.h"

#include <algorithm>
#include <cmath>

#include "physics/contact.h"
#include "world/air.h"

namespace physics {

namespace {

double dot3(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3     to_v3(const double a[3]) { return {static_cast<float>(a[0]), static_cast<float>(a[1]), static_cast<float>(a[2])}; }

void normalize(double a[3])
{
    const double l = std::sqrt(dot3(a, a));
    if (l > 1e-12)
        for (int k = 0; k < 3; ++k) a[k] /= l;
}

// The surface under the soles: what the line from the eyes down the body meets within the legs' length, if it is
// near enough square to them to stand on. Its normal, toward the eyes.
bool under_feet(const FloatBody& body, const std::vector<Tri>& tris, float legs, double n[3])
{
    const V3 d = to_v3(body.u) * -1.0f;
    float    best = legs;
    bool     found = false;
    for (const Tri& t : tris) {
        const V3 a = load(t.a), e1 = load(t.b) - a, e2 = load(t.c) - a;
        const V3 p = cross(d, e2);
        const float det = dot(e1, p);
        if (std::fabs(det) < 1e-9f) continue;
        const V3    s = a * -1.0f;
        const float x = dot(s, p) / det;
        if (x < 0 || x > 1) continue;
        const V3    q = cross(s, e1);
        const float y = dot(d, q) / det, at = dot(e2, q) / det;
        if (y < 0 || x + y > 1 || at <= 0 || at >= best) continue;
        V3 m = cross(e1, e2);
        m = m * (1.0f / length(m));
        if (dot(m, d) > 0) m = m * -1.0f;
        best  = at;
        found = dot(m, d) < -0.6f;
        n[0] = m.x, n[1] = m.y, n[2] = m.z;
    }
    return found;
}

// Takes `into` m/s along the normal out of v's motion into the surface, and by the grip that gives what it slides with.
void hold(double v[3], const double n[3], double into, double friction)
{
    const double vn = dot3(v, n);
    double t[3];
    for (int k = 0; k < 3; ++k) t[k] = v[k] - n[k] * vn;
    const double slide = std::sqrt(dot3(t, t));
    const double keep  = slide > 1e-9 ? std::max(0.0, 1.0 - friction * into / slide) : 0.0;
    for (int k = 0; k < 3; ++k) v[k] = n[k] * (vn + into) + t[k] * keep;
}

} // namespace

void turn_float(FloatBody& b, double right, double up, double roll)
{
    // The body's right: up × forward (the frame is right-handed, and so are right, up, forward).
    const auto side = [&](double r[3]) {
        r[0] = b.u[1] * b.f[2] - b.u[2] * b.f[1];
        r[1] = b.u[2] * b.f[0] - b.u[0] * b.f[2];
        r[2] = b.u[0] * b.f[1] - b.u[1] * b.f[0];
    };
    double r[3];
    side(r);
    for (int k = 0; k < 3; ++k) b.f[k] = b.f[k] * std::cos(right) + r[k] * std::sin(right);
    for (int k = 0; k < 3; ++k) {
        const double f = b.f[k], u = b.u[k];
        b.f[k] = f * std::cos(up) + u * std::sin(up);
        b.u[k] = u * std::cos(up) - f * std::sin(up);
    }
    side(r);
    for (int k = 0; k < 3; ++k) b.u[k] = b.u[k] * std::cos(roll) + r[k] * std::sin(roll);
    normalize(b.f);
    const double lean = dot3(b.u, b.f);
    for (int k = 0; k < 3; ++k) b.u[k] -= b.f[k] * lean;
    normalize(b.u);
}

void step_float(FloatBody& b, const FloatParams& p, double spin, double air, const double swim[3],
                const StaticWorld& world, double dt, std::vector<Tri>& scratch)
{
    // The frame turns about z: outward from the axis by w²ρ, and Coriolis −2 w × v.
    const double a[3] = {spin * spin * b.p[0] + 2.0 * spin * b.v[1], spin * spin * b.p[1] - 2.0 * spin * b.v[0], 0.0};
    for (int k = 0; k < 3; ++k) b.v[k] += a[k] * dt;
    // Paddling: toward its speed the way they want, never slowing anything.
    const double want = std::sqrt(dot3(swim, swim));
    if (want > 1e-6) {
        const double along = dot3(b.v, swim) / want, more = std::clamp(want * p.swim_speed - along, 0.0, double{p.swim} * dt);
        for (int k = 0; k < 3; ++k) b.v[k] += swim[k] / want * more;
    }
    // The air's drag, as a walker's in the air (character.cpp).
    static const CharacterParams k_walker;
    const double thick = 9.81 / (double{k_walker.fall_speed} * k_walker.fall_speed) * air / world::Air::k_atmosphere;
    const double lost  = 1.0 / (1.0 + thick * std::sqrt(dot3(b.v, b.v)) * dt);
    for (double& c : b.v) c *= lost;

    const double speed = std::sqrt(dot3(b.v, b.v));
    scratch.clear();
    world.gather(b.p[0], b.p[1], b.p[2], static_cast<float>(speed * dt) + p.legs + 0.1f, scratch);
    b.touching = false;
    b.impact   = 0;

    double n[3];
    if (under_feet(b, scratch, p.legs, n)) {
        const double into = -dot3(b.v, n);
        if (into > 0) {
            hold(b.v, n, std::min(into, p.legs_take * dt), p.friction);
            b.touching = true;
        }
    }

    // On by less than the ball's radius at a time, and out of whatever it is in, the deepest first.
    const int steps = std::clamp(static_cast<int>(std::ceil(speed * dt / (0.5 * p.radius))), 1, 64);
    double    gone[3] = {0, 0, 0};
    for (int s = 0; s < steps; ++s) {
        for (int k = 0; k < 3; ++k) gone[k] += b.v[k] * dt / steps;
        for (int round = 0; round < 6; ++round) {
            const V3 at = to_v3(gone);
            Contact  deepest{{0, 0, 0}, 0};
            for (const Tri& t : scratch) {
                Contact c;
                if (capsule_triangle(at, at, p.radius, t, c) && c.depth > deepest.depth) deepest = c;
            }
            if (deepest.depth <= 1e-5f) break;
            const double m[3] = {deepest.normal.x, deepest.normal.y, deepest.normal.z};
            for (int k = 0; k < 3; ++k) gone[k] += m[k] * deepest.depth;
            b.touching = true;
            const double into = -dot3(b.v, m);
            if (into > 0) {
                const double was[3] = {b.v[0], b.v[1], b.v[2]};
                hold(b.v, m, into, p.friction);
                b.impact += static_cast<float>(std::hypot(was[0] - b.v[0], was[1] - b.v[1], was[2] - b.v[2]));
            }
        }
    }
    for (int k = 0; k < 3; ++k) b.p[k] += gone[k];
}

bool float_reach(const FloatBody& b, const FloatParams& p, const StaticWorld& world, std::vector<Tri>& scratch,
                 double out[3])
{
    scratch.clear();
    world.gather(b.p[0], b.p[1], b.p[2], p.legs + 0.1f, scratch);
    const V3 shoulder = to_v3(b.u) * -p.shoulders, look = to_v3(b.f);
    float    best = p.arm;
    bool     found = false;
    // The nearest of what the arms reach.
    for (const Tri& t : scratch) {
        const V3 a = load(t.a), e1 = load(t.b) - a, e2 = load(t.c) - a;
        if (length(cross(e1, e2)) < 1e-8f) continue;
        const V3    d    = shoulder - closest_on_triangle(shoulder, a, load(t.b), load(t.c));
        const float dist = length(d);
        if (dist >= best || dist < 1e-4f) continue;
        best  = dist;
        found = true;
        out[0] = d.x / dist, out[1] = d.y / dist, out[2] = d.z / dist;
    }
    // Or the legs, where they stand on something that leads better the way one looks.
    double n[3];
    if (under_feet(b, scratch, p.legs + 0.05f, n) && (!found || dot(to_v3(n), look) > dot(to_v3(out), look))) {
        std::copy(n, n + 3, out);
        found = true;
    }
    return found;
}

bool push_off(FloatBody& b, const FloatParams& p, const StaticWorld& world, std::vector<Tri>& scratch)
{
    double n[3];
    if (!float_reach(b, p, world, scratch, n)) return false;
    const double away = dot3(b.f, n);
    double d[3];
    for (int k = 0; k < 3; ++k) d[k] = b.f[k] - n[k] * away + n[k] * std::max(away, 0.35);
    normalize(d);
    const double into = dot3(b.v, n), was = std::sqrt(dot3(b.v, b.v));
    for (int k = 0; k < 3; ++k) b.v[k] += d[k] * p.push - n[k] * std::min(into, 0.0);
    const double now = std::sqrt(dot3(b.v, b.v)), most = std::max(was, double{p.push_most});
    if (now > most)
        for (double& c : b.v) c *= most / now;
    return true;
}

} // namespace physics
