// physics_check's "craft" part: the passenger craft (game::CraftSystem, docs/decisions/0015). Their
// timetable; their motion through a whole cycle, smooth across every change of phase; what a rider
// feels; their clearance from the hub (the drum's skin but for the trap door, the ring in the glass end,
// the shell, the trusses, the column's cap), from the hull, the mountains and the city, and from one
// another; the docking under the harness; and riding them: in at the gate, down to a pad and off it,
// on again and back to the bay, and out through an open trap door. The services to the Heat Works' gallery
// (docs/decisions/0035) too: their berths, and floating off and on there.

#include <array>
#include <chrono>
#include <numbers>
#include <optional>
#include <set>

#include "ecs/components/player.h"
#include "ecs/components/spatial.h"
#include "game/craft.h"
#include "game/seats.h"
#include "game/thrown.h"
#include "sim.h"
#include "world/hub_models.h"
#include "world/craft_shape.h"
#include "world/hub_interior.h"
#include "world/pipes.h"
#include "world/wrap.h"

namespace {

constexpr double k_pi = std::numbers::pi;
constexpr double k_g  = 9.81;

struct V3
{
    double x = 0, y = 0, z = 0;
};
V3     operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3     operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3     operator*(V3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double norm(V3 a) { return std::sqrt(dot(a, a)); }
V3     ld(const double* p) { return {p[0], p[1], p[2]}; }

const char* phase_name(game::CraftPhase p)
{
    static const char* const k_names[] = {"bay", "drop", "out", "pad", "back", "axis", "dock", "berth"};
    return k_names[static_cast<int>(p)];
}

// The craft's outside (world::CraftShape::hull: the fuselage, wings, legs and lugs, its door shut), as the
// corners of its boxes, in the hub's frame. The fans stand within the wings' boxes.
std::vector<V3> hull_points(const world::CraftShape& s, const game::CraftPose& p)
{
    std::vector<V3> out;
    out.reserve(8 * s.hull.size());
    for (const auto& b : s.hull)
        for (int k = 0; k < 8; ++k) {
            const double c[3] = {(k & 1) ? b[3] : b[0], (k & 2) ? b[4] : b[1], (k & 4) ? b[5] : b[2]};
            const world::HubPoint h = game::CraftSystem::to_hub(p, c);
            out.push_back({h.x, h.y, h.z});
        }
    return out;
}

// How far a point is from the craft's outside (0 inside it).
double hull_distance(const world::CraftShape& s, const game::CraftPose& p, V3 q)
{
    const V3 r = q - ld(p.o);
    const double x = dot(r, ld(p.right)), y = dot(r, ld(p.fwd)), z = dot(r, ld(p.up));
    double best = 1e30;
    for (const auto& b : s.hull) {
        const double dx = std::max({0.0, b[0] - x, x - b[3]});
        const double dy = std::max({0.0, b[1] - y, y - b[4]});
        const double dz = std::max({0.0, b[2] - z, z - b[5]});
        best = std::min(best, dx * dx + dy * dy + dz * dz);
    }
    return std::sqrt(best);
}

} // namespace

void check_craft(const world::Manifest& m, const physics::CollisionWorld& cw, const char* world_dir)
{
    char buf[640];
    if (!m.hubs || !m.hubs->flights || m.pads.empty()) {
        check(false, "the craft's routes and pads", "the manifest has no hubs.flights or maglev.pads");
        return;
    }
    const world::HubManifest& h = *m.hubs;
    const std::string dir = std::string(ASSETS_DIR) + "/models/";
    const auto shape = world::load_craft_shape(dir + "craft");
    std::vector<std::string> names;
    for (const world::HubEnd& e : h.ends) names.push_back(e.name);
    const auto interior = world::load_hub_interior(dir + "hub", names);
    game::HubSystem hubs;
    game::CraftSystem craft;
    const bool made = shape && interior && hubs.create(m, *interior) && craft.create(m, *shape, hubs);
    // What is solid by the axis too: whoever falls out of a bay floats past it.
    const auto solid = world::load_hub_models(std::string(ASSETS_DIR) + "/models/hub");
    const auto brine = world::load_pipes(world_dir, m);
    if (made && solid) hubs.add_solids(m, *solid, brine ? &*brine : nullptr);
    const double omega = physics::RotatingFrame::for_radius(m.radius, m.spin).rate();
    const double turn  = 2.0 * k_pi / std::fabs(h.spin - omega);
    {
        const double turns = made ? craft.cycle() / turn : 0.0;
        std::snprintf(buf, sizeof buf, "%zu craft, a cycle of %.1f s, %.4f of the drum's turns on the habitat",
                      made ? craft.count() : 0, made ? craft.cycle() : 0.0, turns);
        check(made && craft.count() == 26
                  && std::fabs(turns - std::round(turns)) < 1e-6,
              "the craft's timetable", buf);
    }
    if (!made) return;
    const world::CraftShape& s = craft.shape(0);
    const world::HubFrame&   f = craft.frame();
    const int north = craft.hub();
    const int in    = h.ends[static_cast<size_t>(north)].inward;
    const double cycle = craft.cycle();
    // When craft c's phase `ph` begins, in the cycle from its release.
    auto start = [&](int c, game::CraftPhase ph) { return craft.release(c) + craft.start(c, ph); };
    const int n_craft = static_cast<int>(craft.count());
    std::vector<int> pads_craft, direct, shuttles;
    for (int c = 0; c < n_craft; ++c)
        (craft.service(c) == game::CraftService::Pads ? pads_craft : craft.service(c) == game::CraftService::Direct ? direct : shuttles).push_back(c);
    // From the south end's frame to the hub's: half a turn about x, and the length from apex to apex.
    const double span = m.map_h + 2.0 * m.radius;
    const auto from_south = [&](V3 q) { return V3{q.x, -q.y, span - q.z}; };
    const int south = hubs.axis_end(0.0);
    {
        const bool some = pads_craft.size() == 15 && direct.size() == 5 && shuttles.size() == 6 && craft.berths() == 4;
        std::snprintf(buf, sizeof buf, "%zu to the north pads, %zu direct to the gallery (%.0f s out, %.0f back, %.0f at it), %zu "
                      "from the south pads (%.0f s up, %.0f down, %.0f at it)", pads_craft.size(), direct.size(),
                      some ? craft.leg(direct[0], game::CraftPhase::Out) : 0, some ? craft.leg(direct[0], game::CraftPhase::Back) : 0,
                      some ? craft.leg(direct[0], game::CraftPhase::Berth) : 0, shuttles.size(),
                      some ? craft.leg(shuttles[0], game::CraftPhase::Back) : 0, some ? craft.leg(shuttles[0], game::CraftPhase::Out) : 0,
                      some ? craft.leg(shuttles[0], game::CraftPhase::Berth) : 0);
        check(some, "the services", buf);
        if (!some) return;
    }

    // -- A whole cycle of each craft, every 10 ms -------------------------------------------------
    // Smoothness: each step's change of place and velocity against the mean velocity and acceleration
    // over it (trapezoids: a jump, or a velocity that isn't the place's, shows; a smooth path is ~mm).
    // What a rider feels at the cabin's middle: the specific force in cabin axes.
    const double dt = 0.01;
    double worst_p = 0, worst_v = 0, worst_turn = 0;
    std::string where_p, where_v, where_turn;
    // Into the floor where they weigh much; where little (near the axis, where the design lets them
    // float), how hard they are pushed off it or across it.
    constexpr double k_heavy = 0.4 * k_g;
    double peak_sf = 0, min_up = 1e9, worst_side = 0, worst_tilt = 0, drop_sf = 0, bay_sf[2] = {1e9, 0};
    double light_push = 0;
    std::string where_push;
    std::string where_up, where_side;
    // Bound for the gallery they are belted in: what counts is how hard, whatever way, and how hard across.
    double belt_sf = 0, belt_side = 0, belt_up = 1e9, moored = 0;
    std::string where_belt;
    const double cabin_mid[3] = {0.0, 1.5, s.floor};
    for (int c = 0; c < static_cast<int>(craft.count()); ++c) {
        const double t0 = craft.release(c);
        game::CraftPose prev = craft.pose(c, t0 - dt);
        for (double u = 0; u < craft.cycle(c) + dt; u += dt) {
            const double t = t0 + u;
            const game::CraftPose p = craft.pose(c, t);
            const V3 dp = ld(p.o) - ld(prev.o) - (ld(p.v) + ld(prev.v)) * (0.5 * dt);
            const V3 dv = ld(p.v) - ld(prev.v) - (ld(p.a) + ld(prev.a)) * (0.5 * dt);
            // The angle of the turn between them: trace = 1 + 2 cos θ.
            const double tr = dot(ld(p.right), ld(prev.right)) + dot(ld(p.fwd), ld(prev.fwd)) + dot(ld(p.up), ld(prev.up));
            const double tilt_step = std::acos(std::clamp(0.5 * (tr - 1.0), -1.0, 1.0));
            auto note = [&](double v, double& worst, std::string& where) {
                if (v <= worst) return;
                worst = v;
                char w[96];
                std::snprintf(w, sizeof w, "craft %d, %s→%s at %.2f s", c, phase_name(prev.phase), phase_name(p.phase), u);
                where = w;
            };
            note(norm(dp), worst_p, where_p);
            note(norm(dv), worst_v, where_v);
            note(tilt_step / dt, worst_turn, where_turn);
            prev = p;

            const physics::Carrier k = craft.carrier(c, cabin_mid, t);
            const double sf = std::sqrt(double{k.a[0]} * k.a[0] + double{k.a[1]} * k.a[1] + double{k.a[2]} * k.a[2]);
            const double side = std::hypot(k.a[0], k.a[1]);
            if (p.phase == game::CraftPhase::Drop) {
                drop_sf = std::max(drop_sf, sf);
                continue;
            }
            if (p.phase == game::CraftPhase::Bay) {
                bay_sf[0] = std::min(bay_sf[0], sf);
                bay_sf[1] = std::max(bay_sf[1], sf);
            }
            if (craft.service(c) != game::CraftService::Pads && p.phase != game::CraftPhase::Bay
                && p.phase != game::CraftPhase::Axis && p.phase != game::CraftPhase::Dock) {
                if (p.berthed) {
                    moored = std::max(moored, sf);
                    continue;
                }
                belt_sf = std::max(belt_sf, sf);
                belt_up = std::min(belt_up, double{k.a[2]});
                if (side > belt_side) {
                    belt_side = side;
                    char w[96];
                    std::snprintf(w, sizeof w, "craft %d %s at %.1f s", c, phase_name(p.phase), u);
                    where_belt = w;
                }
                continue;
            }
            peak_sf = std::max(peak_sf, sf);
            if (k.a[2] < min_up) {
                min_up = k.a[2];
                char w[96];
                std::snprintf(w, sizeof w, "craft %d %s at %.1f s", c, phase_name(p.phase), u);
                where_up = w;
            }
            const double ang = std::atan2(side, std::max(1e-6, double{k.a[2]}));
            if (sf < k_heavy && side > light_push) {
                light_push = side;
                char w[96];
                std::snprintf(w, sizeof w, "craft %d %s at %.1f s", c, phase_name(p.phase), u);
                where_push = w;
            }
            if (sf >= k_heavy && ang > worst_side) {
                worst_side = ang;
                char w[96];
                std::snprintf(w, sizeof w, "craft %d %s at %.1f s, %.2f g", c, phase_name(p.phase), u, sf / k_g);
                where_side = w;
            }
            // Tilt from the habitat's up, where the habitat pulls with a quarter g or more.
            const double rho = std::hypot(p.o[0], p.o[1]);
            if (rho > 0.25 * m.radius) {
                const V3 hup{-p.o[0] / rho, -p.o[1] / rho, 0};
                worst_tilt = std::max(worst_tilt, std::acos(std::clamp(dot(hup, ld(p.up)), -1.0, 1.0)));
            }
        }
    }
    std::snprintf(buf, sizeof buf, "place %.1f mm (%s), velocity %.1f mm/s (%s)", 1e3 * worst_p, where_p.c_str(),
                  1e3 * worst_v, where_v.c_str());
    check(worst_p < 0.005 && worst_v < 0.05, "the craft move smoothly", buf);
    std::snprintf(buf, sizeof buf, "fastest turn %.2f rad/s (%s)", worst_turn, where_turn.c_str());
    check(worst_turn < 0.6, "the craft turn smoothly", buf);
    std::snprintf(buf, sizeof buf, "peak %.2f g; least into the floor %.2f g (%s); %.2f g falling; in the bay %.2f-%.2f g",
                  peak_sf / k_g, min_up / k_g, where_up.c_str(), drop_sf / k_g, bay_sf[0] / k_g, bay_sf[1] / k_g);
    check(peak_sf < 1.45 * k_g && min_up > -0.15 * k_g && drop_sf < 0.05 * k_g && std::fabs(bay_sf[1] / k_g - 0.5) < 0.02,
          "what a craft's riders weigh", buf);
    std::snprintf(buf, sizeof buf, "weighing 0.4 g or more, at most %.1f° off the floor's normal (%s); less, pushed across "
                  "at most %.2f g (%s); tilted %.1f° from the habitat's up at most", worst_side * 180.0 / k_pi,
                  where_side.c_str(), light_push / k_g, where_push.c_str(), worst_tilt * 180.0 / k_pi);
    // (The light push is the first seconds after the drop, as the craft turns onto its course: TODO.md.)
    check(worst_side < 20.0 * k_pi / 180.0 && light_push < 0.25 * k_g && worst_tilt < 56.0 * k_pi / 180.0,
          "a craft's riders stand straight", buf);

    std::snprintf(buf, sizeof buf, "peak %.2f g, across the seats at most %.2f g (%s), up out of them %.2f g; %.3f g at the berths",
                  belt_sf / k_g, belt_side / k_g, where_belt.c_str(), std::max(0.0, -belt_up) / k_g, moored / k_g);
    check(belt_sf < 1.45 * k_g && belt_side < 0.45 * k_g && belt_up > -0.35 * k_g && moored < 0.02 * k_g,
          "what the gallery's passengers feel", buf);

    // -- Clearance from the hub -------------------------------------------------------------------
    // Every 20 ms of each craft's cycle, the box's points: inside the drum only in the hangar; through
    // its skin only where its own trap door is; through the glass end only within the ring; never at
    // the shell or its collar; and the trusses and the column's cap kept off.
    {
        // The skin from just outside a craft's feet on its doors (they stand on the leaves) to its outside.
        // (Their feet's pads, flat on the curved leaves, sink 2.5 cm into them at their outer corners.)
        const double ring = h.opening, end = h.hangar.end, skin0 = h.hangar.rest + 0.1, skin1 = h.drum_radius + 0.3;
        const double collar = 60.5;
        double truss_gap = 1e9, cap_gap = 1e9, skin_margin = 1e9, ring_margin = 1e9;
        std::string where_truss;
        int bad_skin = 0, bad_ring = 0, bad_shell = 0, bad_hangar = 0;
        std::string where;
        const double foot_r = h.trusses.foot[0], foot_z = h.trusses.foot[1];
        const double head_r = h.trusses.head[0], head_z = h.trusses.head[1];
        for (int c = 0; c < n_craft; ++c) {
            const double t0 = craft.release(c);
            const bool   hub = craft.bay_of(c) >= 0;
            for (double u = 0; u < craft.cycle(c); u += 0.02) {
                const double t = t0 + u;
                const game::CraftPose p = craft.pose(c, t);
                const int             bay = craft.bay_of(c);
                const game::BayState  bs = hub ? craft.bay(bay, t) : game::BayState{};
                const double drum = world::drum_angle(h.spin, omega, in, t);
                const double bay_phi = drum + in * 2.0 * k_pi * bay / h.hangar.bays;
                for (const V3& q : hull_points(s, p)) {
                    const double rho = std::hypot(q.x, q.y);
                    if (q.z < h.drum_z0 + 70.5 && rho < collar) ++bad_shell;   // the shell, its collar, the bulkhead
                    if (q.z > h.drum_z0 && q.z < h.hangar.gate_z + 0.5 && rho < h.floor_radius) ++bad_hangar;
                    if (q.z > h.drum_z0 && q.z < h.drum_z1 + 0.3 && rho > skin0 && rho < skin1) {
                        // In the skin: within the trap door's hole, its leaves open?
                        double da = std::atan2(q.y, q.x) - bay_phi;
                        da -= 2.0 * k_pi * std::round(da / (2.0 * k_pi));
                        const double across = std::fabs(da) * h.floor_radius;
                        const double margin = std::min({h.hangar.trap_half - across, q.z - h.hangar.trap_z[0],
                                                        h.hangar.trap_z[1] - q.z});
                        skin_margin = std::min(skin_margin, margin);
                        if (margin < 0 || bs.leaves < 0.999) {
                            if (!bad_skin++) {
                                std::snprintf(buf, sizeof buf, "craft %d %s at %.2f s: %.2f m round, z %.2f, leaves %.2f",
                                              c, phase_name(p.phase), u, across, q.z, bs.leaves);
                                where = buf;
                            }
                        }
                    }
                    if (q.z > end - 0.2 && q.z < h.drum_z1 + 0.3 && rho < h.floor_radius) {
                        ring_margin = std::min(ring_margin, ring - rho);
                        if (rho > ring) ++bad_ring;
                    }
                    // The cap and the column beyond it.
                    const double cz = h.cap_z[0];
                    const double qz = std::min(q.z, span - q.z);     // the other end's likewise
                    const double d = qz >= cz ? rho - h.cap_radius : std::hypot(std::max(0.0, rho - h.cap_radius), cz - qz);
                    cap_gap = std::min(cap_gap, d);
                }
                // The trusses, out of the drum (in it, the drum's skin is what clears them).
                if (p.phase == game::CraftPhase::Bay || p.phase == game::CraftPhase::Dock) continue;
                const V3 mid = ld(p.o) + ld(p.up) * s.middle;
                const bool far = mid.z > 0.5 * span;                // the trusses of the end it is nearer
                for (int k = 0; k < h.trusses.count; ++k) {
                    const double a = (h.trusses.at + 360.0 * k / h.trusses.count) * k_pi / 180.0;
                    const V3 e{std::cos(a), std::sin(a), 0};
                    V3 A = e * foot_r + V3{0, 0, foot_z}, B = e * head_r + V3{0, 0, head_z};
                    if (far) A = from_south(A), B = from_south(B);
                    const V3 AB = B - A;
                    const double L = norm(AB);
                    const double tm = std::clamp(dot(mid - A, AB) / (L * L), 0.0, 1.0);
                    if (norm(A + AB * tm - mid) > 40.0) {
                        truss_gap = std::min(truss_gap, norm(A + AB * tm - mid) - 10.0 - h.trusses.reach);
                        continue;
                    }
                    for (double w = -25.0; w <= 25.0; w += 0.25) {
                        const double tt = std::clamp(tm + w / L, 0.0, 1.0);
                        const double g = hull_distance(s, p, A + AB * tt) - h.trusses.reach;
                        if (g < truss_gap) {
                            truss_gap = g;
                            std::snprintf(buf, sizeof buf, "truss %d, craft %d %s at %.1f s, %.0f m along it", k, c,
                                          phase_name(p.phase), u, tt * L);
                            where_truss = buf;
                        }
                    }
                }
            }
        }
        // The pipes on the struts and along the shell, those of every bundle: the points of their middle lines
        // against each craft's hull, where it is near the hub.
        const auto pipes = world::load_pipes(world_dir, m);
        if (!pipes) check(false, "the pipes load", "no pipes.bin");
        else {
            struct Dot { V3 p; double r; };
            std::vector<Dot> at_end[2];                               // the hub's, the Heat Works'
            for (int e = 0; e < 2; ++e)
            for (int k = 0; k < h.pipes.bundles; ++k)
                for (const world::Pipe& pipe : (*pipes)[static_cast<size_t>(e ? south : north)].pipes)
                    for (size_t i = 1; i < pipe.stations.size(); ++i) {
                        const world::PipeStation &a = pipe.stations[i - 1], &b = pipe.stations[i];
                        if (std::hypot(a.x, a.y) > 200.0) continue;
                        const int n = std::max(1, static_cast<int>(std::ceil(b.along - a.along)));
                        for (int q = 0; q < n; ++q) {
                            const double w = static_cast<double>(q) / n;
                            const world::HubPoint o = world::turn_about_z({a.x + w * (b.x - a.x), a.y + w * (b.y - a.y),
                                                                           a.z + w * (b.z - a.z)}, 2.0 * k_pi * k / h.pipes.bundles);
                            const V3 at{o.x, o.y, o.z};
                            at_end[e].push_back({e ? from_south(at) : at, std::max(a.r, b.r)});
                        }
                    }
            double gap = 1e9;
            std::string where_pipe;
            for (int c = 0; c < n_craft; ++c)
                for (double u = 0; u < craft.cycle(c); u += 0.05) {
                    const game::CraftPose p = craft.pose(c, craft.release(c) + u);
                    if (p.phase == game::CraftPhase::Bay || p.phase == game::CraftPhase::Dock || p.phase == game::CraftPhase::Pad)
                        continue;
                    const V3 mid = ld(p.o) + ld(p.up) * s.middle;
                    if (std::min(mid.z, span - mid.z) > 650.0 || std::hypot(mid.x, mid.y) > 250.0) continue;
                    // (Standing at the gallery, once is enough.)
                    if (p.berthed && std::fmod(u, 60.0) >= 0.05) continue;
                    for (const Dot& d : at_end[mid.z > 0.5 * span]) {
                        if (norm(d.p - mid) > gap + 12.0) continue;
                        const double g = hull_distance(s, p, d.p) - d.r;
                        if (g < gap) {
                            gap = g;
                            std::snprintf(buf, sizeof buf, "craft %d %s at %.1f s, %.0f m in", c, phase_name(p.phase), u, d.p.z);
                            where_pipe = buf;
                        }
                    }
                }
            std::snprintf(buf, sizeof buf, "at least %.1f m (%s)", gap, where_pipe.c_str());
            check(gap > 5.0, "the craft clear the pipes on the struts", buf);
        }
        std::snprintf(buf, sizeof buf, "%d points in the drum's skin outside an open trap door%s%s; at least %.2f m inside "
                      "its edges", bad_skin, bad_skin ? ", first " : "", where.c_str(), skin_margin);
        check(bad_skin == 0 && skin_margin > 0.5, "out through the trap door", buf);
        std::snprintf(buf, sizeof buf, "%d points outside the ring; at least %.2f m inside it", bad_ring, ring_margin);
        check(bad_ring == 0 && ring_margin > 2.0, "in through the ring in the glass end", buf);
        std::snprintf(buf, sizeof buf, "%d points at the shell or its collar, %d in the drum short of the bays", bad_shell,
                      bad_hangar);
        check(bad_shell == 0 && bad_hangar == 0, "the craft keep to the hangar", buf);
        std::snprintf(buf, sizeof buf, "trusses %.1f m (%s), the column's cap %.1f m", truss_gap, where_truss.c_str(), cap_gap);
        check(truss_gap > 5.0 && cap_gap > 10.0, "the craft clear the trusses and the cap", buf);
    }

    // -- Clearance from the hull, the mountains and the city: each pad's route, every 0.1 s ----------
    {
        double least = 1e9, least_away = 1e9, hull = 1e9;
        std::string where;
        const double R = m.radius;
        std::set<int> flown;       // one to each pad, and one that has none
        for (int c = 0; c < n_craft; ++c) {
            if (!flown.insert(craft.pad(c)).second) continue;
            const bool padded = craft.pad(c) >= 0;
            const world::LandingPad& pad = m.pads[static_cast<size_t>(std::max(0, craft.pad(c)))];
            const double t0 = craft.release(c);
            for (double u = 0; u < craft.cycle(c); u += 0.1) {
                const game::CraftPose p = craft.pose(c, t0 + u);
                if (p.phase == game::CraftPhase::Bay || p.phase == game::CraftPhase::Dock || p.berthed) continue;
                for (const V3& q : hull_points(s, p)) {
                    double x, y, alt;
                    f.to_map({q.x, q.y, q.z}, x, y, alt);
                    // The end cap, beyond the end: out of the hub, how near its bowl.
                    const double beyond = std::max({0.0, y - m.map_h, -y});
                    if (alt < R - 60.0 && beyond > 0.0) hull = std::min(hull, R - std::hypot(beyond, R - alt));
                    if (alt > 1500.0) continue;    // over the highest peaks
                    const auto hit = cw.raycast_down(x, y, std::max(alt + 600.0, 1800.0));
                    const double gap = hit ? alt - hit->alt : alt;
                    const double from_pad = !padded ? 1e9 : std::hypot(world::wrap_dx(x - pad.x), y - pad.y);
                    if (gap < least) least = gap;
                    if (from_pad > 40.0 && gap < least_away) {
                        least_away = gap;
                        std::snprintf(buf, sizeof buf, "craft %d %s at %.1f s over (%.0f, %.0f)%s", c, phase_name(p.phase), u,
                                      x, y, hit && hit->building ? ", a building" : "");
                        where = buf;
                    }
                }
            }
        }
        std::snprintf(buf, sizeof buf, "%.1f m over the ground and buildings away from the pads (%s); %.2f m at the pads; "
                      "the hull %.0f m off", least_away, where.c_str(), least, hull);
        check(least > -0.05 && least_away > 5.0 && hull > 50.0, "the craft clear the hull and the ground", buf);
    }

    // -- On the pads ---------------------------------------------------------------------------------
    {
        double worst = 0;
        for (int c = 0; c < n_craft; ++c) {
            if (craft.pad(c) < 0) continue;
            const double t = start(c, game::CraftPhase::Pad) + 10.0;
            const game::CraftPose p = craft.pose(c, t);
            const world::LandingPad& pad = m.pads[static_cast<size_t>(craft.pad(c))];
            double x, y, alt;
            f.to_map({p.o[0], p.o[1], p.o[2]}, x, y, alt);
            worst = std::max({worst, std::hypot(world::wrap_dx(x - pad.x), y - pad.y), std::fabs(alt - pad.alt),
                              p.landed ? 0.0 : 1e3});
        }
        double off = 0;
        for (const world::LandingPad& pad : m.pads) {
            const auto hit = cw.raycast_down(pad.x, pad.y, pad.alt + 1.0);
            off = std::max(off, hit ? std::fabs(pad.alt - hit->alt) : 1e3);
        }
        std::snprintf(buf, sizeof buf, "feet within %.3f m of the pads' middles; the tops of all %zu within %.2f m of them", worst,
                      m.pads.size(), off);
        check(worst < 0.01 && m.pads.size() == 6 && off < 0.05, "the craft stand on their pads", buf);
    }

    // -- At the gallery: its glass, hoods, frame and doorways against the craft that come to them ----------------
    {
        const world::HubWorks& w = h.works;
        double worst = 0, moving = 1e9, standing = 1e9, ramp = 1e9;
        std::string where, where_ramp;
        std::vector<physics::Tri> tris;
        // The least distance from the works to a craft's outside, or (`door`) to the way in over its ramp, as tall as
        // a head goes: each triangle quartered down to 15 cm, wherever it could still be the nearest.
        const auto gap_at = [&](const game::CraftPose& p, bool door) {
            const V3 mid = ld(p.o) + ld(p.up) * s.middle, q = from_south(mid);     // its own inverse
            tris.clear();
            hubs.axis_solids(south).gather(q.x, q.y, q.z, 14.0f, tris);
            double least = 3.0;      // m: farther counts as that
            const auto off = [&](V3 at) {
                const V3 hp = from_south(q + at);
                if (!door) return hull_distance(s, p, hp);
                const V3 d = hp - ld(p.o);
                const double y = dot(d, ld(p.fwd)), z = dot(d, ld(p.up));
                return std::hypot(std::max(0.0, std::fabs(dot(d, ld(p.right))) - 0.6), std::max({0.0, s.aisle[1] - y, y - 9.5}),
                                  std::max({0.0, s.floor + 0.1 - z, z - s.floor - 1.9}));
            };
            const auto search = [&](const auto& self, V3 a, V3 b, V3 c) -> void {
                const V3     m3 = (a + b + c) * (1.0 / 3.0);
                const double r = std::max({norm(a - m3), norm(b - m3), norm(c - m3)}), d = off(m3);
                if (d - r >= least) return;
                least = std::min(least, d);
                if (r < 0.15) return;
                const V3 ab = (a + b) * 0.5, bc = (b + c) * 0.5, ca = (c + a) * 0.5;
                self(self, ab, bc, ca), self(self, a, ab, ca), self(self, ab, b, bc), self(self, ca, bc, c);
            };
            for (const physics::Tri& t : tris)
                search(search, {t.a[0], t.a[1], t.a[2]}, {t.b[0], t.b[1], t.b[2]}, {t.c[0], t.c[1], t.c[2]});
            return least;
        };
        std::set<int> seen;
        for (int c = 0; c < n_craft; ++c) {
            const int b = craft.berth_of(c);
            if (b < 0) continue;
            const double at = start(c, game::CraftPhase::Berth), stay = craft.leg(c, game::CraftPhase::Berth);
            const game::CraftPose p = craft.pose(c, at + 0.5 * stay);
            const V3 mid = from_south(ld(p.o) + ld(p.up) * s.middle);
            const double a = craft.berth_angle(b), da = std::remainder(std::atan2(mid.y, mid.x) - a, 2.0 * k_pi);
            // Feet out, nose at the glass.
            const V3 feet = from_south(ld(p.o)), nose = V3{p.fwd[0], -p.fwd[1], -p.fwd[2]};
            worst = std::max({worst, std::fabs(da) * w.berth_rest, std::fabs(std::hypot(feet.x, feet.y) - w.berth_rest),
                              std::fabs(mid.z - w.berth_middle), norm(nose - V3{0, 0, -1}), p.berthed ? 0.0 : 1e3});
            if (!seen.insert(b).second) continue;
            standing = std::min(standing, gap_at(p, false));
            if (const double r0 = gap_at(p, true); r0 < ramp) {
                ramp = r0;
                where_ramp = "berth " + std::to_string(b);
            }
            for (double u = 1.0; u < 60.0; u += u < 20 ? 0.5 : 1.0)
                for (const double t : {at - u, at + stay + u}) {
                    const double g = gap_at(craft.pose(c, t), false);
                    if (g < moving) {
                        moving = g;
                        std::snprintf(buf, sizeof buf, "craft %d, %.1f s %s", c, u, t < at ? "before" : "after");
                        where = buf;
                    }
                }
        }
        std::snprintf(buf, sizeof buf, "within %.3f m of the berths' places; %.2f m from the works standing, %.2f m moving (%s); %s the way in",
                      worst, standing, moving, where.c_str(), ramp > 0 ? "nothing in" : ("something in " + where_ramp + "'s").c_str());
        check(worst < 0.02 && standing > 0.05 && moving > 0.05 && ramp > 0, "the craft stand at the gallery", buf);

        // The doorways: shut but while a craft stands there with its ramp down.
        int wrong = 0;
        for (double t = 0; t < craft.cycle(direct[0]); t += 0.25)
            for (int b = 0; b < craft.berths(); ++b) {
                bool down = false;
                for (int c = 0; c < n_craft; ++c)
                    if (craft.berth_of(c) == b && craft.pose(c, t).berthed && craft.pose(c, t).door > 0.49f) down = true;
                if (craft.berth_gate(b, t) > 0 && !down) ++wrong;
            }
        std::snprintf(buf, sizeof buf, "open %d times with no craft there", wrong);
        check(wrong == 0, "the gallery's doorways", buf);
    }

    // -- Apart from one another ---------------------------------------------------------------------
    {
        double least = 1e9;
        std::string where;
        const double t0 = craft.release(0);
        const size_t n = craft.count();
        std::vector<V3> mid(n);
        for (double u = 0; u < cycle; u += 0.1) {
            for (size_t c = 0; c < n; ++c) {
                const game::CraftPose p = craft.pose(static_cast<int>(c), t0 + u);
                mid[c] = ld(p.o) + ld(p.up) * s.middle;
            }
            for (size_t a = 0; a < n; ++a)
                for (size_t b = a + 1; b < n; ++b) {
                    const double d = norm(mid[a] - mid[b]);
                    if (d < least) {
                        least = d;
                        std::snprintf(buf, sizeof buf, "craft %zu (%s) and %zu (%s)", a,
                                      phase_name(craft.phase(static_cast<int>(a), t0 + u)), b,
                                      phase_name(craft.phase(static_cast<int>(b), t0 + u)));
                        where = buf;
                    }
                }
        }
        const double room = std::hypot(s.length, s.span, s.height);   // two half-diagonals
        std::snprintf(buf, sizeof buf, "middles at least %.1f m apart (%s); their boxes need %.1f", least, where.c_str(), room);
        check(least > room + 2.0, "the craft keep apart", buf);
    }

    // -- Docking: past the harness, under its clamps, taken and lowered ------------------------------
    {
        // In the bay's frame: radius out from the axis, round the floor, along z. The craft's box
        // there, its feet out; the harness's, from the model's (tools/forma_hub.py: beam to clamps).
        double gap_before = 1e9, gap_after = 0;
        const double dock_from = start(0, game::CraftPhase::Dock), dock = craft.leg(0, game::CraftPhase::Dock);
        const double h_out = h.hangar.harness + 0.2 + 0.9;   // the clamps' tips, holding a craft at rest
        for (double t = dock_from; t < dock_from + dock; t += 0.02) {
            const game::CraftPose p = craft.pose(0, t);
            if (p.phase != game::CraftPhase::Dock) continue;
            const game::BayState bs = craft.bay(0, t);
            const double phi = world::drum_angle(h.spin, omega, in, t) + 0.0;
            const V3 er{std::cos(phi), std::sin(phi), 0}, et = V3{-std::sin(phi), std::cos(phi), 0} * double(in);
            const V3 o = ld(p.o);
            const double rho_feet = dot(o, er), q = dot(o, et);
            const double c_in = rho_feet - h.hangar.lugs;     // its lugs' tops
            const double r_out = h_out + bs.beam;
            const double half_h = 1.3, half_c = 0.5 * s.span;
            // Apart round the floor, or apart radially: the larger is the gap.
            const double round_gap = std::fabs(q) - half_c - half_h;
            // Its lugs out past the clamps, or its feet in from the beam's inner face.
            const double radial    = std::max(c_in - r_out, h.hangar.beam[0] - 0.35 + bs.beam - rho_feet);
            const double gap = std::max(round_gap, radial);
            const double u = t - dock_from;
            // The moves: aside, out, back under the beam (10 + 30 + 10 s); the clamps close (2 s).
            if (u < 50.0) gap_before = std::min(gap_before, gap);
            if (u > 52.1) gap_after = std::max(gap_after, std::fabs(c_in - r_out));
        }
        std::snprintf(buf, sizeof buf, "at least %.2f m from the harness coming in; the clamps on its lugs within %.3f m after",
                      gap_before, gap_after);
        check(gap_before > 0.5 && gap_after < 0.01, "a craft docks under its harness", buf);
    }

    // -- Riding ---------------------------------------------------------------------------------------
    Sim sim(cw, m);
    sim.hubs = &hubs;
    double clock = 0;
    float  pen = 0;
    // Walks `forward` toward `yaw` for `secs`; getting on or off a craft, the look is carried into the
    // new frame's axes, as main.cpp does, so that one keeps walking the same way.
    auto run = [&](double secs, float forward, float yaw) {
        game::PlayerInput pin;
        pin.forward = forward;
        pin.yaw     = yaw;
        std::vector<physics::Tri> tris;
        for (double t = 0; t < secs - 1e-9; t += 1.0 / 60.0) {
            const double step = std::min(1.0 / 60.0, secs - t);
            clock += step;
            hubs.clock = craft.clock = clock;
            const int before = game::player_craft(sim.reg, sim.player).craft;
            game::update_player(sim.reg, sim.player, pin, cw, sim.frame, sim.map_h, step, nullptr, &hubs, &craft,
                                m.column_gap);
            const game::CraftPlace r = game::player_craft(sim.reg, sim.player);
            if (r.craft != before) {
                const double x = sim.view().x;
                double d[3] = {std::sin(pin.yaw), std::cos(pin.yaw), 0.0};
                if (before >= 0) craft.look_from_cabin(before, pin.yaw, 0.0f, x, clock, d);
                float pitch = 0;
                if (r.craft >= 0) craft.look_in_cabin(r.craft, d, x, clock, pin.yaw, pitch);
                else pin.yaw = static_cast<float>(std::atan2(d[0], d[1]));
            }
            if (r.craft >= 0 && game::player_seat(sim.reg, sim.player) < 0) {     // seated, nobody is simulated
                tris.clear();
                game::CabinWorld(craft.shape(r.craft), craft.pose(r.craft, clock).door).gather(r.x, r.y, r.z, 1.0f, tris);
                pen = std::max(pen, physics::capsule_penetration(tris, {}));
            }
        }
    };
    const double deeper_yaw = in < 0 ? k_pi : 0.0;     // toward the hangar's end in the drum's map
    const int c0 = 0;
    // In its bay 12 s, door down, gate open: from in front of the gate up the ramp into the cabin.
    clock = start(c0, game::CraftPhase::Bay) + 12.0 - cycle;
    hubs.clock = craft.clock = clock;
    {
        double left = 0;
        const game::CraftPhase ph = craft.phase(c0, clock, &left);
        game::place_in_hub(sim.reg, sim.player, m.radius, hubs, {north, 0.0, in * (h.hangar.gate_z - 3.0), 0.0});
        run(0.5, 0, 0);
        run(6.0, 1.0f, static_cast<float>(deeper_yaw));
        const game::CraftPlace r = game::player_craft(sim.reg, sim.player);
        std::snprintf(buf, sizeof buf, "craft %d (%s, %.0f s left, gate %.2f): aboard %d at (%.2f, %.2f, %.2f)", c0,
                      phase_name(ph), left, craft.bay(c0, clock).gate, r.craft, r.x, r.y, r.z);
        check(ph == game::CraftPhase::Bay && r.craft == c0 && std::fabs(r.z - s.floor) < 0.05, "aboard a craft at its gate", buf);
    }
    // Down to its pad, standing.
    {
        const game::CraftPlace at = game::player_craft(sim.reg, sim.player);
        double to_pad = 0;
        craft.phase(c0, clock, &to_pad);
        double drift = 0, low = 1e9, high = -1e9, float_high = -1e9;
        std::string rose;
        bool   off = false;
        pen = 0;
        const double until = clock + to_pad + craft.leg(c0, game::CraftPhase::Drop) + craft.leg(c0, game::CraftPhase::Out) + 6.0;
        while (clock < until) {
            run(0.25, 0, 0);
            const game::CraftPlace r = game::player_craft(sim.reg, sim.player);
            if (r.craft != c0) {
                off = true;
                break;
            }
            drift = std::max(drift, std::hypot(r.x - at.x, r.y - at.y));
            const game::CraftPhase ph = craft.phase(c0, clock);
            // On the floor wherever they weigh much; beside the axis they may float a little.
            const double at[3] = {r.x, r.y, r.z};
            const physics::Carrier k = craft.carrier(c0, at, clock);
            const bool heavy = std::sqrt(double{k.a[0]} * k.a[0] + double{k.a[1]} * k.a[1] + double{k.a[2]} * k.a[2]) > 0.4 * k_g;
            if (ph != game::CraftPhase::Drop && ph != game::CraftPhase::Bay) float_high = std::max(float_high, r.z);
            if (ph != game::CraftPhase::Drop && ph != game::CraftPhase::Bay && heavy) {
                low  = std::min(low, r.z);
                if (r.z > high) {
                    high = r.z;
                    double left = 0;
                    craft.phase(c0, clock, &left);
                    std::snprintf(buf, sizeof buf, " (highest in %s, %.1f s before its end)", phase_name(ph), left);
                    rose = buf;
                }
            }
        }
        const game::CraftPose p = craft.pose(c0, clock);
        std::snprintf(buf, sizeof buf, "%s; drifted %.2f m on the floor; feet %.3f-%.3f m up weighing 0.4 g or more%s, at most %.2f "
                      "floating; penetration %.3f m; now %s, door %.2f", off ? "thrown out" : "aboard all the way", drift, low,
                      high, rose.c_str(), float_high, pen,
                      phase_name(p.phase), p.door);
        check(!off && drift < 1.0 && low > s.floor - 0.05 && high < s.floor + 0.05 && float_high < s.ceiling - 1.8 + 0.05 && pen < 0.02
                  && p.landed && p.door > 0.99,
              "riding a craft down to its pad", buf);
    }
    // Off down the ramp onto the pad; and back up it.
    {
        run(4.0, 1.0f, 0.0f);    // toward its nose, and a couple of metres past the ramp
        const game::CraftPlace r = game::player_craft(sim.reg, sim.player);
        const game::PlayerView v = sim.view();
        const world::LandingPad& pad = m.pads[static_cast<size_t>(craft.pad(c0))];
        std::snprintf(buf, sizeof buf, "aboard %d; at (%.1f, %.1f), %.2f m over the pad's top, %.1f m from its middle%s", r.craft,
                      v.x, v.y, v.alt - pad.alt, std::hypot(world::wrap_dx(v.x - pad.x), v.y - pad.y),
                      v.grounded ? ", standing" : "");
        check(r.craft < 0 && std::fabs(v.alt - (pad.alt - 0.02)) < 0.1 && v.grounded, "off a craft onto its pad", buf);
        // Turn round toward the pad's middle, and back up the ramp.
        const float back = static_cast<float>(std::atan2(world::wrap_dx(pad.x - v.x), pad.y - v.y));
        run(5.0, 1.0f, back);
        const game::CraftPlace again = game::player_craft(sim.reg, sim.player);
        std::snprintf(buf, sizeof buf, "aboard %d at (%.2f, %.2f, %.2f), door %.2f", again.craft, again.x, again.y, again.z,
                      craft.pose(c0, clock).door);
        check(again.craft == c0 && std::fabs(again.z - s.floor) < 0.05, "aboard a craft on its pad", buf);
    }
    // Back to the hub and its bay; out at its door into the drum, and through the gate.
    {
        double to_bay = 0;
        game::CraftPhase ph = craft.phase(c0, clock, &to_bay);
        bool off = false;
        int  loose = 0, held = 0;      // steps in flight back not seated, and seated
        pen = 0;
        const double until = clock + to_bay + craft.leg(c0, game::CraftPhase::Back) + craft.leg(c0, game::CraftPhase::Axis) +
                             craft.leg(c0, game::CraftPhase::Dock) + 8.0;
        while (clock < until) {
            // Trying to walk all the way once it is off (on its pad they would walk out at the door): held in a
            // seat, they go nowhere.
            run(0.25, game::craft_holds_riders(craft, c0, clock) ? 1.0f : 0.0f, 0.0f);
            if (game::player_craft(sim.reg, sim.player).craft != c0) {
                off = true;
                break;
            }
            if (game::craft_holds_riders(craft, c0, clock))
                ++(game::player_seat(sim.reg, sim.player) >= 0 && game::player_held(sim.reg, sim.player) ? held : loose);
        }
        ph = craft.phase(c0, clock);
        const bool still = game::player_seat(sim.reg, sim.player) >= 0, freed = !game::player_held(sim.reg, sim.player);
        std::snprintf(buf, sizeof buf, "%s; held in a seat %d of %d steps of the flight back, then %s; penetration %.3f m; "
                      "now %s, door %.2f, gate %.2f", off ? "thrown out" : "aboard all the way", held, held + loose,
                      still && freed ? "free to stand" : still ? "still held" : "not seated", pen, phase_name(ph),
                      craft.pose(c0, clock).door, craft.bay(c0, clock).gate);
        check(!off && pen < 0.02 && ph == game::CraftPhase::Bay && loose == 0 && held > 100 && still && freed,
              "riding a craft back to its bay, seated", buf);
        game::stand(sim.reg, sim.player, nullptr, &craft, sim.frame.radius);
        run(8.0, 1.0f, 0.0f);
        const game::DrumPlace d = sim.in_hub();
        std::snprintf(buf, sizeof buf, "in hub %d at %.2f round, %.2f in (the gate at %.2f)", d.hub, d.x, in * d.y,
                      double{h.hangar.gate_z});
        check(d.hub == north && in * d.y < h.hangar.gate_z - 0.5 && std::fabs(d.alt) < 0.05, "off a craft in its bay", buf);
    }
    // The gate, shut, keeps one out of the bay.
    {
        const double t_out = craft.release(1) + 30.0;       // craft 1 flying out: its gate shut
        clock = t_out;
        hubs.clock = craft.clock = clock;
        const double x1 = hubs.wrap(north) * craft.bay_of(1) / h.hangar.bays;
        game::place_in_hub(sim.reg, sim.player, m.radius, hubs, {north, x1, in * (h.hangar.gate_z - 3.0), 0.0});
        run(0.5, 0, 0);
        run(4.0, 1.0f, static_cast<float>(deeper_yaw));
        const game::DrumPlace d = sim.in_hub();
        const double want = h.hangar.gate_z - h.hangar.gate_leaf - 0.3;
        std::snprintf(buf, sizeof buf, "stopped %.3f m in (the gate's face %.3f less a capsule's radius: %.3f)", in * d.y,
                      double{h.hangar.gate_z - h.hangar.gate_leaf}, want);
        check(d.hub == north && std::fabs(in * d.y - want) < 0.05, "a shut gate", buf);
    }
    // Left in a bay when its craft goes: out through the trap door with it.
    {
        const int c = 2;
        const double x2 = hubs.wrap(north) * craft.bay_of(c) / h.hangar.bays + 7.5;    // on a leaf, beside the craft
        clock = craft.release(c) - 11.0;
        hubs.clock = craft.clock = clock;
        game::place_in_hub(sim.reg, sim.player, m.radius, hubs, {north, x2, in * h.hangar.middle, 0.0});
        run(0.5, 0, 0);
        const bool stood = sim.in_hub().hub == north && std::fabs(sim.in_hub().alt) < 0.1;
        // How fast they fall at the most: in the second cylinder, which throws them the other way, one of the column's
        // trusses is in the way after a few metres.
        double fell = 0;
        for (int k = 0; k < 28; ++k) {
            run(0.5, 0, 0);
            if (sim.in_hub().hub < 0) fell = std::max(fell, -double{sim.view().v[2]});
        }
        const game::PlayerView v = sim.view();
        const double rho = m.radius - v.alt;
        std::snprintf(buf, sizeof buf, "%s on the leaf; then in hub %d, %.1f m from the axis, having fallen at %.1f m/s", stood ? "stood" : "fell",
                      sim.in_hub().hub, rho, fell);
        check(stood && sim.in_hub().hub < 0 && rho > h.floor_radius + 1.0 && fell > 5.0, "out through an open trap door", buf);
    }
    // -- To the gallery -------------------------------------------------------------------------------------------
    const auto& fs = hubs.axis_frame(south);
    const auto eyes = [&] {
        const auto& pos = sim.reg.get<ecs::CylindricalPosition>(sim.player);
        const world::HubPoint q = fs.from_map(pos.theta * m.radius, pos.z, m.radius - pos.r);
        return V3{q.x, q.y, q.z};
    };
    // Afloat at the eyes' place, on the way to `to` (the south end's frame) at v m/s.
    const auto drift_to = [&](V3 to, double v) {
        const V3 at = eyes(), d = (to - at) * (1.0 / std::max(1e-6, norm(to - at)));
        const double x = sim.reg.get<ecs::CylindricalPosition>(sim.player).theta * m.radius;
        double l[3], g[3];
        fs.dir_to_local({d.x * v, d.y * v, d.z * v}, x, l);
        fs.dir_to_local({d.x, d.y, d.z}, x, g);
        sim.reg.get<ecs::Velocity>(sim.player) = {static_cast<float>(l[0]), static_cast<float>(l[1]), static_cast<float>(l[2])};
        game::set_float_look(sim.reg, sim.player, m.radius, static_cast<float>(std::atan2(g[0], g[1])),
                             static_cast<float>(std::asin(std::clamp(g[2], -1.0, 1.0))));
    };
    // Goes there, aiming again every quarter of a second; how near it came.
    const auto float_to = [&](V3 to, double near, double secs) {
        double t = 0;
        for (; t < secs && norm(to - eyes()) > near; t += 0.25) {
            drift_to(to, 1.2);
            run(0.25, 0, 0);
        }
        return norm(to - eyes());
    };
    const auto in_ring = [&](V3 p) {
        const float* g = h.works.gallery;
        const double rho = std::hypot(p.x, p.y);
        return rho > g[0] && rho < g[1] && p.z > g[2] && p.z < g[3];
    };
    // From a south pad: up the ramp, seated and held once the door is shut, let go at the berth; up from the seat,
    // afloat, out at the door and into the gallery; back in, and off with the craft again.
    {
        const int c = shuttles[0];
        const world::LandingPad& pad = m.pads[static_cast<size_t>(craft.pad(c))];
        clock = start(c, game::CraftPhase::Pad) + 15.0;
        hubs.clock = craft.clock = clock;
        game::place_player(sim.reg, sim.player, m.radius, pad.x, pad.y + craft.along_map(c) * 9.4, pad.alt, nullptr, &hubs);
        run(0.5, 0, 0);
        const bool out_front = game::player_craft(sim.reg, sim.player).craft < 0;
        run(3.5, 1.0f, craft.along_map(c) > 0 ? static_cast<float>(k_pi) : 0.0f);
        const int got = game::player_craft(sim.reg, sim.player).craft;
        std::snprintf(buf, sizeof buf, "%s in front of its ramp, then aboard %d", out_front ? "stood" : "didn't stand", got);
        check(out_front && got == c, "aboard a shuttle at a south pad", buf);

        int loose = 0, held = 0;
        bool off = false;
        const double at = start(c, game::CraftPhase::Berth);
        while (clock < at + 8.0) {
            run(0.25, 0, 0);
            if (game::player_craft(sim.reg, sim.player).craft != c) {
                off = true;
                break;
            }
            if (game::craft_holds_riders(craft, c, clock)) ++(game::player_held(sim.reg, sim.player) ? held : loose);
        }
        const bool freed = !off && game::player_seat(sim.reg, sim.player) >= 0 && !game::player_held(sim.reg, sim.player);
        std::snprintf(buf, sizeof buf, "%s; held in a seat %d of %d steps; at the gallery %s", off ? "thrown out" : "aboard all the way",
                      held, held + loose, freed ? "free to get up" : "not freed");
        check(!off && loose == 0 && held > 700 && freed, "riding a shuttle up to the gallery", buf);

        game::stand(sim.reg, sim.player, nullptr, &craft, sim.frame.radius);
        run(1.0, 0, 0);
        const bool afloat = game::player_floating(sim.reg, sim.player) && game::floating_in(sim.reg, sim.player, hubs, craft).has_value();
        // Along the aisle to the doorway and through it.
        const double a = craft.berth_angle(craft.berth_of(c)), z1 = h.works.gallery[3];
        const double line = h.works.berth_rest - s.floor - 1.05;       // half way up the cabin
        const auto on_line = [&](double z) { return V3{line * std::cos(a), line * std::sin(a), z}; };
        const double aisle = float_to(on_line(h.works.berth_middle - 4.0), 0.5, 25.0);
        const double inside = float_to(on_line(z1 - 3.0), 0.5, 25.0);
        const V3 e = eyes();
        std::snprintf(buf, sizeof buf, "%s in the cabin; %.1f m from the door's line, then %.1f m from a place in the gallery, at (%.1f, %.1f, %.1f)",
                      afloat ? "afloat" : "not afloat", aisle, inside, e.x, e.y, e.z);
        check(afloat && in_ring(e) && inside < 0.6, "floating off into the gallery", buf);

        // And in again: sitting down by hand, then up, and left afloat in the cabin when it goes, with a balloon.
        float_to(on_line(z1 + 1.0), 0.5, 20.0);
        const double back = float_to(on_line(h.works.berth_middle - 1.5), 0.5, 25.0);
        const auto here = game::floating_in(sim.reg, sim.player, hubs, craft);
        bool sat = false;
        if (here) {
            const int k = game::nearest_free_seat(s.seats, game::craft_key(c), game::k_craft_riders, here->x, here->y);
            game::sit_in_berth(sim.reg, sim.player, craft, *here, k);
            run(0.5, 0, 0);
            sat = game::player_seat(sim.reg, sim.player) == k && !game::player_held(sim.reg, sim.player);
            game::stand(sim.reg, sim.player, nullptr, &craft, sim.frame.radius);
            run(0.5, 0, 0);
        }
        const bool up = game::player_floating(sim.reg, sim.player);
        game::ThrownWorld tw;
        tw.collision = &cw, tw.frame = &sim.frame, tw.map_h = m.map_h, tw.hubs = &hubs, tw.craft = &craft;
        game::throw_one(sim.reg, sim.player, m.radius, game::ThrownKind::ball, 0.0f, 0.0f, 0.02f, &craft);
        const double leave = start(c, game::CraftPhase::Berth) + craft.leg(c, game::CraftPhase::Berth);
        while (clock < leave + 40.0) {
            run(1.0 / 30.0, 0, 0);
            tw.clock = clock;
            game::update_thrown(sim.reg, sim.player, tw, 1.0 / 30.0);
        }
        int with = 0, balls = 0;
        for (const auto b : sim.reg.view<game::Thrown>()) {
            ++balls;
            if (sim.reg.get<ecs::InCraft>(b).craft == c) ++with;
        }
        game::clear_thrown(sim.reg);
        const int now = game::player_craft(sim.reg, sim.player).craft;
        std::snprintf(buf, sizeof buf, "%.1f m from a place in the cabin; %s, %s up again; when it left aboard %d, %s, with %d of %d balls", back,
                      sat ? "sat down" : "didn't sit", up ? "afloat" : "not afloat", now,
                      game::player_held(sim.reg, sim.player) ? "held in a seat" : "loose", with, balls);
        check(back < 0.6 && sat && up && now == c && game::player_held(sim.reg, sim.player) && with == 1 && balls == 1,
              "leaving the gallery with a craft", buf);
    }
    // Direct from the hub, from the bay's door shutting to the gallery and home.
    {
        const int c = direct[0];
        clock = craft.release(c) - 20.0;
        hubs.clock = craft.clock = clock;
        game::board_craft(sim.reg, sim.player, m.radius, craft, {c, s.aisle[0], s.aisle[1], s.aisle[2]});
        int loose = 0, held = 0;
        bool off = false, let_go = false;
        while (clock < craft.release(c) - 20.0 + craft.cycle(c)) {
            run(0.5, 0, 0);
            if (game::player_craft(sim.reg, sim.player).craft != c) {
                off = true;
                break;
            }
            if (game::craft_holds_riders(craft, c, clock)) ++(game::player_held(sim.reg, sim.player) ? held : loose);
            else if (craft.phase(c, clock) == game::CraftPhase::Berth) let_go = !game::player_held(sim.reg, sim.player);
        }
        std::snprintf(buf, sizeof buf, "%s; held in a seat %d of %d steps; %s at the gallery; back in %s", off ? "thrown out" : "aboard all the way",
                      held, held + loose, let_go ? "free" : "held", phase_name(craft.phase(c, clock)));
        check(!off && loose == 0 && held > 1500 && let_go && craft.phase(c, clock) == game::CraftPhase::Bay,
              "to the gallery and back, direct", buf);
    }
    // What a step costs aboard, walking in the aisle in flight.
    {
        const double t = craft.release(3) + 60.0;
        clock = t;
        hubs.clock = craft.clock = clock;
        game::board_craft(sim.reg, sim.player, m.radius, craft, {3, s.aisle[0], s.aisle[1] - 4.0, s.aisle[2]});
        game::PlayerInput pin;
        pin.forward = 1;
        pin.right   = 0.2f;
        const auto w0 = std::chrono::steady_clock::now();
        for (int k = 0; k < 1200; ++k) {
            clock += 1.0 / 120.0;
            hubs.clock = craft.clock = clock;
            game::update_player(sim.reg, sim.player, pin, cw, sim.frame, sim.map_h, 1.0 / 120.0, nullptr, &hubs, &craft,
                                m.column_gap);
        }
        const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - w0).count() / 1200.0;
        std::snprintf(buf, sizeof buf, "%.0f us a step; still aboard %d", us, game::player_craft(sim.reg, sim.player).craft);
        check(us < 300.0 && game::player_craft(sim.reg, sim.player).craft == 3, "a step aboard a craft", buf);
    }
}
