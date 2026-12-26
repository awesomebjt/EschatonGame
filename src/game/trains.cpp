#include "game/trains.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "physics/rotating_frame.h"
#include "world/formats.h"
#include "world/wrap.h"

namespace game {

namespace {

constexpr double k_body_height = 1.8;    // the player's capsule

double smooth(double t)
{
    t = std::clamp(t, 0.0, 1.0);
    return t * t * (3 - 2 * t);
}

void append_quad(const float p[4][3], std::vector<physics::Tri>& out)
{
    for (const auto& k : {std::array<int, 3>{0, 1, 2}, std::array<int, 3>{0, 2, 3}}) {
        physics::Tri t;
        for (int c = 0; c < 3; ++c) {
            t.a[c] = p[k[0]][c];
            t.b[c] = p[k[1]][c];
            t.c[c] = p[k[2]][c];
        }
        out.push_back(t);
    }
}

// A train's boxes and doors as triangles relative to a body beside it.
class Gather
{
public:
    Gather(const TrainState& s, double x, double y, double alt, float reach, std::vector<physics::Tri>& out)
        : m_o(TrainSystem::to_local(s, x, y, alt)), m_axial(s.axial), m_reach(reach), m_out(out)
    {
        if (s.radius > 0) m_narrow = (s.radius - alt) / s.radius;
    }

