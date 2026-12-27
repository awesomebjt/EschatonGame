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

// The gallery's services. A direct flight's day is this many of its bay's turns with a craft, so the bay is kept as
// the others are; each shuttle has a pad and a berth, k_shuttles to each, evenly spread. What is left of the day,
// they stand at the gallery.
constexpr int    k_direct = 5, k_shuttles = 2;
constexpr double k_south_dwell = 90.0, k_berth_least = 60.0;
// Within this of its berth a craft holds the attitude it stands there in; beyond the other it flies as elsewhere.
constexpr double k_berth_near = 40.0, k_berth_far = 95.0;
// A direct flight's riders sit all the way, so it leans little, whatever way it pushes.
constexpr double k_direct_tilt = 20.0 * k_pi / 180.0;
constexpr double k_berth_gate_time = 2.0;
// The ferry's way in, s from when it starts out of the lock (its way out is the same, backward): the hatch opens; along
// the axis; out from it; along to its rails, a little over them; down on them; up to the drum's speed; and up to the wall.
struct Stretch { double at, time; };
constexpr double  k_hatch_time = 4.0;
constexpr Stretch k_ferry_in{2.0, 19.0}, k_ferry_out{20.0, 24.0}, k_ferry_along{42.0, 20.0}, k_ferry_down{62.0, 4.0}, k_ferry_spin{67.0, 40.0},
    k_ferry_up{109.0, 5.0};
