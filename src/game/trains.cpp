#include "game/trains.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "physics/rotating_frame.h"
#include "world/formats.h"
#include "world/rigid.h"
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
        : m_o(TrainSystem::to_local(s, x, y, alt)), m_axial(s.axial), m_rigid(s.rigid), m_reach(reach), m_out(out)
    {
        if (s.rigid) {
            const double phi = world::wrap_dx(x - s.anchor) / s.radius;
            m_sin = std::sin(phi);
            m_cos = std::cos(phi);
        } else if (s.radius > 0) {
            m_narrow = (s.radius - alt) / s.radius;
        }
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
        q[0] = static_cast<float>(m_rigid ? dx * m_cos + z * m_sin : dx * m_narrow);
        q[2] = static_cast<float>(m_rigid ? z * m_cos - dx * m_sin : z);
    }
    bool far(double s0, double t0, double z0, double s1, double t1, double z1) const
    {
        return s0 > m_o.s + m_reach || s1 < m_o.s - m_reach || t0 > m_o.t + m_reach || t1 < m_o.t - m_reach
            || z0 > m_o.z + m_reach || z1 < m_o.z - m_reach;
    }

    TrainSystem::Local         m_o;
    bool                       m_axial, m_rigid;
    double                     m_reach, m_sin = 0, m_cos = 1, m_narrow = 1;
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
        for (world::TrainDoor d : car.doors) {
            if (p.turned) {
                d.x = -d.x;
                d.y = -d.y;
            }
            d.x += p.x;
            body.doors.push_back(d);
        }
        for (const std::array<float, 3>& b : car.buttons)
            body.inside.push_back({p.x + (p.turned ? -b[0] : b[0]), p.turned ? -b[1] : b[1], b[2]});
    }
    if (shape.gate >= 0)
        for (const std::array<float, 3>& b : shape.cars[static_cast<size_t>(shape.gate)].buttons)
            body.landing.push_back({b[0], b[1], b[2]});     // gate-local: buttons() places it
    body.shape = std::move(shape);
    m_bodies.push_back(std::move(body));
}

