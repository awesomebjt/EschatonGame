// Weightless beside the axis (docs/decisions/0033-weightless.md): the floating body, what is solid there, and moving
// about in the Heat Works' rooms.

#include <chrono>
#include <cmath>
#include <numbers>
#include <random>
#include <string>
#include <vector>

#include "ecs/components/player.h"
#include "ecs/components/spatial.h"
#include "game/hubs.h"
#include "game/thrown.h"
#include "physics/contact.h"
#include "physics/float_body.h"
#include "sim.h"
#include "world/formats.h"
#include "world/hub.h"
#include "world/hub_interior.h"
#include "world/hub_models.h"
#include "world/pipes.h"

namespace {

constexpr double k_deg = std::numbers::pi / 180.0;

struct Afloat
{
    Sim&                   sim;
    game::HubSystem&       hubs;
    const world::HubFrame& f;
    double                 R;

    // The eyes at a point of the hub's frame, looking along `look`, moving at v.
    void put(const world::HubPoint& p, const world::HubPoint& look, const world::HubPoint& v = {})
    {
        double x, y, alt, l[3], w[3];
        f.to_map(p, x, y, alt);
        sim.place(x, y, alt - game::k_eye_height);
        sim.run(1.0 / 60.0);      // which finds them afloat
        auto& pos = sim.reg.get<ecs::CylindricalPosition>(sim.player);
        pos = {R - alt, x / R, y};
        f.dir_to_local(v, x, w);
        sim.reg.get<ecs::Velocity>(sim.player) = {static_cast<float>(w[0]), static_cast<float>(w[1]), static_cast<float>(w[2])};
        f.dir_to_local(look, x, l);
        game::set_float_look(sim.reg, sim.player, R, static_cast<float>(std::atan2(l[0], l[1])),
                             static_cast<float>(std::asin(std::clamp(l[2] / std::hypot(l[0], l[1], l[2]), -1.0, 1.0))));
    }
    world::HubPoint at() const
    {
        const auto& pos = sim.reg.get<ecs::CylindricalPosition>(sim.player);
        return f.from_map(pos.theta * R, pos.z, R - pos.r);
    }
    world::HubPoint velocity() const
    {
        const auto&  v = sim.reg.get<ecs::Velocity>(sim.player);
        const double l[3] = {v.x, v.y, v.z};
        return f.dir_from_local(l, sim.reg.get<ecs::CylindricalPosition>(sim.player).theta * R);
    }
};

double rho_of(const world::HubPoint& p) { return std::hypot(p.x, p.y); }
double apart(const world::HubPoint& a, const world::HubPoint& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }

} // namespace