constexpr double k_ferry_arrive = 115.0, k_ferry_stay = 110.0, k_ferry_over = 0.6;
constexpr int    k_ferry_turns  = 18;       // of the drum, in its day: it comes to the wall where the doorway is then
constexpr double k_approach_near = 35.0;     // s before it stands in the lock, 1.1 km from it, 380 m off the axis
constexpr double k_lobby_time = 2.0;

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
void   store_f(D3 a, float* p) { p[0] = static_cast<float>(a.x); p[1] = static_cast<float>(a.y); p[2] = static_cast<float>(a.z); }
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
    for (int k = 0; k < 8; ++k) out[k].x += s.slide * door;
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
bool CraftSystem::create(const world::Manifest& m, const world::CraftShape& shape, const HubSystem& hubs, const world::CraftShape* ferry)
{
    m_craft.clear();
    m_ferry = -1;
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
    m_omega  = physics::RotatingFrame::for_radius(m.radius, m.spin).rate();
    m_spin   = h.spin;
    m_rel    = m_spin - m_omega;
    m_turn   = 2.0 * k_pi / std::fabs(m_rel);
    m_drum_sign = -m_inward;
    m_works  = h.works;
    m_length = m.map_h + 2.0 * m.radius;
    // The gallery's services fly if everything they need is there.
    const bool gallery = m_routes.gallery_bay >= 0 && m_works.berth_at.size() >= 2;
    if (std::fabs(m_shape.middle - 0.5 * m_hangar.lugs) > 0.01 || m_shape.length > m_hangar.craft[0] + 0.01) {
        std::fprintf(stderr, "craft: the model doesn't fit the hangar's; regenerate tools/craft.py and the manifest\n");
        return false;
    }

    const world::HubFrame& f = m_frame;
    // The north pads come first, and the hub's craft fly to those.
    int np = 0;
    std::vector<double> pad_turn;
    for (const world::LandingPad& pad : m_pads) {
        const world::HubPoint pp = f.from_map(pad.x, pad.y, pad.alt);
        const double phi = std::atan2(pp.y, pp.x);
        if (pad.end > 0) {
            ++np;
            pad_turn.push_back(phi - m_routes.pad_phi);
        } else {
            // From the first of the south's: the shuttles' routes are for that one.
            const world::HubPoint p0 = f.from_map(m_pads[static_cast<size_t>(np)].x, pad.y, pad.alt);
            pad_turn.push_back(phi - std::atan2(p0.y, p0.x));
        }
    }
    const int south = static_cast<int>(m_pads.size()) - np;
    if (np <= 0) {
        std::fprintf(stderr, "craft: the manifest has no pads at the north end (export_chunks.py --maglev)\n");
        return false;
    }

    // The drop's end as this engine works it out, in place of the routes' first knots (the same but for
    // rounding), so the drop and the flight meet exactly.
    const auto drop_end = [&](double turn, world::CraftKnot& k) {
        const double rho0 = m_hangar.rest - m_routes.lift - m_shape.middle;
        const double phi  = m_routes.pad_phi + turn + m_routes.release;
        const D3     c0{rho0 * std::cos(phi), rho0 * std::sin(phi), m_hangar.middle};
        const D3     wh{0, 0, m_inward * m_omega};
        const D3     u = cross(D3{0, 0, m_inward * m_spin}, c0);
        const double tau = m_routes.drop, th = -m_inward * m_omega * tau;
        const D3     c  = rot_z(c0 + u * tau, th);
        const D3     ru = rot_z(u, th);
        const D3     v  = ru - cross(wh, c);
        const D3     a  = cross(wh, ru) * -2.0 + cross(wh, cross(wh, c));
        const double off = len(load(k.p) - c);
        store(c, k.p);
        store(v, k.v);
        store(a, k.a);
        return off;
    };
    drop_end(0.0, m_routes.out.front());
    if (gallery) {
        if (m_routes.gallery_pad >= np || south <= 0
            || drop_end(pad_turn[static_cast<size_t>(m_routes.gallery_pad)], m_routes.direct_out.front()) > 0.05) {
            std::fprintf(stderr, "craft: the gallery's routes don't fit this hangar; export_chunks.py --maglev\n");
            return false;
        }
    }
    const double out = m_routes.out.back().t, back = m_routes.back.back().t;
    m_axis = m_routes.axis.back().t;
    m_dock = k_dock;
    const double busy = m_routes.drop + out + k_pad_dwell + back + m_axis + m_dock;
    // A whole number of turns between a bay's craft too, so every one of them finds it where the route
    // wants it (and then a share of the cycle is a whole number of the bays' sixths of a turn, which the
    // even spread below needs).
    m_cycle = std::ceil((busy + k_bay_least) / (k_per_bay * m_turn)) * k_per_bay * m_turn;
    m_bay   = m_cycle - busy;
    using P = CraftPhase;
    m_services[size_t(CraftService::Pads)] = {{{P::Drop, m_routes.drop}, {P::Out, out}, {P::Pad, k_pad_dwell}, {P::Back, back},
                                               {P::Axis, m_axis}, {P::Dock, m_dock}, {P::Bay, m_bay}}, m_cycle};
    if (gallery) {
        // From a bay as those are, k_direct of its turns long; the gallery has what the flights leave.
        const double there = m_routes.direct_out.back().t, home = m_routes.direct_back.back().t;
        const double day   = k_direct * m_cycle / k_per_bay;
        const double at    = day - m_routes.drop - there - home - m_axis - m_dock - m_bay;
        m_services[size_t(CraftService::Direct)] = {{{P::Drop, m_routes.drop}, {P::Out, there}, {P::Berth, at}, {P::Back, home},
                                                     {P::Axis, m_axis}, {P::Dock, m_dock}, {P::Bay, m_bay}}, day};
        const double down = m_routes.shuttle_out.back().t, up = m_routes.shuttle_back.back().t;
        const double rest = m_cycle - down - k_south_dwell - up;
        m_services[size_t(CraftService::Shuttle)] = {{{P::Out, down}, {P::Pad, k_south_dwell}, {P::Back, up}, {P::Berth, rest}},
                                                     m_cycle};
        // One berth serves them all, so each must be gone before the next comes in.
        if (at < k_berth_least || rest < k_berth_least || at + 60.0 > m_cycle / k_per_bay
            || rest + 60.0 > m_cycle / k_shuttles) {
            std::fprintf(stderr, "craft: %.0f and %.0f s at the gallery don't fit its berths\n", at, rest);
            return false;
        }
    }

    const int bays = m_hangar.bays;
    const int n    = bays * k_per_bay;
    // The releases, evenly spread: the hangar takes its craft in single file along the axis, so none may
    // follow another closely. A craft can only be released when its bay comes round to its route's angle
    // (the bay's hub angle runs α + inward·rel·t, so t ≡ inward·(φ − α)/rel, mod a turn), and bays and
    // pads lie on a grid of angles, so each place of the spread takes the bay that comes round to its pad's
    // route then. Pads go in turn. The bays then come out each k_per_bay-th of the cycle in turn.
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
        if (gallery && c.bay == m_routes.gallery_bay) {
            if (c.pad != m_routes.gallery_pad) {
                std::fprintf(stderr, "craft: bay %d lets go toward pad %d, not %d as the gallery's route has it\n", c.bay,
                             c.pad, m_routes.gallery_pad);
                return false;
            }
            c.service = CraftService::Direct;
            c.pad     = -1;
            c.turn    = 0;
            c.berth   = berths() - 1;
        }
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
    if (gallery) {
        // The rest of the direct flights, in the turns of the bay after those it had; then the shuttles.
        const std::vector<double>& r = by_bay[static_cast<size_t>(m_routes.gallery_bay)];
        for (int j = k_per_bay; j < k_direct; ++j) {
            Craft c;
            c.service = CraftService::Direct;
            c.bay     = m_routes.gallery_bay;
            c.berth   = berths() - 1;
            c.release = r.front() + j * m_cycle / k_per_bay;
            m_craft.push_back(std::move(c));
        }
        const int pads = std::min(south, berths() - 1);
        for (int j = 0; j < pads * k_shuttles; ++j) {
            Craft c;
            c.service = CraftService::Shuttle;
            c.pad     = np + j % pads;
            c.berth   = j % pads;
            c.turn    = pad_turn[static_cast<size_t>(c.pad)];
            c.release = m_cycle * j / (pads * k_shuttles);
            m_craft.push_back(std::move(c));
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
    // The attitude, leg by leg: out from the drop's end, turning with the drum as it fell, or from its berth; back
    // from where it stood.
    for (int k = 0; k < static_cast<int>(m_craft.size()); ++k) {
        Craft& c = m_craft[static_cast<size_t>(k)];
        const double t_out = c.release + start(k, P::Out), t_back = c.release + start(k, P::Back);
        CraftPose at;
        D3 w0{};
        if (c.bay >= 0) {
            drum_locked(c.bay, t_out, 0, 0, m_hangar.middle, 0, 0, 0, 0, at);
            w0 = {0, 0, m_inward * m_rel};
        } else {
            standing(k, P::Berth, at);
        }
        const Q  q0 = from_view(load(at.fwd), load(at.up));
        const double qa[4] = {q0.w, q0.x, q0.y, q0.z}, wa[3] = {w0.x, w0.y, w0.z};
        c.out = follow(k, 0, t_out, t_out + leg(k, P::Out), qa, wa);
        standing(k, c.pad >= 0 ? P::Pad : P::Berth, at);
        const Q  qp = from_view(load(at.fwd), load(at.up));
        const double qb[4] = {qp.w, qp.x, qp.y, qp.z}, wb[3] = {0, 0, 0};
        c.back = follow(k, 1, t_back, t_back + leg(k, P::Back) + leg(k, P::Axis), qb, wb);
    }
    std::printf("craft: %zu, %d to a bay; a cycle of %.0f s (%d of the drum's turns); out %.0f s, back %.0f + %.0f s, "
                "%.0f s in a bay\n", m_craft.size(), k_per_bay, m_cycle, static_cast<int>(std::lround(m_cycle / m_turn)), out,
                back, m_axis, m_bay);
    if (gallery) {
        const int d = n, u = static_cast<int>(m_craft.size()) - 1;      // one of each
        std::printf("craft: to the gallery, %d direct from bay %d (%.0f s there, %.0f back, %.0f at it), %d from the south "
                    "pads (%.0f up, %.0f down, %.0f at it)\n", k_direct, m_routes.gallery_bay, leg(d, P::Out), leg(d, P::Back),
                    leg(d, P::Berth), u + 1 - n - (k_direct - k_per_bay), leg(u, P::Back), leg(u, P::Out), leg(u, P::Berth));
    }
    if (ferry && h.ferry) {
        m_ferry_shape = *ferry;
        m_rails       = *h.ferry;
        if (std::fabs(m_rails.rest - ferry->floor - m_drum.floor_radius) > 0.01) {
            std::fprintf(stderr, "craft: the ferry's floor isn't level with the lounge's; regenerate tools/ferry.py and the manifest\n");
            return true;
        }
        // The rails' far end is wherever the doorway is when it has the drum's speed; a whole number of turns to its day
        // has that the same every time.
        const double day = k_ferry_turns * m_turn;
        m_services[size_t(CraftService::Ferry)] = {{{P::Arrive, k_ferry_arrive}, {P::Lounge, k_ferry_stay}, {P::Depart, k_ferry_arrive},
                                                    {P::Away, day - 2 * k_ferry_arrive - k_ferry_stay}}, day};
        Craft c;
        c.service = CraftService::Ferry;
        m_ferry   = static_cast<int>(m_craft.size());
        m_craft.push_back(std::move(c));
        std::printf("craft: the ferry, a day of %.0f s, %.0f at the lounge\n", day, k_ferry_stay);
    }
    return true;
}

int CraftSystem::livery(int craft) const
{
    return service(craft) == CraftService::Pads ? pad(craft) : world::k_craft_accents - 1;     // the ferry's are all one
}

const std::vector<world::CraftKnot>& CraftSystem::route(int craft, int leg) const
{
    switch (service(craft)) {
    case CraftService::Direct:  return leg == 0 ? m_routes.direct_out : m_routes.direct_back;
    case CraftService::Shuttle: return leg == 0 ? m_routes.shuttle_out : m_routes.shuttle_back;
    default:                    return leg == 0 ? m_routes.out : m_routes.back;
    }
}

void CraftSystem::standing(int craft, CraftPhase where, CraftPose& out) const
{
    // Where its way there ends: a shuttle comes back to its berth, the others go out to where they stand.
    const Craft& c = m_craft[static_cast<size_t>(craft)];
    const bool   berth = where == CraftPhase::Berth;
    const world::CraftKnot& k = route(craft, berth && c.service == CraftService::Shuttle ? 1 : 0).back();
    const D3 p  = rot_z(load(k.p), c.turn);
    const D3 up = unit(D3{-p.x, -p.y, 0});
    // The nose toward the south apex in a berth and toward the concourse, the strip's middle, on a pad: both the
    // way in from the north hub, but for a south pad's.
    const D3 fwd{0, 0, !berth && m_pads[static_cast<size_t>(c.pad)].end < 0 ? double(m_inward) : -double(m_inward)};
    store(up, out.up);
    store(fwd, out.fwd);
    store(cross(up, fwd), out.right);
    const double at[3] = {p.x, p.y, p.z}, z[3] = {0, 0, 0};
    store(D3{}, out.w);
    store(D3{}, out.dw);
    from_middle(at, z, z, out);
}

double CraftSystem::bay_angle(int bay, double t) const
{
    return m_inward * 2.0 * k_pi * bay / m_hangar.bays + world::drum_angle(m_spin, m_omega, m_inward, t);
}

double CraftSystem::drum_x(int bay) const { return m_drum.wrap() * bay / m_hangar.bays; }

double CraftSystem::local(int craft, double t) const
{
    const double cycle = serving(craft).cycle;
    double u = std::fmod(t - m_craft[static_cast<size_t>(craft)].release, cycle);
    return u < 0 ? u + cycle : u;
}

double CraftSystem::leg(int craft, CraftPhase p) const
{
    for (const Leg& l : day(craft))
        if (l.phase == p) return l.time;
    return 0;
}

double CraftSystem::start(int craft, CraftPhase p) const
{
    double t = 0;
    for (const Leg& l : day(craft)) {
        if (l.phase == p) break;
        t += l.time;
    }
    return t;
}

CraftSystem::Visit CraftSystem::visit(int Craft::*where, int k, CraftPhase stands, double t) const
{
    Visit v;
    v.left = v.next = 1e18;
    for (int c = 0; c < static_cast<int>(m_craft.size()); ++c) {
        const double stay = leg(c, stands);
        if (m_craft[static_cast<size_t>(c)].*where != k || stay <= 0) continue;
        // Since it last arrived there; it comes again when its day is out.
        const double day = serving(c).cycle;
        double w = local(c, t) - start(c, stands);
        if (w < 0) w += day;
        if (w < stay) {
            if (!v.here) v.next = std::min(v.next, v.left);
            v.craft = c, v.here = true, v.left = stay - w;
            v.next  = std::min(v.next, day - w);
        } else if (!v.here && day - w < v.left) {
            v.next = v.left;
            v.craft = c, v.left = day - w;
            v.next  = std::min(v.next, 2 * day - w);
        } else {
            v.next = std::min(v.next, day - w);
        }
    }
    if (v.craft < 0) v.left = v.next = 0;
    return v;
}

CraftSystem::Visit CraftSystem::at_bay(int bay, double t) const { return visit(&Craft::bay, bay, CraftPhase::Bay, t); }
CraftSystem::Visit CraftSystem::at_pad(int pad, double t) const { return visit(&Craft::pad, pad, CraftPhase::Pad, t); }
CraftSystem::Visit CraftSystem::at_berth(int berth, double t) const { return visit(&Craft::berth, berth, CraftPhase::Berth, t); }

CraftPhase CraftSystem::phase(int craft, double t, double* left) const
{
    // In from Earth, it isn't back from its visit before.
    if (craft == m_ferry && approaching(t)) {
        if (left) *left = from_earth.from + k_visit_lead - t;
        return CraftPhase::Away;
    }
    double u = local(craft, t);
    const std::vector<Leg>& legs = day(craft);
    for (size_t k = 0; k < legs.size(); ++k) {
        if (u < legs[k].time || k + 1 == legs.size()) {
            if (left) *left = legs[k].time - u;
            return legs[k].phase;
        }
        u -= legs[k].time;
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
    // Near the axis, coming back to the hub: toward the attitude it will dock in (below), by its distance from it.
    // Near its berth: toward the one it stands in there.
    const bool home = leg == 1 && c.bay >= 0 && P.z < 0.5 * m_length;
    double near = home ? smooth((k_axis_far - std::hypot(P.x, P.y)) / (k_axis_far - k_axis_near)) : 0.0;
    CraftPose moored;
    if (c.berth >= 0 && !home) {
        standing(craft, CraftPhase::Berth, moored);
        const D3 at = load(moored.o) + load(moored.up) * m_shape.middle;
        near = smooth((k_berth_far - len(P - at)) / (k_berth_far - k_berth_near));
    }
    const auto dock = [&](double df[3], double du[3]) {
        if (home) {
            target(craft, 2, t, p, v, a, df, du);
        } else {
            std::copy(moored.fwd, moored.fwd + 3, df);
            std::copy(moored.up, moored.up + 3, du);
        }
    };
    if (near >= 1.0) {
        dock(fwd, up);
        return;
    }
    const D3 sf = A + cross(wh, V) * 2.0 + cross(wh, cross(wh, P));
    const double rho = std::hypot(P.x, P.y);
    const D3 h = rho > 1e-6 ? D3{-P.x / rho, -P.y / rho, 0} : D3{0, 0, 1};
    D3 u = unit(sf + h * k_up_bias);
    // Within k_tilt of the habitat's up where the craft pushes its riders hard, as the routes are planned
    // (a third of a g); where it hardly does, beside the axis, wherever that push is.
    const double g     = std::sqrt(dot(sf, sf));
    // Bound for the gallery, where they are belted in, no farther at any time.
    const double hold  = c.service == CraftService::Pads ? smooth((g - 0.2 * 9.81) / (0.13 * 9.81)) : 1.0;
    const double most  = c.service == CraftService::Direct ? k_direct_tilt : k_tilt;
    const double limit = most + (k_pi - most) * (1.0 - hold);
    const double tilt  = std::acos(std::clamp(dot(u, h), -1.0, 1.0));
    if (tilt > limit) {
        const D3 side = unit(u - h * dot(u, h));
        u = h * std::cos(limit) + side * std::sin(limit);
    }
    // The nose: its way, and from the hub out, toward it back (a shuttle's day runs the other way); a little
    // aside, where it stood facing the other way, so that the turn goes one way and not by chance.
    const bool from_hub = c.service != CraftService::Shuttle;
    D3 hint{0, 0, (leg == 0) == from_hub ? 1.0 : -1.0};
    if (leg == 1 || !from_hub) hint = hint + rot_z(D3{0, 1, 0}, std::atan2(P.y, P.x)) * 0.1;
    D3 f = V + hint * 10.0;
    f = f - u * dot(f, u);
    if (len(f) < 1e-3) f = hint - u * dot(hint, u);
    f = unit(f);
    if (near > 0.0) {
        double df[3], du[3];
        dock(df, du);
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
    const double back = this->leg(craft, CraftPhase::Back);
    // The target at absolute time t, and where on the routes that is.
    auto aim = [&](double t, int& which) {
        double p[3], v[3], a[3], fwd[3], up[3];
        double r = t - t0;
        which = leg;
        if (leg == 0 || r < back || c.bay < 0) {
            route_at(route(craft, leg), c.turn, r, p, v, a);
        } else {
            which = 2;
            route_at(m_routes.axis, c.turn, r - back, p, v, a);
        }
        target(craft, which, t, p, v, a, fwd, up);
        return from_view(load(fwd), load(up));
    };
    // The exact attitude it must end in, and blends onto: standing where it is bound, or turning with the drum as
    // it will in its bay.
    const bool docks = leg == 1 && c.bay >= 0;
    CraftPose  end;
    if (!docks) standing(craft, leg == 1 || c.pad < 0 ? CraftPhase::Berth : CraftPhase::Pad, end);
    const D3   w_end = docks ? D3{0, 0, m_inward * m_rel} : D3{};
    auto exact = [&](double t) {
        if (docks) drum_locked(c.bay, t, 0, 0, m_hangar.middle, 0, 0, 0, 0, end);
        return from_view(load(end.fwd), load(end.up));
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

void CraftSystem::drum_place(int craft, double& x, double& y) const
{
    x = craft == m_ferry ? lobby_x() : drum_x(bay_of(craft));
    y = m_inward * (craft == m_ferry ? double{m_rails.z[2]} : m_hangar.middle);
}

void CraftSystem::ferry_pose(double tau, double t, CraftPose& out) const
{
    // Everything in its way but the spin is a function of how far in it is, v seconds from the lock, and the way out is
    // that run backward. Its up is always toward the axis along its own radius, its nose toward the drum.
    const double T = k_ferry_spin.time, away = leg(m_ferry, CraftPhase::Away);
    const double W = m_inward * m_rel;                                      // the drum's turn, about the hub's z
    const auto   door = [&](double when) {
        return m_inward * 2.0 * k_pi * m_rails.sector / m_rails.sectors + world::drum_angle(m_spin, m_omega, m_inward, when);
    };
    const double t0 = t - tau;                                              // when it set out from the lock
    double v = 0, back = 1, phi = 0, dphi = 0, ddphi = 0;
    switch (out.phase) {
    case CraftPhase::Arrive: v = tau; break;
    case CraftPhase::Lounge: v = k_ferry_arrive; break;
    case CraftPhase::Depart: v = 2 * k_ferry_arrive + k_ferry_stay - tau, back = -1; break;
    default:                 v = 0, back = 0; break;
    }
    // How far the drum's turn has taken hold, q of it, and how far that has turned it: the integral of q.
    const auto gained = [](double x) { return x <= 0 ? 0.0 : x >= 1 ? 0.5 + (x - 1) : x * x * x * x * (2.5 + x * (-3.0 + x)); };
    const double spun = t0 + k_ferry_spin.at + T, slows = t0 + 2 * k_ferry_arrive + k_ferry_stay - k_ferry_spin.at - T;
    const double first = door(spun) - 0.5 * W * T, last = door(slows) + 0.5 * W * T;       // where on the rails it stands still
    double q, dq, ddq;
    if (out.phase == CraftPhase::Away) {
        // Out of sight in the lock it turns to where it next comes in.
        const double u = tau - (2 * k_ferry_arrive + k_ferry_stay), turn = std::remainder(first - last, 2.0 * k_pi);
        move(last, last + turn, 0.3 * away, 0.4 * away, u, phi, dphi, ddphi);
    } else {
        const double x = (v - k_ferry_spin.at) / T;
        quintic_step(x, q, dq, ddq);
        dphi  = W * q;
        ddphi = back * W * dq / T;
        phi   = back >= 0 ? first + W * T * gained(x) : last - W * T * gained(x);
        if (x >= 1) phi = door(t);
    }
    // Its soles from the axis and its middle in from the apex, each in two moves.
    const auto path = [&](std::initializer_list<std::pair<Stretch, double>> moves, double from, double& p, double& dp, double& ddp) {
        p = from, dp = ddp = 0;
        for (const auto& [s, to] : moves) {
            if (v <= s.at) break;
            move(from, to, s.at, s.time, v, p, dp, ddp);
            from = to;
        }
        dp *= back;
    };
    double rho, drho, ddrho, z, dz, ddz;
    path({{k_ferry_out, m_rails.rest - k_ferry_over}, {k_ferry_down, double{m_rails.rest}}}, m_rails.middle, rho, drho, ddrho);
    path({{k_ferry_in, double{m_rails.z[0]}}, {k_ferry_along, double{m_rails.z[1]}}, {k_ferry_up, double{m_rails.z[2]}}}, m_rails.lock, z, dz, ddz);
    const D3 er{std::cos(phi), std::sin(phi), 0}, et{-std::sin(phi), std::cos(phi), 0}, up = er * -1.0, fwd{0, 0, 1};
    store(er * rho + D3{0, 0, z}, out.o);
    store(up, out.up);
    store(fwd, out.fwd);
    store(cross(up, fwd), out.right);
    store(er * drho + et * (rho * dphi) + D3{0, 0, dz}, out.v);
    store(er * (ddrho - rho * dphi * dphi) + et * (rho * ddphi + 2.0 * drho * dphi) + D3{0, 0, ddz}, out.a);
    store(D3{0, 0, dphi}, out.w);
    store(D3{0, 0, ddphi}, out.dw);
    out.docked = out.phase == CraftPhase::Lounge;
    out.door   = !lounge_open(t) ? 0.0f : station(m_ferry, CraftPhase::Lounge, t, 2.0 + k_lobby_time, m_ferry_shape.door_time, 4.0 + k_lobby_time);
}

// A door at a stand: 0 shut to 1 open, opening `after` s from when the craft came to stand, and shut `before` it leaves.
float CraftSystem::station(int craft, CraftPhase stands, double t, double after, double time, double before) const
{
    double left = 0;
    if (craft < 0 || phase(craft, t, &left) != stands) return 0.0f;
    const double stay = leg(craft, stands);
    return static_cast<float>(open_shut(stay - left, after, time, stay - before - time));
}

float CraftSystem::lobby_gate(double t) const 
{
    return !lounge_open(t) ? 0.0f : station(m_ferry, CraftPhase::Lounge, t, 2.0, k_lobby_time, 4.0);
}

CraftSystem::Docking CraftSystem::docking(double t) const
{
    if (m_ferry < 0) return {};
    const double day = cycle(m_ferry), in = release(m_ferry) + start(m_ferry, CraftPhase::Arrive) - k_visit_lead;
    Docking v;
    v.from  = in + day * std::floor((t - in) / day);
    v.until = v.from + k_visit_lead + leg(m_ferry, CraftPhase::Arrive) + leg(m_ferry, CraftPhase::Lounge);
    return v;
}

// Where the ferry is on its way in from Earth, by its middle, and how it is turned. From outside it goes straight on, until it
// brakes along the axis and, sooner, across it; it comes from the Sun's side, between the two cylinders. It shows them to the
// windows on its right, turns its nose to the lock with its floor toward where it brakes to, and at the last turns with the hub.
void CraftSystem::approach_at(double t, double o_out[3], double fwd_out[3], double up_out[3]) const
{
    constexpr double k_across_time = 50.0;                                  // s of braking across; then it is on the axis
    constexpr double k_v = 150.0, k_v_twin = 30.0;                          // m/s
    const double u = t - (from_earth.from - k_approach);
    // From how far a craft at v must start to stand still at 0 after d, and where it is then x of the way: none of it jolts.
    const auto along = [&](double v, double d) {
        const double x = (u - k_coast) / d;
        if (x <= 0) return -v * (0.5 * d - (u - k_coast));
        return x >= 1 ? 0.0 : v * d * (x - x * x * x + 0.5 * x * x * x * x - 0.5);
    };
    const D3 at{along(k_v, k_across_time), -along(k_v_twin, k_across_time), along(k_v, k_brake) + m_rails.lock};
    struct Turned { D3 f, u; };
    const auto facing = [](const D3& f, const D3& hint) {
        const D3 r = unit(cross(hint, f));
        return Turned{f, cross(f, r)};
    };
    // Its right side to the two of them, their far ends up; then its nose along the axis; then as it stands in the lock.
    const D3 look = unit(D3{0, 0.5 * k_twin_y, 13000.0} - at);
    const D3 high = unit(D3{-0.35, 0, 1} - look * dot(D3{-0.35, 0, 1}, look));
    const Turned seen{cross(look, high), high}, nose = facing({0, 0, 1}, {-1, 0, 0});
    CraftPose lock;
    lock.phase = CraftPhase::Away;
    ferry_pose(local(m_ferry, from_earth.from), from_earth.from, lock);
    const double a = -inertial(t);                                          // from the hub's frame to the inertial one
    const Turned docked{rot_z(load(lock.fwd), a), rot_z(load(lock.up), a)};
    const auto blend = [](const Turned& p, const Turned& q, double s) {
        const Q r = slerp(from_view(p.f, p.u), from_view(q.f, q.u), s);
        return Turned{rotate(r, {0, 1, 0}), rotate(r, {0, 0, 1})};
    };
    const auto smoother = [](double x) {
        double q, dq, ddq;
        quintic_step(x, q, dq, ddq);
        return q;
    };
    Turned now = blend(seen, nose, smoother((u - (k_coast - 16.0)) / 22.0));
    now        = blend(now, docked, smoother((u - (k_coast + 22.0)) / 30.0));
    store(rot_z(at, -a), o_out);
    store(rot_z(now.f, -a), fwd_out);
    store(rot_z(now.u, -a), up_out);
}

CraftPose CraftSystem::approach(double t) const
{
    // Its rates are differences: the way there is smooth, and a double has room to spare for them.
    constexpr double h = 0.02;
    D3 o[5], f[5], u[5], r[5];
    for (int k = 0; k < 5; ++k) {
        double a[3], b[3], c[3];
        approach_at(t + (k - 2) * h, a, b, c);
        o[k] = load(a), f[k] = load(b), u[k] = load(c), r[k] = cross(u[k], f[k]);
        o[k] = o[k] - u[k] * m_rails.middle;                                // its soles
    }
    const auto turning = [&](int k) {
        const D3 df = (f[k + 1] - f[k - 1]) * (0.5 / h), du = (u[k + 1] - u[k - 1]) * (0.5 / h), dr = (r[k + 1] - r[k - 1]) * (0.5 / h);
        return (cross(f[k], df) + cross(u[k], du) + cross(r[k], dr)) * 0.5;
    };
    CraftPose p;
    p.phase = CraftPhase::Away;
    store(o[2], p.o), store(f[2], p.fwd), store(u[2], p.up), store(r[2], p.right);
    store((o[3] - o[1]) * (0.5 / h), p.v);
    store((o[3] + o[1] - o[2] * 2.0) * (1.0 / (h * h)), p.a);
    store(turning(2), p.w);
    store((turning(3) - turning(1)) * (0.5 / h), p.dw);
    return p;
}

bool CraftSystem::far_out(double t) const { return approaching(t) && t < from_earth.from - k_approach_near; }

float CraftSystem::outer_door(double t) const
{
    if (from_earth.until <= 0 || t < from_earth.from - k_approach || t > from_earth.from + 6.0) return 0.0f;
    return static_cast<float>(open_shut(t - from_earth.from, -26.0, 5.0, 0.6));
}

float CraftSystem::hatch(double t) const
{
    if (m_ferry < 0) return 0.0f;
    double left = 0;
    const CraftPhase p = phase(m_ferry, t, &left);
    // Open before it moves, and shut once it is out from the axis; the same on its way out.
    if (p == CraftPhase::Away) {
        const double shut = approaching(t) ? 0.0 : 1.0 - smooth((leg(m_ferry, p) - left) / k_hatch_time);     // behind the one before
        return static_cast<float>(std::max(smooth((k_hatch_time - left) / k_hatch_time), shut));
    }
    const double v = p == CraftPhase::Arrive ? k_ferry_arrive - left : p == CraftPhase::Depart ? left : k_ferry_arrive;
    return static_cast<float>(1.0 - smooth((v - k_ferry_out.at - 8.0) / k_hatch_time));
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
    case CraftPhase::Arrive:
    case CraftPhase::Lounge:
    case CraftPhase::Depart:
    case CraftPhase::Away:
        if (approaching(t)) {
            CraftPose there = approach(t);
            if (far_out(t)) {
                // Too far out for the habitat's map: its middle stands where it will in the lock, turned as it is.
                for (int k = 0; k < 3; ++k) there.o[k] = (k == 2 ? m_rails.lock : 0.0) - there.up[k] * m_rails.middle;
            }
            return there;
        }
        ferry_pose(tau, t, out);
        break;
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
    {
        const double r = tau - start(craft, CraftPhase::Out);
        route_at(route(craft, 0), c.turn, r, p, v, a);
        attitude_at(c.out, r, out);
        from_middle(p, v, a, out);
        break;
    }
    case CraftPhase::Pad:
    case CraftPhase::Berth: {
        standing(craft, out.phase, out);
        (out.phase == CraftPhase::Pad ? out.landed : out.berthed) = true;
        const double stay = leg(craft, out.phase), u = stay - left;
        out.door = static_cast<float>(open_shut(u, k_pad_door_open, m_shape.door_time,
                                                stay - k_pad_door_shut - m_shape.door_time));
        break;
    }
    case CraftPhase::Back:
    case CraftPhase::Axis: {
        const double r = tau - start(craft, CraftPhase::Back);
        if (out.phase == CraftPhase::Back) route_at(route(craft, 1), c.turn, r, p, v, a);
        else route_at(m_routes.axis, c.turn, r - leg(craft, CraftPhase::Back), p, v, a);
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
    const double     len = leg(craft, ph), u = len - left;
    switch (ph) {
    case CraftPhase::Bay:
    case CraftPhase::Arrive:        // the ferry has none
    case CraftPhase::Lounge:
    case CraftPhase::Depart:
    case CraftPhase::Away: return 0.0f;
    case CraftPhase::Drop: return static_cast<float>(smooth(u / len));
    case CraftPhase::Pad:
    case CraftPhase::Berth: return static_cast<float>(std::max(1.0 - smooth(u / k_spool), smooth((k_spool - left) / k_spool)));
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
    const CraftPose p = craft == m_ferry && approaching(t) ? approach(t) : pose(craft, t);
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

bool CraftSystem::holds(int craft, const double c[3], double slack) const
{
    const auto& b = shape(craft).cabin;
    return c[0] > b[0] - slack && c[0] < b[3] + slack && c[1] > b[1] - slack && c[1] < b[4] + slack
        && c[2] > b[2] - slack && c[2] < b[5] + slack;
}

void CraftSystem::cabin_to_drum(int craft, const double c[3], double& x, double& y, double& alt) const
{
    const CraftPose p = pose(craft, clock);
    const double rho = -dot(load(p.o), load(p.up));     // its feet's radius: up points at the axis
    const double k = along_drum(craft);
    drum_place(craft, x, y);
    x  += k * c[0];
    x  -= m_drum.wrap() * std::floor(x / m_drum.wrap());
    y  += k * c[1];
    alt = m_drum.floor_radius - rho + c[2];
}

void CraftSystem::drum_to_cabin(int craft, double x, double y, double alt, double c[3]) const
{
    const CraftPose p = pose(craft, clock);
    const double rho = -dot(load(p.o), load(p.up));
    double x0, y0;
    drum_place(craft, x0, y0);
    double dx = x - x0;
    dx -= m_drum.wrap() * std::round(dx / m_drum.wrap());
    c[0] = dx * along_drum(craft);
    c[1] = (y - y0) * along_drum(craft);
    c[2] = alt - (m_drum.floor_radius - rho);
}

void CraftSystem::cabin_to_map(int craft, const double c[3], double& x, double& y, double& alt) const
{
    const world::LandingPad& pad = m_pads[static_cast<size_t>(m_craft[static_cast<size_t>(craft)].pad)];
    const double k = m_frame.radius / std::max(1.0, m_frame.radius - pad.alt);
    x   = world::wrap_x(pad.x + along_map(craft) * c[0] * k);
    y   = pad.y + along_map(craft) * c[1];
    alt = pad.alt + c[2];
}

void CraftSystem::map_to_cabin(int craft, double x, double y, double alt, double c[3]) const
{
    const world::LandingPad& pad = m_pads[static_cast<size_t>(m_craft[static_cast<size_t>(craft)].pad)];
    const double k = std::max(1.0, m_frame.radius - pad.alt) / m_frame.radius;
    c[0] = world::wrap_dx(x - pad.x) * k * along_map(craft);
    c[1] = (y - pad.y) * along_map(craft);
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
    // The ferry's doorway in the steel wall, and the ferry behind it.
    if (m_ferry >= 0 && std::fabs(m_inward * y - m_rails.gate[3]) < reach + 2.0) {
        const D3     o{x, y, alt};
        const double dx = std::remainder(lobby_x() - x, W), half_w = 0.5 * m_rails.gate[0], wall = m_inward * 0.5 * (m_rails.gate[2] + m_rails.gate[3]);
        const double slide = half_w * lobby_gate(t), thin = m_rails.gate[4];
        const auto   emit = [&](const std::array<float, 6>& b, double sign, D3 base) {
            D3 c[8];
            corners(b, c);
            for (auto& q : c) q = D3{base.x + sign * q.x, base.y + sign * q.y, base.z + q.z};
            if (near_box(c, o, reach)) emit_box(c, o, kx, out);
        };
        if (std::fabs(dx) < 4.0 + reach) {
            const float g0 = static_cast<float>(slide), g1 = static_cast<float>(slide + half_w), th = static_cast<float>(thin);
            for (const double sign : {1.0, -1.0}) emit({g0, -th, 0.0f, g1, th, m_rails.gate[1]}, sign, {x + dx, wall, 0});
            const CraftPose p = pose(m_ferry, t);
            if (p.docked) {
                double x0, y0;
                drum_place(m_ferry, x0, y0);
                const D3 base{x + dx, y0, m_drum.floor_radius + dot(load(p.o), load(p.up))};
                for (const auto& b : m_ferry_shape.hull) emit(b, along_drum(m_ferry), base);
                D3 c[8];
                door_corners(m_ferry_shape, p.door, c);
                const auto [lo, hi] = std::pair{c[0], c[7]};
                emit({float(lo.x), float(lo.y), float(lo.z), float(hi.x), float(hi.y), float(hi.z)}, along_drum(m_ferry), base);
            }
        }
    }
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
        if (holds(k, c)) return CraftPlace{k, c[0], c[1], c[2]};
    }
    return std::nullopt;
}

void CraftSystem::gather_map(double x, double y, double alt, float reach, double t, std::vector<physics::Tri>& out) const
{
    for (int k = 0; k < static_cast<int>(m_craft.size()); ++k) {
        if (this->pad(k) < 0) continue;
        const world::LandingPad& pad = m_pads[static_cast<size_t>(this->pad(k))];
        const double lim = 0.5 * std::hypot(m_shape.length, m_shape.span) + 2.0 + reach;
        if (std::fabs(world::wrap_dx(x - pad.x)) > lim || std::fabs(y - pad.y) > lim || std::fabs(alt - pad.alt) > 8 + reach)
            continue;
        const CraftPose p = pose(k, t);
        if (!p.landed) continue;
        double oc[3];
        map_to_cabin(k, x, y, alt, oc);
        const D3 o{oc[0], oc[1], oc[2]};
        // In cabin metres about the walker, then turned onto the map's axes (both of the cabin's are
        // the map's reversed at a north pad).
        const float along = static_cast<float>(along_map(k));
        D3 c[8];
        auto emit = [&](D3* q) {
            if (!near_box(q, o, reach)) return;
            const size_t from = out.size();
            emit_box(q, o, 1.0, out);
            for (size_t i = from; i < out.size(); ++i)
                for (float* v : {out[i].a, out[i].b, out[i].c}) {
                    v[0] *= along;
                    v[1] *= along;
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
        if (pad(k) < 0) continue;
        double c[3];
        map_to_cabin(k, x, y, alt, c);
        if (!holds(k, c) || !pose(k, t).landed) continue;
        return CraftPlace{k, c[0], c[1], c[2]};
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------------------------------
double CraftSystem::berth_angle(int berth) const
{
    return m_works.berth_at[static_cast<size_t>(berth)] * k_pi / 180.0;
}

world::HubPoint CraftSystem::berth_point(int berth) const
{
    const double rho = 0.5 * (m_works.berth_top + m_works.gallery[1]), a = berth_angle(berth);
    return across(-m_inward, rho * std::cos(a), rho * std::sin(a), m_works.gallery[3]);
}

float CraftSystem::berth_gate(int berth, double t) const
{
    // Open once the ramp is down, shut before it goes up.
    for (int k = 0; k < static_cast<int>(m_craft.size()); ++k) {
        if (berth_of(k) != berth) continue;
        double left = 0;
        if (phase(k, t, &left) != CraftPhase::Berth) continue;
        const double stay = leg(k, CraftPhase::Berth), door = m_shape.door_time;
        return static_cast<float>(open_shut(stay - left, k_pad_door_open + 0.5 * door, k_berth_gate_time,
                                            stay - k_pad_door_shut - door - k_berth_gate_time));
    }
    return 0.0f;
}

world::HubPoint CraftSystem::across(int inward, double x, double y, double z) const
{
    // The two ends' frames are each other's turned half round about x, an apex-to-apex length off.
    return inward == m_inward ? world::HubPoint{x, y, z} : world::HubPoint{x, -y, m_length - z};
}

void CraftSystem::gather_axis(int inward, double x, double y, double z, float reach, double t,
                              std::vector<physics::Tri>& out) const
{
    constexpr double k_room = 60.0;     // m beyond the berths a craft is met in: past that it is under way
    if (inward == m_inward || berths() == 0 || z < m_works.gallery[2] - reach || z > m_works.berth_middle + k_room
        || std::hypot(x, y) > m_works.gallery[1] + k_room)
        return;
    D3 c[8];
    // The doorways' leaves, in the works' frame.
    const double half = m_works.berth_half, z1 = m_works.gallery[3];
    if (std::fabs(z - z1) < reach + 1.0)
        for (int b = 0; b < berths(); ++b) {
            const double slide = half * berth_gate(b, t), a = berth_angle(b);
            const D3 o = rot_z({x, y, z}, -a);
            for (const double y0 : {slide, -half - slide}) {
                for (int i = 0; i < 8; ++i)
                    c[i] = {(i & 1) ? m_works.gallery[1] : m_works.berth_top, (i & 2) ? y0 + half : y0,
                            (i & 4) ? z1 + m_works.berth_leaf : z1 - m_works.berth_leaf};
                if (!near_box(c, o, reach)) continue;
                const size_t from = out.size();
                emit_box(c, o, 1.0, out);
                for (size_t i = from; i < out.size(); ++i)
                    for (float* v : {out[i].a, out[i].b, out[i].c}) store_f(rot_z({v[0], v[1], v[2]}, a), v);
            }
        }
    // The craft, in their cabins' metres and then turned into the frame.
    const world::HubPoint q = across(inward, x, y, z);
    for (int k = 0; k < static_cast<int>(m_craft.size()); ++k) {
        if (berth_of(k) < 0) continue;
        const CraftPose p = pose(k, t);
        const D3 d = D3{q.x, q.y, q.z} - load(p.o);
        if (len(d) > m_shape.length + reach) continue;
        const D3 R = load(p.right), F = load(p.fwd), U = load(p.up);
        const double in[3] = {dot(d, R), dot(d, F), dot(d, U)};
        const D3 o{in[0], in[1], in[2]};
        const size_t from = out.size();
        if (holds(k, in, 0.4)) {
            CabinWorld(m_shape, p.door).gather(o.x, o.y, o.z, reach, out);
        } else {
            for (const auto& b : m_shape.hull) {
                corners(b, c);
                if (near_box(c, o, reach)) emit_box(c, o, 1.0, out);
            }
            door_corners(m_shape, p.door, c);
            if (near_box(c, o, reach)) emit_box(c, o, 1.0, out);
        }
        for (size_t i = from; i < out.size(); ++i)
            for (float* v : {out[i].a, out[i].b, out[i].c}) {
                const D3 h = R * v[0] + F * v[1] + U * v[2];
                store_f({h.x, -h.y, -h.z}, v);
            }
    }
}

std::optional<CraftPlace> CraftSystem::in_berth(int inward, double x, double y, double z, double t, bool shut) const
{
    if (inward == m_inward || berths() == 0 || z < m_works.gallery[3] || z > m_works.berth_middle + m_shape.length)
        return std::nullopt;
    const world::HubPoint q = across(inward, x, y, z);
    for (int k = 0; k < static_cast<int>(m_craft.size()); ++k) {
        if (berth_of(k) < 0) continue;
        const CraftPose p = pose(k, t);
        if (!p.berthed || (shut && p.door > 0)) continue;
        const D3 d = D3{q.x, q.y, q.z} - load(p.o);
        const double c[3] = {dot(d, load(p.right)), dot(d, load(p.fwd)), dot(d, load(p.up))};
        if (holds(k, c)) return CraftPlace{k, c[0], c[1], c[2]};
    }
    return std::nullopt;
}

void CraftSystem::axis_to_cabin(int craft, int inward, double t, const float v[3], float out[3]) const
{
    const CraftPose p = pose(craft, t);
    const D3 h = inward == m_inward ? D3{v[0], v[1], v[2]} : D3{v[0], -v[1], -v[2]};
    store_f({dot(h, load(p.right)), dot(h, load(p.fwd)), dot(h, load(p.up))}, out);
}

void BesideAxis::gather(double x, double y, double z, float half, std::vector<physics::Tri>& out) const
{
    m_hubs.axis_solids(m_end).gather(x, y, z, half, out);
    if (m_craft && m_craft->enabled()) m_craft->gather_axis(m_hubs.axis_frame(m_end).inward, x, y, z, half, m_t, out);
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