bool TrainSystem::create(const world::Manifest& m, world::TrainShape train, std::optional<world::TrainShape> elevator,
                         std::optional<world::TrainShape> tram, const TrainService& sv)
{
    m_service = sv;
    m_radius  = m.radius;
    m_period  = 0;
    m_bodies.clear();
    m_tracks.clear();
    m_trains.clear();
    m_trips.clear();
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
        int local = 0;
        for (const world::MaglevTrack& on : strip.line->tracks) {
            const bool express = on.service == world::TrackService::Express;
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

    // The scaffolds: an elevator up each mast and a tram along each arm, which go when called. The
    // elevator's car is turned so its doors face along the axis, toward the station at the foot and
    // toward the arm at the top; the tram's open both ways.
    const size_t elevators = m_bodies.size();
    if (elevator) add_body(std::move(*elevator));
    const size_t trams = m_bodies.size();
    if (tram) add_body(std::move(*tram));
    auto on_call = [&](Track t, const TrainService::OnCall& how, double from, double to, uint8_t sides0, uint8_t sides1) {
        t.rigid = t.on_call = true;
        t.door_time = how.door_time;
        t.hold      = how.hold;
        t.stops     = {{from, sides0}, {to, sides1}};
        for (int k = 0; k < 2; ++k) {
            Leg l;
            l.from = k;
            l.to   = 1 - k;
            l.way  = (k ? from - to : to - from) > 0 ? 1.0 : -1.0;
            l.run  = TrainRun(std::fabs(to - from), how.speed, 0.0, how.accel, how.jerk);
            t.legs.push_back(l);
        }
        t.first = static_cast<int>(m_trains.size());
        t.count = 1;
        m_trains.push_back({static_cast<int>(m_tracks.size()), 0.0});
        m_tracks.push_back(std::move(t));
    };
    for (const world::Mast& mast : m.masts) {
        // Left of the elevator's length (+x) is +y: toward the arm if that runs to +y.
        const uint8_t arm_side = mast.outward > 0 ? 1 : 2, station_side = mast.outward > 0 ? 2 : 1;
        for (size_t k = 0; elevator && k < mast.elevators.size(); ++k) {
            const world::Mast::Elevator& e = mast.elevators[k];
            Track t;
            t.body     = elevators;
            t.service  = Service::Elevator;
            t.vertical = true;
            t.anchor   = mast.x;
            t.across   = e.across;
            t.y        = e.y;
            on_call(std::move(t), sv.elevator, e.z0, e.z1, station_side, arm_side);
        }
        for (size_t k = 0; tram && k < mast.trams.size(); ++k) {
            const world::Mast::Tram& r = mast.trams[k];
            Track t;
            t.body    = trams;
            t.service = Service::Tram;
            t.axial   = true;
            t.anchor  = mast.x;
            t.across  = r.across;
            t.z       = r.z;
            on_call(std::move(t), sv.tram, r.y0, r.y1, 3, 3);
        }
    }
    m_trips.assign(m_trains.size(), {});
    reset_calls();
    return !m_trains.empty();
}

TrainState TrainSystem::place(const Track& tk, double along) const
{
    TrainState s;
    s.service  = tk.service;
    s.axial    = tk.axial;
    s.vertical = tk.vertical;
    s.radius   = m_radius;
    s.rigid    = tk.rigid;
    if (tk.rigid) {
        s.anchor = tk.anchor;
        s.across = tk.across;
        s.up     = tk.vertical ? along : tk.z;
        s.y      = tk.vertical ? tk.y : along;
        world::from_rigid(m_radius, tk.anchor, {s.across, s.up}, s.x, s.alt);
        return s;
    }
    s.alt = tk.z;
    (tk.axial ? s.y : s.x) = tk.axial ? along : world::wrap_x(along);
    (tk.axial ? s.x : s.y) = tk.across;
    return s;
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
    if (tk.on_call) return on_call_state(train, tk, time);
    double u = std::fmod(time + tr.phase, tk.cycle);
    if (u < 0) u += tk.cycle;
    size_t k = tk.legs.size() - 1;
    while (k > 0 && u < tk.legs[k].t0) --k;
    const Leg&   leg  = tk.legs[k];
    const Stop&  from = tk.stops[static_cast<size_t>(leg.from)];
    const double w    = u - leg.t0;

    const TrainRun::At p = leg.run.at(w - tk.dwell);
    TrainState s = place(tk, from.at + leg.way * p.s * tk.scale);
    s.heading = leg.way > 0 ? 1 : -1;
    if (w < tk.dwell) {
        s.stopped = true;
        s.stop    = leg.from;
        s.left    = tk.dwell - w;
        open_doors(s, from, w - m_service.door_wait, tk.dwell - m_service.door_wait - w, tk.door_time);
    } else {
        s.v    = leg.way * p.v;
        s.a    = leg.way * p.a;
        s.stop = leg.to;
        s.left = tk.dwell + leg.run.time() - w;
    }
    return s;
}

TrainState TrainSystem::on_call_state(int train, const Track& tk, double time) const
{
    // The last trip begun by now, or failing that the first there is: before it, it stood where that
    // one starts.
    const std::vector<Call>& trips = m_trips[static_cast<size_t>(train)];
    size_t k = trips.size() - 1;
    while (k > 0 && trips[k].t0 > time) --k;
    const Call&  c     = trips[k];
    const double w     = time - c.t0;
    const double leave = tk.door_time + m_service.door_wait;
    const Leg&   leg   = tk.legs[c.from == 0 ? 0 : 1];
    const double run   = c.from == c.to ? 0.0 : leg.run.time();

    auto standing = [&](int at, double opening, double closing, double left) {
        TrainState s = place(tk, tk.stops[static_cast<size_t>(at)].at);
        s.stopped = true;
        s.stop    = at;
        s.left    = left;
        s.heading = at == 0 ? 1 : -1;
        open_doors(s, tk.stops[static_cast<size_t>(at)], opening, closing, tk.door_time);
        return s;
    };
    constexpr double k_open = 1e9;
    if (c.from == c.to || w < 0) return standing(c.from, k_open, k_open, -1.0);
    if (w < leave) return standing(c.from, k_open, tk.door_time - w, leave - w);
    if (w >= leave + run) return standing(c.to, w - leave - run - m_service.door_wait, k_open, -1.0);
    const TrainRun::At p = leg.run.at(w - leave);
    TrainState s = place(tk, tk.stops[static_cast<size_t>(c.from)].at + leg.way * p.s);
    s.heading = leg.way > 0 ? 1 : -1;
    s.v       = leg.way * p.v;
    s.a       = leg.way * p.a;
    s.stop    = c.to;
    s.left    = leave + run - w;
    return s;
}

std::optional<Call> TrainSystem::call(int train, int stop, double now) const
{
    const Track& tk = track(train);
    if (!tk.on_call || stop < 0 || stop >= static_cast<int>(tk.stops.size())) return std::nullopt;
    const Call& last = last_call(train);
    if (last.to == stop) return std::nullopt;            // there, or on its way
    Call c;
    c.train = train;
    c.from  = last.to;
    c.to    = static_cast<uint8_t>(stop);
    c.t0    = std::max(now + m_service.call_lead, last.free);
    c.free  = c.t0 + 2 * (tk.door_time + m_service.door_wait) + tk.legs[c.from == 0 ? 0 : 1].run.time() + tk.hold;
    return c;
}

bool TrainSystem::apply(const Call& c)
{
    if (c.train < 0 || c.train >= static_cast<int>(m_trains.size()) || !track(c.train).on_call) return false;
    std::vector<Call>& trips = m_trips[static_cast<size_t>(c.train)];
    const Call& last = trips.back();
    if (c.from != last.to || c.to == c.from || c.to >= track(c.train).stops.size() || c.t0 < last.free - 1e-6
        || !(c.free > c.t0))
        return false;
    trips.push_back(c);
    // A few are kept, for a clock that slews back a little.
    if (trips.size() > 8) trips.erase(trips.begin());
    return true;
}

bool TrainSystem::set_base(const Call& c)
{
    if (c.train < 0 || c.train >= static_cast<int>(m_trains.size()) || !track(c.train).on_call) return false;
    const size_t n = track(c.train).stops.size();
    if (c.from >= n || c.to >= n || !(c.free >= c.t0)) return false;
    m_trips[static_cast<size_t>(c.train)].assign(1, c);
    return true;
}

void TrainSystem::reset_calls()
{
    for (size_t k = 0; k < m_trains.size(); ++k) {
        Call c;
        c.train = static_cast<int>(k);
        c.t0 = c.free = -1e30;
        m_trips[k].assign(1, c);
    }
}

void TrainSystem::buttons(double time, std::vector<Button>& out) const
{
    out.clear();
    for (const Track& tk : m_tracks) {
        if (!tk.on_call) continue;
        const Body& body = m_bodies[tk.body];
        Button b;
        b.train = tk.first;
        for (size_t k = 0; k < tk.stops.size(); ++k) {
            const TrainState at = place(tk, tk.stops[k].at);
            b.stop = static_cast<int>(k);
            for (int side = 0; side < 2; ++side) {
                if (!(tk.stops[k].sides >> side & 1)) continue;
                for (const Local& p : body.landing) {
                    const double at_s = body.shape.gate_at;
                    to_map(at, side ? Local{at_s - p.s, -p.t, p.z} : Local{at_s + p.s, p.t, p.z}, b.x, b.y, b.alt);
                    out.push_back(b);
                }
            }
        }
        const TrainState now = state(tk.first, time);
        b.stop = -1;
        for (const Local& p : body.inside) {
            to_map(now, p, b.x, b.y, b.alt);
            out.push_back(b);
        }
    }
}

std::optional<Call> TrainSystem::press(const Button& b, double now) const
{
    if (b.stop >= 0) return call(b.train, b.stop, now);
    const TrainState s = state(b.train, now);
    if (!s.stopped || s.left >= 0 || now < last_call(b.train).t0) return std::nullopt;     // going, or about to
    return call(b.train, s.stop == 0 ? 1 : 0, now);
}

int TrainSystem::aimed(const std::vector<Button>& list, double radius, double x, double y, double alt,
                       const double dir[3], double reach)
{
    int    best   = -1;
    double best_d = reach;
    for (size_t k = 0; k < list.size(); ++k) {
        const Button& b = list[k];
        if (std::fabs(b.y - y) > reach || std::fabs(b.alt - alt) > reach
            || std::fabs(world::wrap_dx(b.x - x)) * (radius - alt) / radius > reach)
            continue;
        // True metres from the eyes, beside the axis too: around, along the axis, up.
        const world::RigidPoint p = world::to_rigid(radius, x, b.x, b.alt);
        const double dx = p.x, dy = b.y - y, dz = p.z - alt;
        const double along = dx * dir[0] + dy * dir[1] + dz * dir[2];
        const double off2  = dx * dx + dy * dy + dz * dz - along * along;
        // A button is a hand's breadth across; the cone is a little wider, the more so the farther.
        const double room = 0.12 + 0.08 * along;
        if (along > 0.1 && along < best_d && off2 < room * room) {
            best   = static_cast<int>(k);
            best_d = along;
        }
    }
    return best;
}

TrainState TrainSystem::at_gate(int train, size_t gate, double time) const
{
    const Track& tk = track(train);
    TrainState   s  = place(tk, tk.stops[gate].at);
    s.stopped = true;
    s.stop    = static_cast<int>(gate);
    if (const TrainState now = state(train, time); now.stopped && now.stop == s.stop)
        for (int side = 0; side < 2; ++side) s.open[side] = now.open[side];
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
    clock += dt;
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
    double dx = world::wrap_dx(x - s.x), dz = alt - s.alt;
    if (s.rigid) {
        const world::RigidPoint p = world::to_rigid(s.radius, s.anchor, x, alt);
        dx = p.x - s.across;
        dz = p.z - s.up;
    }
    const double dy = y - s.y;
    return s.axial ? Local{dy, -dx, dz} : Local{dx, dy, dz};
}

void TrainSystem::to_map(const TrainState& s, const Local& p, double& x, double& y, double& alt)
{
    const double dx = s.axial ? -p.t : p.s;
    y = s.y + (s.axial ? p.s : p.t);
    if (s.rigid) {
        world::from_rigid(s.radius, s.anchor, {s.across + dx, s.up + p.z}, x, alt);
        return;
    }
    x   = world::wrap_x(s.x + dx);
    alt = s.alt + p.z;
}

// -- Bodies -----------------------------------------------------------------------------

void TrainSystem::gather(int train, const TrainState& s, bool aboard, double x, double y, double alt, float reach,
                         std::vector<physics::Tri>& out) const
{
    const Body&  body = m_bodies[kind(train)];
    const Gather to(s, x, y, alt, reach, out);
    for (const std::array<float, 6>& b : body.boxes) to.box(b);
    if (!aboard && body.shape.gate >= 0 && s.stopped) return;
    for (const world::TrainDoor& d : body.doors)
        if (s.open[d.y > 0 ? 0 : 1] <= 0.5f) to.shut(d);       // shut until it is half open
}

void TrainSystem::gather_gates(double time, bool aboard, double x, double y, double alt, float reach,
                               std::vector<physics::Tri>& out) const
{
    for (const Track& tk : m_tracks) {
        const world::TrainShape& shape = m_bodies[tk.body].shape;
        if (!tk.rigid || shape.gate < 0) continue;
        if (std::fabs(world::to_rigid(m_radius, tk.anchor, x, alt).x - tk.across) > 2 * shape.half_width + reach) continue;
        const world::TrainCar& gate = shape.cars[static_cast<size_t>(shape.gate)];
        for (size_t k = 0; k < tk.stops.size(); ++k) {
            const Local p = to_local(place(tk, tk.stops[k].at), x, y, alt);
            if (std::fabs(p.s - shape.gate_at) > 0.5 * gate.length + reach || p.z > shape.roof + reach + 1.0
                || p.z + k_body_height < shape.underside - reach)
                continue;
            const TrainState s = at_gate(tk.first, k, time);
            const Gather     to(s, x, y, alt, reach, out);
            for (int side = 0; side < 2; ++side) {
                if (!(tk.stops[k].sides >> side & 1)) continue;
                const float at_s = shape.gate_at;
                for (std::array<float, 6> b : gate.boxes)
                    to.box(side ? std::array<float, 6>{at_s - b[3], -b[4], b[2], at_s - b[0], -b[1], b[5]}
                                : std::array<float, 6>{at_s + b[0], b[1], b[2], at_s + b[3], b[4], b[5]});
                if (aboard || s.open[side] > 0.5f) continue;
                for (world::TrainDoor d : gate.doors) {
                    if (side) {
                        d.x = -d.x;
                        d.y = -d.y;
                    }
                    d.x += at_s;
                    to.shut(d);
                }
            }
        }
    }
}

void TrainSystem::near(double x, double y, double alt, double time, double reach, std::vector<int>& out) const
{
    out.clear();
    for (const Track& t : m_tracks) {
        const world::TrainShape& shape = m_bodies[t.body].shape;
        double across = t.axial ? world::wrap_dx(x - t.across) : y - t.across, dz = alt - t.z;
        if (t.rigid) {
            const world::RigidPoint p = world::to_rigid(m_radius, t.anchor, x, alt);
            across = p.x - t.across;
            dz     = p.z - t.z;
        }
        if (std::fabs(across) > shape.half_width + reach) continue;
        if (t.vertical ? std::fabs(y - t.y) > 0.5 * shape.length + reach
                       : dz > shape.roof + reach || dz + k_body_height < shape.underside - reach)
            continue;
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
