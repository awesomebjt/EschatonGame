// The hubs' frame (world/hub.h): round trips to map space, the basis the renderer places them by,
// and which way the drums turn.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <numbers>

#include "ecs/components/spatial.h"
#include "render/culling.h"
#include "sim.h"
#include "world/hub.h"
#include "world/hub_interior.h"
#include "world/wrap.h"

void check_hubs(const world::Manifest& m)
{
    char buf[256];
    if (!m.hubs) {
        check(false, "the manifest has hubs", "no hubs block; rerun export_chunks.py");
        return;
    }
    const world::HubManifest& h = *m.hubs;
    const double omega = physics::RotatingFrame::for_radius(m.radius).omega;
    for (const world::HubEnd& e : h.ends) {
        const world::HubFrame f{m.radius, e.apex_y, e.inward};
        const double end = e.inward < 0 ? m.map_h : 0.0;

        // The apex is R beyond the end, on the axis; going in from it heads back over the map.
        double x, y, alt;
        f.to_map({0.0, -1.0, 0.0}, x, y, alt);
        double in_x, in_y, in_alt;
        f.to_map({0.0, -1.0, 100.0}, in_x, in_y, in_alt);
        std::snprintf(buf, sizeof buf, "apex y %.2f (end %.0f), 100 m in: y %.2f", y, end, in_y);
        // (The manifest has apex_y to a tenth of a millimetre.)
        check(std::fabs(std::fabs(y - end) - m.radius) < 1e-3 && std::fabs(alt - (m.radius - 1.0)) < 1e-9
                  && std::fabs(std::fabs(in_y - end) - (m.radius - 100.0)) < 1e-3,
              (e.name + " hub: apex and inward").c_str(), buf);

        // Round trips, and true metres: a step across the hub is a step in the habitat.
        double worst = 0, stretch = 0;
        for (int k = 0; k < 200; ++k) {
            const double a = 0.37 * k, rho = 0.5 + 0.25 * k, z = 0.9 * k;
            const world::HubPoint p{rho * std::cos(a), rho * std::sin(a), z};
            f.to_map(p, x, y, alt);
            const world::HubPoint q = f.from_map(x, y, alt);
            worst = std::max({worst, std::fabs(q.x - p.x), std::fabs(q.y - p.y), std::fabs(q.z - p.z)});
            // 1 cm along the local map axes, measured in the hub's frame.
            const double r = m.radius - alt;
            const world::HubPoint ax = f.from_map(x + 0.01 * m.radius / r, y, alt);
            const world::HubPoint ay = f.from_map(x, y + 0.01, alt);
            const world::HubPoint az = f.from_map(x, y, alt + 0.01);
            for (const world::HubPoint& o : {ax, ay, az})
                stretch = std::max(stretch, std::fabs(std::hypot(o.x - q.x, o.y - q.y, o.z - q.z) - 0.01));
        }
        std::snprintf(buf, sizeof buf, "worst %.2g m, steps off by %.2g m in 1 cm", worst, stretch);
        check(worst < 1e-6 && stretch < 1e-6, (e.name + " hub: map round trip").c_str(), buf);

        // The renderer's basis puts a hub point where cylinder.sh puts the same point from the map,
        // for a camera on the floor below, in the hub and far down the habitat.
        double off = 0;
        const double cams[3][3] = {{5000.0, end - e.inward * 3000.0, 300.0},
                                   {12550.0, e.apex_y + e.inward * 120.0, m.radius - 46.0},
                                   {20000.0, end + e.inward * 25000.0, 2.0}};
        for (const auto& cam : cams) {
            const world::HubBasis b = world::hub_basis(f, cam[0], cam[1], cam[2]);
            for (int k = 0; k < 50; ++k) {
                const double a = 1.3 * k;
                const world::HubPoint p{(1.0 + k) * std::cos(a), (1.0 + k) * std::sin(a), 3.6 * k};
                double r[3];
                for (int i = 0; i < 3; ++i) r[i] = b.origin[i] + p.x * b.x[i] + p.y * b.y[i] + p.z * b.z[i];
                f.to_map(p, x, y, alt);
                float want[3];
                render::cyl_position(m.radius, cam[2], world::wrap_dx(x - cam[0]), y - cam[1], alt, want);
                off = std::max({off, std::fabs(r[0] - want[0]), std::fabs(r[1] - want[1]), std::fabs(r[2] - want[2])});
            }
        }
        std::snprintf(buf, sizeof buf, "worst %.3f m", off);
        check(off < 0.02, (e.name + " hub: render basis").c_str(), buf);

        // The drum turns the habitat's way (+z of its Cartesian frame, where the floor under map x = 0
        // moves toward +x), faster: seen from the shell, once every 2π / (spin − ω).
        const double dt = 0.01, t0 = 37.0;
        const double a0 = world::drum_angle(h.spin, omega, e.inward, t0);
        const double a1 = world::drum_angle(h.spin, omega, e.inward, t0 + dt);
        const world::HubPoint p0{h.floor_radius * std::cos(a0), h.floor_radius * std::sin(a0), 120.0};
        const world::HubPoint p1{h.floor_radius * std::cos(a1), h.floor_radius * std::sin(a1), 120.0};
        // The habitat's frame has y and z the hub's times inward.
        const double hx0 = p0.x, hy0 = e.inward * p0.y, hx1 = p1.x, hy1 = e.inward * p1.y;
        const double turn = (hx0 * hy1 - hy0 * hx1) / (h.floor_radius * h.floor_radius) / dt;
        std::snprintf(buf, sizeof buf, "%.4f rad/s about the habitat's axis (spin %.4f - omega %.4f)", turn, h.spin, omega);
        check(std::fabs(turn - (h.spin - omega)) < 1e-6, (e.name + " hub: the drum's turn").c_str(), buf);
    }

    // Half a g on the drum's floor, for one who stands still on it.
    const double g = h.spin * h.spin * h.floor_radius / 9.81;
    std::snprintf(buf, sizeof buf, "%.3f g at %.1f m", g, h.floor_radius);
    check(std::fabs(g - 0.5) < 0.005, "the Control Can's weight", buf);
}

