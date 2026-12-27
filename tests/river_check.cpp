// The riverwalks and marinas (docs/decisions/0043-riverwalks-and-marinas.md): down the stairs and ramps, into every kind
// of pavilion and up on its roof, along the walk and under the bridges, and out of the water on to quay, dock and boat.

#include <cmath>
#include <map>
#include <numbers>
#include <string>

#include "ecs/components/player.h"
#include "sim.h"
#include "world/wrap.h"

namespace {

constexpr float  k_pi      = std::numbers::pi_v<float>;
constexpr double k_walk_z  = -2.3;      // WALK_Z, ROOF, PAVILION_D in tools/riverwalk_shapes.py
constexpr double k_roof    = 4.0;
constexpr double k_front   = -5.5;

struct Module
{
    const world::Manifest&       m;
    const world::BridgeInstance& b;
    double x(double lx, double ly) const { return world::wrap_x((b.col + 0.5) * m.chunk_x + b.x + std::cos(b.rot) * lx - std::sin(b.rot) * ly); }
    double y(double lx, double ly) const { return (b.row + 0.5) * m.chunk_y + b.y + std::sin(b.rot) * lx + std::cos(b.rot) * ly; }
    // The yaw (0 along +y, a quarter turn along +x) that looks along local (dx, dy), and a map place in the module's axes.
    float  yaw(double dx, double dy) const
    {
        return static_cast<float>(std::atan2(std::cos(b.rot) * dx - std::sin(b.rot) * dy, std::sin(b.rot) * dx + std::cos(b.rot) * dy));
    }
    double back(double px, double py) const
    {
        const double dx = world::wrap_dx(px - x(0, 0)), dy = py - y(0, 0);
        return -std::sin(b.rot) * dx + std::cos(b.rot) * dy;
    }
};

} // namespace

