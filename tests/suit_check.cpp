// The wingsuit and the hurts (docs/decisions/0020-wingsuit-and-injury.md): the glide it flies hands-off,
// what the rotating frame does to it, banking, pulling up and stalling, landing, and how hard a fall hurts.

#include <cmath>
#include <numbers>

#include "ecs/components/physics.h"
#include "ecs/components/player.h"
#include "ecs/components/spatial.h"
#include "game/injury.h"
#include "sim.h"
#include "world/air.h"

namespace {

// A flight from (x, y, alt) along `yaw`, already gliding: 38 m/s forward and 16 down.
void launch(Sim& sim, double x, double y, double alt, float yaw)
{
    game::launch_suit(sim.reg, sim.player, sim.frame.radius, x, y, alt, yaw, 38.0f);
    sim.reg.get<ecs::Velocity>(sim.player).z = -16.0f;
}

const ecs::Injury& injury(const Sim& sim) { return sim.reg.get<ecs::Injury>(sim.player); }

} // namespace

void check_suit(const world::Manifest& m, const physics::CollisionWorld& cw)
{
    char buf[512];
    Sim sim(cw, m);
    double x = 0.5 * m.map_w, y = 0.5 * m.map_h, ground = 0;
    game::find_spawn(cw, x, y, ground);

    // -- The suit itself: a best glide of 2.5, trimmed a little faster ---------------------------------
    // Its lift and drag at trim, level at the floor, with no frame: what it would fly on Earth in this air.
    {
        const physics::SuitParams p;
        physics::Suit suit{true, 0.0f, 0.0f, 0.0f, 0.0f};
        const float  u[3] = {0.0f, 40.0f, 0.0f};
        double a[3];
        physics::suit_acceleration(suit, p, u, world::Air::density(0.0, m.radius), a);
        const double ld = a[2] / -a[1];
        // The speed at which that lift holds one up at 1 g, gliding at that angle.
        const double v = 40.0 * std::sqrt(9.81 * std::cos(std::atan(1.0 / ld)) / a[2]);
        std::snprintf(buf, sizeof buf, "lift/drag %.2f at trim (aoa %.1f deg); at 1 g it glides at %.1f m/s, %.1f "
                      "forward and %.1f down", ld, suit.alpha * 180 / std::numbers::pi, v, v * std::cos(std::atan(1.0 / ld)),
                      v * std::sin(std::atan(1.0 / ld)));
        const double fwd = v * std::cos(std::atan(1.0 / ld)), sink = v * std::sin(std::atan(1.0 / ld));
        check(ld > 2.2 && ld < 2.6 && fwd > 35 && fwd < 55 && sink > 12 && sink < 20, "the suit trims at ~2.4 : 1", buf);
    }

    // -- Hands-off in the habitat: it settles, along the axis, a little better --------------------------
    // Sinking, the frame pushes the flight anti-spinward (2 omega v_z), and anti-spinward one is lighter: an
    // axial glide drifts round that way and comes out better than the suit's own.
    {
        launch(sim, x, y, ground + 600, 0.0f);
        sim.run(10.0);
        const auto a = sim.view();
        sim.run(12.0);
        const auto b = sim.view();
        const double run  = std::hypot(world::wrap_dx(b.x - a.x), b.y - a.y);
        const double drop = a.alt - b.alt;
        const double fwd = std::hypot(b.v[0], b.v[1]), sink = -b.v[2];
        std::snprintf(buf, sizeof buf, "glide %.2f over 12 s at alt %.0f-%.0f; now %.1f m/s forward, %.1f down, "
                      "heading %+.0f deg", run / drop, a.alt - ground, b.alt - ground, fwd, sink,
                      b.heading * 180 / std::numbers::pi);
        check(b.suit && run / drop > 2.2 && run / drop < 3.6 && fwd > 30 && fwd < 48 && sink > 8 && sink < 20,
              "the suit glides hands-off", buf);
    }

    // -- The rotating frame: anti-spinward is lighter -----------------------------------------------------
    {
        double lost[2];
        for (int k = 0; k < 2; ++k) {
            const float yaw = k == 0 ? -0.5f * std::numbers::pi_v<float> : 0.5f * std::numbers::pi_v<float>;
            launch(sim, x, y, ground + 600, yaw);
            sim.run(15.0);
            lost[k] = ground + 600 - sim.view().alt;
        }
        std::snprintf(buf, sizeof buf, "in 15 s anti-spinward lost %.0f m, spinward %.0f m", lost[0], lost[1]);
        check(lost[0] < 0.8 * lost[1], "anti-spinward glides further", buf);
    }

    // -- Banking turns the flight, and costs height ---------------------------------------------------------
    {
        launch(sim, x, y, ground + 600, 0.0f);
        sim.run(4.0);
        const double level = ground + 600 - sim.view().alt;
        launch(sim, x, y, ground + 600, 0.0f);
        sim.run(4.0, 0.0f, 1.0f);
        const auto v = sim.view();
        const double banked = ground + 600 - v.alt;
        std::snprintf(buf, sizeof buf, "4 s of D: heading %+.0f deg, bank %.0f deg; lost %.0f m, level %.0f m",
                      v.heading * 180 / std::numbers::pi, v.bank * 180 / std::numbers::pi, banked, level);
        check(v.heading > 0.3f && banked > level, "D banks right and turns", buf);
    }

    // -- S: a short pull flares, a long one stalls ----------------------------------------------------------
    {
        launch(sim, x, y, ground + 600, 0.0f);
        sim.run(5.0);
        const float before = -sim.view().v[2];
        sim.run(0.6, -1.0f);
        float least = 1e9f;
        for (int k = 0; k < 30; ++k) {
            sim.run(0.05);
            least = std::min(least, -sim.view().v[2]);
        }
        std::snprintf(buf, sizeof buf, "sink %.1f m/s, down to %.1f after 0.6 s of S", before, least);
        check(least < 0.5f * before, "a short pull flares", buf);

        launch(sim, x, y, ground + 600, 0.0f);
        sim.run(5.0);
        float most_alpha = 0, slowest = 1e9f;
        for (int k = 0; k < 60; ++k) {
            sim.run(0.05, -1.0f);
            const auto v = sim.view();
            most_alpha = std::max(most_alpha, v.alpha);
            slowest    = std::min(slowest, std::hypot(v.v[0], v.v[1], v.v[2]));
        }
        sim.run(3.0, -1.0f);
        const auto e = sim.view();
        const float fwd = std::hypot(e.v[0], e.v[1]), sink = -e.v[2];
        std::snprintf(buf, sizeof buf, "3 s of S: aoa to %.0f deg, airspeed down to %.1f; 3 s more: %.1f forward, %.1f down",
                      most_alpha * 180 / std::numbers::pi, slowest, fwd, sink);
        check(most_alpha > 0.55f && slowest < 25.0f && sink > fwd, "holding S stalls and drops", buf);
    }

    // -- Landing takes it off; Q only in the air --------------------------------------------------------------
    {
        launch(sim, x, y, ground + 60, 0.0f);
        const uint32_t before = injury(sim).count;
        double t = 0;
        while (!sim.view().grounded && t < 20) {
            sim.run(1.0 / 60.0);
            t += 1.0 / 60.0;
        }
        const auto v = sim.view();
        const bool on_ground = game::toggle_suit(sim.reg, sim.player, 0.0f);
        std::snprintf(buf, sizeof buf, "landed after %.1f s: suit %s, hurt %s at %.1f m/s; Q on the ground %s", t,
                      v.suit ? "on" : "off", game::hurt_name(static_cast<game::Hurt>(injury(sim).level)),
                      injury(sim).speed, on_ground ? "put it on" : "did nothing");
        check(v.grounded && !v.suit && !on_ground && injury(sim).count > before && injury(sim).level >= 2,
              "landing in the suit takes it off", buf);
    }

    // -- The parachute: a jump in the suit opens it, without tearing anyone's arms off, and one lands unhurt -------
    {
        launch(sim, x, y, ground + 500, 0.0f);
        sim.run(5.0);
        const uint32_t before = injury(sim).count;
        float hardest = 0, last[3];
        std::copy(sim.view().v, sim.view().v + 3, last);
        sim.run(1.0 / 60.0, 0, 0, 0, true);
        for (int k = 0; k < 240; ++k) {
            auto v = sim.view();
            std::copy(v.v, v.v + 3, last);
            sim.run(1.0 / 60.0);
            v = sim.view();
            hardest = std::max(hardest, std::hypot(v.v[0] - last[0], v.v[1] - last[1], v.v[2] - last[2]) * 60.0f / 9.81f);
        }
        // It swings before it settles into its glide.
        float slow = 1e9f, fast = 0;
        for (int k = 0; k < 300; ++k) {
            sim.run(0.1);
            if (k < 200) continue;
            const auto w = sim.view();
            slow = std::min(slow, -w.v[2]), fast = std::max(fast, -w.v[2]);
        }
        const auto  v = sim.view();
        const float fwd = std::hypot(v.v[0], v.v[1]), sink = -v.v[2];
        // The last of it over the street, before it meets a wall.
        game::launch_suit(sim.reg, sim.player, sim.frame.radius, x, y, ground + 8, 0.0f, 9.0f);
        sim.reg.get<ecs::Wingsuit>(sim.player).canopy = 1.0f;
        double t = 0;
        while (!sim.view().grounded && t < 200) sim.run(1.0 / 60.0), t += 1.0 / 60.0;
        std::snprintf(buf, sizeof buf, "opens at %.1f g to %.1f m/s forward, %.1f down (%.1f to %.1f over ten seconds); on the ground %.0f s later, %u hurts", hardest, fwd,
                      sink, slow, fast, t, injury(sim).count - before);
        check(v.canopy >= 1.0f && hardest < 6.0f && fwd > 6.0f && fwd < 14.0f && sink > 2.0f && sink < 6.0f && fast - slow < 1.0f && sim.view().grounded
                  && injury(sim).count == before, "a parachute lands one unhurt", buf);
    }

    // -- How hard a fall hurts ----------------------------------------------------------------------------
    // Dropped from rest onto the street: 2 m (6 m/s), 4 m (9), 9 m (13), 20 m (20), 45 m (28 in the air).
    {
        const double heights[5] = {2, 4, 9, 20, 45};
        int levels[5];
        float speeds[5];
        for (int k = 0; k < 5; ++k) {
            sim.place(x, y, ground + heights[k]);
            sim.run(0.5);
            const uint32_t before = injury(sim).count;
            double t = 0;
            while (!sim.view().grounded && t < 10) {
                sim.run(1.0 / 60.0);
                t += 1.0 / 60.0;
            }
            sim.run(0.1);
            levels[k] = injury(sim).count > before ? injury(sim).level : 0;
            speeds[k] = injury(sim).count > before ? injury(sim).speed : 0.0f;
        }
        std::snprintf(buf, sizeof buf, "2/4/9/20/45 m: %s %.0f, %s %.0f, %s %.0f, %s %.0f, %s %.0f m/s",
                      game::hurt_name(game::Hurt(levels[0])), speeds[0], game::hurt_name(game::Hurt(levels[1])), speeds[1],
                      game::hurt_name(game::Hurt(levels[2])), speeds[2], game::hurt_name(game::Hurt(levels[3])), speeds[3],
                      game::hurt_name(game::Hurt(levels[4])), speeds[4]);
        check(levels[0] == 0 && levels[1] == 1 && levels[2] == 2 && levels[3] == 3 && levels[4] == 4,
              "falls hurt by height", buf);
    }

    // -- Sprinting into walls never hurts ----------------------------------------------------------------
    {
        sim.place(x, y, ground);
        sim.run(0.5);
        const uint32_t before = injury(sim).count;
        for (int k = 0; k < 8; ++k) {
            sim.place(x, y, ground);
            sim.run(12.0, 1.0f, 0.0f, static_cast<float>(k * std::numbers::pi / 4), false, true);
        }
        std::snprintf(buf, sizeof buf, "%u hurts in 96 s of sprinting about", injury(sim).count - before);
        check(injury(sim).count == before, "walking and running never hurt", buf);
    }
}
