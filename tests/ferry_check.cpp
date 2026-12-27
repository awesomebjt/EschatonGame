// physics_check's "ferry" part: the ferry between the cylinders, in the north hub's bay (game::CraftSystem,
// docs/decisions/0052-the-ferry.md). Its timetable; its motion through a whole day, smooth across every change of phase;
// what its riders feel; its clearance from the bay it moves in, as that is drawn, and from the hatch and the doorway; its
// doors, open only at the lounge; and riding it: walked into, held to a seat when it goes, and walked out of, at half a g.

#include <numbers>
#include <optional>
#include <string>
#include <vector>

#include "game/craft.h"
#include "game/opening.h"
#include "game/seats.h"
#include "game/thrown.h"
#include "sim.h"
#include "world/craft_shape.h"
#include "world/hub_interior.h"
#include "world/hub_models.h"

void check_ferry(const world::Manifest& m, const physics::CollisionWorld& cw)
{
    using game::CraftPhase;
    constexpr double k_g = 9.81;
    char buf[512];
    const std::string dir = std::string(ASSETS_DIR) + "/models/";
    const auto shape = world::load_craft_shape(dir + "craft"), own = world::load_craft_shape(dir + "ferry");
    if (!m.hubs || !m.hubs->ferry || !shape || !own) {
        check(false, "the ferry", "no hubs.ferry in the manifest, or no assets/models/ferry");
        return;
    }
    const world::HubManifest& h = *m.hubs;
    std::vector<std::string> names;
    for (const world::HubEnd& e : h.ends) names.push_back(e.name);
    const auto interior = world::load_hub_interior(dir + "hub", names);
    game::HubSystem   hubs;
    game::CraftSystem craft;
    if (!interior || !hubs.create(m, *interior) || !craft.create(m, *shape, hubs, &*own) || craft.ferry() < 0) {
        check(false, "the ferry", "there is none");
        return;
    }
    const int c = craft.ferry(), in = craft.frame().inward;
    const world::CraftShape& s = craft.shape(c);
    const world::HubFerry&   r = craft.rails();
    const double day = craft.cycle(c), t0 = craft.release(c);
    const double turn = 2.0 * std::numbers::pi / std::fabs(h.spin - physics::RotatingFrame::for_radius(m.radius, m.spin).rate());
    const auto from = [&](CraftPhase p) { return t0 + craft.start(c, p); };
    std::snprintf(buf, sizeof buf, "a day of %.1f s, %.4f of the drum's turns: in %.0f, at the lounge %.0f, out %.0f, away %.0f", day, day / turn,
                  craft.leg(c, CraftPhase::Arrive), craft.leg(c, CraftPhase::Lounge), craft.leg(c, CraftPhase::Depart), craft.leg(c, CraftPhase::Away));
    check(std::fabs(day / turn - std::round(day / turn)) < 1e-6 && craft.leg(c, CraftPhase::Away) > 20 && craft.count() == 27,
          "the ferry's timetable", buf);

    // -- Its motion, and what is felt in every seat of it ---------------------------------------------------
    {
        const double dt = 0.01;
        double off = 0, dv = 0, spun = 0, most = 0, across = 0, lift = 0, rest[2] = {1e9, 0}, bad_door = 0;
        double at_off = 0, at_across = 0;
        const double seats[3][3] = {{-1.3, -4.8, s.floor + 0.6}, {1.3, 2.8, s.floor + 0.6}, {0.0, 5.0, s.floor + 0.9}};
        game::CraftPose was = craft.pose(c, t0 - dt);
        for (double u = 0; u < day + dt; u += dt) {
            const double t = t0 + u;
            const game::CraftPose p = craft.pose(c, t);
            double e2 = 0, f2 = 0, tr = 0;
            for (int k = 0; k < 3; ++k) {
                const double e = p.o[k] - was.o[k] - 0.5 * dt * (p.v[k] + was.v[k]), f = p.v[k] - was.v[k] - 0.5 * dt * (p.a[k] + was.a[k]);
                e2 += e * e, f2 += f * f;
                tr += p.right[k] * was.right[k] + p.fwd[k] * was.fwd[k] + p.up[k] * was.up[k];
            }
            if (std::sqrt(e2) > off) off = std::sqrt(e2), at_off = u;
            dv   = std::max(dv, std::sqrt(f2));
            spun = std::max(spun, std::acos(std::clamp(0.5 * (tr - 1.0), -1.0, 1.0)) / dt);
            was  = p;
            for (const auto& q : seats) {
                const physics::Carrier k = craft.carrier(c, q, t);
                const double side = std::hypot(k.a[0], k.a[1]);
                most = std::max(most, std::hypot(side, double{k.a[2]}));
                if (side > across) across = side, at_across = u;
                lift = std::max(lift, -double{k.a[2]});
                if (p.phase == CraftPhase::Lounge && q == seats[2])
                    rest[0] = std::min(rest[0], double{k.a[2]}), rest[1] = std::max(rest[1], double{k.a[2]});
            }
            const bool open = p.door > 0 || craft.lobby_gate(t) > 0;
            if (open && !p.docked) ++bad_door;
            if (p.door > 0 && craft.lobby_gate(t) < 1) ++bad_door;
        }
        std::snprintf(buf, sizeof buf, "place %.2f mm (at %.1f s), velocity %.2f mm/s, turning at most %.3f rad/s", 1e3 * off, at_off, 1e3 * dv, spun);
        check(off < 0.001 && dv < 0.01 && spun < 0.45, "the ferry moves smoothly", buf);
        std::snprintf(buf, sizeof buf, "at most %.2f g, %.3f g across (at %.1f s), %.3f g up out of the seats; %.3f-%.3f g at the lounge",
                      most / k_g, across / k_g, at_across, lift / k_g, rest[0] / k_g, rest[1] / k_g);
        check(most < 0.55 * k_g && across < 0.12 * k_g && lift < 0.12 * k_g && rest[0] > 0.45 * k_g && rest[1] < 0.55 * k_g,
              "what the ferry's riders feel", buf);
        check(bad_door == 0, "its doors open only at the lounge", "the doorway's first, and shut last");
    }

    // -- Clear of the bay ------------------------------------------------------------------------------------
    if (const auto models = world::load_hub_models(dir + "hub")) {
        // Points along the edges of everything drawn there, against the hull's boxes, 5 cm short of touching.
        std::vector<std::array<float, 3>> points;
        const auto& mesh = models->shell[0].mesh;
        for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
            for (size_t e = 0; e < 3; ++e) {
                const float* a = mesh.vertices[mesh.indices[i + e]].pos;
                const float* b = mesh.vertices[mesh.indices[i + (e + 1) % 3]].pos;
                const float  l = std::hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]);
                const int    n = 1 + static_cast<int>(l / 0.2f);
                for (int k = 0; k < n; ++k) {
                    const float w = static_cast<float>(k) / static_cast<float>(n);
                    const std::array<float, 3> q{a[0] + w * (b[0] - a[0]), a[1] + w * (b[1] - a[1]), a[2] + w * (b[2] - a[2])};
                    if (std::hypot(q[0], q[1]) < 49.5f && q[2] < 80.0f) points.push_back(q);
                }
            }
        int    hits = 0;
        double hatch = 1e9, wall = 1e9, leaves = 1.0;
        std::string where;
        for (double t = from(CraftPhase::Arrive); t < from(CraftPhase::Lounge) + 0.25; t += 0.2) {
            const game::CraftPose p = craft.pose(c, t);
            for (const auto& q : points) {
                const double d[3] = {q[0] - p.o[0], q[1] - p.o[1], q[2] - p.o[2]};
                double l[3] = {0, 0, 0};
                for (int k = 0; k < 3; ++k) l[0] += d[k] * p.right[k], l[1] += d[k] * p.fwd[k], l[2] += d[k] * p.up[k];
                if (std::fabs(l[0]) > 3 || std::fabs(l[1]) > 8 || l[2] < 0 || l[2] > 5) continue;
                for (const auto& b : s.hull)
                    if (l[0] > b[0] - 0.05 && l[0] < b[3] + 0.05 && l[1] > b[1] - 0.05 && l[1] < b[4] + 0.03 && l[2] > b[2] - 0.05 && l[2] < b[5] + 0.05) {
                        if (!hits++) {
                            std::snprintf(buf, sizeof buf, "; first at %.1f s, (%.1f, %.1f, %.1f) of the hub", t - from(CraftPhase::Arrive), q[0], q[1], q[2]);
                            where = buf;
                        }
                        break;
                    }
            }
            for (const auto& b : s.hull)
                for (int k = 0; k < 8; ++k) {
                    const double at[3] = {k & 1 ? b[3] : b[0], k & 2 ? b[4] : b[1], k & 4 ? b[5] : b[2]};
                    const world::HubPoint q = game::CraftSystem::to_hub(p, at);
                    wall = std::min(wall, r.gate[2] - q.z);
                    // Its length passes the hatch while any of it is there.
                    if (p.o[2] - 7.5 < 1.0 && p.o[2] + 7.5 > 0.0) {
                        hatch  = std::min(hatch, 5.0 - std::hypot(q.x, q.y));
                        leaves = std::min(leaves, double{craft.hatch(t)});
                    }
                }
        }
        std::snprintf(buf, sizeof buf, "%d of %zu places in the bay touched%s; %.2f m inside the hatch, that at least %.2f open; %.3f m from the steel wall", hits,
                      points.size(), where.c_str(), hatch, leaves, wall);
        check(hits == 0 && hatch > 1.5 && leaves > 0.999 && wall > 0.02 && wall < 0.08, "the ferry clears the bay", buf);
        const double shut = craft.hatch(from(CraftPhase::Lounge)) + craft.hatch(from(CraftPhase::Away) + 0.5 * craft.leg(c, CraftPhase::Away));
        std::snprintf(buf, sizeof buf, "%.2f", shut);
        check(shut == 0, "the hatch shuts behind it, and after it", buf);
    } else {
        check(false, "the ferry clears the bay", "no hub models");
    }

    // -- Riding it ----------------------------------------------------------------------------------------------
    Sim sim(cw, m);
    sim.hubs = &hubs;
    double clock = 0, slowest = 1e9;
    game::PlayerInput pin;
    const auto run = [&](double secs, float forward) {
        pin.forward = forward;
        for (double left = secs; left > 1e-9; left -= 1.0 / 60.0) {
            const double step = std::min(1.0 / 60.0, left);
            clock += step;
            hubs.clock = craft.clock = clock;
            const int before = game::player_craft(sim.reg, sim.player).craft;
            game::update_player(sim.reg, sim.player, pin, cw, sim.frame, sim.map_h, step, nullptr, &hubs, &craft, m.column_gap);
            const int now = game::player_craft(sim.reg, sim.player).craft;
            if (now == before) continue;
            const double x = sim.view().x;
            double d[3] = {std::sin(pin.yaw), std::cos(pin.yaw), 0.0};
            float  pitch = 0;
            if (before >= 0) craft.look_from_cabin(before, pin.yaw, 0.0f, x, clock, d);
            if (now >= 0) craft.look_in_cabin(now, d, x, clock, pin.yaw, pitch);
            else pin.yaw = static_cast<float>(std::atan2(d[0], d[1]));
        }
        slowest = std::min(slowest, secs);
    };
    // In front of its doorway, 12 s after it came; toward the steel wall and in.
    clock = from(CraftPhase::Lounge) + 12.0;
    hubs.clock = craft.clock = clock;
    game::place_in_hub(sim.reg, sim.player, m.radius, hubs, {craft.hub(), craft.lobby_x(), in * (r.gate[3] + 3.0), 0.0});
    pin.yaw = in > 0 ? static_cast<float>(std::numbers::pi) : 0.0f;
    run(0.5, 0);
    run(2.0, 1.0f);
    {
        const game::CraftPlace a = game::player_craft(sim.reg, sim.player);
        std::snprintf(buf, sizeof buf, "aboard %d (the ferry is %d) at (%.2f, %.2f, %.3f), the floor at %.2f", a.craft, c, a.x, a.y, a.z, s.floor);
        check(a.craft == c && std::fabs(a.z - s.floor) < 0.03, "walking aboard the ferry", buf);
        if (a.craft != c) return;
    }
    // It goes, and they are held to a seat, out and through the lock and in again.
    run(from(CraftPhase::Depart) + 5.0 - clock, 0);
    const int  seat = game::player_seat(sim.reg, sim.player);
    const bool held = seat >= 0 && game::craft_holds_riders(craft, c, clock);
    run(from(CraftPhase::Lounge) + day + 10.0 - clock, 0);
    {
        const game::CraftPlace a = game::player_craft(sim.reg, sim.player);
        std::snprintf(buf, sizeof buf, "seat %d, held %d; back at the lounge aboard %d, in seat %d, held %d", seat, held, a.craft,
                      game::player_seat(sim.reg, sim.player), game::craft_holds_riders(craft, c, clock));
        check(held && a.craft == c && !game::craft_holds_riders(craft, c, clock), "held to a seat until the door opens", buf);
    }
    if (game::player_seat(sim.reg, sim.player) >= 0) game::stand(sim.reg, sim.player, nullptr, &craft, m.radius);
    run(1.0, 0);
    // Along the aisle and out: past the wall, on the lounge's floor.
    {
        const game::CraftPlace a = game::player_craft(sim.reg, sim.player);
        pin.yaw = static_cast<float>(std::atan2(-a.x, 1.0));       // into the aisle first
        for (int k = 0; k < 40 && std::fabs(game::player_craft(sim.reg, sim.player).x) > 0.08; ++k) run(0.05, 1.0f);
        pin.yaw = 0;
        run(0.2, 0);
        for (int k = 0; k < 100 && game::player_craft(sim.reg, sim.player).craft >= 0; ++k) run(0.1, 1.0f);
        run(0.7, 1.0f);
        run(1.0, 0);
        const game::DrumPlace d = game::player_hub(sim.reg, sim.player);
        double left = 0;
        craft.phase(c, clock, &left);
        std::snprintf(buf, sizeof buf, "from seat place (%.2f, %.2f) to the drum %d, %.2f m past the wall, %.3f m up, %.0f s before it leaves", a.x, a.y, d.hub,
                      in * d.y - r.gate[3], d.alt, left);
        check(d.hub == craft.hub() && in * d.y > r.gate[3] + 1.0 && std::fabs(d.alt) < 0.05, "walking out of the ferry into the lounge", buf);
    }
    // With nothing behind it the doorway is a wall.
    clock = from(CraftPhase::Depart) + 30.0;
    hubs.clock = craft.clock = clock;
    game::place_in_hub(sim.reg, sim.player, m.radius, hubs, {craft.hub(), craft.lobby_x() + 0.3, in * (r.gate[3] + 2.0), 0.0});
    pin.yaw = in > 0 ? static_cast<float>(std::numbers::pi) : 0.0f;
    run(3.0, 1.0f);
    const game::DrumPlace d = game::player_hub(sim.reg, sim.player);
    std::snprintf(buf, sizeof buf, "in the drum %d, %.2f m from the leaves", d.hub, in * d.y - r.gate[3]);
    check(d.hub == craft.hub() && in * d.y > 0.5 * (r.gate[2] + r.gate[3]) + 0.2, "its doorway shut keeps one in the lounge", buf);

    // -- As a new story starts: aboard it from Earth, though its doors are else shut -----------------------
    {
        const auto a = game::arrive_from_earth(craft, 1000.0, 1200.0);
        if (!a) {
            check(false, "in from Earth", "no way in");
            return;
        }
        const world::Seat& q = s.seats[static_cast<size_t>(a->seat)];
        clock = hubs.clock = craft.clock = a->clock;
        craft.lounge_shut = true;
        craft.from_earth  = craft.docking(a->hatch);
        game::board_craft(sim.reg, sim.player, m.radius, craft, {c, q.x, q.y, q.z});
        game::sit(sim.reg, sim.player, nullptr, &craft, a->seat);
        double before = 0;
        const bool   out_there = craft.approaching(clock) && craft.phase(c, clock, &before) == CraftPhase::Away && craft.hatch(clock) <= 0
                              && std::fabs(before - (a->hatch - clock)) < 1e-6 && game::craft_holds_riders(craft, c, clock) && q.x > 1.0f;
        // On the way in, by its true place: how fast, what is felt in the seat, and that it comes to where it waits in the lock.
        {
            const double from = craft.from_earth.from, h = 0.01;
            const auto   near_to = [](const double x[3], const double y[3]) { return std::hypot(x[0] - y[0], x[1] - y[1], x[2] - y[2]); };
            double coast = 0, brake = 0, jump = 0, least = 1e9, hull = 1e9, w = 0, step = 0;
            game::CraftPose was = craft.approach(a->clock);
            for (double t = a->clock + h; t < from; t += h) {
                const game::CraftPose p = craft.approach(t);
                const double u = t - a->clock, seat[3] = {q.x, q.y, q.z};
                const physics::Carrier f = craft.carrier(c, seat, t);
                const double g = std::hypot(f.a[0], f.a[1], f.a[2]) / k_g;
                (u < game::k_coast - 1.0 ? coast : brake) = std::max(u < game::k_coast - 1.0 ? coast : brake, g);
                // Continuous: as far as its velocity says.
                for (int k = 0; k < 3; ++k) jump = std::max(jump, std::fabs(p.o[k] - was.o[k] - 0.5 * h * (p.v[k] + was.v[k])));
                step = std::max({step, near_to(p.fwd, was.fwd), near_to(p.up, was.up)});
                w    = std::max(w, std::hypot(p.w[0], p.w[1], p.w[2]));
                // Clear of the hull, a ball ahead of its pole, and in at the middle of the lock.
                const double rho = std::hypot(p.o[0] + p.up[0] * r.middle, p.o[1] + p.up[1] * r.middle), z = p.o[2] + p.up[2] * r.middle;
                hull = std::min(hull, z > -40.0 ? 1e9 : std::hypot(rho, z - m.radius) - m.radius - 10.0);
                if (z > -40.0) least = std::min(least, 5.0 - rho - 2.7);
                was = p;
            }
            const game::CraftPose end = craft.approach(from - 1e-4), stood = craft.pose(c, from + 1e-4);
            const double off = near_to(end.o, stood.o), turned = near_to(end.fwd, stood.fwd) + near_to(end.up, stood.up);
            const game::CraftPose start = craft.approach(a->clock);
            const double range = std::hypot(start.o[0], start.o[1], start.o[2]);
            std::snprintf(buf, sizeof buf, "from %.1f km; %.4f g while it coasts, at most %.2f g after; %.2g mm from smooth, turning at most %.2f rad/s; %.0f mm and %.4f from how it stands in the lock; "
                          "%.1f m from the lock's side, %.0f from the hull", range / 1000, coast, brake, jump * 1000, w, off * 1000, turned, least, hull);
            check(range > 20000 && coast < 0.005 && brake < 0.8 && jump < 1e-3 && step < 0.01 && off < 0.01 && turned < 0.002 && least > 1.5 && hull > 25 && w < 0.4,
                  "the way in from Earth", buf);
            bool door = craft.outer_door(from - 9.0) >= 1 && craft.outer_door(from + 6.0) <= 0;
            for (double t = a->clock; t < a->hatch + 5; t += 0.1) door = door && !(craft.outer_door(t) > 0 && craft.hatch(t) > 0);
            check(door, "the lock's two doors, never both open", door ? "nor either" : "THEY ARE");
        }
        // A pouch out of the pocket, let go of: it hangs where it is while the ferry coasts, and goes on without it when it brakes.
        {
            entt::registry& reg = sim.reg;
            game::ThrownWorld w;
            w.collision = &cw, w.frame = &sim.frame, w.map_h = sim.map_h, w.column_gap = m.column_gap, w.column_radius = m.column_radius;
            w.hubs = &hubs, w.craft = &craft, w.yaw = 0.0f, w.pitch = 0.0f;
            const double was_at = clock, dt = 1.0 / 60.0;
            const auto pass = [&](double until) {
                while (clock < until) {
                    clock = std::min(until, clock + dt);
                    w.clock = hubs.clock = craft.clock = clock;
                    game::update_thrown(reg, sim.player, w, dt);
                }
            };
            int pockets = 0;
            for (const world::CraftShape::Pouch& p : s.pouches) pockets += p.seat == a->seat;
            w.clock = clock;
            game::take_new(reg, game::ThrownKind::drink);
            const entt::entity e = game::held_thrown(reg);
            pass(clock + 1.0);
            game::throw_held(reg, sim.player, m.radius, 0.0f, 0.0f, 0.02f, &craft);
            pass(clock + 0.5);
            const auto at = [&] { const auto& q = reg.get<ecs::InCraft>(e); return std::array<double, 3>{q.x, q.y, q.z}; };
            const auto gone = [&](const std::array<double, 3>& x) { const auto y = at(); return std::hypot(y[0] - x[0], y[1] - x[1], y[2] - x[2]); };
            const auto first = at();
            pass(clock + 5.0);
            const double hung = gone(first);
            const auto   second = at();
            pass(was_at + game::k_coast + 25.0);
            const double went = gone(second);
            const bool   aboard = reg.valid(e) && reg.get<ecs::InCraft>(e).craft == c;
            const auto   last = at();
            std::snprintf(buf, sizeof buf, "%d in the pocket ahead; let go of, %.2f m in 5 s, %s; braking, %.2f m, to (%.2f, %.2f, %.2f)", pockets, hung,
                          aboard ? "aboard" : "LOST", went, last[0], last[1], last[2]);
            check(pockets == 2 && aboard && hung < 1.0 && went > 0.3 && last[2] > s.floor - 0.05, "a pouch let go of on the way", buf);
            game::clear_thrown(reg);
            clock = hubs.clock = craft.clock = was_at;
        }
        const double began = clock;
        run(a->hatch - clock + craft.leg(c, CraftPhase::Arrive) + 8.0, 0);
        const double hour = std::remainder(clock - 8.0 - 1000.0, 1200.0);
        const bool   open = craft.lobby_gate(clock) >= 1 && !game::craft_holds_riders(craft, c, clock) && game::player_seat(sim.reg, sim.player) == a->seat;
        std::snprintf(buf, sizeof buf, "from %.0f s, seat %d at (%.2f, %.2f), %s; the doors %s after %.0f s, %+.0f s from the hour meant", began, a->seat, q.x, q.y,
                      out_there ? "outside" : "NOT OUTSIDE", open ? "open" : "SHUT", clock - began, hour);
        check(out_there && open && std::fabs(hour) < 60, "in from Earth", buf);

        // Up, out, and to whoever waits.
        game::stand(sim.reg, sim.player, nullptr, &craft, m.radius);
        const double up = clock;
        pin.yaw = static_cast<float>(std::atan2(-game::player_craft(sim.reg, sim.player).x, 0.3));
        for (int k = 0; k < 60 && std::fabs(game::player_craft(sim.reg, sim.player).x) > 0.08; ++k) run(0.05, 1.0f);
        pin.yaw = 0;
        double near = 1e9;
        const auto to_ruth = [&] {
            const game::DrumPlace me = game::player_hub(sim.reg, sim.player);
            for (const auto& p : hubs.people())
                if (p.name == "ruth" && me.hub == p.at.hub) near = std::hypot(std::remainder(p.at.x - me.x, hubs.wrap(me.hub)), p.at.y - me.y);
        };
        for (int k = 0; k < 200 && near > game::k_welcome; ++k) run(0.1, 1.0f), to_ruth();
        const game::DrumPlace out = game::player_hub(sim.reg, sim.player);
        std::snprintf(buf, sizeof buf, "%.1f s from the seat to %.2f m from her, %.2f m past the wall", clock - up, near, in * out.y - r.gate[3]);
        check(near <= game::k_welcome && near > 1.5 && in * out.y > r.gate[3] + 0.6, "off it, to whoever meets one", buf);

        // The next time it is closed, but not on whoever has stayed aboard.
        const double next = craft.from_earth.until + day - 60.0;
        const bool   shut = craft.lobby_gate(next) == 0 && craft.pose(c, next).door == 0;
        craft.lets_off    = craft.docking(next);
        const bool   off  = craft.lobby_gate(next) >= 1 && craft.pose(c, next).door >= 1;
        craft.lounge_shut = false, craft.from_earth = craft.lets_off = {};
        check(shut && off, "closed after that, but to those aboard", shut ? off ? "both" : "it keeps them in" : "it is open");
    }
}
