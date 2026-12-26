// The people, cars and pigeons (game::StreetLife): where they stand, that the cars keep to the roads and
// are solid, that a moving one throws the player aside, and that the pigeons keep over the roofs and
// under 200 m.

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "core/json.h"
#include "ecs/components/player.h"
#include "game/ground_seats.h"
#include "game/injury.h"
#include "game/street_life.h"
#include "game/trains.h"
#include "sim.h"
#include "world/world_loader.h"
#include "world/train_shape.h"
#include "world/wrap.h"

namespace {

// The cars' sizes from tools/figures.py's index, without loading its models.
void car_sizes(game::StreetLife& life)
{
    std::ifstream     in(std::string(ASSETS_DIR) + "/models/figures/index.json", std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    const auto doc = json::parse(text.str());
    if (!doc) return;
    game::CarSize sz[2];
    const json::Value& models = (*doc)["models"];
    for (size_t k = 0; k < models.size(); ++k) {
        const json::Value& e = models[k];
        const int i = e["name"].as_string() == "car" ? 0 : e["name"].as_string() == "van" ? 1 : -1;
        if (i < 0) continue;
        sz[i] = {static_cast<float>(e["length"].as_double()), static_cast<float>(e["width"].as_double()),
                 static_cast<float>(e["height"].as_double())};
    }
    life.set_sizes(sz[0], sz[1]);
}

} // namespace

void check_life(const world::Manifest& m, const physics::CollisionWorld& cw, const std::string& world_dir)
{
    char buf[512];
    game::StreetLife life;
    life.load(world_dir, m);
    car_sizes(life);
    std::snprintf(buf, sizeof buf, "%zu standing still, %zu moving cars, %zu pigeons", life.still_count(), life.car_count(),
                  life.pigeon_count());
    check(life.still_count() > 100000 && life.car_count() > 1000 && life.pigeon_count() > 1000, "the street life loads", buf);
    if (life.empty()) return;

    // Everyone and everything that stands still stands on something: the pavement, a platform, a bench's
    // seat, the road.
    {
        std::vector<game::StillFigure> still;
        // A barber's customer, and those at an office's desks: their chairs (Shop.barber in tools/forma_shops.py,
        // Front.desks in forma_fronts.py) have no collision, being behind a shut front, so what is under them is
        // the floor, that far down.
        constexpr double k_shut_in[] = {0.62, 0.46};
        int barbers = 0;
        int n = 0, off = 0, kinds[6] = {}, offk[6] = {};
        double worst = 0, wx = 0, wy = 0;
        for (int k = 0; k < 400; ++k) {
            still.clear();
            const double x = std::fmod(k * 7919.3, m.map_w), y = 1500.0 + std::fmod(k * 3571.7, m.map_h - 3000.0);
            life.still_near(x, y, 300.0, still);
            for (size_t i = 0; i < still.size(); i += 7) {
                const game::StillFigure& f = still[i];
                if (f.kind > 5) { ++off; continue; }
                ++kinds[f.kind];
                const auto g = cw.raycast_down(f.x, f.y, f.alt + 0.6);
                double gap = g ? std::fabs(f.alt - g->alt) : 99.0;   // a bench's seat collides, so is the hit
                for (const double seat : k_shut_in)
                    if (f.kind == 1 && f.indoors && std::fabs(f.alt - seat) < 0.006 && std::fabs(gap - seat) < 0.15) {
                        ++barbers;
                        gap = std::fabs(gap - seat);
                    }
                // A stadium's stands collide as a slope under the steps' edges (tools/feature_shapes.py), up to a
                // step's depth below who sits on them.
                if (f.kind == 1 && !f.indoors && f.alt > 1.0f && gap < 0.7) gap = std::min(gap, 0.15);
                ++n;
                if (gap > 0.15) { ++off; ++offk[f.kind]; }
                if (gap > worst) { worst = gap; wx = f.x; wy = f.y; }
            }
        }
        std::snprintf(buf, sizeof buf, "%d sampled (%d standing, %d on benches, %d cars, %d vans), %d off the ground "
                      "by over 15 cm (%d, %d, %d, %d; worst %.2f m at %.0f, %.0f); %d in barbers' and office chairs", n, kinds[0], kinds[1], kinds[4], kinds[5], off,
                      offk[0], offk[1], offk[4], offk[5], worst, wx, wy, barbers);
        check(n > 1000 && off <= n / 200, "people and parked cars stand on something", buf);
    }

    // Those who walk: on the pavement, through nothing, each at a walking pace and round their way without a jump.
    {
        std::vector<game::Walker> now, next;
        int    n = 0, off = 0, fast = 0;
        double worst = 0, wx = 0, wy = 0, quickest = 0;
        for (int k = 0; k < 300; ++k) {
            now.clear();
            next.clear();
            const double x = std::fmod(k * 5003.9, m.map_w), y = 1500.0 + std::fmod(k * 3109.3, m.map_h - 3000.0), t = 40.0 + k * 17.0;
            life.walkers_near(x, y, 300.0, t, now);
            life.walkers_near(x, y, 310.0, t + 0.1, next);
            for (const game::Walker& w : now) {
                // From over their heads: a table, a wall or a step in the way would be met first.
                const auto   g   = cw.raycast_down(w.x, w.y, w.alt + 1.7);
                const double gap = g ? std::fabs(w.alt - g->alt) : 99.0;
                ++n;
                if (gap > 0.1) ++off;
                if (gap > worst) { worst = gap; wx = w.x; wy = w.y; }
                double step = 1e9;
                for (const game::Walker& o : next)
                    if (o.seed == w.seed) step = std::min(step, std::hypot(world::wrap_dx(o.x - w.x), o.y - w.y));
                quickest = std::max(quickest, step * 10.0);
                if (step > 0.25) ++fast;
            }
        }
        std::snprintf(buf, sizeof buf, "%zu in all, %d sampled, %d with something in their way (worst %.2f m at %.0f, %.0f), "
                      "%d that jumped (fastest %.2f m/s)", life.walker_count(), n, off, worst, wx, wy, fast, quickest);
        check(life.walker_count() > 100000 && n > 1000 && off <= n / 200 && fast == 0, "people walk the pavements", buf);
    }

    // The moving cars keep to the roads and bridges.
    {
        std::vector<game::MovingCar> cars;
        int n = 0, off = 0;
        double worst = 0;
        for (int k = 0; k < 300; ++k) {
            cars.clear();
            const double x = std::fmod(k * 6007.1, m.map_w), y = 1500.0 + std::fmod(k * 2711.3, m.map_h - 3000.0);
            life.cars_near(x, y, 400.0, 100.0 + k * 13.0, cars);
            for (const game::MovingCar& c : cars) {
                const auto g = cw.raycast_down(c.x, c.y, c.alt + 0.6);
                const double gap = g ? std::fabs(c.alt - g->alt) : 99.0;
                ++n;
                if (gap > 0.2) ++off;
                worst = std::max(worst, gap);
            }
        }
        std::snprintf(buf, sizeof buf, "%d sampled, %d off the road by over 20 cm (worst %.2f m)", n, off, worst);
        check(n > 500 && off <= n / 200, "moving cars keep to the roads", buf);

        // Those near a place, against every car there is.
        std::vector<game::MovingCar> all, near;
        int wrong = 0, found = 0;
        for (const double t : {0.0, 777.0, 5001.5}) {
            all.clear();
            life.cars_near(0, 0.5 * m.map_h, m.map_w + m.map_h, t, all);
            if (all.size() != life.car_count()) ++wrong;
            for (int k = 0; k < 60; ++k) {
                const double x = std::fmod(k * 7013.7, m.map_w), y = 1000.0 + std::fmod(k * 4711.3, m.map_h - 2000.0);
                const double reach = k % 2 ? 1100.0 : 12.0;
                near.clear();
                life.cars_near(x, y, reach, t, near);
                size_t n_all = 0;
                for (const game::MovingCar& c : all) n_all += std::hypot(world::wrap_dx(c.x - x), c.y - y) <= reach;
                if (n_all != near.size()) ++wrong;
                found += static_cast<int>(near.size());
            }
        }
        std::snprintf(buf, sizeof buf, "%d found round 180 places, %d places wrong", found, wrong);
        check(found > 5000 && wrong == 0, "every car near a place is found", buf);
    }

    // Where to try them: somewhere with a parked car, one coming and people about, whatever the world. The first
    // cylinder's street comes first, then a grid over the map.
    double spot[2] = {1721.0, 19058.0};
    const auto busy = [&](double x, double y) {
        std::vector<game::StillFigure> still;
        std::vector<game::MovingCar>   cars;
        life.still_near(x, y, 300.0, still);
        life.cars_near(x, y, 400.0, 80.0, cars);
        int parked = 0, standing = 0, moving = 0;
        for (const auto& f : still) {
            parked += f.kind == 4;
            standing += f.kind == 0 && !f.indoors;
        }
        for (const auto& c : cars) moving += std::fabs(c.pitch) < 0.01 && c.alt < 0.0;
        return parked > 0 && standing > 40 && moving > 0;
    };
    for (int n = 0; n < 400 && !busy(spot[0], spot[1]); ++n) {
        spot[0] = (n % 20 + 0.5) * m.map_w / 20.0;
        spot[1] = 5000.0 + (n / 20 + 0.5) * (m.map_h - 10000.0) / 20.0;
    }

    // The player walks into a parked car and stops at its side; a moving car throws them aside. Both need
    // the clock, which runs on the trains'.
    game::TrainSystem ts;
    auto shape = world::load_train_shape(std::string(ASSETS_DIR) + "/models/trains");
    if (!shape || !ts.create(m, std::move(*shape))) {
        check(false, "a parked car is solid", "no trains, so no clock");
        return;
    }
    {
        std::vector<game::StillFigure> still;
        life.still_near(spot[0], spot[1], 300.0, still);
        const game::StillFigure* car = nullptr;
        for (const auto& f : still)
            if (f.kind == 4) { car = &f; break; }
        if (!car) {
            check(false, "a parked car is solid", "no parked car near the test spot");
        } else {
            Sim sim(cw, m);
            sim.trains = &ts;
            sim.life   = &life;
            ts.clock   = 50.0;
            // 3 m out from its road side (its left: the curb is on its right), walking at it.
            const double f[2] = {std::sin(car->yaw), std::cos(car->yaw)}, r[2] = {f[1], -f[0]};
            sim.place(car->x - r[0] * 3.0, car->y - r[1] * 3.0, car->alt);
            const float yaw = static_cast<float>(std::atan2(r[0], r[1]));
            sim.run(3.0, 1.0f, 0.0f, yaw);
            const auto v = sim.view();
            const double side = world::wrap_dx(v.x - car->x) * r[0] + (v.y - car->y) * r[1];
            std::snprintf(buf, sizeof buf, "walked at it for 3 s, stopped %.2f m from its middle (its side at %.2f)", -side,
                          0.5 * life.size(4).width);
            check(-side > 0.5 * life.size(4).width + 0.25 && -side < 1.6, "a parked car is solid", buf);
        }
    }
    {
        // Likewise at someone standing in the open, from in front of them.
        std::vector<game::StillFigure> still;
        life.still_near(spot[0], spot[1], 300.0, still);
        int tried = 0, stopped = 0;
        for (const auto& p : still) {
            if (p.kind != 0 || p.indoors || tried >= 12) continue;
            // Nobody else, nor a car, within the way to them.
            bool clear = true;
            for (const auto& o : still)
                if (&o != &p && std::hypot(world::wrap_dx(o.x - p.x), o.y - p.y) < 4.5) clear = false;
            if (!clear) continue;
            Sim sim(cw, m);
            sim.trains = &ts;
            sim.life   = &life;
            ts.clock   = 50.0;
            const double f[2] = {std::sin(p.yaw), std::cos(p.yaw)};
            sim.place(p.x + f[0] * 1.5, p.y + f[1] * 1.5, p.alt);
            sim.run(1.5, 1.0f, 0.0f, static_cast<float>(std::atan2(-f[0], -f[1])));
            const auto   v     = sim.view();
            const double ahead = world::wrap_dx(v.x - p.x) * f[0] + (v.y - p.y) * f[1];
            ++tried;
            if (ahead > 0.3 && ahead < 1.0) ++stopped;
        }
        std::snprintf(buf, sizeof buf, "walked at %d of them, stopped by %d", tried, stopped);
        check(tried > 2 && stopped == tried, "someone standing is solid", buf);
    }
    {
        // A car ahead on its lane, the player standing in its way.
        std::vector<game::MovingCar> cars;
        const double t = 80.0;
        life.cars_near(spot[0], spot[1], 400.0, t, cars);
        const game::MovingCar* car = nullptr;
        // One that goes straight on over the spot 18 m ahead of it, not off round a corner first.
        std::vector<game::MovingCar> later;
        life.cars_near(spot[0], spot[1], 450.0, t + 1.5, later);
        for (const auto& c : cars) {
            if (std::fabs(c.pitch) >= 0.01 || c.alt >= 0.0) continue;
            const double ax = c.x + std::sin(c.yaw) * 18.0, ay = c.y + std::cos(c.yaw) * 18.0;
            for (const auto& o : later)
                if (std::hypot(world::wrap_dx(o.x - ax), o.y - ay) < 0.5 && std::cos(o.yaw - c.yaw) > 0.99) { car = &c; break; }
            if (car) break;
        }
        if (!car) {
            check(false, "a car throws the player aside", "no moving car near the test spot");
        } else {
            Sim sim(cw, m);
            sim.trains = &ts;
            sim.life   = &life;
            ts.clock   = t;
            const double f[2] = {std::sin(car->yaw), std::cos(car->yaw)}, r[2] = {f[1], -f[0]};
            const double px = car->x + f[0] * 18.0, py = car->y + f[1] * 18.0;
            sim.place(px, py, car->alt);
            // Only the first car: a busy road's next lane may have another, which throws them back.
            sim.run(2.0);
            const auto v = sim.view();
            const double dx = world::wrap_dx(v.x - px), dy = v.y - py;
            const double aside = std::fabs(dx * r[0] + dy * r[1]), along = dx * f[0] + dy * f[1];
            std::snprintf(buf, sizeof buf, "thrown %.1f m aside and %.1f m along; %s", aside, along,
                          std::isfinite(v.x) ? "on their feet again" : "lost");
            check(std::isfinite(v.x) && aside > 0.5 * life.size(car->kind).width && along < 20.0,
                  "a car throws the player aside", buf);

            // It hurts, by its speed; and rest heals.
            const auto& hurt = sim.reg.get<ecs::Injury>(sim.player);
            const float after = hurt.health;
            const int   level = hurt.level;
            sim.life = nullptr;     // off the road, as far as they are concerned
            sim.run(20.0);
            std::snprintf(buf, sizeof buf, "hit at %.1f m/s, %s, health %.0f; %.0f after 20 s of rest", hurt.speed,
                          game::hurt_name(game::Hurt(level)), after, hurt.health);
            check(level >= 1 && after < 100.0f && hurt.health > after, "a car's hit hurts, and rest heals", buf);
        }
    }

    // The seats that stand still: as many as there are guests and more, each guest on one, and sitting and standing up.
    {
        const auto w = world::load_world(world_dir);
        game::GroundSeats seats;
        if (w) {
            const world::Manifest& wm = w->manifest;
            for (const auto& [block, modules] : {std::pair{&wm.props, &w->props}, std::pair{&wm.diners, &w->diners},
                                                 std::pair{&wm.eateries, &w->eateries}, std::pair{&wm.lobbies, &w->lobbies},
                                                 std::pair{&wm.fronts, &w->fronts}, std::pair{&wm.cathedrals, &w->cathedrals},
                                                 std::pair{&wm.riverwalk, &w->riverwalk}, std::pair{&wm.marina, &w->marina}})
                if (*block) seats.add(wm, **block, *modules);
        }
        // From in front of each seated guest, looking at them: taken. And a little to either side there are free ones.
        std::vector<game::StillFigure> still;
        int guests = 0, sat_on = 0, freed = 0, stood = 0, tried = 0;
        double eye_off = 0;
        Sim sim(cw, m);
        for (int k = 0; k < 200; ++k) {
            still.clear();
            life.still_near(std::fmod(k * 7919.3, m.map_w), 1500.0 + std::fmod(k * 3571.7, m.map_h - 3000.0), 200.0, still);
            for (size_t i = 0; i < still.size(); i += 5) {
                const game::StillFigure& f = still[i];
                if (f.kind != 1) continue;
                const double sy = std::sin(f.yaw), cy = std::cos(f.yaw);
                ++guests;
                for (const double side : {0.0, -0.9, 0.9}) {
                    const double tx = f.x + cy * side, ty = f.y - sy * side, ex = tx + sy, ey = ty + cy, ez = f.alt + 1.2;
                    const double n = std::sqrt(1.0 + 0.9 * 0.9), d[3] = {-sy / n, -cy / n, -0.9 / n};
                    const auto s = seats.in_view(ex, ey, ez, d, &life);
                    if (!s) continue;
                    if (std::hypot(world::wrap_dx(s->x - f.x), s->y - f.y) < 0.3) ++sat_on;
                    ++freed;
                    if (++tried > 40) continue;
                    sim.place(ex, ey, s->floor + 0.02);
                    const auto before = sim.view();
                    game::sit_on_ground(sim.reg, sim.player, sim.frame.radius, *s);
                    sim.run(0.5);
                    auto eye = sim.view();
                    eye.alt += sim.reg.get<ecs::Seated>(sim.player).eye;
                    eye_off = std::max(eye_off, std::fabs(eye.alt - s->z - 1.0) + std::hypot(world::wrap_dx(eye.x - s->x), eye.y - s->y) - 0.3);
                    game::stand(sim.reg, sim.player, nullptr, nullptr, sim.frame.radius);
                    const auto now = sim.view();
                    stood += game::player_seat(sim.reg, sim.player) < 0 && std::hypot(now.x - before.x, now.y - before.y) < 0.01;
                }
            }
        }
        std::snprintf(buf, sizeof buf, "%zu seats; beside %d guests %d free, %d of them under someone; the eyes within %.3f m, "
                      "up again where they stood %d of %d", seats.count(), guests, freed, sat_on, eye_off, stood, std::min(tried, 40));
        check(seats.count() > life.still_count() / 100 && guests > 100 && freed > 50 && sat_on == 0 && eye_off < 0.01
                  && stood == std::min(tried, 40), "one can sit on the free seats of benches, diners and halls", buf);
    }

    // The pigeons: over the roofs (and the trees, the ground) and under 200 m, for an hour.
    {
        std::vector<game::Pigeon> birds;
        int n = 0, low = 0, high = 0;
        double lowest = 1e9, lx = 0, ly = 0, la = 0;
        for (int k = 0; k < 120; ++k) {
            birds.clear();
            const double x = std::fmod(k * 4111.7, m.map_w), y = 2000.0 + std::fmod(k * 1999.1, m.map_h - 4000.0);
            life.pigeons_near(x, y, 3000.0, k * 30.0, birds);
            for (size_t i = 0; i < birds.size(); i += 3) {
                const game::Pigeon& b = birds[i];
                const auto g = cw.raycast_down(b.x, b.y, 600.0);
                const double clear = b.alt - (g ? g->alt : 0.0);
                ++n;
                if (clear < 8.0) ++low;
                if (b.alt > 200.0) ++high;
                if (clear < lowest) { lowest = clear; lx = b.x; ly = b.y; la = b.alt; }
            }
        }
        std::snprintf(buf, sizeof buf, "%d sampled over an hour: %d within 8 m of what is under them (least %.1f m, at %.0f, %.0f, %.0f m up), "
                      "%d over 200 m", n, low, lowest, lx, ly, la, high);
        check(n > 1000 && low == 0 && high == 0, "pigeons fly over the roofs, under 200 m", buf);
    }
}
