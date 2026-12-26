// physics_check's maglev: the timetable, and riding and changing trains.

#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <map>
#include <numbers>
#include <string>
#include <vector>

#include "sim.h"
#include "world/wrap.h"

namespace {

using game::Service;
using game::TrainState;
using Local = game::TrainSystem::Local;

char buf[320];

// The stations' dimensions that a passenger's way depends on (tools/station_shapes.py).
constexpr double k_edge = 1.58, k_width = 6.0, k_top = 0.45;    // a platform, from its track's middle
constexpr double k_ramp_at = 60.75;                             // from the crossing, on either platform

// Trains of one kind and direction.
std::vector<int> of(const game::TrainSystem& ts, Service who)
{
    std::vector<int> out;
    for (int k = 0; k < static_cast<int>(ts.count()); ++k)
        if (ts.service_of(k) == who) out.push_back(k);
    return out;
}

// Where along its track a train is, in metres on the map.
double along(const TrainState& s) { return s.axial ? s.y : s.x; }

// Walks the player about, in the frame of the strip at map x = anchor: X toward +x of it, y along the
// axis, in true metres at the player's height.
struct Walker
{
    Sim&   sim;
    double anchor;

    double X() const
    {
        const auto   v   = sim.view();
        const double phi = world::wrap_dx(v.x - anchor) / sim.frame.radius;
        return (sim.frame.radius - v.alt) * std::sin(phi);
    }
    double y() const { return sim.view().y; }

    // Straight to (X, y). False if it takes longer than twice what it should.
    bool go(double tx, double ty, bool sprint = false, double near = 0.12)
    {
        const double speed = sprint ? 8.0 : 4.0;
        const double limit = 2.0 * std::hypot(tx - X(), ty - y()) / speed + 1.0;
        for (double t = 0; t < limit; t += 1.0 / 60.0) {
            const double dx = tx - X(), dy = ty - y(), d = std::hypot(dx, dy);
            if (d < near) return true;
            // The last step is as short as it need be.
            sim.run(1.0 / 60.0, static_cast<float>(std::min(1.0, d / (speed / 15.0))), 0,
                    static_cast<float>(std::atan2(dx, dy)), false, sprint);
        }
        return false;
    }
    void face(double dx, double dy, double secs, float speed = 1.0f)
    {
        sim.run(secs, speed, 0, static_cast<float>(std::atan2(dx, dy)));
    }
    int riding() const { return game::player_ride(sim.reg, sim.player).train; }
};

// The open door nearest to `at` along the train, on side `side` (+1 left).
Local door_of(const game::TrainSystem& ts, int k, double at, int side)
{
    const world::TrainShape& shape = ts.shape(k);
    Local best{1e9, 0, 0};
    for (const auto& place : shape.train)
        for (const auto& d : shape.cars[static_cast<size_t>(place.car)].doors) {
            const double ds = place.x + (place.turned ? -d.x : d.x), dy = place.turned ? -d.y : d.y;
            if (dy * side > 0 && std::fabs(ds - at) < std::fabs(best.s - at)) best = {ds, dy, d.z0};
        }
    return best;
}

// The next time from `from` that train k stops, to 1 ms.
double next_stop(const game::TrainSystem& ts, int k, double from)
{
    TrainState s = ts.state(k, from);
    if (s.stopped) from += s.left + 0.01, s = ts.state(k, from);
    return from + s.left;
}

// ... at stop `stop`.
double next_stop_at(const game::TrainSystem& ts, int k, int stop, double from)
{
    for (int n = 0; n < 100; ++n) {
        from = next_stop(ts, k, from);
        if (ts.state(k, from + 0.01).stop == stop) return from;
        from += 0.01;
    }
    return -1;
}

const char* name_of(Service s)
{
    static const char* const k_names[] = {"round", "local", "express"};
    return k_names[static_cast<size_t>(s)];
}

// Over two whole cycles: speed is the rate of change of place, acceleration of speed, neither ever
// jumps, and every stop is as long as it should be.
void check_timetable(const world::Manifest& m, const game::TrainSystem& ts, int k, const char* kind)
{
    const game::TrainService& sv = ts.service();
    const double omega = physics::RotatingFrame::for_radius(m.radius).omega, g = omega * omega * m.radius;
    const TrainState start = ts.state(k, 0);
    const Service    who   = start.service;
    const bool       loop  = who == Service::Loop, car = false;
    const double accel = sv.accel, jerk = sv.jerk, wait = sv.dwell;

    const double cycle = ts.cycle(k), dt = 0.01;
    double top = 0, worst_a = 0, worst_jerk = 0, slip = 0, weigh[2] = {1e9, 0}, off = 0, shortest = 1e9;
    double dwell = 0, worst_dwell = 0;
    int    stops = 0, turns = 0;
    const bool circuit = ts.circuit(k);
    TrainState p = start;
    for (double t = dt; t < 2 * cycle; t += dt) {
        const TrainState s = ts.state(k, t);
        const double r = m.radius - s.alt, scale = loop ? m.radius / r : 1.0;
        const double moved = loop ? world::wrap_dx(s.x - p.x) : along(s) - along(p);
        slip       = std::max(slip, std::fabs(moved / scale - 0.5 * (s.v + p.v) * dt));
        if (s.axial)        // across, on a transfer table
            slip = std::max(slip, std::fabs(world::wrap_dx(s.x - p.x) - 0.5 * (s.v_across + p.v_across) * dt));
        worst_a    = std::max(worst_a, std::fabs(s.a_across));
        worst_a    = std::max(worst_a, std::max(std::fabs(s.a), std::fabs(s.v - p.v) / dt));
        worst_jerk = std::max(worst_jerk, std::fabs(s.a - p.a) / dt);
        top        = std::max(top, std::fabs(s.v));
        const double spin = omega * r + (s.axial ? 0.0 : s.v), felt = spin * spin / r / g;
        weigh[0] = std::min(weigh[0], felt);
        weigh[1] = std::max(weigh[1], felt);
        if (s.stopped) {
            dwell += dt;
            double gap = car ? 0 : 1e9;
            for (const auto& st : m.stations) {
                if (car) break;
                gap = std::min(gap, std::fabs(loop ? world::wrap_dx(st.x - s.x) : st.y - s.y));
            }
            off = std::max(off, gap);
        } else if (p.stopped) {
            ++stops;
            // After a transfer table it stands longer, the rest of the hop the turn didn't take.
            if (stops > 1) worst_dwell = std::max(worst_dwell, circuit && dwell > wait ? 0.0 : std::fabs(dwell - wait));
            dwell = 0;
        }
        if (s.heading != p.heading) ++turns;
        shortest = std::min(shortest, s.left);
        p = s;
    }
    const TrainState end = ts.state(k, 2 * cycle);
    const double back = std::hypot(world::wrap_dx(end.x - start.x), end.y - start.y, end.alt - start.alt);
    const int    n = static_cast<int>(ts.stops(k)), legs = 2 * (loop || circuit ? n : 2 * (n - 1));
    std::snprintf(buf, sizeof buf, "%s: up to %.1f m/s (%.0f km/h), %.2f m/s2, %.2f m/s3, %.3f-%.2f g, %d stops, %d turns in %.0f s",
                  kind, top, top * 3.6, worst_a, worst_jerk, weigh[0], weigh[1], stops, turns, 2 * cycle);
    check(slip < 2e-4 && worst_a < accel + 1e-3 && worst_jerk < jerk + 0.01 && weigh[1] < sv.weight_max + 1e-3
              && (car ? weigh[0] > 0.005 : weigh[0] > sv.weight_min - 1e-3) && off < 0.01 && worst_dwell < 0.03
              && std::abs(stops - legs) <= 1 && (loop ? turns == 0 : std::abs(turns - 4) <= 1) && back < 0.01 && shortest > -1e-6,
          "a train keeps its timetable", buf);
}

} // namespace