void check_river(const world::Manifest& m, const physics::CollisionWorld& cw, const world::WorldData& w, const game::StreetLife& life)
{
    if (!m.riverwalk || !m.marina) return;
    char buf[512];
    const auto each = [&](const world::BridgeManifest& set, const std::vector<std::vector<world::BridgeInstance>>& mods, const std::string& what, size_t most,
                          auto&& f) {
        for (size_t t = 0; t < set.types.size() && t < mods.size(); ++t)
            if (set.types[t].name == what)
                for (size_t k = 0, step = std::max<size_t>(1, mods[t].size() / most); k < mods[t].size(); k += step) f(Module{m, mods[t][k]});
    };
    const auto bad_at = [](std::string& s, const Module& q, const char* why) {
        if (s.size() < 200) s += std::string(" ") + why + " at " + std::to_string(int(q.x(0, 0))) + "," + std::to_string(int(q.y(0, 0)));
    };

    {
        int n = 0, bad = 0;
        std::string where;
        each(*m.riverwalk, w.riverwalk, "stair", 200, [&](const Module& q) {
            Sim sim(cw, m);
            sim.place(q.x(0, 1.2), q.y(0, 1.2), 0.05);
            sim.run(2.2, 1, 0, q.yaw(0, -1));
            const auto v = sim.view();
            const bool down = std::fabs(v.alt - k_walk_z) < 0.05 && v.grounded;
            sim.run(2.6, 1, 0, q.yaw(0, 1));
            const bool up = std::fabs(sim.view().alt) < 0.05;
            ++n;
            if (!down || !up) ++bad, bad_at(where, q, down ? "not up" : ("not down but " + std::to_string(v.alt).substr(0, 5)).c_str());
        });
        std::snprintf(buf, sizeof buf, "%d of them, down and up again; %d failed%s", n, bad, where.c_str());
        check(n > 50 && bad == 0, "the stairs to the riverwalk", buf);
    }
    {
        // Whatever stands on the walk is on it, not past its kerb, and so is everyone.
        int things = 0, people = 0, bad = 0;
        std::string where;
        const auto on = [&](double px, double py, double z) {
            const auto g = cw.raycast_down(world::wrap_x(px), py, z + 0.5);
            return g && std::fabs(g->alt - z) < 0.15;
        };
        std::vector<game::StillFigure> still;
        for (const char* what : {"quay_bench", "planter", "stair"})
            each(*m.riverwalk, w.riverwalk, what, 100000, [&](const Module& q) {
                if (q.b.z > -1.0f) return;
                ++things;
                const double half = std::string(what) == "quay_bench" ? 1.15 : 0.0, deep = std::string(what) == "stair" ? -4.8 : -0.55;
                for (const double lx : {-half, half})
                    if (!on(q.x(lx, deep), q.y(lx, deep), k_walk_z)) {
                        ++bad, bad_at(where, q, what);
                        break;
                    }
                still.clear();
                life.still_near(q.x(0, 0), q.y(0, 0), 14.0, still);
                for (const auto& f : still) {
                    if (f.kind != 0 || f.indoors || std::fabs(f.alt - k_walk_z) > 0.05) continue;
                    ++people;
                    if (!on(f.x, f.y, f.alt)) ++bad, bad_at(where, q, "someone");
                }
            });
        std::snprintf(buf, sizeof buf, "%d benches, tubs and stairs and %d looks at people; %d off it%s", things, people, bad, where.c_str());
        check(things > 1000 && people > 500 && bad == 0, "what is on the riverwalk stands on it", buf);
    }
    {
        // Every kind of pavilion: in at its door, and where there is a terrace up to that from the street.
        int in = 0, on = 0, bad = 0;
        std::string where;
        for (const world::BridgeType& t : m.riverwalk->types) {
            if (!t.name.starts_with("quay_") || t.name == "quay_bench") continue;
            const bool big = t.shade[0][2] > 5, shop = t.seats.empty();
            each(*m.riverwalk, w.riverwalk, t.name, 12, [&](const Module& q) {
                Sim sim(cw, m);
                const double door = big ? 0.0 : 1.925;
                sim.place(q.x(door, -8.3), q.y(door, -8.3), k_walk_z + 0.03);
                sim.run(1.2, 1, 0, q.yaw(0, 1));
                const auto v = sim.view();
                ++in;
                if (q.back(v.x, v.y) < k_front + 0.8 || std::fabs(v.alt - k_walk_z) > 0.06) ++bad, bad_at(where, q, (t.name + " shut").c_str());
                if (shop) return;
                const double sx = big ? 0.0 : -2.15;
                sim.place(q.x(sx, 4.2), q.y(sx, 4.2), 0.05);
                sim.run(1.4, 1, 0, q.yaw(0, -1));
                ++on;
                if (std::fabs(sim.view().alt - (k_walk_z + k_roof)) > 0.08) ++bad, bad_at(where, q, (t.name + " no roof").c_str());
            });
        }
        std::snprintf(buf, sizeof buf, "%d entered, %d roofs climbed; %d failed%s", in, on, bad, where.c_str());
        check(in > 100 && on > 50 && bad == 0, "the riverwalk's pavilions", buf);
    }
    {
        // Nobody walks through anything: whoever is on the walk near a lifebuoy (one every 80 m), there is room for them.
        std::vector<game::Walker> now;
        std::vector<physics::Tri> tris;
        int n = 0, off = 0, in = 0;
        double wx = 0, wy = 0;
        each(*m.riverwalk, w.riverwalk, "lifebuoy", 400, [&](const Module& q) {
            for (const double t : {100.0, 700.0}) {
                now.clear();
                life.walkers_near(q.x(0, 0), q.y(0, 0), 45.0, t, now);
                for (const game::Walker& p : now) {
                    if (p.alt > -1) continue;
                    ++n;
                    const auto g = cw.raycast_down(p.x, p.y, p.alt + 1.7);
                    tris.clear();
                    cw.gather(p.x, p.y, p.alt, 2.5f, tris);
                    const bool no_ground = !g || std::fabs(g->alt - p.alt) > 0.05, inside = physics::capsule_penetration(tris, {}) > 0.15f;
                    off += no_ground, in += inside;
                    if (no_ground || inside) wx = p.x, wy = p.y;
                }
            }
        });
        std::snprintf(buf, sizeof buf, "%d looked at: %d off the ground, %d in something (last at %.0f, %.0f)", n, off, in, wx, wy);
        check(n > 500 && off == 0 && in <= n / 200, "people walk along the river", buf);
    }
    if (life.boat_count()) {
        // The boats under way: in deep enough water, through nothing, never into one another, and shouldering a swimmer aside.
        int n = 0, dry = 0, in = 0, met = 0, swum = 0, through = 0;
        double wx = 0, wy = 0;
        std::vector<physics::Tri> tris;
        for (double t = 0; t < 1500; t += 41) {
            std::vector<game::MovingBoat> all;
            for (uint32_t k = 0; k < life.boat_count(); ++k) all.push_back(life.boat(k, t));
            for (size_t k = 0; k < all.size(); ++k) {
                const game::MovingBoat& b = all[k];
                const game::BoatType& type = life.boat_types()[b.type];
                bool wet = true, clear = true;
                for (const double u : {-0.45, -0.15, 0.15, 0.4})
                    for (const double v : {-0.45, 0.45}) {
                        const double s = u > 0.3 ? 0.4 * v : v;      // the bow is narrow
                        const double x = world::wrap_x(b.x + std::sin(b.yaw) * u * type.length + std::cos(b.yaw) * s * type.width);
                        const double y = b.y + std::cos(b.yaw) * u * type.length - std::sin(b.yaw) * s * type.width;
                        const auto water = cw.water(x, y);
                        wet &= water && water->depth > 0.7;
                        tris.clear();
                        cw.gather(x, y, b.alt + 0.1, 2.5f, tris);
                        clear &= physics::capsule_penetration(tris, {}) < 0.02f;
                    }
                ++n, dry += !wet, in += !clear;
                if (!wet || !clear) wx = b.x, wy = b.y;
                for (size_t q = k + 1; q < all.size(); ++q)
                    if (std::hypot(world::wrap_dx(all[q].x - b.x), all[q].y - b.y) < 4.5) ++met, wx = b.x, wy = b.y;
            }
        }
        for (uint32_t k = 0; k < life.boat_count(); k += 40) {
            // Treading water 12 m ahead of it.
            Sim sim(cw, m);
            const game::MovingBoat b = life.boat(k, 0);
            double p[2];
            life.boat_was(k, 0, -12.0, p);
            sim.place(p[0], p[1], b.alt - 1.4);
            ++swum;
            game::TrainSystem clock;        // no trains, only the time
            for (double t = 0; t < 6; t += 1.0 / 60.0) {
                clock.clock = t;
                game::update_player(sim.reg, sim.player, {}, cw, sim.frame, m.map_h, 1.0 / 60.0, &clock, nullptr, nullptr, 0.0, &life);
                const game::MovingBoat at = life.boat(k, t);
                const auto v = sim.view();
                through += std::hypot(world::wrap_dx(v.x - at.x), v.y - at.y) < 0.8;
            }
        }
        std::snprintf(buf, sizeof buf, "%zu boats, %d places: %d aground, %d in something (last at %.0f, %.0f), %d into one another; %d swimmers met, %d frames inside one",
                      life.boat_count(), n, dry, in, wx, wy, met, swum, through);
        check(life.boat_count() > 100 && dry == 0 && in == 0 && met == 0 && through == 0, "the boats under way", buf);
    }
    {
        // Out of the water: at the walk's edge, at the docks, on to the boats one can step aboard; and not up a wall.
        struct Kind { const char* what; const world::BridgeManifest& set; const std::vector<std::vector<world::BridgeInstance>>& mods;
                      double x, y, dx, dy, alt; };
        // From local (x, y), swimming along (dx, dy); `alt`: the least to be stood at in the end.
        const Kind kinds[] = {
            {"lifebuoy", *m.riverwalk, w.riverwalk, 0, 0, 0, 0, k_walk_z - 0.05},
            {"head", *m.marina, w.marina, 1.0, 0, 0, 0, m.water_z + 0.45},
            {"rowboat", *m.marina, w.marina, 0, 0, 0, 0, m.water_z + 0.35},
            {"houseboat", *m.marina, w.marina, 5.0, 0, 0, 0, m.water_z + 0.75}};
        for (const Kind& k : kinds) {
            int n = 0, bad = 0;
            double worst = 0;
            std::string where;
            each(k.set, k.mods, k.what, 25, [&](const Module& q) {
                // In from wherever there is open water within 4 to 14 m.
                const double tx = q.x(k.x, k.y), ty = q.y(k.x, k.y);
                std::vector<physics::Tri> tris;
                for (double r = 4; r < 14; r += 1)
                    for (int a = 0; a < 16; ++a) {
                        const double ca = std::cos(2 * k_pi * a / 16), sa = std::sin(2 * k_pi * a / 16);
                        bool open = true;
                        double start = r;
                        for (const double d : {0.0, 0.7, 1.4}) {        // room there, and a little way in
                            tris.clear();
                            const double px = world::wrap_x(tx + ca * (start - d)), py = ty + sa * (start - d);
                            const auto water = cw.water(px, py);
                            const auto top = cw.raycast_down(px, py, m.water_z + 3.0);
                            cw.gather(px, py, m.water_z - 1.4, 2.5f, tris);
                            open = open && water && water->depth > 2 && (!top || top->alt < m.water_z - 1.5) && physics::capsule_penetration(tris, {}) < 0.001f;
                        }
                        if (!open) continue;
                        Sim sim(cw, m);
                        sim.place(world::wrap_x(tx + ca * r), ty + sa * r, m.water_z - 1.4);
                        game::PlayerInput in;
                        in.yaw = static_cast<float>(std::atan2(-ca, -sa)), in.forward = 1;
                        double t = 0;
                        for (; t < 14 && !(sim.view().alt > k.alt && sim.view().grounded); t += 1.0 / 60.0)
                            game::update_player(sim.reg, sim.player, in, cw, sim.frame, m.map_h, 1.0 / 60.0);
                        ++n;
                        worst = std::max(worst, t);
                        if (t >= 14) ++bad, bad_at(where, q, "stuck");
                        return;
                    }
            });
            std::snprintf(buf, sizeof buf, "%d times, %d failed; %.1f s at most%s", n, bad, worst, where.c_str());
            int there = 0;      // a narrow river has no marinas
            each(k.set, k.mods, k.what, 25, [&](const Module&) { ++there; });
            check((n > 8 || !there) && bad == 0, (std::string("out of the water: ") + k.what).c_str(), buf);
        }
    }
}