// -- Walking in the drums -------------------------------------------------------------------------
// In the north hub's drum (game/hubs.h, physics/drum_collision.h): the frames agree with the
// habitat's, one stands, walks and jumps at half a g, the walls, doorways, furniture and ceiling stop
// them, and they cross the seam where the drum's map wraps.

namespace {

constexpr double k_pi = std::numbers::pi;

} // namespace

void check_hub_walk(const world::Manifest& m, const physics::CollisionWorld& cw)
{
    char buf[256];
    if (!m.hubs) return;
    std::vector<std::string> names;
    for (const world::HubEnd& e : m.hubs->ends) names.push_back(e.name);
    const auto interior = world::load_hub_interior(std::string(ASSETS_DIR) + "/models/hub", names);
    check(interior.has_value(), "the hubs' interiors load", "assets/models/hub/interior.json");
    if (!interior) return;
    game::HubSystem hubs;
    check(hubs.create(m, *interior), "the drums are walkable", "game::HubSystem::create");
    if (!hubs.enabled()) return;
    const auto start = hubs.spawn();
    check(start.has_value(), "a drum has a reception to start in", "interior.json's spawn");
    if (!start) return;
    const int    hub = start->at.hub;
    const int    s   = hubs.map(hub).inward;
    const double wrap = hubs.wrap(hub), sector = wrap / 6.0;
    const double near = interior->depth[0], far = interior->depth[1];
    hubs.clock = 1234.5;

    // The drum's map axes are the habitat's local map axes where it is: a step round it is a step
    // spinward, along it a step along map y, up up; and standing still one goes round with it.
    {
        const game::DrumPlace p{hub, 77.0, s * 130.0, 1.0};
        double x0, y0, a0;
        hubs.to_map(p, x0, y0, a0);
        double worst = 0;
        const double r = m.radius - a0;
        for (int k = 0; k < 3; ++k) {
            game::DrumPlace q = p;
            (k == 0 ? q.x : k == 1 ? q.y : q.alt) += 0.01;
            double x, y, a;
            hubs.to_map(q, x, y, a);
            const double d[3] = {world::wrap_dx(x - x0) * r / m.radius, y - y0, a - a0};
            // A step round is floor metres, shorter up toward the axis.
            const double want = k == 0 ? 0.01 * (interior->floor_radius - p.alt) / interior->floor_radius : 0.01;
            for (int i = 0; i < 3; ++i) worst = std::max(worst, std::fabs(d[i] - (i == k ? want : 0.0)));
        }
        const auto back = hubs.find(x0, y0, a0);
        const double off = back ? std::max({std::fabs(back->x - p.x), std::fabs(back->y - p.y), std::fabs(back->alt - p.alt)}) : 1e9;
        hubs.clock += 0.1;
        double x1, y1, a1;
        hubs.to_map(p, x1, y1, a1);
        hubs.clock -= 0.1;
        const double carried = world::wrap_dx(x1 - x0) * r / m.radius / 0.1;
        const double want    = (m.hubs->spin - physics::RotatingFrame::for_radius(m.radius).omega) * (interior->floor_radius - p.alt);
        std::snprintf(buf, sizeof buf, "axes off by %.1g m in 1 cm, round trip %.1g m; carried spinward at %.2f m/s (%.2f)",
                      worst, off, carried, want);
        check(worst < 1e-5 && off < 1e-6 && std::fabs(carried - want) < 0.02 && std::fabs(y1 - y0) < 1e-9,
              "a drum's map and the habitat's", buf);
        const bool none = !hubs.find(x0, y0, interior->ceiling + 0.5 + a0 - p.alt)       // over the ceiling
                          && !hubs.find(0.0, m.map_h * 0.5, 0.0);                          // the habitat's floor
        game::DrumPlace bay = p;
        bay.y = s * 40.0;
        double bx, by, ba;
        hubs.to_map(bay, bx, by, ba);
        check(none && !hubs.find(bx, by, ba), "only a drum's walkable space is a drum's",
              "not over its ceiling, nor in the bay, nor on the habitat's floor");
    }

    Sim sim(cw, m);
    sim.hubs = &hubs;
    auto depth_of = [&](const game::DrumPlace& p) { return s * p.y; };
    auto put = [&](double x, double depth, double alt = 0.02) {
        game::place_in_hub(sim.reg, sim.player, m.radius, hubs, {hub, x, s * depth, alt});
        sim.worst_penetration = 0;
    };
    // Yaw 0 looks along +map y: deeper in is yaw 0 where inward is +1, π at the north end.
    const double deeper = s > 0 ? 0.0 : k_pi, spinward = 0.5 * k_pi;

    // Standing in the reception.
    const double xc = start->at.x, d0 = depth_of(start->at);
    put(xc, d0);
    sim.run(2.0);
    game::DrumPlace at = sim.in_hub();
    std::snprintf(buf, sizeof buf, "hub %d at (%.3f, %.3f) alt %.3f, %s; penetration %.3f m", at.hub, at.x,
                  depth_of(at), at.alt, sim.view().grounded ? "grounded" : "airborne", sim.worst_penetration);
    check(at.hub == hub && std::fabs(at.x - xc) < 0.01 && std::fabs(depth_of(at) - d0) < 0.01 && std::fabs(at.alt) < 0.02
              && sim.view().grounded && sim.worst_penetration < 0.02,
          "standing in a drum's reception", buf);

    // A jump at half a g goes twice as high as at the floor of the habitat, under the ceiling.
    {
        double top = 0;
        game::queue_jump(sim.reg, sim.player);
        for (int k = 0; k < 150; ++k) {
            sim.run(1.0 / 60.0);
            top = std::max(top, sim.in_hub().alt);
        }
        const double want = 5.0 * 5.0 / (2.0 * m.hubs->spin * m.hubs->spin * interior->floor_radius);
        std::snprintf(buf, sizeof buf, "apex %.2f m (%.2f at half a g)", top, want);
        check(std::fabs(top - want) < 0.15 * want && sim.view().grounded, "a jump in a drum", buf);
    }

    // Walking spinward and back along the aisle between the benches.
    for (const double dir : {1.0, -1.0}) {
        put(xc, d0);
        sim.run(0.3);
        sim.run(3.0, 1.0, 0.0, static_cast<float>(dir > 0 ? spinward : -spinward));
        at = sim.in_hub();
        double moved = at.x - xc;
        moved -= wrap * std::round(moved / wrap);
        std::snprintf(buf, sizeof buf, "%.2f m round, %.3f m along, alt %.3f; penetration %.3f m", moved,
                      depth_of(at) - d0, at.alt, sim.worst_penetration);
        check(dir * moved > 10.5 && dir * moved < 12.5 && std::fabs(depth_of(at) - d0) < 0.05 && std::fabs(at.alt) < 0.02
                  && sim.worst_penetration < 0.02,
              dir > 0 ? "walking spinward in a drum" : "walking anti-spinward in a drum", buf);
    }

    // The steel wall: up the reception's middle line toward it, which stops one a capsule's radius off.
    put(xc, d0);
    sim.run(10.0, 1.0, 0.0, static_cast<float>(deeper + k_pi), false, true);
    at = sim.in_hub();
    std::snprintf(buf, sizeof buf, "stopped %.3f m in (the wall's face at %.2f); penetration %.3f m", depth_of(at), near,
                  sim.worst_penetration);
    check(std::fabs(depth_of(at) - (near + 0.3)) < 0.05 && sim.worst_penetration < 0.02, "the steel wall stops one", buf);

    // Through the bulkhead's doorway to the gates, and up to them: the bays beyond are the craft's. Where
    // there are craft the gates move with them and the craft check walks into them; the other hub's
    // (the south's, empty) are shut for good, the first wall past the bulkhead across a doorway's middle.
    {
        const int    other = 1 - hub;
        const double so    = hubs.map(other).inward;
        double       gate  = far;
        for (const world::HubBox& w : interior->ends[static_cast<size_t>(other)].walls) {
            const double from = std::min(so * w[2], so * w[3]);
            if (w[0] <= 0.0f && w[1] >= 0.0f && w[4] < 0.5f && w[5] > 1.5f && from > m.hubs->bulkhead + 0.5)
                gate = std::min(gate, from);
        }
        game::place_in_hub(sim.reg, sim.player, m.radius, hubs, {other, 0.0, so * d0, 0.02});
        sim.worst_penetration = 0;
        sim.run(8.0, 1.0, 0.0, static_cast<float>(so > 0 ? 0.0 : k_pi), false, true);
        at = sim.in_hub();
        std::snprintf(buf, sizeof buf, "hub %d, stopped %.3f m in (its gate at %.2f, the hangar's end at %.2f); "
                      "penetration %.3f m", at.hub, so * at.y, gate, far, sim.worst_penetration);
        check(at.hub == other && gate < far - 1.0 && std::fabs(so * at.y - (gate - 0.3)) < 0.05
                  && sim.worst_penetration < 0.02,
              "through a doorway to a shut gate", buf);
    }

    // Beside the doorway the bulkhead is a wall.
    const double bulk = m.hubs->bulkhead - 0.15;
    put(xc + 13.5, d0);
    sim.run(6.0, 1.0, 0.0, static_cast<float>(deeper), false, true);
    at = sim.in_hub();
    std::snprintf(buf, sizeof buf, "stopped %.3f m in (the bulkhead at %.2f)", depth_of(at), bulk);
    check(std::fabs(depth_of(at) - (bulk - 0.3)) < 0.05 && sim.worst_penetration < 0.02, "the bulkhead stops one", buf);

    // The reception desk, 5.5 m spinward, its 0.7 m depth round the drum.
    put(xc, d0 + 5.0);
    sim.run(4.0, 1.0, 0.0, static_cast<float>(spinward));
    at = sim.in_hub();
    std::snprintf(buf, sizeof buf, "stopped %.3f m round from the middle line (the desk's face at 5.15)", at.x - xc);
    check(std::fabs(at.x - xc - 4.85) < 0.08 && sim.worst_penetration < 0.02, "the reception desk stops one", buf);

    // The ceiling: rising fast from 4 m up, the head stops under its ribs.
    {
        put(xc, d0, 4.0);
        sim.reg.get<ecs::Velocity>(sim.player) = {0.0f, 0.0f, 8.0f};
        double top = 0;
        for (int k = 0; k < 60; ++k) {
            sim.run(1.0 / 60.0);
            top = std::max(top, sim.in_hub().alt);
        }
        const double roof = interior->ceiling - 0.35 - 1.8;
        std::snprintf(buf, sizeof buf, "the feet rose to %.2f m (the head meets the ribs at %.2f)", top, roof);
        check(top < roof + 0.02 && top > roof - 0.3 && sim.in_hub().hub == hub, "the ceiling stops a rise", buf);
    }

    // Round the seam, between two rows of desks in the offices by the control room.
    {
        put(wrap - 3.0, near + 28.0);
        sim.run(0.3);
        sim.run(2.0, 1.0, 0.0, static_cast<float>(spinward));
        at = sim.in_hub();
        std::snprintf(buf, sizeof buf, "from %.1f to %.2f round, alt %.3f; penetration %.3f m", wrap - 3.0, at.x,
                      at.alt, sim.worst_penetration);
        check(at.x > 3.5 && at.x < 6.0 && std::fabs(at.alt) < 0.02 && sim.worst_penetration < 0.02,
              "across the seam of a drum's map", buf);
    }

    // In from noclip: a place in the habitat's map inside the drum puts one in it; one outside, not.
    {
        double x, y, alt;
        hubs.to_map({hub, 2.0 * sector + 1.0, s * 150.5, 3.0}, x, y, alt);
        sim.place(x, y, alt);
        const game::DrumPlace in = sim.in_hub();
        sim.run(1.5);
        at = sim.in_hub();
        sim.place(0.5 * m.map_w, 0.5 * m.map_h, 0.0);
        std::snprintf(buf, sizeof buf, "in hub %d at %.2f round, %.2f in, %.2f up; landed at %.3f", in.hub, in.x,
                      depth_of(in), in.alt, at.alt);
        check(in.hub == hub && std::fabs(in.x - (2.0 * sector + 1.0)) < 1e-6 && std::fabs(in.alt - 3.0) < 1e-6
                  && std::fabs(at.alt) < 0.02 && sim.in_hub().hub < 0,
              "into a drum from the habitat's map", buf);
    }

    // What a step costs there, among the desks of the offices (as physics_check's world cost, on a street).
    {
        put(3.0 * sector, near + 30.0);
        game::PlayerInput in;
        in.forward = 1;
        in.right   = 0.3f;
        in.yaw     = static_cast<float>(spinward);
        const auto t0 = std::chrono::steady_clock::now();
        for (int k = 0; k < 1200; ++k)
            game::update_player(sim.reg, sim.player, in, cw, sim.frame, sim.map_h, 1.0 / 120.0, nullptr, &hubs);
        const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / 1200.0;
        std::snprintf(buf, sizeof buf, "%.0f us a step, %zu triangles in the drum", us, hubs.collision(hub).triangles());
        check(us < 500.0, "a step in a drum", buf);
    }
}