    void box(const std::array<float, 6>& b) const
    {
        if (far(b[0], b[1], b[2], b[3], b[4], b[5])) return;
        // Corner k has x from bit 0, y from bit 1, z from bit 2.
        static constexpr int k_faces[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4},
                                              {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
        for (const auto& f : k_faces) {
            float q[4][3];
            for (int k = 0; k < 4; ++k) put(b[f[k] & 1 ? 3 : 0], b[f[k] & 2 ? 4 : 1], b[f[k] & 4 ? 5 : 2], q[k]);
            append_quad(q, m_out);
        }
    }

    // A plane in the middle of the wall, so a body caught in the doorway is put out on the side most
    // of it is on.
    void shut(const world::TrainDoor& d) const
    {
        const double s0 = d.x - d.half - 0.03, s1 = d.x + d.half + 0.03;
        if (far(s0, d.y, d.z0, s1, d.y, d.z1)) return;
        float q[4][3];
        put(s0, d.y, d.z0, q[0]);
        put(s1, d.y, d.z0, q[1]);
        put(s1, d.y, d.z1, q[2]);
        put(s0, d.y, d.z1, q[3]);
        append_quad(q, m_out);
    }

private:
    // A train-local point relative to the body, along its own tangent, the axis and up.
    void put(double ps, double pt, double pz, float q[3]) const
    {
        const double a = ps - m_o.s, b = pt - m_o.t, z = pz - m_o.z;
        const double dx = m_axial ? -b : a;
        q[1] = static_cast<float>(m_axial ? a : b);
        q[0] = static_cast<float>(dx * m_narrow);
        q[2] = static_cast<float>(z);
    }
    bool far(double s0, double t0, double z0, double s1, double t1, double z1) const
    {
        return s0 > m_o.s + m_reach || s1 < m_o.s - m_reach || t0 > m_o.t + m_reach || t1 < m_o.t - m_reach
            || z0 > m_o.z + m_reach || z1 < m_o.z - m_reach;
    }

    TrainSystem::Local         m_o;
    bool                       m_axial;
    double                     m_reach, m_narrow = 1;
    std::vector<physics::Tri>& m_out;
};

} // namespace

// -- A run ------------------------------------------------------------------------

TrainRun::TrainRun(double distance, double max_speed, double coast, double accel, double jerk)
    : m_distance(distance), m_accel(accel), m_jerk(jerk)
{
    // Speeding up takes v/a + a/j and covers half that times v, twice over with braking, which
    // leaves `coast` seconds at v when v²/a + (a/j + coast) v = distance.
    const double b = accel / jerk + coast;
    set(std::min(max_speed, 0.5 * accel * (std::sqrt(b * b + 4.0 * distance / accel) - b)));
}

TrainRun TrainRun::timed(double distance, double time, double accel, double jerk)
{
    // The whole run takes v/a + a/j + distance/v: the slower of the two speeds that make it `time`.
    const double t = time - accel / jerk, d = t * t - 4.0 * distance / accel;
    TrainRun r(distance, 1e9, 0.0, accel, jerk);
    if (t > 0 && d > 0) {
        r.m_accel = accel;
        r.set(0.5 * accel * (t - std::sqrt(d)));
    }
    return r;
}

void TrainRun::set(double speed)
{
    m_speed = speed;
    // Too slow to reach full acceleration: it only builds up and dies away again.
    if (m_speed < m_accel * m_accel / m_jerk) m_accel = std::sqrt(m_speed * m_jerk);
    m_ease  = m_accel / m_jerk;
    m_ramp  = m_speed / m_accel + m_ease;
    m_coast = std::max(0.0, m_distance / m_speed - m_ramp);
}

TrainRun::At TrainRun::at(double t) const
{
    if (t <= 0) return {};
    if (t >= time()) return {m_distance, 0, 0};
    if (t > 0.5 * time()) {            // braking is speeding up played backwards
        const At b = at(time() - t);
        return {m_distance - b.s, b.v, -b.a};
    }
    const double ramp_s = 0.5 * m_speed * m_ramp;
    if (t >= m_ramp) return {ramp_s + m_speed * (t - m_ramp), m_speed, 0};
    if (t < m_ease) return {m_jerk * t * t * t / 6, m_jerk * t * t / 2, m_jerk * t};
    if (t > m_ramp - m_ease) {
        const double r = m_ramp - t;
        return {ramp_s - m_speed * r + m_jerk * r * r * r / 6, m_speed - m_jerk * r * r / 2, m_jerk * r};
    }
    const double v0 = m_accel * m_ease / 2, s0 = m_accel * m_ease * m_ease / 6, u = t - m_ease;
    return {s0 + v0 * u + m_accel * u * u / 2, v0 + m_accel * u, m_accel};
}

// -- The timetable ------------------------------------------------------------------

template <typename Run>
void TrainSystem::add_track(Track t, bool loop, double way, int trains, double at, Run&& run)
{
    const int n = static_cast<int>(t.stops.size());
    auto leg = [&](int from, int to, double dir) {
        double d = dir * (t.stops[static_cast<size_t>(to)].at - t.stops[static_cast<size_t>(from)].at);
        if (d <= 0) d += world::kMapW;          // on round the cylinder
        Leg l;
        l.way  = dir;
        l.t0   = t.cycle;
        l.from = from;
        l.to   = to;
        l.run  = run(d / t.scale);
        t.cycle += t.dwell + l.run.time();
        t.legs.push_back(l);
    };
    if (loop) {
        for (int k = 0; k < n; ++k) {
            const int from = way > 0 ? k : n - 1 - k;
            leg(from, (from + (way > 0 ? 1 : n - 1)) % n, way);
        }
    } else {
        for (int k = 0; k + 1 < n; ++k) leg(k, k + 1, 1.0);
        for (int k = n - 1; k > 0; --k) leg(k, k - 1, -1.0);
    }
    for (Stop& st : t.stops) st.across = t.across;
    t.across_lo = t.across_hi = t.across;
    t.door_time = m_service.door_time;
    t.first = static_cast<int>(m_trains.size());
    t.count = trains;
    for (int k = 0; k < trains; ++k)
        m_trains.push_back({static_cast<int>(m_tracks.size()), t.cycle * static_cast<double>(k) / trains - at});
    m_tracks.push_back(std::move(t));
}

void TrainSystem::add_body(world::TrainShape shape)
{
    Body body;
    for (const world::TrainPlace& p : shape.train) {
        const world::TrainCar& car = shape.cars[static_cast<size_t>(p.car)];
        for (std::array<float, 6> b : car.boxes) {
            if (p.turned) b = {-b[3], -b[4], b[2], -b[0], -b[1], b[5]};
            b[0] += p.x;
            b[3] += p.x;
            body.boxes.push_back(b);
        }
        for (world::Seat q : car.seats) {
            if (p.turned) q = {-q.x, -q.y, q.z, -q.fx, -q.fy};
            q.x += p.x;
            body.seats.push_back(q);
        }
        for (world::TrainDoor d : car.doors) {
            if (p.turned) {
                d.x = -d.x;
                d.y = -d.y;
            }
            d.x += p.x;
            body.doors.push_back(d);
        }
    }
    body.shape = std::move(shape);
    m_bodies.push_back(std::move(body));
}

bool TrainSystem::create(const world::Manifest& m, world::TrainShape train, const TrainService& sv)
{
    m_service = sv;
    m_radius  = m.radius;
    m_period  = 0;
    m_bodies.clear();
    m_tracks.clear();
    m_trains.clear();
    m_turns.clear();
    m_tables.clear();
    m_deck.clear();
    if (m.platforms)
        for (const world::BridgeType& t : m.platforms->types)
            if (t.name == "table_deck") m_deck = t.boxes;
    for (const world::TransferTable& g : m.tables) m_tables.push_back({g, -1, 0});
    add_body(std::move(train));

    // The lines round the cylinder: rows of stretches at one y that together close the circle.
    struct Ring { double y = 0, length = 0; const world::MaglevLine* line = nullptr; std::vector<double> stops; };
    std::map<long long, Ring> found;            // by y, in millimetres
    for (const world::MaglevLine& l : m.lines) {
        if (l.axial) continue;
        Ring& r = found[std::llround(l.y0 * 1000)];
        r.y = l.y0;
        r.length += l.x1 - l.x0;
        r.line = &l;
    }
    std::vector<Ring> rings;
    for (auto& [key, r] : found) {
        for (const world::StationPlot& s : m.stations)
            if (std::fabs(s.y - r.y) < 1.0) r.stops.push_back(world::wrap_x(s.x));
        std::sort(r.stops.begin(), r.stops.end());
        if (r.stops.size() >= 2 && std::fabs(r.length - m.map_w) < 1.0) rings.push_back(std::move(r));
    }
    struct Strip { const world::MaglevLine* line = nullptr; std::vector<double> stops; };
    std::vector<Strip> strips;
    for (const world::MaglevLine& l : m.lines) {
        if (!l.axial) continue;
        Strip st{&l, {}};
        for (const world::StationPlot& s : m.stations)
            if (std::fabs(world::wrap_dx(s.x - l.x0)) < 1.0 && s.y > l.y0 && s.y < l.y1) st.stops.push_back(s.y);
        std::sort(st.stops.begin(), st.stops.end());
        if (st.stops.size() >= 2) strips.push_back(std::move(st));
    }

    // How fast a train may go round, with the spin and against it, and the longest leg there is.
    const double omega = physics::RotatingFrame::for_radius(m.radius).omega, g = omega * omega * m.radius;
    double ring_leg = 0;        // s, the slowest leg of any
    for (const Ring& r : rings) {
        const double rad  = m.radius - r.line->z;
        const double fast = std::min(std::sqrt(sv.weight_max * g * rad) - omega * rad,
                                     omega * rad - std::sqrt(sv.weight_min * g * rad));
        for (size_t k = 0; k < r.stops.size(); ++k) {
            const double d = k ? r.stops[k] - r.stops[k - 1] : r.stops[0] - r.stops.back() + world::kMapW;
            ring_leg = std::max(ring_leg, TrainRun(d * rad / m.radius, fast, sv.coast, sv.accel, sv.jerk).time());
        }
    }
    double strip_leg = 0;
    for (const Strip& s : strips)
        for (size_t k = 1; k < s.stops.size(); ++k)
            strip_leg = std::max(strip_leg, TrainRun(s.stops[k] - s.stops[k - 1], 1e9, sv.coast, sv.accel, sv.jerk).time());

    // A local is a `hop` from one ring to the next. Coming back it passes each ring an even number
    // of hops later, so if rings stop every two hops, neighbours a hop apart, it always finds them
    // at the same moment of theirs.
    const double hop = std::max(sv.dwell + strip_leg, 0.5 * (sv.dwell + ring_leg));
    m_period = 2 * hop;
    auto timed = [&](double time) {
        return [time, &sv](double d) { return TrainRun::timed(d, time - sv.dwell, sv.accel, sv.jerk); };
    };

    for (size_t k = 0; k < rings.size(); ++k) {
        const Ring& ring = rings[k];
        for (const world::MaglevTrack& on : ring.line->tracks) {
            // Keeping right: spinward (+x) on the track at −y.
            const double way = on.offset > 0 ? -1.0 : 1.0;
            Track t;
            t.service = Service::Loop;
            t.across  = ring.y + on.offset;
            t.z       = ring.line->z;
            t.scale   = m.radius / (m.radius - t.z);
            t.dwell   = sv.dwell;
            for (double x : ring.stops) t.stops.push_back({x, static_cast<uint8_t>(on.offset > 0 ? 1 : 2)});
            const int n = static_cast<int>(t.stops.size());
            add_track(std::move(t), true, way, n, std::fmod(static_cast<double>(k) * hop, m_period), timed(m_period));
        }
    }
    for (size_t k = 0; k < strips.size(); ++k) {
        const Strip& strip = strips[k];
        size_t first = 0;       // the ring its first station is on
        while (first < rings.size() && std::fabs(rings[first].y - strip.stops[0]) > 1.0) ++first;
        // The locals round a circuit, if the strip has its tables: up the track at +x (keeping right), down
        // the other. Outside its track there is a platform everywhere, inside only at the ends (left of +y
        // is -x).
        double up = 0, down = 0;
        for (const world::MaglevTrack& on : strip.line->tracks) {
            if (on.service != world::TrackService::Local) continue;
            (on.offset > 0 ? up : down) = world::wrap_x(strip.line->x0 + on.offset);
        }
        bool circuit = false;
        if (up != down) {
            Track t;
            t.service = Service::Local;
            t.axial   = true;
            t.z       = strip.line->z;
            t.dwell   = sv.dwell;
            const size_t n = strip.stops.size();
            for (size_t s = 0; s < n; ++s)
                t.stops.push_back({strip.stops[s], static_cast<uint8_t>(s == 0 || s + 1 == n ? 3 : 2), up});
            for (size_t s = n; s-- > 0;)
                t.stops.push_back({strip.stops[s], static_cast<uint8_t>(s == 0 || s + 1 == n ? 3 : 1), down});
            circuit = add_circuit(std::move(t), hop, static_cast<double>(first) * hop + sv.connection);
        }
        int local = 0;
        for (const world::MaglevTrack& on : strip.line->tracks) {
            const bool express = on.service == world::TrackService::Express;
            if (!express && circuit) continue;
            Track t;
            t.service = express ? Service::Express : Service::Local;
            t.axial   = true;
            t.across  = world::wrap_x(strip.line->x0 + on.offset);
            t.z       = strip.line->z;
            t.dwell   = sv.dwell;
            if (express) {
                t.stops = {{strip.stops.front(), 3}, {strip.stops.back(), 3}};
                const TrainRun run(strip.stops.back() - strip.stops.front(), sv.express, sv.coast, sv.accel, sv.jerk);
                // Out of step from strip to strip; it meets no other train.
                add_track(std::move(t), false, 1.0, 1, 2.0 * (sv.dwell + run.time()) * static_cast<double>(k) / static_cast<double>(strips.size()),
                          [&](double) { return run; });
                continue;
            }
            // Outside its track there is a platform everywhere, inside only at the ends. Left of +y is −x.
            for (size_t s = 0; s < strip.stops.size(); ++s)
                t.stops.push_back({strip.stops[s], static_cast<uint8_t>(s == 0 || s + 1 == strip.stops.size() ? 3
                                                                        : on.offset < 0 ? 1 : 2)});
            // One local is for those getting off the rings' trains, the other for those making for
            // them; and about half a cycle apart.
            const double meet  = local % 2 ? -sv.connection : sv.connection;
            const double shift = m_period * std::round(0.5 * static_cast<double>(strip.stops.size() - 1)) * local
                               + m_period * static_cast<double>(k);
            add_track(std::move(t), false, 1.0, 1, static_cast<double>(first) * hop + meet + shift, timed(hop));
            ++local;
        }
    }

    list_halts();
    return !m_trains.empty();
}

void TrainSystem::list_halts()
{
    m_halts.clear();
    for (size_t t = 0; t < m_tracks.size(); ++t) {
        const Track& tk = m_tracks[t];
        double lo = 1e18, hi = -1e18;
        for (const Stop& s : tk.stops) lo = std::min(lo, s.at), hi = std::max(hi, s.at);
        for (size_t k = 0; k < tk.legs.size(); ++k) {
            const Leg&  leg = tk.legs[k];
            const Stop& at  = tk.stops[static_cast<size_t>(leg.from)];
            Halt h;
            h.service = tk.service;
            h.axial   = tk.axial;
            h.turns   = leg.turn >= 0;
            h.x       = tk.axial ? at.across : at.at;
            h.y       = tk.axial ? at.at : at.across;
            h.alt     = tk.z;
            h.way     = leg.way;
            h.to      = !tk.axial ? tk.stops[static_cast<size_t>(leg.to)].at : leg.way > 0 ? hi : lo;
            h.track   = static_cast<int>(t);
            h.leg     = k;
            m_halts.push_back(h);
        }
    }
}

TrainSystem::Call TrainSystem::call(const Halt& h, double time) const
{
    const Track& tk  = m_tracks[static_cast<size_t>(h.track)];
    const Leg&   leg = tk.legs[h.leg];
    Call c;
    c.left = c.next = 1e18;
    for (int i = tk.first; i < tk.first + tk.count; ++i) {
        // Since this train last arrived here (it may have been held before its leg began); it comes again when
        // its cycle is out.
        double w = std::fmod(time + m_trains[static_cast<size_t>(i)].phase - (leg.t0 - leg.held), tk.cycle);
        if (w < 0) w += tk.cycle;
        const double again = tk.cycle - w;
        if (w < leg.held + tk.dwell) {
            if (!c.here) c.next = std::min(c.next, c.left);
            c.here = true;
            c.left = leg.held + tk.dwell - w;
            c.next = std::min(c.next, again);
        } else if (!c.here && again < c.left) {
            c.next = std::min(c.left, again + tk.cycle);
            c.left = again;
        } else {
            c.next = std::min(c.next, again);
        }
    }
    return c;
}

TrainState TrainSystem::place(const Track& tk, double along, double across) const
{
    TrainState s;
    s.service  = tk.service;
    s.axial    = tk.axial;
    s.radius   = m_radius;
    s.alt      = tk.z;
    (tk.axial ? s.y : s.x) = tk.axial ? along : world::wrap_x(along);
    (tk.axial ? s.x : s.y) = tk.axial ? world::wrap_x(across) : across;
    return s;
}

// -- The circuits and their tables ----------------------------------------------------------

bool TrainSystem::add_circuit(Track t, double hop, double at)
{
    const TrainService& sv = m_service;
    const int n = static_cast<int>(t.stops.size()), half = n / 2;
    if (n < 4 || n % 2) return false;
    // A table past either end: past the last stop of the way up, on the track that comes in there.
    auto find = [&](int end, const Stop& st) {
        for (size_t k = 0; k < m_tables.size(); ++k) {
            const world::TransferTable& g = m_tables[k].geo;
            if (g.end == end && m_tables[k].track < 0 && std::fabs(world::wrap_dx(g.x - st.across)) < 1.0
                && (g.y - st.at) * end > 0 && std::fabs(g.y - st.at) < 1000.0)
                return static_cast<int>(k);
        }
        return -1;
    };
    const int north = find(1, t.stops[static_cast<size_t>(half - 1)]), south = find(-1, t.stops[static_cast<size_t>(n - 1)]);
    if (north < 0 || south < 0) return false;

    const double length = m_bodies[t.body].shape.length;
    std::vector<Turn> turns;
    for (const int k : {north, south}) {
        const world::TransferTable& g = m_tables[static_cast<size_t>(k)].geo;
        const Stop& st = t.stops[static_cast<size_t>(k == north ? half - 1 : n - 1)];
        Turn tu;
        tu.table = k;
        tu.out   = std::fabs(g.y - st.at);
        tu.on    = TrainRun(tu.out, sv.table_speed, 0.0, sv.accel, sv.jerk);
        tu.off   = tu.on;
        tu.side  = TrainRun(std::fabs(world::wrap_dx(g.to_x - g.x)), sv.table_across, 0.0, sv.table_accel, sv.table_accel);
        tu.pause = sv.table_pause;
        // Its last car is off the deck when the train's middle is half a train and half the deck from where
        // it stood: by bisection, the run being monotonic.
        const double clear = 0.5 * (g.length + length) + 0.5;
        double lo = 0, hi = tu.off.time();
        for (int i = 0; i < 60; ++i) (tu.off.at(0.5 * (lo + hi)).s < clear ? lo : hi) = 0.5 * (lo + hi);
        tu.leaves = hi;
        // The whole turn in a hop, the table back where it waits before the next train comes onto it.
        const double busy  = t.dwell + tu.on.time() + 2 * tu.pause + tu.side.time() + tu.off.time();
        const double table = t.dwell + tu.on.time() + 3 * tu.pause + 2 * tu.side.time() + tu.leaves;
        if (busy + sv.door_time + 2 * sv.door_wait > hop || table > hop + t.dwell + tu.on.time() * 0.5) return false;
        turns.push_back(tu);
    }

    t.cycle = 0;
    for (int k = 0; k < n; ++k) {
        Leg l;
        l.t0   = t.cycle;
        l.from = k;
        l.to   = (k + 1) % n;
        const Stop& a = t.stops[static_cast<size_t>(l.from)];
        const Stop& b = t.stops[static_cast<size_t>(l.to)];
        if (k == half - 1 || k == n - 1) {
            l.way  = k == half - 1 ? 1.0 : -1.0;     // the way onto the table
            l.turn = static_cast<int>(m_turns.size());
            m_turns.push_back(turns[k == half - 1 ? 0 : 1]);
            Table& tb = m_tables[static_cast<size_t>(m_turns.back().table)];
            tb.track = static_cast<int>(m_tracks.size());
            tb.leg   = t.legs.size();
            tb.geo.x    = a.across;     // exactly the tracks', which the manifest gives to the millimetre
            tb.geo.to_x = b.across;
        } else {
            l.way = b.at > a.at ? 1.0 : -1.0;
            l.run = TrainRun::timed(std::fabs(b.at - a.at), hop - t.dwell, sv.accel, sv.jerk);
        }
        t.cycle += hop;
        t.legs.push_back(l);
    }
    // After a turn a train stands in the station on the other side, doors open, from the end of its run
    // off the table until it leaves.
    for (size_t k = 0; k < t.legs.size(); ++k) {
        const Leg& prev = t.legs[(k + t.legs.size() - 1) % t.legs.size()];
        if (prev.turn < 0) continue;
        const Turn& tu = m_turns[static_cast<size_t>(prev.turn)];
        t.legs[k].held = hop - (t.dwell + tu.on.time() + 2 * tu.pause + tu.side.time() + tu.off.time());
    }
    t.across    = t.stops[0].across;
    t.across_lo = t.across_hi = t.across;
    for (const Stop& st : t.stops) {
        const double d = world::wrap_dx(st.across - t.across);
        t.across_lo = std::min(t.across_lo, t.across + d);
        t.across_hi = std::max(t.across_hi, t.across + d);
    }
    t.door_time = sv.door_time;
    t.first = static_cast<int>(m_trains.size());
    t.count = n;
    for (int k = 0; k < n; ++k)
        m_trains.push_back({static_cast<int>(m_tracks.size()), t.cycle * static_cast<double>(k) / n - at});
    m_tracks.push_back(std::move(t));
    return true;
}

void TrainSystem::turning(const Track& tk, const Leg& leg, double w, TrainState& s) const
{
    const Turn&  tu   = m_turns[static_cast<size_t>(leg.turn)];
    const Stop&  from = tk.stops[static_cast<size_t>(leg.from)];
    const Stop&  to   = tk.stops[static_cast<size_t>(leg.to)];
    const double side = world::wrap_dx(to.across - from.across) > 0 ? 1.0 : -1.0;
    const double hop  = tk.cycle / static_cast<double>(tk.legs.size());
    const double busy = tu.on.time() + 2 * tu.pause + tu.side.time() + tu.off.time();
    const double on_table = from.at + leg.way * tu.out;
    auto put = [&](double along, double across) {
        s = place(tk, along, across);
        s.heading = leg.way > 0 ? 1 : -1;
    };
    if (w < tk.dwell) {
        put(from.at, from.across);
        s.stopped = true;
        s.stop    = leg.from;
        s.left    = tk.dwell - w;
        open_doors(s, from, w + leg.held - m_service.door_wait, tk.dwell - m_service.door_wait - w, tk.door_time);
        return;
    }
    double u = w - tk.dwell;
    const double arrive = tk.dwell + busy - w;
    if (u < tu.on.time()) {
        const TrainRun::At p = tu.on.at(u);
        put(from.at + leg.way * p.s, from.across);
        s.v = leg.way * p.v;
        s.a = leg.way * p.a;
    } else if ((u -= tu.on.time()) < tu.pause) {
        put(on_table, from.across);
    } else if ((u -= tu.pause) < tu.side.time()) {
        const TrainRun::At p = tu.side.at(u);
        put(on_table, from.across + side * p.s);
        s.v_across = side * p.v;
        s.a_across = side * p.a;
    } else if ((u -= tu.side.time()) < tu.pause) {
        put(on_table, to.across);
    } else if ((u -= tu.pause) < tu.off.time()) {
        const TrainRun::At p = tu.off.at(u);
        put(on_table - leg.way * p.s, to.across);
        s.heading = -s.heading;
        s.v = -leg.way * p.v;
        s.a = -leg.way * p.a;
    } else {
        // In the station on the other side, the doors opening, until its next leg's dwell is out.
        u -= tu.off.time();
        put(to.at, to.across);
        s.heading = -s.heading;
        s.stopped = true;
        s.stop    = leg.to;
        s.left    = hop - w + tk.dwell;
        open_doors(s, to, u - m_service.door_wait, s.left - m_service.door_wait, tk.door_time);
        return;
    }
    s.stop = leg.to;
    s.left = arrive;
}

bool TrainSystem::circuit(int train) const
{
    const Track& tk = m_tracks[static_cast<size_t>(m_trains[static_cast<size_t>(train)].track)];
    return std::any_of(tk.legs.begin(), tk.legs.end(), [](const Leg& l) { return l.turn >= 0; });
}

double TrainSystem::gather_tables(double x, double y, double alt, double time, double dt, float reach,
                                  std::vector<physics::Tri>& out) const
{
    double carried = 0;
    for (size_t k = 0; k < m_tables.size(); ++k) {
        const Table& tb = m_tables[k];
        if (tb.track < 0 || std::fabs(y - tb.geo.y) > 0.5 * tb.geo.length + reach) continue;
        const double at = table_x(static_cast<int>(k), time);
        const double dx = world::wrap_dx(x - at), dz = alt - m_tracks[static_cast<size_t>(tb.track)].z;
        if (std::fabs(dx) > 3.0 + reach || dz > 3.0 + reach || dz < -4.0 - reach) continue;
        // As a train standing on it, its nose outward.
        TrainState s;
        s.axial = true;
        s.x = at, s.y = tb.geo.y, s.alt = m_tracks[static_cast<size_t>(tb.track)].z;
        const Gather to(s, x, y, alt, reach, out);
        for (const std::array<float, 6>& b : m_deck)
            to.box(tb.geo.end > 0 ? b : std::array<float, 6>{-b[3], b[1], b[2], -b[0], b[4], b[5]});
        if (std::fabs(dx) < 1.9 && dz > -1.0 && dz < 0.1) carried = world::wrap_dx(table_x(static_cast<int>(k), time + dt) - at);
    }
    return carried;
}

double TrainSystem::table_x(int k, double time) const
{
    const Table& tb = m_tables[static_cast<size_t>(k)];
    if (tb.track < 0) return tb.geo.x;
    const Track& tk = m_tracks[static_cast<size_t>(tb.track)];
    const Leg&   leg = tk.legs[tb.leg];
    const Turn&  tu  = m_turns[static_cast<size_t>(leg.turn)];
    // How long since the latest of the circuit's trains began this leg: they are a hop apart.
    double w = tk.cycle;
    for (int i = tk.first; i < tk.first + tk.count; ++i) {
        double u = std::fmod(time + m_trains[static_cast<size_t>(i)].phase - leg.t0, tk.cycle);
        if (u < 0) u += tk.cycle;
        w = std::min(w, u);
    }
    const double side = world::wrap_dx(tb.geo.to_x - tb.geo.x) > 0 ? 1.0 : -1.0;
    double u = w - tk.dwell - tu.on.time() - tu.pause;
    if (u < 0) return tb.geo.x;
    if (u < tu.side.time()) return world::wrap_x(tb.geo.x + side * tu.side.at(u).s);
    // Across with the train, there until its last car is off, a pause, and back empty.
    u -= tu.side.time() + tu.pause + tu.leaves + tu.pause;
    if (u < 0) return tb.geo.to_x;
    if (u < tu.side.time()) return world::wrap_x(tb.geo.to_x - side * tu.side.at(u).s);
    return tb.geo.x;
}

void TrainSystem::open_doors(TrainState& s, const Stop& at, double opening, double closing, double door_time) const
{
    for (int side = 0; side < 2; ++side)
        if (at.sides >> side & 1)
            s.open[side] = static_cast<float>(smooth(std::min(opening, closing) / door_time));
}

TrainState TrainSystem::state(int train, double time) const
{
    const Train& tr = m_trains[static_cast<size_t>(train)];
    const Track& tk = m_tracks[static_cast<size_t>(tr.track)];
    double u = std::fmod(time + tr.phase, tk.cycle);
    if (u < 0) u += tk.cycle;
    size_t k = tk.legs.size() - 1;
    while (k > 0 && u < tk.legs[k].t0) --k;
    const Leg&   leg  = tk.legs[k];
    const Stop&  from = tk.stops[static_cast<size_t>(leg.from)];
    const double w    = u - leg.t0;
    if (leg.turn >= 0) {
        TrainState s;
        turning(tk, leg, w, s);
        return s;
    }

    const TrainRun::At p = leg.run.at(w - tk.dwell);
    TrainState s = place(tk, from.at + leg.way * p.s * tk.scale, from.across);
    s.heading = leg.way > 0 ? 1 : -1;
    if (w < tk.dwell) {
        s.stopped = true;
        s.stop    = leg.from;
        s.left    = tk.dwell - w;
        open_doors(s, from, w + leg.held - m_service.door_wait, tk.dwell - m_service.door_wait - w, tk.door_time);
    } else {
        s.v    = leg.way * p.v;
        s.a    = leg.way * p.a;
        s.stop = leg.to;
        s.left = tk.dwell + leg.run.time() - w;
    }
    return s;
}

const TrainRun& TrainSystem::run(int train) const
{
    const Track& tk = track(train);
    return std::max_element(tk.legs.begin(), tk.legs.end(), [](const Leg& a, const Leg& b) {
        return a.run.speed() < b.run.speed();
    })->run;
}

void TrainSystem::advance(double dt, std::optional<double> shared)
{
    constexpr double k_jump = 1.0;     // s off: just joined, or back from a stall
    constexpr double k_slew = 0.02;    // of real time, the most the clock runs fast or slow
    clock += shared ? dt : dt * rate;
    if (!shared) return;
    const double off = *shared - clock;
    clock += std::fabs(off) > k_jump ? off : std::clamp(off, -k_slew * dt, k_slew * dt);
}

// -- Frames ---------------------------------------------------------------------------

void TrainSystem::rider_to_map(int train, const Local& p, double& x, double& y, double& alt) const
{
    to_map(state(train, clock), p, x, y, alt);
}

TrainSystem::Local TrainSystem::to_local(const TrainState& s, double x, double y, double alt)
{
    const double dx = world::wrap_dx(x - s.x), dy = y - s.y, dz = alt - s.alt;
    return s.axial ? Local{dy, -dx, dz} : Local{dx, dy, dz};
}

void TrainSystem::to_map(const TrainState& s, const Local& p, double& x, double& y, double& alt)
{
    const double dx = s.axial ? -p.t : p.s;
    y   = s.y + (s.axial ? p.s : p.t);
    x   = world::wrap_x(s.x + dx);
    alt = s.alt + p.z;
}

// -- Bodies -----------------------------------------------------------------------------

void TrainSystem::gather(int train, const TrainState& s, double x, double y, double alt, float reach,
                         std::vector<physics::Tri>& out) const
{
    const Body&  body = m_bodies[kind(train)];
    const Gather to(s, x, y, alt, reach, out);
    for (const std::array<float, 6>& b : body.boxes) to.box(b);
    for (const world::TrainDoor& d : body.doors)
        if (s.open[d.y > 0 ? 0 : 1] <= 0.5f) to.shut(d);       // shut until it is half open
}

void TrainSystem::near(double x, double y, double alt, double time, double reach, std::vector<int>& out) const
{
    out.clear();
    for (const Track& t : m_tracks) {
        const world::TrainShape& shape = m_bodies[t.body].shape;
        const double mid = 0.5 * (t.across_lo + t.across_hi), spread = 0.5 * (t.across_hi - t.across_lo);
        const double across = t.axial ? world::wrap_dx(x - mid) : y - mid, dz = alt - t.z;
        if (std::fabs(across) > spread + shape.half_width + reach) continue;
        if (dz > shape.roof + reach || dz + k_body_height < shape.underside - reach) continue;
        for (int k = t.first; k < t.first + t.count; ++k) {
            const Local p = to_local(state(k, time), x, y, alt);
            if (std::fabs(p.s) < 0.5 * shape.length + reach && p.z < shape.roof + reach
                && p.z + k_body_height > shape.underside - reach)
                out.push_back(k);
        }
    }
}

bool TrainSystem::holds(int train, const Local& p, double slack) const
{
    // Through a door the feet leave with the body's middle past the skin; over the roof it takes
    // a jump higher than anyone's to be off it.
    const world::TrainShape& shape = m_bodies[kind(train)].shape;
    return std::fabs(p.s) < 0.5 * shape.length + slack && std::fabs(p.t) < shape.half_width + slack
        && p.z > shape.floor - 0.3 && p.z < shape.roof + 0.6 + 6.0 * slack;
}

TrainSystem::Local TrainSystem::aisle(int train) const
{
    // The middle of a car, clear of its doors' draughts.
    const world::TrainShape& shape = m_bodies[kind(train)].shape;
    const world::TrainPlace& p = shape.train[shape.train.size() / 2];
    return {p.x, 0.0, shape.floor + 0.02};
}

} // namespace game
