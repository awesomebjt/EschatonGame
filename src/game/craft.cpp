#include "game/craft.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

#include "game/hubs.h"
#include "physics/rotating_frame.h"
#include "world/wrap.h"

namespace game {

namespace {

constexpr double k_pi = std::numbers::pi;

// The craft's day besides its routes, s.
// On its pad. The route off it is nearly the route onto it backwards, so a craft taking off meets the
// next coming in about halfway between: they pass 20 m apart (no more than their boxes need) with 56 s
// between, 48 m with 70. The pads' turns are a sixth of the cycle apart, so this is what leaves room.
constexpr double k_pad_dwell = 40.0;
constexpr double k_bay_least = 75.0;    // in its bay, at the least: the cycle's slack goes here
// Craft to a bay. A craft is away 471 s of its cycle (drop, out, pad, back, axis) and in its bay the
// rest, so k craft fit a bay only if the cycle is at most 471·k/(k − 1) s: four would need 27 or 28 turns
// and put eight on each pad, too close for one landing to clear the last taking off. Three, in 27 turns
// (628 s): each in its bay (docking and standing) 157 s of every 209, the pads taking one every 105 s,
// the hangar one every 35. (30 turns would space the hangar's more, but its even spread then falls on
// only three of the bays.)
constexpr int k_per_bay = 3;
// Its door on the pad, from landing and to take-off; in the bay from arriving and to the release.
constexpr double k_pad_door_open = 2.0, k_pad_door_shut = 8.0;
constexpr double k_bay_door_open = 3.0, k_bay_door_shut = 16.0;
constexpr double k_gate_time = 2.5, k_gate_shut = 22.0;        // the gate shuts this long before the release
constexpr double k_lift_at = 12.0, k_lift_time = 2.0;          // the harness lifts it off its doors
constexpr double k_leaves_at = 9.0, k_leaves_time = 8.0;       // which then open, done 1 s before the release
constexpr double k_leaves_shut_at = 4.0;                       // and shut after it
constexpr double k_beam_up_at = 3.0, k_beam_up_time = 12.0;    // the empty harness goes up to wait
// Docking, in the drum's frame. The beam waits this far in from holding a craft at rest, the clamps
// this far over the lugs of a craft sliding in under them, which passes the harness this far aside.
constexpr double k_beam_wait = -15.0, k_clamp_gap = 0.7, k_dock_aside = 8.0;
// Slow enough, aside and out from the axis, that riders are pushed across less than 0.13 g by the moves and
// by the drum's spin (its Coriolis, and its centrifugal force 8 m off the axis).
constexpr double k_aside_time = 10.0, k_out_time = 30.0, k_clamp_time = 2.0, k_hold_time = 2.0, k_lower_time = 16.0;
constexpr double k_dock = k_aside_time + k_out_time + k_aside_time + k_clamp_time + k_hold_time + k_lower_time;
// Attitude: the follower's stiffness (rad/s: critically damped, it settles in ~5/k s), its fastest turn
// and how fast that may change, and the blend onto the exact attitude where a leg ends; samples and steps.
constexpr double k_follow = 0.7, k_turn_rate = 0.45, k_turn_accel = 0.4, k_blend = 4.0;
constexpr double k_sample = 0.1, k_step = 0.02;
constexpr double k_lead    = 1.0;       // s: it turns toward where its course will want it this soon
constexpr double k_up_bias = 0.5;       // m/s² of the habitat's up in the craft's up, where little else pulls
constexpr double k_tilt = 55.0 * k_pi / 180.0;
// Coming back to the axis, the attitude it will dock in takes over from the one its flight asks for: all
// of it within this radius, none beyond the outer one (where the habitat's up is still worth following).
constexpr double k_axis_near = 30.0, k_axis_far = 150.0;

// -- small vectors ------------------------------------------------------------------------------
struct D3
{
    double x = 0, y = 0, z = 0;
};
D3     operator+(D3 a, D3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
D3     operator-(D3 a, D3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
D3     operator*(D3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
double dot(D3 a, D3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
D3     cross(D3 a, D3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double len(D3 a) { return std::sqrt(dot(a, a)); }
D3     unit(D3 a) { const double l = len(a); return l > 1e-12 ? a * (1.0 / l) : D3{0, 0, 1}; }
D3     load(const double* p) { return {p[0], p[1], p[2]}; }
void   store(D3 a, double* p) { p[0] = a.x; p[1] = a.y; p[2] = a.z; }
D3     rot_z(D3 a, double ang)
{
    const double c = std::cos(ang), s = std::sin(ang);
    return {c * a.x - s * a.y, s * a.x + c * a.y, a.z};
}

// -- quaternions (w, x, y, z) for the attitude, a proper rotation taking (x, y, z) to (fwd × up, fwd, up)
struct Q
{
    double w = 1, x = 0, y = 0, z = 0;
};
Q    mul(Q a, Q b)
{
    return {a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z, a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w};
}
Q    conj(Q a) { return {a.w, -a.x, -a.y, -a.z}; }
Q    normal(Q a)
{
    const double l = std::sqrt(a.w * a.w + a.x * a.x + a.y * a.y + a.z * a.z);
    return {a.w / l, a.x / l, a.y / l, a.z / l};
}
D3 rotate(Q q, D3 v)
{
    const Q r = mul(mul(q, {0, v.x, v.y, v.z}), conj(q));
    return {r.x, r.y, r.z};
}
Q from_axes(D3 c0, D3 c1, D3 c2)    // the columns of a proper rotation
{
    const double tr = c0.x + c1.y + c2.z;
    Q q;
    if (tr > 0) {
        const double s = std::sqrt(tr + 1.0) * 2.0;
        q = {0.25 * s, (c1.z - c2.y) / s, (c2.x - c0.z) / s, (c0.y - c1.x) / s};
    } else if (c0.x > c1.y && c0.x > c2.z) {
        const double s = std::sqrt(1.0 + c0.x - c1.y - c2.z) * 2.0;
        q = {(c1.z - c2.y) / s, 0.25 * s, (c1.x + c0.y) / s, (c2.x + c0.z) / s};
    } else if (c1.y > c2.z) {
        const double s = std::sqrt(1.0 + c1.y - c0.x - c2.z) * 2.0;
        q = {(c2.x - c0.z) / s, (c1.x + c0.y) / s, 0.25 * s, (c2.y + c1.z) / s};
    } else {
        const double s = std::sqrt(1.0 + c2.z - c0.x - c1.y) * 2.0;
        q = {(c0.y - c1.x) / s, (c2.x + c0.z) / s, (c2.y + c1.z) / s, 0.25 * s};
    }
    return normal(q);
}
Q from_view(D3 fwd, D3 up) { return from_axes(cross(fwd, up), fwd, up); }
D3 rotvec(Q q)      // the rotation q as axis × angle, the shorter way round
{
    if (q.w < 0) q = {-q.w, -q.x, -q.y, -q.z};
    const double s = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
    if (s < 1e-12) return {2 * q.x, 2 * q.y, 2 * q.z};
    const double a = 2.0 * std::atan2(s, q.w);
    return D3{q.x, q.y, q.z} * (a / s);
}
Q exp_rot(D3 r)
{
    const double a = len(r);
    if (a < 1e-12) return normal({1, 0.5 * r.x, 0.5 * r.y, 0.5 * r.z});
    const double s = std::sin(0.5 * a) / a;
    return {std::cos(0.5 * a), r.x * s, r.y * s, r.z * s};
}
Q slerp(Q a, Q b, double t)
{
    double d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    if (d < 0) { b = {-b.w, -b.x, -b.y, -b.z}; d = -d; }
    if (d > 0.9995)
        return normal({a.w + (b.w - a.w) * t, a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t});
    const double th = std::acos(d), s = std::sin(th);
    const double ka = std::sin((1 - t) * th) / s, kb = std::sin(t * th) / s;
    return {a.w * ka + b.w * kb, a.x * ka + b.x * kb, a.y * ka + b.y * kb, a.z * ka + b.z * kb};
}

// Smooth steps: s for doors and the like; q, with its rates, for anything a rider is carried in.
double smooth(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3.0 - 2.0 * x);
}
void quintic_step(double x, double& q, double& dq, double& ddq)
{
    if (x <= 0) { q = dq = ddq = 0; return; }
    if (x >= 1) { q = 1; dq = ddq = 0; return; }
    q   = x * x * x * (10.0 + x * (-15.0 + 6.0 * x));
    dq  = 30.0 * x * x * (1.0 - x) * (1.0 - x);
    ddq = 60.0 * x * (1.0 - x) * (1.0 - 2.0 * x);
}
// A move from a to b over [t0, t0 + d] at t: value, rate, its rate.
void move(double a, double b, double t0, double d, double t, double& v, double& dv, double& ddv)
{
    double q, dq, ddq;
    quintic_step((t - t0) / d, q, dq, ddq);
    v   = a + (b - a) * q;
    dv  = (b - a) * dq / d;
    ddv = (b - a) * ddq / (d * d);
}
// 0 → 1 over [t0, t0 + d], and back 1 → 0 over [t1, t1 + d].
double open_shut(double t, double t0, double d, double t1)
{
    return t < t1 ? smooth((t - t0) / d) : 1.0 - smooth((t - t1) / d);
}

void quintic_knots(const world::CraftKnot& k0, const world::CraftKnot& k1, double t, D3& p, D3& v, D3& a)
{
    const double h = k1.t - k0.t, u = std::clamp((t - k0.t) / h, 0.0, 1.0);
    const double u2 = u * u, u3 = u2 * u, u4 = u3 * u, u5 = u4 * u;
    const double b[6]  = {1 - 10 * u3 + 15 * u4 - 6 * u5, u - 6 * u3 + 8 * u4 - 3 * u5,
                          0.5 * u2 - 1.5 * u3 + 1.5 * u4 - 0.5 * u5, 0.5 * u3 - u4 + 0.5 * u5,
                          -4 * u3 + 7 * u4 - 3 * u5, 10 * u3 - 15 * u4 + 6 * u5};
    const double d[6]  = {-30 * u2 + 60 * u3 - 30 * u4, 1 - 18 * u2 + 32 * u3 - 15 * u4,
                          u - 4.5 * u2 + 6 * u3 - 2.5 * u4, 1.5 * u2 - 4 * u3 + 2.5 * u4,
                          -12 * u2 + 28 * u3 - 15 * u4, 30 * u2 - 60 * u3 + 30 * u4};
    const double dd[6] = {-60 * u + 180 * u2 - 120 * u3, -36 * u + 96 * u2 - 60 * u3, 1 - 9 * u + 18 * u2 - 10 * u3,
                          3 * u - 12 * u2 + 10 * u3, -24 * u + 84 * u2 - 60 * u3, 60 * u - 180 * u2 + 120 * u3};
    const D3 terms[6] = {load(k0.p), load(k0.v) * h, load(k0.a) * (h * h), load(k1.a) * (h * h), load(k1.v) * h,
                         load(k1.p)};
    p = v = a = {};
    for (int i = 0; i < 6; ++i) {
        p = p + terms[i] * b[i];
        v = v + terms[i] * (d[i] / h);
        a = a + terms[i] * (dd[i] / (h * h));
    }
}

// 12 triangles of a box given by its corners (bit 0 x, 1 y, 2 z), relative to `o`, with x scaled.
void emit_box(const D3 c[8], D3 o, double kx, std::vector<physics::Tri>& out)
{
    static const int k_faces[6][4] = {{0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 2, 3, 1}, {4, 5, 7, 6}};
    for (const auto& f : k_faces)
        for (const std::array<int, 3> tri : {std::array<int, 3>{f[0], f[1], f[2]}, std::array<int, 3>{f[0], f[2], f[3]}}) {
            physics::Tri t;
            float* dst[3] = {t.a, t.b, t.c};
            for (int k = 0; k < 3; ++k) {
                const D3 r = c[tri[k]] - o;
                dst[k][0] = static_cast<float>(r.x * kx);
                dst[k][1] = static_cast<float>(r.y);
                dst[k][2] = static_cast<float>(r.z);
            }
            out.push_back(t);
        }
}

void corners(const std::array<float, 6>& b, D3 out[8])
{
    for (int k = 0; k < 8; ++k)
        out[k] = {(k & 1) ? b[3] : b[0], (k & 2) ? b[4] : b[1], (k & 4) ? b[5] : b[2]};
}

// The door's box at its angle, in cabin metres.
void door_corners(const world::CraftShape& s, float door, D3 out[8])
{
    corners(s.door, out);
    const double th = s.open * door, c = std::cos(th), sn = std::sin(th);
    for (int k = 0; k < 8; ++k) {
        const double y = out[k].y - s.hinge[0], z = out[k].z - s.hinge[1];
        out[k].y = s.hinge[0] + y * c - z * sn;
        out[k].z = s.hinge[1] + y * sn + z * c;
    }
}

bool near_box(const D3 c[8], D3 o, double reach)
{
    D3 lo{1e30, 1e30, 1e30}, hi{-1e30, -1e30, -1e30};
    for (int k = 0; k < 8; ++k) {
        lo = {std::min(lo.x, c[k].x), std::min(lo.y, c[k].y), std::min(lo.z, c[k].z)};
        hi = {std::max(hi.x, c[k].x), std::max(hi.y, c[k].y), std::max(hi.z, c[k].z)};
    }
    return o.x > lo.x - reach && o.x < hi.x + reach && o.y > lo.y - reach && o.y < hi.y + reach && o.z > lo.z - reach
        && o.z < hi.z + reach;
}

} // namespace

// ---------------------------------------------------------------------------------------------------
void CabinWorld::gather(double ox, double oy, double oz, float half, std::vector<physics::Tri>& out) const
{
    const D3 o{ox, oy, oz};
    D3 c[8];
    for (const auto& b : m_shape.boxes) {
        corners(b, c);
        if (near_box(c, o, half)) emit_box(c, o, 1.0, out);
    }
    door_corners(m_shape, m_door, c);
    if (near_box(c, o, half)) emit_box(c, o, 1.0, out);
}

// ---------------------------------------------------------------------------------------------------
bool CraftSystem::create(const world::Manifest& m, const world::CraftShape& shape, const HubSystem& hubs)
{
    m_craft.clear();
    if (!m.hubs || !m.hubs->flights || m.hubs->hangar.bays <= 0 || m.pads.empty() || !hubs.enabled()) {
        std::fprintf(stderr, "craft: the manifest has no hangar, routes or pads; none fly (export_chunks.py --maglev)\n");
        return false;
    }
    const world::HubManifest& h = *m.hubs;
    m_hub = -1;
    for (size_t e = 0; e < h.ends.size(); ++e)
        if (h.ends[e].inward < 0 && h.ends[e].cargo) m_hub = static_cast<int>(e);
    if (m_hub < 0) return false;
    m_shape  = shape;
    m_routes = *h.flights;
    m_hangar = h.hangar;
    m_pads   = m.pads;
    m_inward = h.ends[static_cast<size_t>(m_hub)].inward;
    m_frame  = {m.radius, h.ends[static_cast<size_t>(m_hub)].apex_y, m_inward};
    m_drum   = hubs.map(m_hub);
    m_omega  = physics::RotatingFrame::for_radius(m.radius).omega;
    m_spin   = h.spin;
    m_rel    = m_spin - m_omega;
    m_turn   = 2.0 * k_pi / m_rel;
    m_drum_sign = -m_inward;
    m_pad_sign  = -1.0;
    if (std::fabs(m_shape.middle - 0.5 * m_hangar.lugs) > 0.01 || m_shape.length > m_hangar.craft[0] + 0.01) {
        std::fprintf(stderr, "craft: the model doesn't fit the hangar's; regenerate tools/craft.py and the manifest\n");
        return false;
    }

    // The drop's end for the first pad, as this engine works it out, in place of the route's first knot
    // (the same but for rounding), so the drop and the flight meet exactly.
    {
        const double rho0 = m_hangar.rest - m_routes.lift - m_shape.middle;
        const double phi  = m_routes.pad_phi + m_routes.release;
        const D3     c0{rho0 * std::cos(phi), rho0 * std::sin(phi), m_hangar.middle};
        const D3     wh{0, 0, m_inward * m_omega};
        const D3     u = cross(D3{0, 0, m_inward * m_spin}, c0);
        const double tau = m_routes.drop, th = -m_inward * m_omega * tau;
        const D3     c  = rot_z(c0 + u * tau, th);
        const D3     ru = rot_z(u, th);
        const D3     v  = ru - cross(wh, c);
        const D3     a  = cross(wh, ru) * -2.0 + cross(wh, cross(wh, c));
        world::CraftKnot& k = m_routes.out.front();
        store(c, k.p);
        store(v, k.v);
        store(a, k.a);
    }
    m_out       = m_routes.out.back().t;
    m_pad_dwell = k_pad_dwell;
    m_back      = m_routes.back.back().t;
    m_axis      = m_routes.axis.back().t;
    m_dock      = k_dock;
    const double busy = m_routes.drop + m_out + m_pad_dwell + m_back + m_axis + m_dock;
    // A whole number of turns between a bay's craft too, so every one of them finds it where the route
    // wants it (and then a share of the cycle is a whole number of the bays' sixths of a turn, which the
    // even spread below needs).
    m_cycle = std::ceil((busy + k_bay_least) / (k_per_bay * m_turn)) * k_per_bay * m_turn;
    m_bay   = m_cycle - busy;

    const world::HubFrame& f = m_frame;
    const int bays = m_hangar.bays;
    const int n    = bays * k_per_bay;
    // The releases, evenly spread: the hangar takes its craft in single file along the axis, so none may
    // follow another closely. A craft can only be released when its bay comes round to its route's angle
    // (the bay's hub angle runs α + inward·rel·t, so t ≡ inward·(φ − α)/rel, mod a turn), and bays and
    // pads lie on a grid of angles, so each place of the spread takes the bay that comes round to its pad's
    // route then. Pads go in turn. The bays then come out each k_per_bay-th of the cycle in turn.
    const int np = static_cast<int>(m_pads.size());
    std::vector<double> pad_turn(static_cast<size_t>(np));
    for (int q = 0; q < np; ++q) {
        const world::LandingPad& pad = m_pads[static_cast<size_t>(q)];
        const world::HubPoint    pp  = f.from_map(pad.x, pad.y, pad.alt);
        pad_turn[static_cast<size_t>(q)] = std::atan2(pp.y, pp.x) - m_routes.pad_phi;
    }
    auto release_at = [&](int bay, int q) {     // one release of bay `bay` to pad q, mod a turn
        const double phi   = m_routes.pad_phi + pad_turn[static_cast<size_t>(q)] + m_routes.release;
        const double alpha = m_inward * 2.0 * k_pi * bay / bays;
        return m_inward * (phi - alpha) / m_rel;
    };
    const double r0 = release_at(0, 0);
    std::vector<std::vector<double>> by_bay(static_cast<size_t>(bays));
    for (int i = 0; i < n; ++i) {
        Craft c;
        c.pad  = i % np;
        c.turn = pad_turn[static_cast<size_t>(c.pad)];
        const double want = r0 + m_cycle * i / n;
        // The bay whose angle is the route's at `want`: α ≡ φ − inward·rel·t.
        const double phi = m_routes.pad_phi + c.turn + m_routes.release;
        double b = m_inward * (phi - m_inward * m_rel * want) / (2.0 * k_pi) * bays;
        b -= bays * std::floor(b / bays);
        c.bay = static_cast<int>(std::lround(b)) % bays;
        if (std::fabs(b - std::round(b)) > 0.02) {
            std::fprintf(stderr, "craft: %d in a cycle of %.0f s don't fall where the bays come round (%.2f)\n", n,
                         m_cycle, b);
            return false;
        }
        c.release = want + std::remainder(release_at(c.bay, c.pad) - want, m_turn);
        by_bay[static_cast<size_t>(c.bay)].push_back(c.release);
        m_craft.push_back(std::move(c));
    }
    // Each bay's craft must wait for one another to clear it.
    for (int k = 0; k < bays; ++k) {
        std::vector<double>& r = by_bay[static_cast<size_t>(k)];
        std::sort(r.begin(), r.end());
        double least = r.empty() ? 0.0 : r.front() + m_cycle - r.back();
        for (size_t j = 1; j < r.size(); ++j) least = std::min(least, r[j] - r[j - 1]);
        if (static_cast<int>(r.size()) != k_per_bay || least < m_dock + m_bay) {
            std::fprintf(stderr, "craft: bay %d has %zu, %.0f s apart, %.0f s in it each\n", k, r.size(), least,
                         m_dock + m_bay);
            return false;
        }
    }
    // Consecutive arrivals dock in neighbouring bays (the spread puts them a turn and a half apart), so
    // a craft coming in moves aside away from the last one's bay, which is still moving out to it: the
    // other way the two pass 20.7 m apart, too near.
    {
        const Craft& a = m_craft[0];
        const Craft& b = m_craft[1 % m_craft.size()];
        const double t = b.release;
        CraftPose at, side, last;
        drum_locked(b.bay, t, m_shape.middle, 0, m_hangar.middle, 0, 0, 0, 0, at);
        drum_locked(b.bay, t, m_shape.middle, 1, m_hangar.middle, 0, 0, 0, 0, side);
        drum_locked(a.bay, t, m_hangar.rest, 0, m_hangar.middle, 0, 0, 0, 0, last);
        m_aside = dot(load(side.o) - load(at.o), load(last.o)) > 0 ? -k_dock_aside : k_dock_aside;
    }
    // The attitude, leg by leg. Out from the drop's end, turning with the drum as it fell; back from
    // the pad, standing.
    for (int k = 0; k < n; ++k) {
        Craft& c = m_craft[static_cast<size_t>(k)];
        const double t_out = c.release + m_routes.drop;
        CraftPose at;
        drum_locked(c.bay, t_out, 0, 0, m_hangar.middle, 0, 0, 0, 0, at);
        const D3 w0{0, 0, m_inward * m_rel};
        const Q  q0 = from_view(load(at.fwd), load(at.up));
        const double qa[4] = {q0.w, q0.x, q0.y, q0.z}, wa[3] = {w0.x, w0.y, w0.z};
        c.out = follow(k, 0, t_out, t_out + m_out, qa, wa);
        const double t_back = t_out + m_out + m_pad_dwell;
        D3 pend, vend, aend;
        quintic_knots(m_routes.out[m_routes.out.size() - 2], m_routes.out.back(), m_out, pend, vend, aend);
        const D3 pad_up = unit(D3{-pend.x, -pend.y, 0});
        const D3 pad_fwd{0, 0, -double(m_inward)};
        const Q  qp = from_view(rot_z(pad_fwd, 0), rot_z(pad_up, c.turn));
        const double qb[4] = {qp.w, qp.x, qp.y, qp.z}, wb[3] = {0, 0, 0};
        c.back = follow(k, 1, t_back, t_back + m_back + m_axis, qb, wb);
    }
    std::printf("craft: %zu, %d to a bay; a cycle of %.0f s (%d of the drum's turns); out %.0f s, back %.0f + %.0f s, "
                "%.0f s in a bay\n", m_craft.size(), k_per_bay, m_cycle, static_cast<int>(std::lround(m_cycle / m_turn)), m_out,
                m_back, m_axis, m_bay);
    return true;
}

double CraftSystem::bay_angle(int bay, double t) const
{
    return m_inward * 2.0 * k_pi * bay / m_hangar.bays + world::drum_angle(m_spin, m_omega, m_inward, t);
}

double CraftSystem::drum_x(int bay) const { return m_drum.wrap() * bay / m_hangar.bays; }

double CraftSystem::local(int craft, double t) const
{
    double u = std::fmod(t - m_craft[static_cast<size_t>(craft)].release, m_cycle);
    return u < 0 ? u + m_cycle : u;
}

double CraftSystem::leg(CraftPhase p) const
{
    switch (p) {
    case CraftPhase::Drop: return m_routes.drop;
    case CraftPhase::Out:  return m_out;
    case CraftPhase::Pad:  return m_pad_dwell;
    case CraftPhase::Back: return m_back;
    case CraftPhase::Axis: return m_axis;
    case CraftPhase::Dock: return m_dock;
    case CraftPhase::Bay:  return m_bay;
    }
    return 0;
}

CraftPhase CraftSystem::phase(int craft, double t, double* left) const
{
    double u = local(craft, t);
    const double legs[7] = {m_routes.drop, m_out, m_pad_dwell, m_back, m_axis, m_dock, m_bay};
    static const CraftPhase k_phase[7] = {CraftPhase::Drop, CraftPhase::Out,  CraftPhase::Pad, CraftPhase::Back,
                                          CraftPhase::Axis, CraftPhase::Dock, CraftPhase::Bay};
    for (int k = 0; k < 7; ++k) {
        if (u < legs[k] || k == 6) {
            if (left) *left = legs[k] - u;
            return k_phase[k];
        }
        u -= legs[k];
    }
    return CraftPhase::Bay;
}

void CraftSystem::drum_locked(int bay, double t, double rho_feet, double across, double z, double drho,
                              double dacross, double ddrho, double ddacross, CraftPose& out) const
{
    const double phi = bay_angle(bay, t);
    const D3 er{std::cos(phi), std::sin(phi), 0};
    const D3 et = D3{-std::sin(phi), std::cos(phi), 0} * double(m_inward);    // the drum's map's +x there
    const D3 W{0, 0, m_inward * m_rel};
    const D3 o  = er * rho_feet + et * across + D3{0, 0, z};
    const D3 vd = er * drho + et * dacross;
    const D3 ad = er * ddrho + et * ddacross;
    const D3 up = er * -1.0, fwd{0, 0, -1};
    store(o, out.o);
    store(up, out.up);
    store(fwd, out.fwd);
    store(cross(up, fwd), out.right);
    store(vd + cross(W, o), out.v);
    store(ad + cross(W, vd) * 2.0 + cross(W, cross(W, o)), out.a);
    store(W, out.w);
    store(D3{}, out.dw);
}

void CraftSystem::route_at(const std::vector<world::CraftKnot>& route, double turn, double t, double p[3],
                           double v[3], double a[3]) const
{
    size_t i = 0;
    while (i + 2 < route.size() && t > route[i + 1].t) ++i;
    D3 P, V, A;
    quintic_knots(route[i], route[i + 1], t, P, V, A);
    store(rot_z(P, turn), p);
    store(rot_z(V, turn), v);
    store(rot_z(A, turn), a);
}

void CraftSystem::attitude_at(const Track& track, double t, CraftPose& out) const
{
    const std::vector<Sample>& s = track.s;
    const double x = std::clamp(t / track.step, 0.0, static_cast<double>(s.size() - 1));
    const size_t i = std::min(static_cast<size_t>(x), s.size() - 1), j = std::min(i + 1, s.size() - 1);
    const double f = x - static_cast<double>(i);
    const Q q = slerp({s[i].q[0], s[i].q[1], s[i].q[2], s[i].q[3]}, {s[j].q[0], s[j].q[1], s[j].q[2], s[j].q[3]}, f);
    const D3 c0 = rotate(q, {1, 0, 0}), fwd = rotate(q, {0, 1, 0}), up = rotate(q, {0, 0, 1});
    store(c0 * -1.0, out.right);
    store(fwd, out.fwd);
    store(up, out.up);
    for (int k = 0; k < 3; ++k) {
        out.w[k]  = s[i].w[k] + (s[j].w[k] - s[i].w[k]) * f;
        out.dw[k] = s[i].dw[k] + (s[j].dw[k] - s[i].dw[k]) * f;
    }
}

void CraftSystem::from_middle(const double p[3], const double v[3], const double a[3], CraftPose& out) const
{
    const double m = m_shape.middle;
    const D3 up = load(out.up), w = load(out.w), dw = load(out.dw);
    store(load(p) - up * m, out.o);
    store(load(v) - cross(w, up) * m, out.v);
    store(load(a) - (cross(dw, up) + cross(w, cross(w, up))) * m, out.a);
}

void CraftSystem::target(int craft, int leg, double t, const double p[3], const double v[3], const double a[3],
                         double fwd[3], double up[3]) const
{
    const Craft& c = m_craft[static_cast<size_t>(craft)];
    if (leg == 2) {     // along the axis: as it will stand in its bay
        CraftPose at;
        drum_locked(c.bay, t, 0, 0, m_hangar.middle, 0, 0, 0, 0, at);
        std::copy(at.fwd, at.fwd + 3, fwd);
        std::copy(at.up, at.up + 3, up);
        return;
    }
    const D3 P = load(p), V = load(v), A = load(a), wh{0, 0, m_inward * m_omega};
    // Near the axis, coming back: toward the attitude it will dock in (below), by its distance from it.
    const double near = leg == 1 ? smooth((k_axis_far - std::hypot(P.x, P.y)) / (k_axis_far - k_axis_near)) : 0.0;
    if (near >= 1.0) {
        target(craft, 2, t, p, v, a, fwd, up);
        return;
    }
    const D3 sf = A + cross(wh, V) * 2.0 + cross(wh, cross(wh, P));
    const double rho = std::hypot(P.x, P.y);
    const D3 h = rho > 1e-6 ? D3{-P.x / rho, -P.y / rho, 0} : D3{0, 0, 1};
    D3 u = unit(sf + h * k_up_bias);
    // Within k_tilt of the habitat's up where the craft pushes its riders hard, as the routes are planned
    // (a third of a g); where it hardly does, beside the axis, wherever that push is.
    const double g     = std::sqrt(dot(sf, sf));
    const double hold  = smooth((g - 0.2 * 9.81) / (0.13 * 9.81));
    const double limit = k_tilt + (k_pi - k_tilt) * (1.0 - hold);
    const double tilt  = std::acos(std::clamp(dot(u, h), -1.0, 1.0));
    if (tilt > limit) {
        const D3 side = unit(u - h * dot(u, h));
        u = h * std::cos(limit) + side * std::sin(limit);
    }
    // The nose: its way, and toward the pads out, toward the hub back (a little aside, so that the turn
    // off the pad goes one way and not by chance).
    D3 hint{0, 0, leg == 0 ? 1.0 : -1.0};
    if (leg == 1) hint = hint + rot_z(D3{0, 1, 0}, m_routes.pad_phi + c.turn) * 0.1;
    D3 f = V + hint * 10.0;
    f = f - u * dot(f, u);
    if (len(f) < 1e-3) f = hint - u * dot(hint, u);
    f = unit(f);
    if (near > 0.0) {
        double df[3], du[3];
        target(craft, 2, t, p, v, a, df, du);
        const Q q = slerp(from_view(f, u), from_view(load(df), load(du)), near);
        f = rotate(q, {0, 1, 0});
        u = rotate(q, {0, 0, 1});
    }
    store(f, fwd);
    store(u, up);
}

CraftSystem::Track CraftSystem::follow(int craft, int leg, double t0, double t1, const double q0[4],
                                       const double w0[3]) const
{
    const Craft& c = m_craft[static_cast<size_t>(craft)];
    // The target at absolute time t, and where on the routes that is.
    auto aim = [&](double t, int& which) {
        double p[3], v[3], a[3], fwd[3], up[3];
        double r = t - t0;
        which = leg;
        if (leg == 0) {
            route_at(m_routes.out, c.turn, r, p, v, a);
        } else if (r < m_back) {
            route_at(m_routes.back, c.turn, r, p, v, a);
        } else {
            which = 2;
            route_at(m_routes.axis, c.turn, r - m_back, p, v, a);
        }
        target(craft, which, t, p, v, a, fwd, up);
        return from_view(load(fwd), load(up));
    };
    // The exact attitude it must end in: on the pad, or in its bay.
    CraftPose end;
    if (leg == 0) {
        double p[3], v[3], a[3];
        route_at(m_routes.out, c.turn, m_out, p, v, a);
        store(unit(D3{-p[0], -p[1], 0}), end.up);
        store(D3{0, 0, -double(m_inward)}, end.fwd);
    } else {
        drum_locked(c.bay, t1, 0, 0, m_hangar.middle, 0, 0, 0, 0, end);
    }
    const Q q_end = from_view(load(end.fwd), load(end.up));
    const D3 w_end = leg == 0 ? D3{} : D3{0, 0, m_inward * m_rel};
    // What it blends onto at time t: standing on the pad, or turning with the drum as it will in its bay.
    auto exact = [&](double t) {
        if (leg == 0) return q_end;
        CraftPose e;
        drum_locked(c.bay, t, 0, 0, m_hangar.middle, 0, 0, 0, 0, e);
        return from_view(load(e.fwd), load(e.up));
    };

    Track track;
    std::vector<Sample>& out = track.s;
    Q  q = normal({q0[0], q0[1], q0[2], q0[3]});
    D3 w = load(w0);
    int which = leg;
    Q  prev = aim(std::min(t0 + k_lead, t1), which);
    // Whole samples over the leg, so that the last is at its end exactly; whole steps to a sample.
    const int    n    = std::max(1, static_cast<int>(std::ceil((t1 - t0) / k_sample)));
    const double each = (t1 - t0) / n;
    const int    per  = std::max(1, static_cast<int>(std::lround(each / k_step)));
    const double step = each / per;
    track.step = each;
    D3 dw{};
    for (int s = 0; s <= n; ++s) {
        const double t = t0 + s * each;
        // What is drawn: the follower, blended onto the exact attitude for the last k_blend s.
        const double b = smooth((t - (t1 - k_blend)) / k_blend);
        const Q  qs = slerp(q, exact(t), b);
        const D3 ws = w * (1 - b) + w_end * b;
        Sample sm{{qs.w, qs.x, qs.y, qs.z}, {ws.x, ws.y, ws.z}, {dw.x * (1 - b), dw.y * (1 - b), dw.z * (1 - b)}};
        out.push_back(sm);
        for (int k = 0; k < per && s < n; ++k) {
            const double tt = t + k * step;
            const Q  next = aim(std::min(tt + step + k_lead, t1), which);
            const D3 w_aim = rotvec(mul(next, conj(prev))) * (1.0 / step);   // the target's own turn
            prev = next;
            const D3 err = rotvec(mul(next, conj(q)));
            // As a craft can turn: its spin changing no faster than k_turn_accel, never past k_turn_rate.
            // What is kept is the change it made, so that the riders feel what it does.
            D3 want = err * (k_follow * k_follow) + (w_aim - w) * (2.0 * k_follow);
            if (len(want) > k_turn_accel) want = want * (k_turn_accel / len(want));
            D3 next_w = w + want * step;
            if (len(next_w) > k_turn_rate) next_w = next_w * (k_turn_rate / len(next_w));
            dw = (next_w - w) * (1.0 / step);
            w  = next_w;
            q = normal(mul(exp_rot(w * step), q));
        }
    }
    return track;
}

CraftPose CraftSystem::pose(int craft, double t) const
{
    const Craft& c = m_craft[static_cast<size_t>(craft)];
    CraftPose out;
    double left = 0;
    out.phase = phase(craft, t, &left);
    const double tau = local(craft, t);
    double p[3], v[3], a[3];
    switch (out.phase) {
    case CraftPhase::Drop: {
        // Let go, it goes straight on as seen from outside, turning as it was; the habitat turns on.
        const double t_r  = t - tau;
        const double phi  = bay_angle(c.bay, t_r);
        const double rho0 = m_hangar.rest - m_routes.lift - m_shape.middle;
        const D3 c0{rho0 * std::cos(phi), rho0 * std::sin(phi), m_hangar.middle};
        const D3 wh{0, 0, m_inward * m_omega};
        const D3 u = cross(D3{0, 0, m_inward * m_spin}, c0);
        const double th = -m_inward * m_omega * tau;
        const D3 cm = rot_z(c0 + u * tau, th), ru = rot_z(u, th);
        drum_locked(c.bay, t, 0, 0, m_hangar.middle, 0, 0, 0, 0, out);   // its axes, turning with the drum still
        store(cm, p);
        store(ru - cross(wh, cm), v);
        store(cross(wh, ru) * -2.0 + cross(wh, cross(wh, cm)), a);
        from_middle(p, v, a, out);
        break;
    }
    case CraftPhase::Out:
        route_at(m_routes.out, c.turn, tau - m_routes.drop, p, v, a);
        attitude_at(c.out, tau - m_routes.drop, out);
        from_middle(p, v, a, out);
        break;
    case CraftPhase::Pad: {
        route_at(m_routes.out, c.turn, m_out, p, v, a);
        const D3 up = unit(D3{-p[0], -p[1], 0}), fwd{0, 0, -double(m_inward)};
        store(up, out.up);
        store(fwd, out.fwd);
        store(cross(up, fwd), out.right);
        const double z[3] = {0, 0, 0};
        from_middle(p, z, z, out);
        out.landed = true;
        const double u = m_pad_dwell - left;
        out.door = static_cast<float>(open_shut(u, k_pad_door_open, m_shape.door_time,
                                                m_pad_dwell - k_pad_door_shut - m_shape.door_time));
        break;
    }
    case CraftPhase::Back:
    case CraftPhase::Axis: {
        const double r = tau - m_routes.drop - m_out - m_pad_dwell;
        if (out.phase == CraftPhase::Back) route_at(m_routes.back, c.turn, r, p, v, a);
        else route_at(m_routes.axis, c.turn, r - m_back, p, v, a);
        attitude_at(c.back, r, out);
        from_middle(p, v, a, out);
        break;
    }
    case CraftPhase::Dock: {
        // Beside its bay's harness, out to under it, across under it, and lowered with it onto its doors.
        const double u = m_dock - left, m = m_shape.middle;
        const double rho_w = m_hangar.rest - m + k_beam_wait + k_clamp_gap;   // its middle, under the clamps
        double rho = m, q = 0, dq = 0, ddq = 0, dr = 0, ddr = 0;
        double t1 = k_aside_time, t2 = t1 + k_out_time, t3 = t2 + k_aside_time;
        double t4 = t3 + k_clamp_time + k_hold_time;
        if (u < t1) {
            move(0, m_aside, 0, k_aside_time, u, q, dq, ddq);
        } else if (u < t2) {
            q = m_aside;
            move(m, rho_w + m, t1, k_out_time, u, rho, dr, ddr);
        } else if (u < t3) {
            rho = rho_w + m;
            move(m_aside, 0, t2, k_aside_time, u, q, dq, ddq);
        } else if (u < t4) {
            rho = rho_w + m;
        } else {
            move(rho_w + m, m_hangar.rest, t4, k_lower_time, u, rho, dr, ddr);
        }
        drum_locked(c.bay, t, rho, q, m_hangar.middle, dr, dq, ddr, ddq, out);
        break;
    }
    case CraftPhase::Bay: {
        // On its doors; lifted off them by the harness before they open.
        const double r = left;
        double rho, dr, ddr;
        move(m_hangar.rest, m_hangar.rest - m_routes.lift, m_bay - k_lift_at, k_lift_time, m_bay - r, rho, dr, ddr);
        drum_locked(c.bay, t, rho, 0, m_hangar.middle, dr, 0, ddr, 0, out);
        out.docked = true;
        const double u = m_bay - r;
        out.door = static_cast<float>(open_shut(u, k_bay_door_open, m_shape.door_time,
                                                m_bay - k_bay_door_shut - m_shape.door_time));
        break;
    }
    }
    return out;
}

float CraftSystem::fans(int craft, double t) const
{
    constexpr double k_spool = 4.0;   // s for the fans to wind up or down
    double left = 0;
    const CraftPhase ph  = phase(craft, t, &left);
    const double     len = leg(ph), u = len - left;
    switch (ph) {
    case CraftPhase::Bay:  return 0.0f;
    case CraftPhase::Drop: return static_cast<float>(smooth(u / len));
    case CraftPhase::Pad:  return static_cast<float>(std::max(1.0 - smooth(u / k_spool), smooth((k_spool - left) / k_spool)));
    case CraftPhase::Dock: {
        // Flown aside and out under its harness, then held by it: the clamps close here.
        const double clamped = k_aside_time + k_out_time + k_aside_time;
        return static_cast<float>(1.0 - smooth((u - clamped) / k_spool));
    }
    default: return 1.0f;
    }
}

world::HubPoint CraftSystem::trap_point(int bay, double t) const
{
    const double phi = bay_angle(bay, t), z = 0.5 * (m_hangar.trap_z[0] + m_hangar.trap_z[1]);
    return {m_hangar.rest * std::cos(phi), m_hangar.rest * std::sin(phi), z};
}

world::HubPoint CraftSystem::gate_point(int bay, double t) const
{
    const double phi = bay_angle(bay, t), rho = m_drum.floor_radius - 0.5 * m_hangar.gate_h;
    return {rho * std::cos(phi), rho * std::sin(phi), m_hangar.gate_z};
}

int CraftSystem::in_bay(int bay, double t) const
{
    // Until its harness is up and its doors shut the last to leave has the bay; then the next, once it
    // starts to come in; between, the last still (its harness waiting, its doors shut).
    const double gone = std::max(k_beam_up_at + k_beam_up_time, k_leaves_shut_at + k_leaves_time);
    int last = -1, coming = -1;
    double least = 1e18;
    for (int c = 0; c < static_cast<int>(m_craft.size()); ++c) {
        if (m_craft[static_cast<size_t>(c)].bay != bay) continue;
        const double tau = local(c, t);
        if (tau < least) least = tau, last = c;
        const CraftPhase ph = phase(c, t);
        if (ph == CraftPhase::Dock || ph == CraftPhase::Bay) coming = c;
    }
    return least < gone || coming < 0 ? last : coming;
}

BayState CraftSystem::bay(int bay, double t) const
{
    BayState s;
    double left = 0;
    const int craft = in_bay(bay, t);
    const CraftPhase ph = phase(craft, t, &left);
    const double tau = local(craft, t);
    // The trap door: open through the release, shut soon after; opening again before the next.
    if (ph == CraftPhase::Bay) {
        const double r = left;
        s.leaves = static_cast<float>(smooth((k_leaves_at - r) / k_leaves_time));
        const double u = m_bay - r;
        const double gate_at = k_bay_door_open + m_shape.door_time + 1.0;
        s.gate = static_cast<float>(open_shut(u, gate_at, k_gate_time, m_bay - k_gate_shut));
        double b, db, ddb;
        move(0, -m_routes.lift, m_bay - k_lift_at, k_lift_time, u, b, db, ddb);
        s.beam = static_cast<float>(b);
    } else {
        s.leaves = static_cast<float>(1.0 - smooth((tau - k_leaves_shut_at) / k_leaves_time));
        double b, db, ddb;
        move(-m_routes.lift, k_beam_wait, k_beam_up_at, k_beam_up_time, tau, b, db, ddb);
        if (ph == CraftPhase::Dock) {
            const double u = m_dock - left;
            const double t3 = 2 * k_aside_time + k_out_time, t4 = t3 + k_clamp_time + k_hold_time;
            if (u >= t4) move(k_beam_wait + k_clamp_gap, 0, t4, k_lower_time, u, b, db, ddb);
            else move(k_beam_wait, k_beam_wait + k_clamp_gap, t3, k_clamp_time, u, b, db, ddb);
        }
        s.beam = static_cast<float>(b);
    }
    return s;
}

// ---------------------------------------------------------------------------------------------------
world::HubPoint CraftSystem::to_hub(const CraftPose& p, const double c[3])
{
    const D3 q = load(p.o) + load(p.right) * c[0] + load(p.fwd) * c[1] + load(p.up) * c[2];
    return {q.x, q.y, q.z};
}

void CraftSystem::dir_to_hub(const CraftPose& p, const double d[3], double out[3])
{
    store(load(p.right) * d[0] + load(p.fwd) * d[1] + load(p.up) * d[2], out);
}

void CraftSystem::velocity_at(const CraftPose& p, const double c[3], const float v[3], double out[3])
{
    const world::HubPoint q = to_hub(p, c);
    const D3 r = D3{q.x, q.y, q.z} - load(p.o);
    const double rel[3] = {v[0], v[1], v[2]};
    double d[3];
    dir_to_hub(p, rel, d);
    store(load(p.v) + cross(load(p.w), r) + load(d), out);
}

void CraftSystem::rider_to_map(const CraftPlace& r, double t, double& x, double& y, double& alt) const
{
    const double c[3] = {r.x, r.y, r.z};
    m_frame.to_map(to_hub(pose(r.craft, t), c), x, y, alt);
}

void CraftSystem::rider_velocity_to_map(const CraftPlace& r, const float v[3], double t, float out[3]) const
{
    const CraftPose p = pose(r.craft, t);
    const double c[3] = {r.x, r.y, r.z};
    double vh[3], x, y, alt, l[3];
    velocity_at(p, c, v, vh);
    m_frame.to_map(to_hub(p, c), x, y, alt);
    m_frame.dir_to_local({vh[0], vh[1], vh[2]}, x, l);
    for (int k = 0; k < 3; ++k) out[k] = static_cast<float>(l[k]);
}

physics::Carrier CraftSystem::carrier(int craft, const double c[3], double t) const
{
    const CraftPose p = pose(craft, t);
    const world::HubPoint q = to_hub(p, c);
    const D3 P{q.x, q.y, q.z}, r = P - load(p.o), w = load(p.w), dw = load(p.dw);
    const D3 wh{0, 0, m_inward * m_omega};
    const D3 v  = load(p.v) + cross(w, r);
    const D3 a  = load(p.a) + cross(dw, r) + cross(w, cross(w, r));
    const D3 sf = a + cross(wh, v) * 2.0 + cross(wh, cross(wh, P));
    const D3 W  = w + wh;                       // its spin, seen from outside
    const D3 R = load(p.right), F = load(p.fwd), U = load(p.up);
    physics::Carrier out;
    out.a[0] = static_cast<float>(dot(sf, R));
    out.a[1] = static_cast<float>(dot(sf, F));
    out.a[2] = static_cast<float>(dot(sf, U));
    // The cabin's axes are a mirror, in which a cross product comes out turned round.
    out.w[0] = static_cast<float>(-dot(W, R));
    out.w[1] = static_cast<float>(-dot(W, F));
    out.w[2] = static_cast<float>(-dot(W, U));
    out.inside = true;
    return out;
}

bool CraftSystem::holds(const double c[3], double slack) const
{
    const auto& b = m_shape.cabin;
    return c[0] > b[0] - slack && c[0] < b[3] + slack && c[1] > b[1] - slack && c[1] < b[4] + slack
        && c[2] > b[2] - slack && c[2] < b[5] + slack;
}

void CraftSystem::cabin_to_drum(int craft, const double c[3], double& x, double& y, double& alt) const
{
    const CraftPose p = pose(craft, clock);
    const double rho = -dot(load(p.o), load(p.up));     // its feet's radius: up points at the axis
    x   = drum_x(bay_of(craft)) + m_drum_sign * c[0];
    x  -= m_drum.wrap() * std::floor(x / m_drum.wrap());
    y   = m_inward * m_hangar.middle + m_drum_sign * c[1];
    alt = m_drum.floor_radius - rho + c[2];
}

void CraftSystem::drum_to_cabin(int craft, double x, double y, double alt, double c[3]) const
{
    const CraftPose p = pose(craft, clock);
    const double rho = -dot(load(p.o), load(p.up));
    double dx = x - drum_x(bay_of(craft));
    dx -= m_drum.wrap() * std::round(dx / m_drum.wrap());
    c[0] = dx * m_drum_sign;
    c[1] = (y - m_inward * m_hangar.middle) * m_drum_sign;
    c[2] = alt - (m_drum.floor_radius - rho);
}

void CraftSystem::cabin_to_map(int craft, const double c[3], double& x, double& y, double& alt) const
{
    const world::LandingPad& pad = m_pads[static_cast<size_t>(m_craft[static_cast<size_t>(craft)].pad)];
    const double k = m_frame.radius / std::max(1.0, m_frame.radius - pad.alt);
    x   = world::wrap_x(pad.x + m_pad_sign * c[0] * k);
    y   = pad.y + m_pad_sign * c[1];
    alt = pad.alt + c[2];
}

void CraftSystem::map_to_cabin(int craft, double x, double y, double alt, double c[3]) const
{
    const world::LandingPad& pad = m_pads[static_cast<size_t>(m_craft[static_cast<size_t>(craft)].pad)];
    const double k = std::max(1.0, m_frame.radius - pad.alt) / m_frame.radius;
    c[0] = world::wrap_dx(x - pad.x) * k * m_pad_sign;
    c[1] = (y - pad.y) * m_pad_sign;
    c[2] = alt - pad.alt;
}

void CraftSystem::gather_drum(double x, double y, double alt, float reach, double t,
                              std::vector<physics::Tri>& out) const
{
    const double W = m_drum.wrap(), kx = std::max(1.0, m_drum.floor_radius - alt) / m_drum.floor_radius;
    const double half = m_hangar.trap_half, g = 0.5 * m_hangar.gate_w;
    const double y0 = std::min(m_inward * m_hangar.trap_z[0], m_inward * m_hangar.trap_z[1]);
    const double y1 = std::max(m_inward * m_hangar.trap_z[0], m_inward * m_hangar.trap_z[1]);
    const double gy = m_inward * m_hangar.gate_z, gt = m_hangar.gate_leaf;
    const double l0 = m_drum.floor_radius - m_hangar.leaf[1], l1 = m_drum.floor_radius - m_hangar.leaf[0];
    for (int k = 0; k < m_hangar.bays; ++k) {
        double dx = drum_x(k) - x;
        dx -= W * std::round(dx / W);
        if (std::fabs(dx) > half + m_hangar.leaf_slide + reach + 1.0) continue;
        if (y < std::min(y0, gy) - reach - 1.0 || y > std::max(y1, gy) + reach + 1.0) continue;
        const double xk = x + dx;               // the bay's middle line, by the walker
        const BayState s = bay(k, t);
        const D3 o{x, y, alt};
        D3 c[8];
        auto box = [&](double ax, double bx, double ay, double by, double az, double bz) {
            for (int i = 0; i < 8; ++i)
                c[i] = {(i & 1) ? bx : ax, (i & 2) ? by : ay, (i & 4) ? bz : az};
            if (near_box(c, o, reach)) emit_box(c, o, kx, out);
        };
        const double slide = m_hangar.leaf_slide * s.leaves;
        if (s.leaves < 0.999) {
            box(xk + slide, xk + half + slide, y0, y1, l0, l1);
            box(xk - half - slide, xk - slide, y0, y1, l0, l1);
        }
        const double gs = g * s.gate;
        box(xk + gs, xk + g + gs, gy - gt, gy + gt, 0.0, m_hangar.gate_h);
        box(xk - g - gs, xk - gs, gy - gt, gy + gt, 0.0, m_hangar.gate_h);
        // Its craft, if one stands there.
        const CraftPose p = pose(in_bay(k, t), t);
        if (!p.docked) continue;
        const double rho = -dot(load(p.o), load(p.up));
        const D3 base{xk, m_inward * m_hangar.middle, m_drum.floor_radius - rho};
        auto place = [&](D3 q) { return D3{base.x + m_drum_sign * q.x, base.y + m_drum_sign * q.y, base.z + q.z}; };
        for (const auto& b : m_shape.hull) {
            corners(b, c);
            for (auto& q : c) q = place(q);
            if (near_box(c, o, reach)) emit_box(c, o, kx, out);
        }
        door_corners(m_shape, p.door, c);
        for (auto& q : c) q = place(q);
        if (near_box(c, o, reach)) emit_box(c, o, kx, out);
    }
}

std::optional<CraftPlace> CraftSystem::board_drum(double x, double y, double alt, double t) const
{
    for (int k = 0; k < static_cast<int>(m_craft.size()); ++k) {
        if (!pose(k, t).docked) continue;
        double c[3];
        drum_to_cabin(k, x, y, alt, c);
        if (holds(c)) return CraftPlace{k, c[0], c[1], c[2]};
    }
    return std::nullopt;
}

void CraftSystem::gather_map(double x, double y, double alt, float reach, double t, std::vector<physics::Tri>& out) const
{
    for (int k = 0; k < static_cast<int>(m_craft.size()); ++k) {
        const world::LandingPad& pad = m_pads[static_cast<size_t>(m_craft[static_cast<size_t>(k)].pad)];
        const double lim = 0.5 * std::hypot(m_shape.length, m_shape.span) + 2.0 + reach;
        if (std::fabs(world::wrap_dx(x - pad.x)) > lim || std::fabs(y - pad.y) > lim || std::fabs(alt - pad.alt) > 8 + reach)
            continue;
        const CraftPose p = pose(k, t);
        if (!p.landed) continue;
        double oc[3];
        map_to_cabin(k, x, y, alt, oc);
        const D3 o{oc[0], oc[1], oc[2]};
        // In cabin metres about the walker, then turned onto the map's axes (both of the cabin's are
        // the map's reversed there).
        D3 c[8];
        auto emit = [&](D3* q) {
            if (!near_box(q, o, reach)) return;
            const size_t from = out.size();
            emit_box(q, o, 1.0, out);
            for (size_t i = from; i < out.size(); ++i)
                for (float* v : {out[i].a, out[i].b, out[i].c}) {
                    v[0] *= static_cast<float>(m_pad_sign);
                    v[1] *= static_cast<float>(m_pad_sign);
                }
        };
        for (const auto& b : m_shape.hull) {
            corners(b, c);
            emit(c);
        }
        door_corners(m_shape, p.door, c);
        emit(c);
    }
}

std::optional<CraftPlace> CraftSystem::board_map(double x, double y, double alt, double t) const
{
    for (int k = 0; k < static_cast<int>(m_craft.size()); ++k) {
        double c[3];
        map_to_cabin(k, x, y, alt, c);
        if (!holds(c) || !pose(k, t).landed) continue;
        return CraftPlace{k, c[0], c[1], c[2]};
    }
    return std::nullopt;
}

void CraftSystem::view_axes(int craft, float yaw, float pitch, double map_x, double t, double forward[3],
                            double up[3]) const
{
    // As main.cpp's view on the map: the look, and the up tilted with it so that the two stay square.
    const CraftPose p = pose(craft, t);
    const double sp = std::sin(pitch), cp = std::cos(pitch), sy = std::sin(yaw), cy = std::cos(yaw);
    const double d[3] = {sy * cp, cy * cp, sp}, u[3] = {-sp * sy, -sp * cy, cp};
    double dh[3], uh[3];
    dir_to_hub(p, d, dh);
    dir_to_hub(p, u, uh);
    m_frame.dir_to_local({dh[0], dh[1], dh[2]}, map_x, forward);
    m_frame.dir_to_local({uh[0], uh[1], uh[2]}, map_x, up);
}

void CraftSystem::look_in_cabin(int craft, const double dir[3], double map_x, double t, float& yaw, float& pitch) const
{
    const CraftPose p = pose(craft, t);
    const world::HubPoint h = m_frame.dir_from_local(dir, map_x);
    const D3 d{h.x, h.y, h.z};
    const double x = dot(d, load(p.right)), y = dot(d, load(p.fwd)), z = dot(d, load(p.up));
    yaw   = static_cast<float>(std::atan2(x, y));
    pitch = static_cast<float>(std::asin(std::clamp(z, -1.0, 1.0)));
}

void CraftSystem::look_from_cabin(int craft, float yaw, float pitch, double map_x, double t, double dir[3]) const
{
    double up[3];
    view_axes(craft, yaw, pitch, map_x, t, dir, up);
}

} // namespace game
