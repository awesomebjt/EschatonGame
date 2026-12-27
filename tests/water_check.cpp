// The river and the lakes (docs/decisions/0042-water.md): the bed under them, wading, swimming, diving and getting
// out again, and what floats, sinks and skips.

#include <cmath>
#include <numbers>
#include <random>

#include "ecs/components/physics.h"
#include "ecs/components/player.h"
#include "ecs/components/spatial.h"
#include "game/injury.h"
#include "game/thrown.h"
#include "physics/free_body.h"
#include "sim.h"
#include "world/wrap.h"

namespace {

constexpr float k_pi = std::numbers::pi_v<float>;

struct Spot
{
    double x = 0, y = 0;
    float  ux = 0, uy = 0;      // toward the nearest bank
    physics::Water w;
};

// The way to the nearest bank; false if there is none within 200 m, as in the middle of a lake.
bool toward_bank(const physics::CollisionWorld& cw, Spot& s)
{
    float best = 1e9f;
    for (int k = 0; k < 64; ++k) {
        const float a = 2 * k_pi * k / 64;
        for (float d = 2; d < 200; d += 2)
            if (!cw.water(s.x + d * std::cos(a), s.y + d * std::sin(a))) {
                if (d < best) best = d, s.ux = std::cos(a), s.uy = std::sin(a);
                break;
            }
    }
    return best < 1e9f;
}

struct Swimmer : Sim
{
    using Sim::Sim;
    ecs::Swimming& swim() { return reg.get<ecs::Swimming>(player); }
    ecs::Injury&   hurt() { return reg.get<ecs::Injury>(player); }

    // Looking along (yaw, pitch), as main.cpp has it.
    void go(double secs, float yaw, float pitch, float forward, float rise = 0, bool sprint = false)
    {
        game::PlayerInput in;
        in.yaw = yaw, in.gaze = pitch, in.forward = forward, in.rise = rise, in.sprint = sprint;
        for (double t = 0; t < secs - 1e-9; t += 1.0 / 60.0)
            game::update_player(reg, player, in, world, frame, map_h, 1.0 / 60.0);
    }
};

} // namespace