void check_trains(const world::Manifest& m, const physics::CollisionWorld& cw, game::TrainSystem& ts)
{
    const game::TrainService& sv = ts.service();
    const std::vector<int> loops = of(ts, Service::Loop), locals = of(ts, Service::Local), expresses = of(ts, Service::Express);
    if (loops.empty() || locals.empty() || expresses.empty()) {
        check(false, "a train of every kind", "one is missing");
        return;
    }
    int with = -1, against = -1;
    for (int k : loops) (ts.state(k, 0).heading > 0 ? with : against) = k;
    check_timetable(m, ts, with, "round, spinward");
    check_timetable(m, ts, against, "round, anti-spinward");
    check_timetable(m, ts, locals[0], "local");
    check_timetable(m, ts, locals[1], "the other local");
    // A transfer table's deck holds whoever stands on it, and carries them across.
    if (ts.tables()) {
        double when = -1;
        for (double t = 0; t < 300 && when < 0; t += 0.5)       // as the deck sets off, no train on it when it goes back
            if (ts.table_x(0, t) == ts.table(0).to_x && ts.table_x(0, t + 0.5) != ts.table(0).to_x) when = t;
        Sim sim(cw, m);
        sim.trains = &ts;
        const double before = ts.clock;
        ts.clock = when - 2.0;
        const double z = ts.state(of(ts, Service::Local)[0], 0).alt;
        sim.place(ts.table(0).to_x + 0.3, ts.table(0).y + 20.0, z + 0.05);
        sim.run(20.0);
        const auto v = sim.view();
        std::snprintf(buf, sizeof buf, "after %.1f m across, %.2f m from its track's middle and %.2f m over it",
                      std::fabs(world::wrap_dx(ts.table_x(0, ts.clock) - ts.table(0).to_x)),
                      world::wrap_dx(v.x - ts.table_x(0, ts.clock)), v.alt - z);
        check(when >= 0 && std::fabs(world::wrap_dx(v.x - ts.table_x(0, ts.clock)) - 0.3) < 0.1 && std::fabs(v.alt - z) < 0.05
                  && std::fabs(world::wrap_dx(ts.table_x(0, ts.clock) - ts.table(0).to_x)) > 10.0,
              "a transfer table carries whoever stands on it", buf);
        ts.clock = before;
    }
    check_timetable(m, ts, expresses[0], "express");

    // Round the cylinder: as many trains on a track as it has stops, evenly spaced, all in step.
    {
        std::map<long long, std::vector<int>> tracks;      // by y
        for (int k : loops) tracks[std::llround(ts.state(k, 0).y * 1000)].push_back(k);
        bool   count = true;
        double uneven = 0;
        int    mixed = 0, moments = 0, halts = 0;
        for (const auto& [key, on] : tracks) {
            count = count && on.size() == ts.stops(on[0]);
            for (double t = 0; t < 2 * ts.period(); t += 0.37) {
                size_t stopped = 0;
                for (int k : on) stopped += ts.state(k, t).stopped;
                ++moments;
                if (stopped == on.size()) ++halts;
                else if (stopped) ++mixed;
                std::vector<double> at;
                for (int k : on) at.push_back(world::wrap_x(ts.state(k, t).x));
                std::sort(at.begin(), at.end());
                for (size_t k = 0; k < at.size(); ++k) {
                    const double gap = k ? at[k] - at[k - 1] : at[0] - at.back() + m.map_w;
                    uneven = std::max(uneven, std::fabs(gap - m.map_w / static_cast<double>(at.size())));
                }
            }
        }
        std::snprintf(buf, sizeof buf, "%zu tracks of %zu trains, %zu stops; gaps even to %.2g m; stopped together %d times of %d, "
                      "never some of them", tracks.size(), tracks.begin()->second.size(), ts.stops(loops[0]), uneven, halts, moments);
        check(count && uneven < 0.01 && mixed == 0 && halts > 0, "trains round the cylinder run in unison", buf);
    }

    // At every crossing both its loop trains stop together, and every local's stop is `connection`
    // seconds from theirs. An express stops only at the ends, on a track between the locals'.
    {
        int    met = 0;
        double worst = 0, together = 0;
        int    before = 0, after = 0;
        size_t expect = 0;
        for (int k : locals) {
            double t = 0;
            const size_t per = ts.circuit(k) ? ts.stops(k) : 2 * (ts.stops(k) - 1);
            expect += per;
            for (size_t n = 0; n < per; ++n) {
                t = next_stop(ts, k, t);
                const TrainState s = ts.state(k, t + 0.01);
                // Off a transfer table it comes in early and stands longer: when it leaves is what counts.
                const double arrived = t;
                t += s.left + 0.01 - sv.dwell;
                // The loop trains that stop here within half a period either way.
                std::vector<double> gaps;
                for (int l : loops) {
                    const TrainState at = ts.state(l, 0);
                    if (std::fabs(at.y - s.y) > 5) continue;
                    double u = next_stop(ts, l, t - 0.5 * ts.period());
                    const TrainState there = ts.state(l, u + 0.01);
                    if (std::fabs(world::wrap_dx(there.x - s.x)) < 20) gaps.push_back(t - u);
                }
                if (gaps.size() == 2) {
                    ++met;
                    together = std::max(together, std::fabs(gaps[0] - gaps[1]));
                    // A circuit's locals are a hop apart, so the one before them is a hop less `connection`.
                    const double want = gaps[0] > 0 || !ts.circuit(k) ? sv.connection : ts.hop() - sv.connection;
                    worst    = std::max(worst, std::fabs(std::fabs(gaps[0]) - want));
                    ++(gaps[0] > 0 ? after : before);
                }
                t = std::max(t, arrived) + 0.02;
            }
        }
        std::snprintf(buf, sizeof buf, "%d stops of locals, %d after a loop's trains and %d before, %.0f s after or %.0f s before "
                      "to %.1g s; both of a loop's within %.1g s", met, after, before, sv.connection,
                      ts.circuit(locals[0]) ? ts.hop() - sv.connection : sv.connection, worst, together);
        check(met == static_cast<int>(expect) && worst < 0.01 && together < 0.01
                  && after > 0 && before == after, "trains meet at every crossing", buf);

        bool between = true;
        for (int e : expresses) {
            const TrainState s = ts.state(e, 0);
            int beside = 0;
            for (int k : locals)
                if (const double d = world::wrap_dx(ts.state(k, 0).x - s.x); std::fabs(d) < 20 && std::fabs(d) > 4) beside |= d > 0 ? 1 : 2;
            between = between && beside == 3 && ts.stops(e) == 2;
        }
        const TrainState s = ts.state(expresses[0], next_stop(ts, expresses[0], 0) + 0.01);
        std::snprintf(buf, sizeof buf, "%zu, between two locals each, %.1f km without a stop in %.0f s", expresses.size(),
                      1e-3 * std::fabs(ts.state(expresses[0], next_stop(ts, expresses[0], 0) - 1.0 - ts.run(expresses[0]).time()).y - s.y),
                      ts.run(expresses[0]).time());
        check(between && (s.stop == 0 || s.stop == 1), "expresses run end to end", buf);
    }

    // A train is never off the end of a line: whenever any of it is over a transfer table's deck, the deck is
    // under it, on its track, and carries it across with it.
    if (ts.tables()) {
        const world::TrainShape& shape = ts.shape(locals[0]);
        double worst = 0, first = -1;
        int    across = 0, used = 0;
        for (size_t q = 0; q < ts.tables(); ++q) {
            const world::TransferTable& g = ts.table(static_cast<int>(q));
            bool   moving = false, any = false;
            {
                const double tx = ts.table_x(static_cast<int>(q), -0.05);
                moving = std::fabs(world::wrap_dx(tx - g.x)) > 0.01 && std::fabs(world::wrap_dx(tx - g.to_x)) > 0.01;
            }
            for (double t = 0; t < 2 * ts.hop(); t += 0.05) {
                const double tx = ts.table_x(static_cast<int>(q), t);
                const bool   now = std::fabs(world::wrap_dx(tx - g.x)) > 0.01 && std::fabs(world::wrap_dx(tx - g.to_x)) > 0.01;
                for (int k : locals) {
                    const TrainState s = ts.state(k, t);
                    if (std::fabs(s.y - g.y) > 0.5 * (g.length + shape.length)) continue;
                    if (std::fabs(world::wrap_dx(s.x - g.x)) > 20) continue;
                    if (std::fabs(world::wrap_dx(s.x - tx)) > 1e-3 && std::getenv("TABLE_DEBUG"))
                        std::printf("table %zu t %.2f train %d x %.4f tx %.4f y-g %.2f v %.3f va %.3f stopped %d\n", q, t, k, s.x, tx, s.y - g.y, s.v, s.v_across, s.stopped);
                    worst = std::max(worst, std::fabs(world::wrap_dx(s.x - tx)));
                    any   = true;
                    if (now && q == 1 && first < 0 && std::fabs(world::wrap_dx(tx - 0.5 * (g.x + g.to_x))) < 0.5) first = t;
                }
                if (now && !moving) ++across;
                moving = now;
            }
            used += any;
        }
        std::snprintf(buf, sizeof buf, "%d of %zu tables used, %d crossings in two hops; a train off its deck by %.2g m at most; "
                      "table 1 half across at %.1f s", used, ts.tables(), across, worst, first);
        check(used == static_cast<int>(ts.tables()) && worst < 1e-3 && across == 4 * used, "transfer tables carry the locals", buf);
    }

    // No two trains on a track ever come near each other; and nothing the world holds stands in a
    // train's way: the guide beam's top is the first thing under its middle, and over the skirts'
    // paths there is only the deck.
    {
        std::vector<int> all = loops;
        all.insert(all.end(), locals.begin(), locals.end());
        all.insert(all.end(), expresses.begin(), expresses.end());
        // A train on a transfer table, past an end station, crosses the express's track behind its buffers:
        // there they need only keep out of each other's way.
        const world::TrainShape& shape = ts.shape(loops[0]);
        double closest = 1e9, tabled = 1e9;
        auto on_table = [&](const TrainState& s) {
            for (size_t q = 0; q < ts.tables(); ++q)
                if (s.axial && std::fabs(s.y - ts.table(static_cast<int>(q)).y) < 1.0) return true;
            return false;
        };
        for (double t = 0; t < 1550; t += 1.0) {
            std::vector<TrainState> at;
            for (int k : all) at.push_back(ts.state(k, t));
            for (size_t a = 0; a < at.size(); ++a)
                for (size_t b = 0; b < a; ++b) {
                    const Local l = game::TrainSystem::to_local(at[a], at[b].x, at[b].y, at[b].alt);
                    if (at[a].axial != at[b].axial || std::fabs(l.t) > shape.half_width * 2 + 0.5 || std::fabs(l.z) > 1) continue;
                    if (on_table(at[a]) || on_table(at[b])) tabled = std::min(tabled, std::fabs(l.s));
                    else if (std::fabs(l.t) < 1) closest = std::min(closest, std::fabs(l.s));
                }
        }
        std::snprintf(buf, sizeof buf, "%zu trains of %.0f m, never closer than %.0f m on a track, %.0f m to one on a transfer table",
                      all.size(), shape.length, closest, tabled);
        check(closest > 3 * shape.length && tabled > shape.length + 20, "the trains keep apart", buf);

        int points = 0, blocked = 0;
        double bx = 0, by = 0;
        const double half = shape.half_width, top = shape.roof + 0.1;
        for (const auto& l : m.lines) {
            const double len = l.axial ? l.y1 - l.y0 : l.x1 - l.x0;
            for (double u = 1; u < len; u += 3.0) {
                for (const auto& track : l.tracks) {
                    for (double off : {-half - 0.05, -1.3, 0.0, 1.3, half + 0.05}) {
                        const double across = track.offset + off;
                        const double x = l.axial ? l.x0 + across : l.x0 + u, y = l.axial ? l.y0 + u : l.y0 + across;
                        const auto   hit = cw.raycast_down(x, y, l.z + top);
                        // No deck at all: that stretch wasn't exported.
                        if (!hit || hit->alt < l.z - 1.5) continue;
                        ++points;
                        if (hit->alt < l.z + (std::fabs(off) < 1 ? 0.02 : shape.underside - 0.05)) continue;
                        ++blocked;
                        bx = x;
                        by = y;
                    }
                }
            }
        }
        std::snprintf(buf, sizeof buf, "%d points along the tracks, %d in a train's way (last at %.1f, %.1f)", points,
                      blocked, bx, by);
        check(points > 1000 && blocked == 0, "the tracks are clear", buf);
    }

    // Riding. For each kind of train: in by a door from the platform while it stands at a station, stand
    // still to the next one, out again, and walk its length at full speed.
    for (int k : {with, against, locals[0], expresses[0]}) {
        const world::TrainShape& shape = ts.shape(k);
        Sim sim(cw, m);
        sim.trains = &ts;
        const double t0 = next_stop(ts, k, 40.0) + 2.0;     // the doors take 1.7 s
        ts.clock     = t0;
        TrainState s = ts.state(k, t0);
        char kind[40];
        std::snprintf(kind, sizeof kind, "%s%s", name_of(s.service), s.service == Service::Loop ? (s.heading > 0 ? ", spinward" : ", anti-spinward") : "");
        const auto toward = [&](double ds, double dt) {
            return static_cast<float>(s.axial ? std::atan2(-dt, ds) : std::atan2(ds, dt));
        };
        int  side = s.open[0] > s.open[1] ? 1 : -1;
        auto door = door_of(ts, k, 0, side);
        double x, y, alt;
        game::TrainSystem::to_map(s, {door.s, side * (k_edge + 0.8), k_top + 0.02}, x, y, alt);
        sim.place(x, y, alt);
        sim.run(0.2);
        const auto local = [&] {
            const auto v = sim.view();
            return game::TrainSystem::to_local(ts.state(k, ts.clock), v.x, v.y, v.alt);
        };
        const Local on = local();
        sim.run(0.55, 1.0f, 0, toward(0, -side));
        sim.run(0.3);
        Local in = local();
        std::snprintf(buf, sizeof buf, "%s: from the platform (at %.2f m) through a door 1.32 m wide, standing %.2f m from the middle, "
                      "%.2f m up", kind, on.z, std::fabs(in.t), in.z);
        const bool boarded = game::player_ride(sim.reg, sim.player).train == k && std::fabs(on.z - k_top) < 0.02
                          && std::fabs(in.t) < 1.2 && std::fabs(in.z - shape.floor) < 0.03;
        check(boarded, "boards by a door", buf);
        if (!boarded) continue;

        // To the next stop: not a millimetre, whatever the train does.
        const double arrive = next_stop(ts, k, t0);
        const int    here   = s.stop;
        in = local();
        double creep = 0, top = 0;
        while (ts.clock < arrive + 2.0) {
            sim.run(0.25);
            const Local q = local();
            creep = std::max({creep, std::fabs(q.s - in.s), std::fabs(q.t - in.t), std::fabs(q.z - in.z)});
            top   = std::max(top, std::fabs(ts.state(k, ts.clock).v));
        }
        s = ts.state(k, ts.clock);
        std::snprintf(buf, sizeof buf, "%s: from stop %d to %d at up to %.0f km/h, moved %.1f mm in the car", kind, here, s.stop,
                      top * 3.6, creep * 1000);
        check(s.stopped && s.stop != here && creep < 0.002 && top > 30 && sim.view().grounded, "stands still in a moving train", buf);

        // A jump on the way, at full speed: the air in the car goes along, so they come down where they
        // jumped, but for a hand's breadth of Coriolis.
        {
            const double clock = ts.clock;
            Sim hop(cw, m);
            hop.trains = &ts;
            ts.clock   = arrive - 0.5 * ts.run(k).time();
            game::board_train(hop.reg, hop.player, m.radius, ts, k);
            const auto place = [&] {
                const auto v = hop.view();
                return game::TrainSystem::to_local(ts.state(k, ts.clock), v.x, v.y, v.alt);
            };
            hop.run(0.5);
            const Local  a     = place();
            const double speed = std::fabs(ts.state(k, ts.clock).v);
            double up = 0;              // to the ceiling, which isn't far
            for (int n = 0; n < 120; ++n) {
                hop.run(1.0 / 60.0, 0, 0, 0, n == 0);
                up = std::max(up, place().z - a.z);
            }
            const Local b = place();
            std::snprintf(buf, sizeof buf, "%s: at %.0f km/h, %.2f m up and down %.2f m from there", kind, speed * 3.6, up,
                          std::hypot(b.s - a.s, b.t - a.t));
            check(game::player_ride(hop.reg, hop.player).train == k && hop.view().grounded && up > 0.15
                      && std::hypot(b.s - a.s, b.t - a.t) < 0.15 && speed > 30, "jumps in a moving train", buf);
            ts.clock = clock;
        }

        // Out onto the platform.
        side = s.open[0] > s.open[1] ? 1 : -1;
        for (int n = 0; n < 120 && std::fabs(local().t) < k_edge + 0.8; ++n) sim.run(1.0 / 60.0, 1.0f, 0, toward(0, side));
        sim.run(0.5);
        const Local out = local();
        std::snprintf(buf, sizeof buf, "%s: on the platform %.2f m from the middle of the car, %+.2f m from its floor", kind,
                      std::fabs(out.t), out.z - shape.floor);
        check(game::player_ride(sim.reg, sim.player).train < 0 && std::fabs(out.t) > k_edge && std::fabs(out.z - k_top) < 0.02
                  && sim.view().grounded, "gets off again", buf);

        // The length of the train, through the gangways, at full speed.
        ts.clock = next_stop(ts, k, ts.clock) - 0.5 * ts.run(k).time() - 12.0;
        s = ts.state(k, ts.clock);
        game::board_train(sim.reg, sim.player, m.radius, ts, k);
        sim.run(8.0, 1.0f, 0, toward(-1, 0), false, true);
        const double from = local().s;
        sim.run(13.0, 1.0f, 0, toward(1, 0), false, true);
        const double to = local().s;
        std::snprintf(buf, sizeof buf, "%s: %.0f m of %.0f, from lounge to lounge at %.0f km/h", kind, to - from, shape.length,
                      std::fabs(s.v) * 3.6);
        check(game::player_ride(sim.reg, sim.player).train == k && to - from > shape.length - 10
                  && std::fabs(local().z - shape.floor) < 0.03, "runs the length of the train", buf);
    }

    // Changing trains on foot, on every corner of a crossing, at a walk: from the middle of a loop's
    // train, off by a door, along the platform, up the ramp and onto the local that comes; and the
    // other way, down. A station in the middle of a strip.
    {
        const TrainState  l0 = ts.state(locals[0], 0);
        int               made = 0, tried = 0;
        double            longest = 0, spare = 1e9, step = 0;
        std::string       lost;
        const double half_line = m.lines.empty() ? 0 : [&] {
            double o = 0;
            for (const auto& l : m.lines)
                if (l.axial) for (const auto& t : l.tracks) o = std::max(o, t.offset);
            return o;
        }();
        const world::StationPlot* st = nullptr;
        for (const auto& p : m.stations)
            if (std::fabs(world::wrap_dx(p.x - l0.x)) < 20 && std::fabs(p.y - 0.5 * m.map_h) < 3000) st = &p;
        for (int up = 0; up < 2 && st; ++up) {
            for (int loop : loops) {
                int sides = 0;          // the strip's tracks tried with this train: one local each
                // One train of each track: whichever stops here next.
                const double t1 = next_stop(ts, loop, 700.0);
                const TrainState at = ts.state(loop, t1 + 0.01);
                if (std::fabs(at.y - st->y) > 5 || std::fabs(world::wrap_dx(at.x - st->x)) > 20) continue;
                for (int local : locals) {
                    if (std::fabs(world::wrap_dx(ts.state(local, 0).x - st->x)) > 40) continue;
                    // When this local stops here the right side of a loop's train of that track.
                    int stop = 0;
                    double tl = 700.0;
                    bool   ok = false;
                    int    ring_train = -1;
                    double tr = 0;
                    for (int n = 0; n < 24 && !ok; ++n) {
                        tl = next_stop(ts, local, tl);
                        const TrainState q = ts.state(local, tl + 0.01);
                        stop = q.stop;
                        if (std::fabs(q.y - st->y) < 5) {
                            for (int r : loops) {
                                if (std::fabs(ts.state(r, 0).y - at.y) > 0.5) continue;
                                const double u = next_stop(ts, r, tl - 60.0);
                                const TrainState w = ts.state(r, u + 0.01);
                                if (std::fabs(world::wrap_dx(w.x - st->x)) > 20) continue;
                                // A circuit's locals that stop here are a hop apart, so the one before the ring's
                                // train is a hop less `connection` before it.
                                if ((up && u < tl && tl - u < 60) || (!up && u > tl && u - tl < 0.85 * ts.hop()))
                                    ring_train = r, tr = u, ok = true;
                            }
                        }
                        if (!ok) tl += 0.02;
                    }
                    (void)stop;
                    if (!ok) continue;          // this local is for those going the other way
                    // Off a transfer table a local comes in early: what counts is when it leaves.
                    tl += ts.state(local, tl + 0.01).left + 0.01 - sv.dwell;
                    const double qx = ts.state(local, tl + 0.01).x > st->x ? 1 : -1;
                    const int    side = qx > 0 ? 1 : 2;
                    if (sides & side) continue;
                    sides |= side;
                    ++tried;
                    const int    from = up ? ring_train : local, to = up ? local : ring_train;
                    const double leave = up ? tr : tl, meet = up ? tl : tr;
                    const double qy = at.y > st->y ? 1 : -1;

                    Sim sim(cw, m);
                    sim.trains = &ts;
                    ts.clock   = leave - 1.0;
                    game::board_train(sim.reg, sim.player, m.radius, ts, from);
                    Walker w{sim, st->x};
                    const TrainState f = ts.state(from, leave + 0.01), g = ts.state(to, meet + 0.01);
                    const auto spot = [&](const TrainState& s, const Local& p, double& X, double& y) {
                        double x, alt;
                        game::TrainSystem::to_map(s, p, x, y, alt);
                        X = world::wrap_dx(x - st->x);
                    };
                    const int fs = f.open[0] > 0 || (f.axial ? qx < 0 : qy > 0) ? 1 : -1;
                    const int gs = (g.axial ? qx < 0 : qy > 0) ? 1 : -1;
                    // To the ramp's end of the platform, from the middle of the train.
                    const double goal = k_ramp_at;
                    const double sf = f.axial ? qy : qx, sg = g.axial ? qy : qx;
                    const Local  d0 = door_of(ts, from, sf * 8.0, fs), d1 = door_of(ts, to, sg * 38.0, gs);
                    double ax, ay, bx, by, cx, cy;
                    spot(f, {d0.s, 0, 0}, ax, ay);
                    spot(f, {d0.s, fs * (k_edge + 1.3), 0}, bx, by);
                    sim.run(1.0);
                    bool fine = w.go(ax, ay);
                    while (ts.clock < leave + 1.9) sim.run(1.0 / 60.0);
                    const double t_off = ts.clock;
                    fine = fine && w.go(bx, by);
                    // Rings' platforms are outside y = ±2.35, the strip's outside x = ±8.2.
                    const double ry = qy * (std::fabs(at.y - st->y) + k_edge), lx = qx * (half_line + k_edge);
                    const double pts[4][2] = {{qx * goal, ry + qy * 3.0}, {qx * goal, ry + qy * (k_width + 0.6)},
                                              {lx + qx * (k_width + 0.6), qy * goal}, {lx + qx * 3.0, qy * goal}};
                    double low = 1e9, high = -1e9;
                    for (int n = 0; n < 4 && fine; ++n) {
                        const auto& p = pts[up ? n : 3 - n];
                        const double a0 = sim.view().alt;
                        fine = w.go(p[0], st->y + p[1], false, 0.3);
                        step = std::max(step, n == 2 ? std::fabs(sim.view().alt - a0) : 0.0);
                        low  = std::min(low, sim.view().alt);
                        high = std::max(high, sim.view().alt);
                    }
                    spot(g, {d1.s, gs * (k_edge + 1.0), 0}, cx, cy);
                    fine = fine && w.go(cx, cy);
                    const double walked = ts.clock - t_off;
                    longest = std::max(longest, walked);
                    spare   = std::min(spare, meet + sv.dwell - sv.door_wait - sv.door_time - ts.clock);
                    while (fine && ts.clock < meet + 1.9) sim.run(1.0 / 60.0);
                    spot(g, {d1.s, 0, 0}, cx, cy);
                    fine = fine && w.go(cx, cy);
                    sim.run(12.0);
                    const auto v = sim.view();
                    if (fine && w.riding() == to && !ts.state(to, ts.clock).stopped && v.grounded) ++made;
                    else {
                        char b2[160];
                        std::snprintf(b2, sizeof b2, "; %s, corner %+.0f %+.0f: ended at %.1f, %.1f alt %.1f riding %d not %d",
                                      up ? "up" : "down", qx, qy, w.X(), v.y - st->y, v.alt, w.riding(), to);
                        lost += b2;
                    }
                }
            }
        }
        std::snprintf(buf, sizeof buf, "%d of %d ways, %.0f s on foot at most, up or down %.1f m, %.0f s to spare%s", made, tried,
                      longest, step, spare, lost.c_str());
        check(tried == (ts.circuit(locals[0]) ? 8 : 4) && made == tried && spare > 0, "changes trains on foot", buf);

        // Up from the street to a lower platform by its stairs, and on foot up a ramp to an upper one.
        if (st) {
            Sim sim(cw, m);
            sim.trains = &ts;
            Walker w{sim, st->x};
            sim.place(world::wrap_x(st->x + 101.5), st->y + 7.2, 0.1);
            sim.run(0.3);
            const double a0 = sim.view().alt;
            sim.min_clearance = 1e9;
            bool ok = w.go(66.0, st->y + 7.2);
            const double a1 = sim.view().alt;
            ok = ok && w.go(k_ramp_at, st->y + 10.5) && w.go(half_line + k_edge + k_width + 0.6, st->y + k_ramp_at)
              && w.go(half_line + k_edge + 3.0, st->y + k_ramp_at);
            const double a2 = sim.view().alt;
            std::snprintf(buf, sizeof buf, "from %.2f m to the platforms at %.2f and %.2f m, never through a floor (%.3f), penetration %.3f",
                          a0, a1, a2, sim.min_clearance, sim.worst_penetration);
            check(ok && std::fabs(a0) < 0.05 && std::fabs(a1 - 17.45) < 0.02 && std::fabs(a2 - 22.45) < 0.02
                      && sim.worst_penetration < 0.03f, "climbs from the street to the trains", buf);
        }
    }

    // Up the stairs at a strip's end, from an outer platform and from an island, to the concourse over the
    // tracks' ends, and across it onto the landing pad.
    if (!m.pads.empty()) {
        const world::LandingPad& pad = m.pads[0];
        const world::StationPlot* end = nullptr;
        for (const auto& p : m.stations)
            if (std::fabs(world::wrap_dx(p.x - pad.x)) < 1 && std::fabs(p.y - pad.y) < 100) end = &p;
        const double rail = m.lines.empty() ? 0 : [&] {
            for (const auto& l : m.lines) if (l.axial && std::fabs(world::wrap_dx(l.x0 - end->x)) < 1) return l.z;
            return 0.0;
        }();
        int up = 0;
        double top = 0, worst = 0;
        for (const double x : {13.48, -13.48, 4.1, -4.1}) {
            if (!end) break;
            Sim sim(cw, m);
            sim.trains = &ts;
            Walker w{sim, end->x};
            sim.place(world::wrap_x(end->x + x), end->y + 38.0, rail + 0.6);     // past the islands' last roof post
            sim.run(0.5);
            bool ok = w.go(x, end->y + 46.0) && w.go(x, end->y + 58.0) && w.go(0.0, pad.y);
            ok = ok && std::fabs(sim.view().alt - (pad.alt - 0.02)) < 0.05;
            top   = std::max(top, sim.view().alt - rail);
            worst = std::max(worst, double{sim.worst_penetration});
            up += ok;
            if (!ok && std::getenv("TABLE_DEBUG"))
                std::printf("stair %.2f: ended at %.2f, %.2f alt %.2f\n", x, w.X(), sim.view().y - end->y, sim.view().alt - rail);
        }
        std::snprintf(buf, sizeof buf, "%d of 4 stairs, to %.2f m over the running surface (the pad at %.2f); penetration %.3f", up, top,
                      pad.alt - rail, worst);
        check(up == 4 && worst < 0.03, "climbs to the concourse and its pad", buf);
    }

    // In the way: standing on the track in front of one. And on the roof of one going under a crossing.
    {
        Sim sim(cw, m);
        sim.trains = &ts;
        const world::TrainShape& shape = ts.shape(with);
        const double t = next_stop(ts, with, 0) - 0.5 * ts.run(with).time();
        const TrainState s = ts.state(with, t);
        const Local ahead{0.5 * shape.length + 60.0, 0.3, 0.05};
        double x, y, alt;
        game::TrainSystem::to_map(s, ahead, x, y, alt);
        ts.clock = t;
        sim.place(x, y, alt);
        sim.run(6.0);
        const auto  v = sim.view();
        const Local q = game::TrainSystem::to_local(s, v.x, v.y, v.alt);
        std::snprintf(buf, sizeof buf, "thrown %.1f m along and %.1f m aside, not dragged", q.s - ahead.s, q.t - ahead.t);
        check(game::player_ride(sim.reg, sim.player).train < 0 && std::fabs(q.t) > shape.half_width && q.s - ahead.s < 60
                  && std::isfinite(v.x), "a train throws the player off its track", buf);

        const double stop = next_stop(ts, with, 100.0);
        ts.clock = stop - 45.0;
        const TrainState f = ts.state(with, ts.clock);
        game::TrainSystem::to_map(f, {30.0, 0, shape.roof + 0.05}, x, y, alt);
        game::place_player(sim.reg, sim.player, m.radius, x, y, alt, &ts);
        sim.worst_penetration = 0;
        double fastest = 0;
        for (int n = 0; n < 120; ++n) {
            sim.run(0.5);
            const auto p = sim.view();
            fastest = std::max(fastest, std::hypot(double{p.v[0]}, double{p.v[1]}, double{p.v[2]}));
        }
        const auto e = sim.view();
        std::snprintf(buf, sizeof buf, "ended %.0f m from the stop at alt %.1f, never faster than %.0f m/s", std::hypot(world::wrap_dx(e.x
                      - ts.state(with, stop + 1).x), e.y - f.y), e.alt, fastest);
        check(std::isfinite(e.x) && e.alt > -4 && e.alt < 40 && fastest < 60, "rides on the roof under a crossing", buf);
    }
}