void check_float(const world::Manifest& m, const physics::CollisionWorld& cw, const char* world_dir)
{
    char buf[256];
    if (!m.hubs || m.hubs->works.garden[1] <= 0) {
        check(false, "a world with the Heat Works", "no hubs.works in the manifest");
        return;
    }

    // -- By the laws outside: no air, nothing in the way, a straight line at a steady speed ----------------
    {
        physics::AxisWorld empty;
        empty.begin(m.radius, 0.0, 0.0);
        empty.finish();
        const double w = 0.05, h = 1.0 / 120.0, swim[3] = {0, 0, 0};
        physics::FloatBody b;
        b.p[0] = 12, b.p[1] = -3, b.p[2] = 2000;
        b.v[0] = -1.5, b.v[1] = 0.4, b.v[2] = 0.7;
        const double p0[2] = {b.p[0], b.p[1]}, v0[2] = {b.v[0] - w * b.p[1], b.v[1] + w * b.p[0]};
        std::vector<physics::Tri> scratch;
        const int n = 120 * 20;
        for (int k = 0; k < n; ++k) physics::step_float(b, {}, w, 0.0, swim, empty, h, scratch);
        const double t = n * h, c = std::cos(w * t), s = std::sin(w * t);
        const double X = c * b.p[0] - s * b.p[1], Y = s * b.p[0] + c * b.p[1];
        const double off = std::hypot(X - p0[0] - v0[0] * t, Y - p0[1] - v0[1] * t);
        std::snprintf(buf, sizeof buf, "%.3f m off the straight line after %.0f s", off, t);
        check(off < 0.05 && std::fabs(b.p[2] - 2014.0) < 0.01, "drifting is a straight line outside", buf);
    }

    const std::string dir = std::string(ASSETS_DIR) + "/models/hub";
    std::vector<std::string> names;
    for (const auto& e : m.hubs->ends) names.push_back(e.name);
    const auto interior = world::load_hub_interior(dir, names);
    const auto models   = world::load_hub_models(dir);
    const auto pipes    = world::load_pipes(world_dir, m);
    game::HubSystem hubs;
    if (!interior || !models || !pipes || !hubs.create(m, *interior)) {
        check(false, "the hubs load", dir.c_str());
        return;
    }
    const auto t0 = std::chrono::steady_clock::now();
    hubs.add_solids(m, *models, &*pipes);
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const int south = hubs.axis_end(0.0), north = hubs.axis_end(m.map_h);
    std::snprintf(buf, sizeof buf, "%zu triangles in the north, %zu in the south, in %.2f s", hubs.axis_solids(north).triangles(),
                  hubs.axis_solids(south).triangles(), took);
    check(m.hubs->ends[static_cast<size_t>(south)].works && north != south && hubs.axis_solids(south).triangles() > 50000, "what is solid beside the axis", buf);

    Sim sim(cw, m);
    sim.hubs = &hubs;
    Afloat who{sim, hubs, hubs.axis_frame(south), m.radius};
    const float* g = m.hubs->works.gallery;
    const double gz = 0.5 * (g[2] + g[3]), garden = m.hubs->works.garden[0], garden_r = m.hubs->works.garden[1];
    const auto turned = [](double rho, double deg, double z) { return world::HubPoint{rho * std::cos(deg * k_deg), rho * std::sin(deg * k_deg), z}; };
    const float ball = physics::FloatParams{}.radius;

    // -- Turning in place ---------------------------------------------------------------------------------------
    {
        who.put({3, 2, garden}, {0, 0, 1});
        const world::HubPoint p = who.at();
        const game::Look a = game::float_look(sim.reg, sim.player, m.radius);
        for (int k = 0; k < 90; ++k) game::float_turn(sim.reg, sim.player, 0, 0, k_deg);
        const game::Look b = game::float_look(sim.reg, sim.player, m.radius);
        for (int k = 0; k < 270; ++k) game::float_turn(sim.reg, sim.player, 0, 0, k_deg);
        const game::Look c = game::float_look(sim.reg, sim.player, m.radius);
        const double drift = apart(p, who.at());
        // Head over heels, which no neck does: up and on round.
        for (int k = 0; k < 360; ++k) game::float_turn(sim.reg, sim.player, 0, k_deg, 0);
        const game::Look d = game::float_look(sim.reg, sim.player, m.radius);
        std::snprintf(buf, sizeof buf, "rolled a quarter: %.1f°, the look still %.2f° on; all round: %.2f°, moved %.1e m; head over heels: %.2f°",
                      b.roll / k_deg, std::hypot(b.yaw - a.yaw, b.pitch - a.pitch) / k_deg, c.roll / k_deg, drift,
                      std::hypot(d.yaw - a.yaw, d.pitch - a.pitch, d.roll - a.roll) / k_deg);
        check(std::fabs(b.roll - a.roll - 90 * k_deg) < 0.01 && std::hypot(b.yaw - a.yaw, b.pitch - a.pitch) < 0.01
                  && std::fabs(c.roll - a.roll) < 0.01 && drift == 0.0 && std::hypot(d.yaw - a.yaw, d.pitch - a.pitch, d.roll - a.roll) < 0.02,
              "rolling and turning in place", buf);
    }

    // -- Standing on the gallery's floor, and leaving it -------------------------------------------------------------
    {
        who.put(turned(g[1] - 1.65, -90, gz + 9.0), {0, 0, 1});
        sim.run(20.0);
        const double eye = g[1] - rho_of(who.at());
        const bool   can = game::can_push_off(sim.reg, sim.player, hubs);
        std::snprintf(buf, sizeof buf, "eyes %.2f m over the floor after 20 s, at %.3f g", eye, rho_of(who.at()) / m.radius);
        check(sim.view().floating && std::fabs(eye - 1.65) < 0.06 && can, "standing where one weighs 1/80 g", buf);

        // Looking along the ring, pushing sends one that way.
        who.put(turned(g[1] - 1.6, -90, gz + 9.0), {1, 0, 0});
        const bool off = game::push_off(sim.reg, sim.player, hubs);
        const world::HubPoint v = who.velocity();
        std::snprintf(buf, sizeof buf, "off the floor at %.2f m/s along the look, %.2f up", v.x, v.y);
        check(off && v.x > 2.0 && v.y > 0.4 && v.y < 1.2, "pushing off along the look", buf);
    }

    // -- Off a wall faced, and nothing to push off in the middle ---------------------------------------------------
    {
        who.put({0, 0, garden}, {0, 0, 1});
        const bool none = !game::can_push_off(sim.reg, sim.player, hubs) && !game::push_off(sim.reg, sim.player, hubs);
        // At the gallery's end glass, between two posts, toward the city, coming at it at 1 m/s.
        who.put(turned(43, 93.75, g[3] - 0.7), {0, 0, 1}, {0, 0, 1.0});
        const bool did = game::push_off(sim.reg, sim.player, hubs);
        const double v = who.velocity().z;
        who.put(turned(43, 93.75, g[3] - 1.7), {0, 0, 1});
        const bool out_of_reach = !game::can_push_off(sim.reg, sim.player, hubs);
        std::snprintf(buf, sizeof buf, "from the glass %.2f m/s; %s in the middle, %s 1.7 m off", v, none ? "nothing" : "something",
                      out_of_reach ? "nothing" : "something");
        check(none && did && v < -2.0 && v > -3.0 && out_of_reach, "pushing off a wall in arm's reach", buf);
    }

    // -- From room to room ---------------------------------------------------------------------------------------------
    {
        // Out along the first passage, and on to the gallery's floor. The Coriolis force turns one aside on the way
        // (5 m by the garden's glass), so aimed again every half second, at a point of the passage's line ahead.
        const double at = 30.0;
        who.put({0, 0, garden}, turned(1, at, 0), turned(2.5, at, 0));
        int k = 0;
        for (; k < 60 * 40 && rho_of(who.at()) < g[1] - 2.0; ++k) {
            if (k % 30 == 0) {
                const world::HubPoint p = who.at(), to = turned(rho_of(p) + 3.0, at, garden), d{to.x - p.x, to.y - p.y, to.z - p.z};
                const double l = std::hypot(d.x, d.y, d.z);
                who.put(p, d, {2.5 * d.x / l, 2.5 * d.y / l, 2.5 * d.z / l});
            }
            sim.run(1.0 / 60.0);
        }
        const double t = k / 60.0;
        const double rho = rho_of(who.at());
        who.put({0, 0, garden}, {0, 0, -1}, {0, 0, -2.5});
        double least = 1e9;
        for (k = 0; k < 60 * 80; ++k) {
            if (k % 60 == 0 && who.at().z > 2.0) {
                const world::HubPoint p = who.at();
                const double l = std::hypot(p.x, p.y, 15.0);
                who.put(p, {0, 0, -1}, {-2.5 * p.x / l, -2.5 * p.y / l, -2.5 * 15.0 / l});
            }
            sim.run(1.0 / 60.0);
            least = std::min(least, who.at().z);
        }
        std::snprintf(buf, sizeof buf, "garden to the gallery in %.0f s, %.1f m out; down the tunnel to %.2f m from the apex", t, rho, least);
        check(rho > g[1] - 2.1 && least < 1.5 && least > 0.7 + ball - 0.05, "the passages are open", buf);
    }

    // -- However one flies about in the rooms, one stays in them -----------------------------------------------------------
    {
        std::mt19937 rng(7);
        std::uniform_real_distribution<double> u(-1.0, 1.0);
        int    out = 0, runs = 0;
        double worst = 0, longest = 0;
        std::vector<physics::Tri> tris;
        for (int k = 0; k < 40; ++k) {
            const bool ring = k % 2;
            who.put(ring ? turned(43.0, 180 * u(rng), gz + 8 * u(rng)) : world::HubPoint{8 * u(rng), 8 * u(rng), garden + 8 * u(rng)},
                    {u(rng), u(rng), u(rng)}, {5 * u(rng), 5 * u(rng), 5 * u(rng)});
            for (int s = 0; s < 12; ++s) {
                const auto a = std::chrono::steady_clock::now();
                sim.run(1.0, static_cast<float>(u(rng)), static_cast<float>(u(rng)));
                longest = std::max(longest, std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count() / 120.0);
                if (s % 4 == 3) {
                    game::float_turn(sim.reg, sim.player, 3 * u(rng), 1.5 * u(rng), 3 * u(rng));
                    game::push_off(sim.reg, sim.player, hubs);
                }
                const world::HubPoint p = who.at();
                const double rho = rho_of(p);
                const bool in_ring   = rho > g[0] && rho < g[1] && p.z > g[2] && p.z < g[3];
                const bool in_garden = std::hypot(rho, p.z - garden) < garden_r;
                const bool in_tunnel = rho < 4.0 && p.z > 0.6 && p.z < garden;
                const bool in_spoke  = rho > garden_r - 2 && rho < g[0] + 0.1 && std::fabs(p.z - garden) < 2.0;
                if (!in_ring && !in_garden && !in_tunnel && !in_spoke) ++out;
                tris.clear();
                hubs.axis_solids(south).gather(p.x, p.y, p.z, 1.0f, tris);
                for (const physics::Tri& t : tris) {
                    physics::Contact c;
                    if (physics::capsule_triangle({0, 0, 0}, {0, 0, 0}, ball, t, c)) worst = std::max(worst, double{c.depth});
                }
            }
            ++runs;
        }
        std::snprintf(buf, sizeof buf, "%d flights of 12 s, %d times outside; at most %.4f m into anything; %.0f µs a step", runs, out, worst, 1e6 * longest);
        check(out == 0 && worst < 0.02 && longest < 5e-4, "the rooms hold one in", buf);
    }

    // -- The dome, the light column and a pipe from outside -------------------------------------------------------------------
    {
        who.put(turned(120, 0, 12.0), {0, 0, -1}, {0, 0, -5});
        sim.run(3.0);
        const world::HubPoint a = who.at();
        const double dome = m.radius - std::hypot(a.x, a.y, a.z - m.radius);
        who.put(turned(36, 40, 3000), turned(-1, 40, 0), turned(-5, 40, 0));
        double nearest = 1e9;
        for (int k = 0; k < 180; ++k) {
            sim.run(1.0 / 60.0);
            nearest = std::min(nearest, rho_of(who.at()));
        }
        std::snprintf(buf, sizeof buf, "eyes no nearer than %.2f m to the dome, %.2f m to the column", dome, nearest - m.column_radius);
        check(dome > ball - 0.02 && dome < 2.5 && nearest > m.column_radius + ball - 0.02 && nearest < m.column_radius + 2.0,
              "the dome and the column are solid", buf);

        // Straight at a pipe on the dome, one stops at it.
        const world::PipeStation* s = nullptr;
        for (const world::Pipe& pipe : (*pipes)[static_cast<size_t>(south)].pipes)
            for (const auto& q : pipe.stations)
                if (std::hypot(q.x, q.y) > 90 && std::hypot(q.x, q.y) < 150 && q.z < 20) s = &q;
        double gap = 0;
        if (s) {
            const world::HubPoint n{-s->x / m.radius, -s->y / m.radius, 1.0 - s->z / m.radius};     // off the dome
            who.put({s->x + 6 * n.x, s->y + 6 * n.y, s->z + 6 * n.z}, {-n.x, -n.y, -n.z}, {-3 * n.x, -3 * n.y, -3 * n.z});
            sim.run(2.5);
            gap = apart(who.at(), {s->x, s->y, s->z}) - s->r;
        }
        std::snprintf(buf, sizeof buf, "eyes %.2f m off a pipe on the dome", gap);
        check(s && gap > ball - 0.08 && gap < 4.0, "the pipes are solid", buf);
    }

    // -- Falling out from beside the axis, one comes upright ----------------------------------------------------------------------
    {
        who.put(turned(150, 77, 2000), {0, 0, 1}, turned(12, 77, 0));
        game::float_turn(sim.reg, sim.player, 0, 0, 1.0);
        const bool was = sim.view().floating;
        double t = 0;
        while (t < 30 && sim.view().floating) sim.run(0.25), t += 0.25;
        const game::PlayerView a = sim.view();
        sim.run(5.0);
        const game::PlayerView b = sim.view();
        std::snprintf(buf, sizeof buf, "after %.1f s, %.1f m from the axis at %.1f m/s; 5 s later %.0f m", t, m.radius - a.alt, -a.v[2], m.radius - b.alt);
        check(was && !a.floating && !b.floating && m.radius - a.alt > game::k_float_out && m.radius - a.alt < game::k_float_out + 15 && b.alt < a.alt - 40,
              "falling away from the axis", buf);
    }

    // -- A ball in the gallery ----------------------------------------------------------------------------------------------------
    {
        game::ThrownWorld w;
        w.collision = &cw;
        w.frame     = &sim.frame;
        w.map_h     = m.map_h;
        w.hubs      = &hubs;
        const auto inside = [&](entt::entity e) {
            const auto& p = sim.reg.get<ecs::CylindricalPosition>(e);
            const world::HubPoint q = who.f.from_map(p.theta * m.radius, p.z, m.radius - p.r);
            const double rho = rho_of(q);
            return rho > g[0] - 0.2 && rho < g[1] + 0.3 && q.z > g[2] - 0.2 && q.z < g[3] + 0.2;
        };
        int lost = 0, thrown = 0;
        std::mt19937 rng(3);
        std::uniform_real_distribution<float> u(-1.0f, 1.0f);
        who.put(turned(43, 90, gz + 6), {0, 0, 1});
        const game::Look l = game::float_look(sim.reg, sim.player, m.radius);
        std::vector<entt::entity> all;
        for (int k = 0; k < 24; ++k)
            all.push_back(game::throw_one(sim.reg, sim.player, m.radius, static_cast<game::ThrownKind>(k % 6), l.yaw + 3 * u(rng), 1.5f * u(rng), 1.0f));
        for (int k = 0; k < 60 * 20; ++k) {
            w.clock += 1.0 / 60.0;
            game::update_thrown(sim.reg, entt::null, w, 1.0 / 60.0);
        }
        for (const entt::entity e : all) ++thrown, lost += !sim.reg.valid(e) || !inside(e);
        game::clear_thrown(sim.reg);
        std::snprintf(buf, sizeof buf, "%d thrown as hard as one can, %d outside after 20 s", thrown, lost);
        check(lost == 0, "the glass holds what is thrown", buf);

        // Thrown at the end glass a few metres off and back into the hand, which faces it.
        who.put(turned(43, 90, g[3] - 4.0), {0, 0, 1});
        const game::Look f = game::float_look(sim.reg, sim.player, m.radius);
        w.yaw = f.yaw, w.pitch = f.pitch, w.roll = f.roll;
        const auto e = game::throw_one(sim.reg, sim.player, m.radius, game::ThrownKind::bouncy, f.yaw, f.pitch, 0.5f);
        double t = 0;
        while (t < 3 && game::held_thrown(sim.reg) != e) {
            w.clock += 1.0 / 60.0, t += 1.0 / 60.0;
            game::update_thrown(sim.reg, sim.player, w, 1.0 / 60.0);
        }
        std::snprintf(buf, sizeof buf, "in the hand again after %.2f s", t);
        check(game::held_thrown(sim.reg) == e && t > 0.2 && t < 2.0, "a ball off the glass is caught", buf);
        game::clear_thrown(sim.reg);
    }
}