void check_water(const world::Manifest& m, const physics::CollisionWorld& cw)
{
    char buf[512];
    const auto frame = physics::RotatingFrame::for_radius(m.radius, m.spin);
    std::mt19937 rng(11);
    std::uniform_real_distribution<double> u01(0, 1);

    // -- The bed ----------------------------------------------------------------------------
    // Under every point of the water a bed as deep as it says, and beside the banks no gap to fall through.
    std::vector<Spot> deep;
    int    wet = 0, bad = 0, edge = 0, holes = 0;
    double area = 0, bx = 0, by = 0, step = 0, worst = 0;
    const int n = 1500000;
    for (int k = 0; k < n; ++k) {
        const double x = u01(rng) * m.map_w, y = 600 + u01(rng) * (m.map_h - 1200);
        const auto   w = cw.water(x, y);
        if (!w) continue;
        ++wet;
        const auto hit = cw.raycast_down(x, y, w->level - 0.001);
        if (!hit) {
            ++holes, bx = x, by = y;
            continue;
        }
        if (!hit->building && hit->surface == 0) continue;      // a boat's hull, or a dock
        // A pier may stand there, or the foot of the bank, which goes on a little way under the water.
        const double off = hit->alt - (w->level - w->depth);
        // By an island's tip the prow and its shoal are a little apart.
        if (!hit->building && std::fabs(off) > (w->depth < 0.7 ? 0.25 : 0.01)) ++bad, worst = std::max(worst, std::fabs(off)), bx = x, by = y;
        if (w->depth < 0.3) ++edge, step = std::max(step, std::fabs(off));
        if (w->depth > 3.5 && deep.size() < 400 && !hit->building) deep.push_back({x, y, 0, 0, *w});
    }
    area = m.map_w * (m.map_h - 1200) * wet / n * 1e-6;
    std::snprintf(buf, sizeof buf, "%.1f km2 of water: %d holes, %d off its depth, by %.2f at most (the last at %.0f, %.0f); at the edge a step of at most %.2f m",
                  area, holes, bad, worst, bx, by, step);
    check(area > 10 && holes == 0 && bad < wet / 5000 && worst < 0.6 && step < 0.3, "a bed under all the water", buf);
    if (deep.empty()) return;

    // -- Swimming ----------------------------------------------------------------------------
    {
        // At rest one floats with the eyes over the water, and goes with the current.
        Spot s;
        for (const Spot& d : deep)
            if (std::hypot(d.w.flow[0], d.w.flow[1]) > 0.45) { s = d; break; }
        Swimmer sim(cw, m);
        sim.place(s.x, s.y, s.w.level - 1.0);
        sim.go(4, 0, 0, 0);
        const auto a = sim.view();
        sim.go(10, 0, 0, 0);
        const auto   b    = sim.view();
        const double eye  = b.alt + game::k_eye_height - s.w.level;
        const double went = std::hypot(world::wrap_dx(b.x - a.x), b.y - a.y), run = 10 * std::hypot(s.w.flow[0], s.w.flow[1]);
        std::snprintf(buf, sizeof buf, "eyes %.2f m over it, carried %.1f m in 10 s where the current makes %.1f", eye, went, run);
        check(b.swimming && !b.under && eye > 0.1 && eye < 0.4 && std::fabs(went - run) < 0.25 * run + 0.3 && b.breath == 1,
              "floats, and goes with the current", buf);
    }
    {
        // Let go with the feet through the bed: on it at once, and up from there.
        int under = 0, up = 0, n = 0;
        for (size_t k = 0; k < deep.size() && n < 20; k += 17, ++n) {
            const Spot& s = deep[k];
            Swimmer sim(cw, m);
            sim.place(s.x, s.y, s.w.level - s.w.depth - 1.3);
            sim.go(0.1, 0, 0, 0);
            under += sim.view().alt < s.w.level - s.w.depth - 0.1;
            sim.go(8, 0, 0, 0, 1);
            up += !sim.view().under;
        }
        std::snprintf(buf, sizeof buf, "%d put 1.3 m under the bed: %d still there, %d came up", n, under, up);
        check(n > 5 && under == 0 && up == n, "nobody is left under the bed", buf);
    }
    {
        // Across to the bank, out, and in again.
        int tried = 0, stuck = 0;
        double slow = 0, sx = 0, sy = 0;
        for (size_t k = 0; k < deep.size() && tried < 40; k += 9) {
            Spot s = deep[k];
            if (!toward_bank(cw, s)) continue;
            // Not from beside a dock or a moored boat: nothing in the way of the first strokes.
            bool open = true;
            for (double d = 0; d < 7 && open; d += 0.5)
                for (const double q : {-0.5, 0.5}) {
                    const auto hit = cw.raycast_down(world::wrap_x(s.x + d * s.ux - q * s.uy), s.y + d * s.uy + q * s.ux, s.w.level + 3.0);
                    open = open && (!hit || hit->alt < s.w.level - 1.6);
                }
            if (!open) continue;
            Swimmer sim(cw, m);
            sim.place(s.x, s.y, s.w.level - 1.4);
            const float yaw = std::atan2(s.ux, s.uy);
            sim.go(3, yaw, 0, 1);
            const auto   v  = sim.view();
            const double sp = std::hypot(world::wrap_dx(v.x - s.x) - 3 * s.w.flow[0], v.y - s.y - 3 * s.w.flow[1]) / 3;
            slow = std::max(slow, std::fabs(sp - 1.7));
            // Dry land at last, if only the prow of an island.
            for (int t = 0; t < 120 && sim.view().wet > 0; ++t) sim.go(1, yaw, 0, 1, 0, true);
            ++tried;
            if (sim.view().wet > 0) ++stuck, sx = sim.view().x, sy = sim.view().y;
        }
        std::snprintf(buf, sizeof buf, "%d swims to the bank, %d stuck (at %.0f, %.0f); speed off 1.7 m/s by at most %.2f from a standing start", tried, stuck, sx,
                      sy, slow);
        check(tried > 20 && stuck == 0 && slow < 0.6, "swims to the bank and climbs out", buf);
    }
    {
        // Down to the bed and up again; a breath that lasts, and what comes after it.
        const Spot& s = deep[3];
        Swimmer sim(cw, m);
        sim.place(s.x, s.y, s.w.level - 1.4);
        sim.go(4, 0, -1.4f, 1);
        const auto low = sim.view();
        const float breath = low.breath;
        sim.go(3, 0, 0, 0, 1);
        const auto up = sim.view();
        std::snprintf(buf, sizeof buf, "feet at %.2f, the bed at %.2f, %.0f%% of a breath left; then up to %.2f", low.alt, s.w.level - s.w.depth,
                      100 * breath, up.alt);
        check(low.under && low.alt < s.w.level - s.w.depth + 0.6 && low.alt > s.w.level - s.w.depth - 0.3 && breath < 0.97 && breath > 0.8 && !up.under,
              "dives to the bed and comes up", buf);
        sim.go(2, 0, 0, 0);
        const bool full = sim.view().breath > 0.99f;
        double at = 0, out = -1;
        sim.go(2, 0, -1.4f, 1);
        for (at = 2; at < 90 && out < 0; at += 1) {
            sim.go(1, 0, -1.4f, 0.3f);
            if (sim.hurt().down >= 0) out = at;
        }
        std::snprintf(buf, sizeof buf, "breath back at the surface: %s; staying down, out cold after %.0f s", full ? "yes" : "no", out);
        check(full && out > 45 && out < 70, "nobody breathes water", buf);
    }
    {
        // From a bridge nothing; from the end of a long fall a good deal, but far from what ground would do.
        const Spot& s = deep[5];
        double hurt[2], depth[2];
        int k = 0;
        for (const float v : {12.0f, 42.0f}) {
            Swimmer sim(cw, m);
            sim.place(s.x, s.y, s.w.level + 2.0);
            sim.reg.get<ecs::Velocity>(sim.player).z = -v;
            double low = 0;
            float  slap = 0;
            for (int t = 0; t < 120; ++t) {
                sim.go(1.0 / 60, 0, 0, 0);
                low  = std::min(low, sim.view().alt - s.w.level);
                slap = std::max(slap, sim.view().splash);
            }
            hurt[k]    = sim.hurt().level;
            depth[k++] = low;
            if (slap < v - 1) hurt[0] = 99;
        }
        std::snprintf(buf, sizeof buf, "at 12 m/s hurt %.0f, feet %.1f m under; at 42 hurt %.0f, %.1f m", hurt[0], -depth[0], hurt[1], -depth[1]);
        check(hurt[0] == 0 && hurt[1] >= 1 && hurt[1] < 4 && -depth[0] > 1.8, "falls into the water", buf);
    }

    // -- What floats and what sinks -----------------------------------------------------------
    {
        const Spot& s = deep[7];
        std::string said;
        bool ok = true;
        for (const double dt : {1.0 / 120, 1.0 / 30, 1.0 / 10}) {
            for (int k = 0; k < static_cast<int>(game::ThrownKind::count); ++k) {
                if (static_cast<game::ThrownKind>(k) == game::ThrownKind::balloon) continue;       // which rises
                const auto& spec = game::thrown_spec(static_cast<game::ThrownKind>(k));
                physics::BallBody b;
                b.x = s.x, b.y = s.y, b.alt = s.w.level + 1.0;
                std::vector<physics::Tri> scratch;
                physics::BallWorld around;
                around.world = &cw;
                double high = -1e9, lowest = 1e9;
                for (double t = 0; t < 14; t += dt) {
                    physics::step_ball(b, spec.shape, frame, around, physics::MapBounds::of_habitat(m.map_h), dt, scratch);
                    if (t > 10) high = std::max(high, b.alt), lowest = std::min(lowest, b.alt);
                }
                const double vol  = 4.0 / 3 * std::numbers::pi * std::pow(spec.shape.radius, 3), dens = spec.shape.mass / vol / 1000;
                const auto   here = cw.water(b.x, b.y);
                if (!here) continue;
                const bool   right = dens > 1 ? b.alt < here->level - here->depth + spec.shape.radius + 0.05
                                              : std::fabs(b.wet - dens) < 0.03 && high - lowest < 0.01;
                if (!right || dt == 1.0 / 120) {
                    char one[96];
                    std::snprintf(one, sizeof one, "%s%s %.2f of water, %.0f%% under", said.empty() ? "" : "; ", spec.name, dens, 100 * b.wet);
                    said += one;
                }
                ok &= right;
            }
        }
        check(ok, "floats by its density", said.c_str());
    }
    {
        // A stone low and fast skips; dropped in from above it doesn't, and nor does it bounce for ever.
        const auto& stone = game::thrown_spec(game::ThrownKind::stone);
        const auto skips = [&](double up, float fwd, float down) {
            Spot s = deep[2];
            for (const Spot& d : deep) {       // with 60 m of open water before it
                bool open = true;
                for (int k = 1; k < 13; ++k) open &= cw.water(d.x, d.y + 5.0 * k).has_value();
                if (open) { s = d; break; }
            }
            physics::BallBody b;
            b.x = s.x, b.y = s.y, b.alt = s.w.level + up, b.v[1] = fwd, b.v[2] = -down;
            std::vector<physics::Tri> scratch;
            physics::BallWorld around;
            around.world = &cw;
            int n = 0;
            for (int k = 0; k < 120 * 8 && b.wet < 0.9f; ++k) {
                physics::step_ball(b, stone.shape, frame, around, physics::MapBounds::of_habitat(m.map_h), 1.0 / 120, scratch);
                n += b.splash > 0 && b.wet == 0;
            }
            return std::pair{n, b.y - s.y};
        };
        const auto low = skips(0.8, 22, 0), steep = skips(3, 10, 6);
        std::snprintf(buf, sizeof buf, "%d skips over %.0f m, thrown low; %d thrown down at it", low.first, low.second, steep.first);
        check(low.first >= 3 && low.first < 25 && steep.first == 0, "a stone skips on the water", buf);
    }
}
