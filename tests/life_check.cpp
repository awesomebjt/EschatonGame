// The people, cars and pigeons (game::StreetLife): where they stand, that the cars keep to the roads and
// are solid, that a moving one throws the player aside, and that the pigeons keep over the roofs and
// under 200 m.

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "core/json.h"
#include "game/street_life.h"
#include "game/trains.h"
#include "sim.h"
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

void check_life(const world::Manifest& m, const physics::CollisionWorld& cw)
{
    char buf[512];
    game::StreetLife life;
    life.load(WORLD_DIR, m);
    car_sizes(life);
    std::snprintf(buf, sizeof buf, "%zu standing still, %zu moving cars, %zu pigeons", life.still_count(), life.car_count(),
                  life.pigeon_count());
    check(life.still_count() > 100000 && life.car_count() > 1000 && life.pigeon_count() > 1000, "the street life loads", buf);
    if (life.empty()) return;

    // Everyone and everything that stands still stands on something: the pavement, a platform, a bench's
    // seat, the road.
    {
        std::vector<game::StillFigure> still;
        // A barber's customer: his chair (Shop.barber in tools/forma_shops.py) has no collision, being behind a
        // shut shopfront, so what is under him is the floor, that far down.
        constexpr double k_barber_seat = 0.62;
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
                if (f.kind == 1 && f.indoors && std::fabs(f.alt - k_barber_seat) < 0.006 && gap > 0.15) {
                    ++barbers;
                    gap = std::fabs(gap - k_barber_seat);
                }
                ++n;
                if (gap > 0.15) { ++off; ++offk[f.kind]; }
                if (gap > worst) { worst = gap; wx = f.x; wy = f.y; }
            }
        }
        std::snprintf(buf, sizeof buf, "%d sampled (%d standing, %d on benches, %d cars, %d vans), %d off the ground "
                      "by over 15 cm (%d, %d, %d, %d; worst %.2f m at %.0f, %.0f); %d in barbers' chairs", n, kinds[0], kinds[1], kinds[4], kinds[5], off,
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
        life.still_near(1721.0, 19058.0, 300.0, still);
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
        // A car ahead on its lane, the player standing in its way.
        std::vector<game::MovingCar> cars;
        const double t = 80.0;
        life.cars_near(1721.0, 19058.0, 400.0, t, cars);
        const game::MovingCar* car = nullptr;
        for (const auto& c : cars)
            if (std::fabs(c.pitch) < 0.01 && c.alt < 0.0) { car = &c; break; }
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
        }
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
