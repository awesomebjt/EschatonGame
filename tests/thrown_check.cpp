// Thrown and floating things (docs/decisions/0025-thrown-objects.md): the ball step against what an outside
// observer sees, the air's drag, lift and buoyancy, bounces, and throws in the real streets, trains and drums.

#include <chrono>
#include <cmath>
#include <numbers>
#include <random>

#include "ecs/components/physics.h"
#include "ecs/components/player.h"
#include "ecs/components/spatial.h"
#include "game/craft.h"
#include "game/thrown.h"
#include "physics/free_body.h"
#include "sim.h"
#include "world/air.h"
#include "world/craft_shape.h"
#include "world/hub_interior.h"
#include "world/train_shape.h"
#include "world/wrap.h"

namespace {

using physics::BallBody;
using physics::BallShape;

// So heavy that the air is nothing to it.
constexpr BallShape k_lump{0.05f, 1.0e6f, 0.47f, 0.5f, 0.5f, 0.02f, 0.0f};

// Free flight in the habitat with nothing in the way.
void fly(BallBody& b, const BallShape& s, const physics::RotatingFrame& f, double secs, double dt)
{
    static std::vector<physics::Tri> scratch;
    const physics::MapBounds open{f.radius * 2 * std::numbers::pi, 0.0, false, 0.0};
    for (int k = 0, n = static_cast<int>(std::lround(secs / dt)); k < n; ++k)
        physics::step_ball(b, s, f, {}, open, dt, scratch);
}

// How far off the step is from the straight line an outside observer sees, over a flight.
double off_the_line(const physics::RotatingFrame& f, BallBody b, double secs, double dt)
{
    const double R = f.radius, w = f.rate();
    const double a0 = b.x / R, r0 = R - b.alt;
    // Outside: angle a turns spinward; the habitat's own turning adds ωr.
    const double er[2] = {std::cos(a0), std::sin(a0)}, et[2] = {-er[1], er[0]};
    const double vt = b.v[0] + w * r0, vr = -b.v[2];
    const double p[2] = {er[0] * r0 + (er[0] * vr + et[0] * vt) * secs, er[1] * r0 + (er[1] * vr + et[1] * vt) * secs};
    const double y = b.y + b.v[1] * secs;
    fly(b, k_lump, f, secs, dt);
    const double a = b.x / R + w * secs, r = R - b.alt;
    return std::hypot(r * std::cos(a) - p[0], r * std::sin(a) - p[1], b.y - y);
}

// Whether the straight way from the origin to `d` goes through a triangle (Möller and Trumbore).
bool crosses(const physics::Tri& t, const double d[3])
{
    double e1[3], e2[3], s[3];
    for (int k = 0; k < 3; ++k) e1[k] = t.b[k] - t.a[k], e2[k] = t.c[k] - t.a[k], s[k] = -t.a[k];
    const auto cross = [](const double a[3], const double b[3], double o[3]) {
        o[0] = a[1] * b[2] - a[2] * b[1], o[1] = a[2] * b[0] - a[0] * b[2], o[2] = a[0] * b[1] - a[1] * b[0];
    };
    const auto dot = [](const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    double p[3], q[3];
    cross(d, e2, p);
    const double det = dot(e1, p);
    if (std::fabs(det) < 1e-12) return false;
    const double u = dot(s, p) / det;
    cross(s, e1, q);
    const double v = dot(d, q) / det, at = dot(e2, q) / det;
    return u > 1e-6 && v > 1e-6 && u + v < 1 - 1e-6 && at > 0 && at < 1;
}

struct Throws
{
    entt::registry      reg;
    game::ThrownWorld   w;
    void run(double secs, entt::entity player = entt::null, double frame = 1.0 / 60.0, game::TrainSystem* ts = nullptr,
             game::HubSystem* hubs = nullptr)
    {
        for (double t = 0; t < secs - 1e-9; t += frame) {
            w.clock += frame;
            if (ts) ts->clock = w.clock;
            if (hubs) hubs->clock = w.clock;
            game::update_thrown(reg, player, w, frame);
        }
    }
    game::ThrownView view(entt::entity e) const
    {
        std::vector<game::ThrownView> all;
        game::thrown_views(reg, w.frame->radius, all);
        for (const auto& v : all) if (v.entity == e) return v;
        return {};
    }
};

} // namespace

void check_thrown(const world::Manifest& m, const physics::CollisionWorld& cw)
{
    char buf[512];
    const physics::RotatingFrame f = physics::RotatingFrame::for_radius(m.radius, m.spin);
    const double g = f.omega * f.omega * f.radius;

    // -- With no air to speak of: straight lines, seen from outside ----------------------------------------
    {
        double worst[3] = {0, 0, 0}, near_axis = 0;
        std::mt19937 rng(7);
        std::uniform_real_distribution<double> u(-1, 1);
        for (int k = 0; k < 200; ++k) {
            BallBody b;
            b.x = 25100 * (0.5 + 0.5 * u(rng));
            b.y = 16000;
            b.alt = 1950 + 1900 * u(rng);
            for (float& c : b.v) c = static_cast<float>(40 * u(rng));
            for (int t = 0; t < 3; ++t) worst[t] = std::max(worst[t], off_the_line(f, b, 10.0, game::k_tier_step[t]));
            // And past the axis itself, metres off it.
            b.alt  = m.radius - 30;
            b.v[0] = static_cast<float>(u(rng));
            b.v[2] = static_cast<float>(12 + 6 * u(rng));
            near_axis = std::max(near_axis, off_the_line(f, b, 5.0, 1.0 / 120.0));
        }
        std::snprintf(buf, sizeof buf, "over 10 s, 200 throws: %.4f m off at 120 Hz, %.3f at 30, %.3f at 10; past the "
                      "axis %.4f", worst[0], worst[1], worst[2], near_axis);
        check(worst[0] < 0.02 && worst[1] < 0.05 && worst[2] < 0.5 && near_axis < 0.02, "a throw is a straight line outside", buf);
    }

    // -- The deflections one sees ------------------------------------------------------------------------
    {
        // Dropped 100 m: back, against the spin, by ω g t³ / 3. Thrown up, it lands spinward by 4/3 ω v³ / g².
        // Both with g as it is on the floor, and it is 2.5% less 100 m up: so to 5%.
        BallBody drop;
        drop.y = 16000, drop.alt = 100;
        double t = 0;
        while (drop.alt > 0) fly(drop, k_lump, f, 1.0 / 120.0, 1.0 / 120.0), t += 1.0 / 120.0;
        const double want_drop = -f.rate() * g * t * t * t / 3.0;
        BallBody up;
        up.y = 16000, up.alt = 0, up.v[2] = 30;
        do fly(up, k_lump, f, 1.0 / 120.0, 1.0 / 120.0); while (up.alt > 0);
        const double x_up = world::wrap_dx(up.x), want_up = 4.0 / 3.0 * f.rate() * 27000.0 / (g * g);
        const double x_drop = world::wrap_dx(drop.x);
        std::snprintf(buf, sizeof buf, "dropped 100 m: %+.2f m round (%+.2f by hand); thrown up at 30 m/s: %+.2f m (%+.2f)",
                      x_drop, want_drop, x_up, want_up);
        check(std::fabs(x_drop / want_drop - 1) < 0.05 && std::fabs(x_up / want_up - 1) < 0.05, "drops and lobs drift as they should", buf);
    }

    // -- The air ----------------------------------------------------------------------------------------
    {
        // Without the Coriolis, which would have a fast fall drift and its drag not all be upward.
        const physics::RotatingFrame plumb{f.omega, f.radius, 0.0};
        bool ok = true;
        std::string line;
        for (int k = 0; k < static_cast<int>(game::ThrownKind::count); ++k) {
            const auto& spec = game::thrown_spec(static_cast<game::ThrownKind>(k));
            BallBody b;
            b.y = 16000, b.alt = 2000;
            fly(b, spec.shape, plumb, 35.0, 1.0 / 30.0);
            const double want = physics::ball_fall_speed(spec.shape, plumb, b.alt), fall = -b.v[2];
            std::snprintf(buf, sizeof buf, "%s%s %.1f (%.1f)", k ? ", " : "", spec.name, fall, want);
            line += buf;
            // The weight grows on the way down, and the speed lags a few seconds behind it.
            ok = ok && std::fabs(fall - want) < 0.08 * std::fabs(want) + 0.05;
        }
        check(ok, "each falls at its own speed", ("m/s down after 35 s from 2 km: " + line).c_str());
    }
    {
        // Backspin holds a ball up, sidespin bends it; from 1.7 m, thrown along the axis.
        const BallShape s = game::thrown_spec(game::ThrownKind::ball).shape;
        const auto range = [&](float sx, float sz, double& side) {
            BallBody b;
            b.y = 1000, b.alt = 1.7;
            b.v[1] = 33, b.v[2] = 6;
            b.spin[0] = sx, b.spin[2] = sz;
            while (b.alt > 0) fly(b, s, f, 1.0 / 120.0, 1.0 / 120.0);
            side = world::wrap_dx(b.x);
            return b.y - 1000;
        };
        double s0, s1, s2;
        const double plain = range(0, 0, s0), back = range(120, 0, s1), left = range(0, 120, s2);
        BallBody b;
        b.y = 1000, b.alt = 1.7, b.v[1] = 33, b.v[2] = 6;
        while (b.alt > 0) fly(b, k_lump, f, 1.0 / 120.0, 1.0 / 120.0);
        std::snprintf(buf, sizeof buf, "33 m/s: %.1f m, %.1f with backspin, %.1f without air; sidespin bends it %.1f m",
                      plain, back, b.y - 1000, s2 - s0);
        check(back > plain + 3 && plain < b.y - 1000 - 5 && s2 - s0 < -2 && std::fabs(left - plain) < 8, "spin bends a throw", buf);
    }
    {
        // Let go in the street, a balloon goes up to the column and stays by it, never through.
        const BallShape s = game::thrown_spec(game::ThrownKind::balloon).shape;
        BallBody b;
        b.y = 16000, b.alt = 2;
        std::vector<physics::Tri> scratch;
        physics::BallWorld around;
        around.column_radius = m.column_radius;
        const auto rise = [&](double secs) {
            for (double t = 0; t < secs; t += 0.1) physics::step_ball(b, s, f, around, physics::MapBounds::of_habitat(m.map_h, m.column_gap), 0.1, scratch);
        };
        rise(60);
        const double up = b.v[2], x = world::wrap_dx(b.x), alt = b.alt;
        rise(7200);
        std::snprintf(buf, sizeof buf, "after a minute at alt %.0f, rising %.2f m/s, %+.1f m round; two hours on, %.1f m from "
                      "the axis (the column is %.0f)", alt, up, x, m.radius - b.alt, m.column_radius);
        check(up > 1 && up < 6 && x * m.spin > 0 && m.radius - b.alt >= m.column_radius && m.radius - b.alt < 1500, "a balloon rises to the column", buf);
    }

    // -- The streets ------------------------------------------------------------------------------------
    Throws th;
    th.w.collision = &cw;
    th.w.frame     = &f;
    th.w.map_h     = m.map_h;
    th.w.column_gap    = m.column_gap;
    th.w.column_radius = m.column_radius;
    {
        // Dropped on the street, every kind but the balloon comes to rest on it, touching.
        double x = 0.5 * m.map_w, y = 0.5 * m.map_h, ground = 0;
        game::find_spawn(cw, x, y, ground);
        ground = cw.raycast_down(x, y, ground + 1)->alt;
        bool ok = true;
        std::string line;
        for (int k = 0; k < static_cast<int>(game::ThrownKind::balloon); ++k) {
            const float still[3] = {0, 0, 0};
            const auto  e = game::spawn_thrown(th.reg, m.radius, static_cast<game::ThrownKind>(k), x, y, ground + 2, still);
            th.run(20);
            const auto v = th.view(e);
            const auto under = cw.raycast_down(v.x, v.y, v.alt + 0.05);
            const double gap = under ? v.alt - v.radius - under->alt : 99;
            std::snprintf(buf, sizeof buf, "%s%s %+.1f mm, %.2f m off", k ? ", " : "", game::thrown_spec(v.kind).name, 1e3 * gap,
                          std::hypot(world::wrap_dx(v.x - x), v.y - y));
            line += buf;
            ok = ok && std::fabs(gap) < 0.003 && th.reg.get<game::Thrown>(e).still > 0.5;
        }
        check(ok, "what is dropped comes to rest", line.c_str());
        game::clear_thrown(th.reg);
    }
    {
        // Hard throws every way from street level all over the old city and the strips: nothing goes through a wall
        // or the ground, at any tier's step.
        std::mt19937 rng(11);
        std::uniform_real_distribution<double> u(0, 1);
        const physics::MapBounds bounds = physics::MapBounds::of_habitat(m.map_h, m.column_gap);
        std::vector<physics::Tri> scratch;
        physics::BallWorld around;
        around.world = &cw;
        std::vector<physics::Tri> walls;
        int through = 0, walled = 0, buried = 0, n = 0;
        double worst = 0;
        for (int k = 0; k < 240; ++k) {
            double x = u(rng) * m.map_w, y = 3000 + u(rng) * (m.map_h - 6000), ground = 0;
            if (!game::find_spawn(cw, x, y, ground)) continue;
            BallBody b;
            b.x = x, b.y = y, b.alt = ground + 1.6;
            const double a = u(rng) * 2 * std::numbers::pi, tilt = u(rng) * 1.2 - 0.3;
            b.v[0] = static_cast<float>(80 * std::cos(a) * std::cos(tilt));
            b.v[1] = static_cast<float>(80 * std::sin(a) * std::cos(tilt));
            b.v[2] = static_cast<float>(80 * std::sin(tilt));
            const BallShape s = game::thrown_spec(static_cast<game::ThrownKind>(k % 3)).shape;
            const double    h = game::k_tier_step[k % 2];
            ++n;
            for (double t = 0; t < 12; t += h) {
                walls.clear();
                cw.gather(b.x, b.y, b.alt, static_cast<float>(90 * h + 0.2), walls);
                const double x0 = b.x, y0 = b.y, z0 = b.alt;
                physics::step_ball(b, s, f, around, bounds, h, scratch);
                const double way[3] = {world::wrap_dx(b.x - x0) * (m.radius - z0) / m.radius, b.y - y0, b.alt - z0};
                // A step that bounces turns a corner, which its two ends don't show.
                if (b.impact == 0 && !b.touching)
                    for (const physics::Tri& q : walls) walled += crosses(q, way);
                // Under everything there is: fallen through.
                if (b.alt < -8) { ++through; break; }
            }
            const auto under = cw.raycast_down(b.x, b.y, b.alt + 0.02);
            if (!under) ++buried;
            else worst = std::max(worst, under->alt - (b.alt - s.radius));
        }
        std::snprintf(buf, sizeof buf, "%d throws at 80 m/s: %d ways through a wall, %d through the ground, %d with nothing under them, deepest %.1f mm",
                      n, walled, through, buried, 1e3 * worst);
        check(n > 200 && walled == 0 && through == 0 && buried == 0 && worst < 0.03, "nothing goes through a wall", buf);
    }
    {
        // A bouncing ball never gains: the peaks after each bounce fall by the square of its bounce.
        double x = 0.5 * m.map_w, y = 0.5 * m.map_h, ground = 0;
        game::find_spawn(cw, x, y, ground);
        ground = cw.raycast_down(x, y, ground + 1)->alt;
        const BallShape s = game::thrown_spec(game::ThrownKind::bouncy).shape;
        std::vector<physics::Tri> scratch;
        physics::BallWorld around;
        around.world = &cw;
        BallBody b;
        b.x = x, b.y = y, b.alt = ground + s.radius + 3;
        double peaks[3] = {0, 0, 0}, top = 0;
        int    n = 0;
        bool   rising = false;
        for (double t = 0; t < 8 && n < 3; t += 1.0 / 120.0) {
            physics::step_ball(b, s, f, around, physics::MapBounds::of_habitat(m.map_h), 1.0 / 120.0, scratch);
            if (b.v[2] > 0) rising = true, top = std::max(top, b.alt - ground - s.radius);
            else if (rising) peaks[n++] = top, rising = false, top = 0;
        }
        const double e2 = double{s.bounce} * s.bounce;
        std::snprintf(buf, sizeof buf, "from 3 m: %.2f, %.2f, %.2f m (%.2f, %.2f, %.2f without air)", peaks[0], peaks[1],
                      peaks[2], 3 * e2, 3 * e2 * e2, 3 * e2 * e2 * e2);
        check(peaks[0] > 0.85 * 3 * e2 && peaks[0] < 3 * e2 && peaks[1] < peaks[0] * e2 * 1.02 && peaks[2] < peaks[1] * e2 * 1.02 && peaks[2] > 0.6,
              "a bounce gives back what it should", buf);
    }

    // -- Kicked by the player, and what it costs ----------------------------------------------------------------
    {
        Sim sim(cw, m);
        double x = 0.5 * m.map_w, y = 0.5 * m.map_h, alt = 0;
        game::find_spawn(cw, x, y, alt);
        sim.place(x, y, alt);
        sim.run(1.0);
        th.reg = std::move(sim.reg);
        const auto thrown = game::throw_one(th.reg, sim.player, m.radius, game::ThrownKind::ball, 0.0f, 0.4f, 1.0f);
        th.run(0.5, sim.player);
        const auto v = th.view(thrown);
        const double out = std::hypot(world::wrap_dx(v.x - x), v.y - y);
        game::clear_thrown(th.reg);
        // Walk through one lying in the way, looking back: faced, it would be caught (catch_check.cpp).
        th.w.yaw = std::numbers::pi_v<float>;
        const float still[3] = {0, 0, 0};
        const auto e = game::spawn_thrown(th.reg, m.radius, game::ThrownKind::beach_ball, x, y + 2.0, alt + 0.25, still);
        th.run(2.0, sim.player);
        game::PlayerInput in;
        in.forward = 1;
        for (int k = 0; k < 60; ++k) {
            game::update_player(th.reg, sim.player, in, cw, f, m.map_h, 1.0 / 60.0);
            th.run(1.0 / 60.0, sim.player);
        }
        const auto k  = th.view(e);
        const auto me = game::player_view(th.reg, sim.player, m.radius);
        std::snprintf(buf, sizeof buf, "a throw is %.1f m off after half a second; walking 4 m, the beach ball is %.1f m ahead",
                      out, k.y - me.y);
        check(out > 8 && k.y - me.y > 0.4, "the player throws and kicks", buf);

        game::clear_thrown(th.reg);
        std::mt19937 rng(3);
        std::uniform_real_distribution<float> u(-1, 1);
        for (size_t i = 0; i < game::k_thrown_max + 10; ++i) {
            const float w[3] = {25 * u(rng), 25 * u(rng), 25 + 5 * u(rng)};
            game::spawn_thrown(th.reg, m.radius, game::ThrownKind::bouncy, me.x + 3 * u(rng), me.y + 3 * u(rng), me.alt + 2, w);
        }
        const size_t alive = th.reg.view<game::Thrown>().size();
        const auto t0 = std::chrono::steady_clock::now();
        double worst = 0;
        for (int i = 0; i < 300; ++i) {
            const auto a = std::chrono::steady_clock::now();
            th.run(1.0 / 60.0, sim.player);
            worst = std::max(worst, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count());
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 300;
        th.run(40, sim.player);
        const auto t1 = std::chrono::steady_clock::now();
        th.run(1, sim.player);
        const double rest = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count() / 60;
        std::snprintf(buf, sizeof buf, "%zu bouncing about a street at once: %.2f ms a frame, %.2f at worst; %.2f once they lie still",
                      alive, ms, worst, rest);
        check(alive == game::k_thrown_max && ms < 3.0, "a street full of them is affordable", buf);
        game::clear_thrown(th.reg);
    }

    // -- Trains ------------------------------------------------------------------------------------------
    const std::string dir = std::string(ASSETS_DIR) + "/models/";
    game::TrainSystem ts;
    auto shape = world::load_train_shape(dir + "trains");
    if (shape && ts.create(m, std::move(*shape))) {
        th.w.trains = &ts;
        // In the aisle of a train at full speed: tossed up, it comes down where it was thrown from.
        int    express = -1;
        for (size_t k = 0; k < ts.count(); ++k)
            if (ts.state(static_cast<int>(k), 0).service == game::Service::Express) { express = static_cast<int>(k); break; }
        double t = 0;
        while (t < 2000 && (std::fabs(ts.state(express, t).v) < 100 || std::fabs(ts.state(express, t).a) > 1e-3 || std::fabs(ts.state(express, t + 4).a) > 1e-3)) t += 0.5;
        const auto toss = [&](game::ThrownKind kind, double from, double secs, float up) {
            th.w.clock = ts.clock = from;
            game::board_train(th.reg, th.reg.view<ecs::PlayerTag>().front(), m.radius, ts, express);
            const entt::entity player = th.reg.view<ecs::PlayerTag>().front();
            const auto e = game::throw_one(th.reg, player, m.radius, kind, 0.0f, 1.5707963f, up);
            const auto a = th.reg.get<ecs::Passenger>(e);
            th.run(secs, entt::null, 1.0 / 60.0, &ts);
            const auto b = th.reg.get<ecs::Passenger>(e);
            game::clear_thrown(th.reg);
            return std::array<double, 4>{b.train == express ? 1.0 : 0.0, b.s - a.s, b.t - a.t, b.z - a.z};
        };
        const auto flat = toss(game::ThrownKind::stone, t, 0.6, 0.1f);
        // Braking: a stone in the air runs on ahead, a balloon goes back.
        double brake = t;
        while (brake < t + 4000 && ts.state(express, brake).a * ts.state(express, brake).v > -100) brake += 0.25;
        const double fwd = ts.state(express, brake).v > 0 ? 1 : -1;
        const auto ahead = toss(game::ThrownKind::stone, brake, 0.5, 0.1f);
        const auto back  = toss(game::ThrownKind::balloon, brake, 1.0, 0.0f);
        std::snprintf(buf, sizeof buf, "at %.0f km/h, tossed up: %+.2f m along the car, %+.2f across; braking, a stone goes "
                      "%+.2f m ahead and a balloon %+.2f", 3.6 * std::fabs(ts.state(express, t).v), fwd * flat[1], flat[2],
                      fwd * ahead[1], fwd * back[1]);
        check(flat[0] && ahead[0] && back[0] && std::fabs(flat[1]) < 0.1 && std::fabs(flat[2]) < 0.1 && fwd * ahead[1] > 0.05
              && fwd * back[1] < -0.05, "a train carries what is thrown in it", buf);

        // Hung in the way of the front of one that is moving: knocked on faster than the train.
        th.w.clock = ts.clock = t;
        const game::TrainState s = ts.state(express, t);
        const double run = s.v > 0 ? 1 : -1;
        game::TrainSystem::Local p{run * (0.5 * ts.shape(express).length + 0.5 * std::fabs(s.v)), 0.3, 1.6};
        double x, y, alt;
        game::TrainSystem::to_map(s, p, x, y, alt);
        const float still[3] = {0, 0, 0};
        const auto e = game::spawn_thrown(th.reg, m.radius, game::ThrownKind::bouncy, x, y, alt, still);
        double fastest = 0;
        for (int k = 0; k < 90; ++k) {
            th.run(1.0 / 60.0, entt::null, 1.0 / 60.0, &ts);
            if (th.reg.valid(e)) fastest = std::max(fastest, run * th.view(e).v[s.axial ? 1 : 0]);
        }
        std::snprintf(buf, sizeof buf, "a ball in the way of a train at %.0f m/s leaves at up to %.0f", std::fabs(s.v), fastest);
        check(fastest > std::fabs(s.v) && fastest < 2.1 * std::fabs(s.v), "a train knocks a ball on", buf);
        game::clear_thrown(th.reg);
        th.w.trains = nullptr;
    } else {
        check(m.lines.empty(), "the trains' shape loads", "assets/models/trains/index.json");
    }

    // -- The drum -------------------------------------------------------------------------------------------
    if (!m.hubs) return;
    std::vector<std::string> names;
    for (const auto& h : m.hubs->ends) names.push_back(h.name);
    if (const auto interior = world::load_hub_interior(dir + "hub", names)) {
        game::HubSystem hubs;
        if (hubs.create(m, *interior)) {
            th.w.hubs = &hubs;
            const auto   start  = hubs.spawn();
            const entt::entity player = th.reg.view<ecs::PlayerTag>().front();
            th.w.clock = hubs.clock = 100;
            game::place_in_hub(th.reg, player, m.radius, hubs, start->at);
            // Straight up at 4 m/s, half a g and a spin of 0.32 rad/s: it comes down well to one side.
            const auto e = game::throw_one(th.reg, player, m.radius, game::ThrownKind::stone, 0.0f, 1.5707963f, 4.0f / 22.0f);
            const auto a = th.reg.get<ecs::InHub>(e);
            double low = 1e9, t = 0, x = 0;
            while (t < 6 && low > 0.2) {
                th.run(1.0 / 60.0, entt::null, 1.0 / 60.0, nullptr, &hubs);
                t += 1.0 / 60.0;
                const auto b = th.reg.get<ecs::InHub>(e);
                low = std::min(low, b.alt);
                x   = b.x - a.x;
            }
            // By hand, outside: from r0 at vr inward and Ωr0 round, in a straight line out to the floor.
            const physics::RotatingFrame& d = hubs.frame(start->at.hub);
            const double r0 = d.radius - a.alt, vt = d.omega * r0, fl = d.radius - 0.2;
            const double A = 16 + vt * vt, B = -4 * r0, C = r0 * r0 - fl * fl;
            const double hit = (-B + std::sqrt(B * B - A * C)) / A;
            const double want = d.radius * (std::atan2(vt * hit, r0 - 4 * hit) - d.omega * hit) * (d.spin < 0 ? -1 : 1);
            std::snprintf(buf, sizeof buf, "tossed up at 4 m/s in the Control Can: down after %.2f s (%.2f by hand), %+.2f m round (%+.2f)",
                          t, hit, x, want);
            check(th.reg.get<ecs::InHub>(e).hub == start->at.hub && std::fabs(t - hit) < 0.1 && std::fabs(x - want) < 0.15,
                  "a toss in the drum curves away", buf);
            game::clear_thrown(th.reg);
        }
    }
}
