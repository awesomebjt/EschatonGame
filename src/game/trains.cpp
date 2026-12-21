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

} // namespace

// -- A run ------------------------------------------------------------------------

TrainRun::TrainRun(double distance, double max_speed, const TrainService& sv)
    : m_distance(distance), m_accel(sv.accel), m_jerk(sv.jerk)
{
    // Speeding up takes v/a + a/j and covers half that times v, twice over with braking, which
    // leaves `coast` seconds at v when v²/a + (a/j + coast) v = distance.
    const double b = m_accel / m_jerk + sv.coast;
    m_speed = std::min(max_speed, 0.5 * m_accel * (std::sqrt(b * b + 4.0 * distance / m_accel) - b));
    // Too slow to reach full acceleration: it only builds up and dies away again.
    if (m_speed < m_accel * m_accel / m_jerk) m_accel = std::sqrt(m_speed * m_jerk);
    m_ease  = m_accel / m_jerk;
    m_ramp  = m_speed / m_accel + m_ease;
    m_coast = std::max(0.0, distance / m_speed - m_ramp);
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

void TrainSystem::add_track(Track t, const std::vector<double>& stops, bool loop, double way, double max_speed,
                            double phase, int trains)
{
    const int n = static_cast<int>(stops.size());
    t.stops = stops.size();
    auto leg = [&](int from, int to, double dir) {
        double d = dir * (stops[static_cast<size_t>(to)] - stops[static_cast<size_t>(from)]);
        if (d <= 0) d += world::kMapW;          // on round the cylinder
        Leg l;
        l.at   = stops[static_cast<size_t>(from)];
        l.way  = dir;
        l.t0   = t.cycle;
        l.from = from;
        l.to   = to;
        l.run  = TrainRun(d / t.scale, max_speed, m_service);
        t.cycle += m_service.dwell + l.run.time();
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
    t.first = static_cast<int>(m_trains.size());
    t.count = trains;
    for (int k = 0; k < trains; ++k)
        m_trains.push_back({static_cast<int>(m_tracks.size()), t.cycle * (phase + static_cast<double>(k) / trains)});
    m_tracks.push_back(std::move(t));
}

bool TrainSystem::create(const world::Manifest& m, world::TrainShape shape, const TrainService& service)
{
    m_shape   = std::move(shape);
    m_service = service;
    m_tracks.clear();
    m_trains.clear();
    m_boxes.clear();
    m_doors.clear();
    for (const world::TrainPlace& p : m_shape.train) {
        const world::TrainCar& car = m_shape.cars[static_cast<size_t>(p.car)];
        for (std::array<float, 6> b : car.boxes) {
            if (p.turned) b = {-b[3], -b[4], b[2], -b[0], -b[1], b[5]};
            b[0] += p.x;
            b[3] += p.x;
            m_boxes.push_back(b);
        }
        for (world::TrainDoor d : car.doors) {
            if (p.turned) {
                d.x = -d.x;
                d.y = -d.y;
            }
            d.x += p.x;
            m_doors.push_back(d);
        }
    }

    // Along the strips: a track either side of the line, one train each, half a cycle apart.
    int line = 0;
    for (const world::MaglevLine& l : m.lines) {
        if (!l.axial) continue;
        std::vector<double> stops;
        for (const world::StationPlot& s : m.stations)
            if (std::fabs(world::wrap_dx(s.x - l.x0)) < 1.0 && s.y > l.y0 && s.y < l.y1) stops.push_back(s.y);
        std::sort(stops.begin(), stops.end());
        if (stops.size() < 2) continue;
        for (int side = 0; side < 2; ++side) {
            Track t;
            t.axial  = true;
            t.across = world::wrap_x(l.x0 + (side ? 1 : -1) * m_shape.track);
            t.z      = l.z;
            t.outer  = side;                    // left of +y is −x
            add_track(t, stops, false, 1.0, 1e9, 0.5 * side + 0.09 * line, 1);
        }
        ++line;
    }

    // Round the cylinder: lines at one y that together close the circle.
    struct Ring { double length = 0, z = 0; };
    std::map<long long, Ring> rings;            // by y, in millimetres
    for (const world::MaglevLine& l : m.lines) {
        if (l.axial) continue;
        Ring& r = rings[std::llround(l.y0 * 1000)];
        r.length += l.x1 - l.x0;
        r.z = l.z;
    }
    line = 0;
    for (const auto& [key, ring] : rings) {
        const double y = static_cast<double>(key) / 1000;
        std::vector<double> stops;
        for (const world::StationPlot& s : m.stations)
            if (std::fabs(s.y - y) < 1.0) stops.push_back(world::wrap_x(s.x));
        std::sort(stops.begin(), stops.end());
        if (stops.size() < 2 || std::fabs(ring.length - m.map_w) > 1.0) continue;

        const double r = m.radius - ring.z, omega = physics::RotatingFrame::for_radius(m.radius).omega;
        const double g = omega * omega * m.radius;
        const double fast_with    = std::sqrt(service.weight_max * g * r) - omega * r;
        const double fast_against = omega * r - std::sqrt(service.weight_min * g * r);
        for (int side = 0; side < 2; ++side) {
            // Keeping right: spinward (+x) on the track at −y.
            const double way = side ? -1.0 : 1.0;
            Track t;
            t.across = y + (side ? 1 : -1) * m_shape.track;
            t.z      = ring.z;
            t.scale  = m.radius / r;
            t.outer  = side ? 0 : 1;
            // Lines and directions out of step, so that stations aren't all busy at once.
            add_track(t, stops, true, way, way > 0 ? fast_with : fast_against, 0.031 * line + 0.057 * side,
                      service.per_loop);
        }
        ++line;
    }
    return !m_trains.empty();
}

TrainState TrainSystem::state(int train, double time) const
{
    const Train& tr = m_trains[static_cast<size_t>(train)];
    const Track& tk = m_tracks[static_cast<size_t>(tr.track)];
    double u = std::fmod(time + tr.phase, tk.cycle);
    if (u < 0) u += tk.cycle;
    size_t k = tk.legs.size() - 1;
    while (k > 0 && u < tk.legs[k].t0) --k;
    const Leg&   leg = tk.legs[k];
    const double w   = u - leg.t0, dwell = m_service.dwell;

    TrainState s;
    s.axial   = tk.axial;
    s.alt     = tk.z;
    s.heading = leg.way > 0 ? 1 : -1;
    double along = leg.at;
    if (w < dwell) {
        s.stopped = true;
        s.stop    = leg.from;
        s.left    = dwell - w;
        const double opening = (w - m_service.door_wait) / m_service.door_time;
        const double closing = (dwell - m_service.door_wait - w) / m_service.door_time;
        s.open[tk.outer] = static_cast<float>(smooth(std::min(opening, closing)));
    } else {
        const TrainRun::At p = leg.run.at(w - dwell);
        along += leg.way * p.s * tk.scale;
        s.v    = leg.way * p.v;
        s.a    = leg.way * p.a;
        s.stop = leg.to;
        s.left = dwell + leg.run.time() - w;
    }
    (tk.axial ? s.y : s.x) = tk.axial ? along : world::wrap_x(along);
    (tk.axial ? s.x : s.y) = tk.across;
    return s;
}

const TrainRun& TrainSystem::run(int train) const
{
    const Track& tk = m_tracks[static_cast<size_t>(m_trains[static_cast<size_t>(train)].track)];
    return std::max_element(tk.legs.begin(), tk.legs.end(), [](const Leg& a, const Leg& b) {
        return a.run.speed() < b.run.speed();
    })->run;
}

size_t TrainSystem::stops(int train) const
{
    return m_tracks[static_cast<size_t>(m_trains[static_cast<size_t>(train)].track)].stops;
}

double TrainSystem::cycle(int train) const
{
    return m_tracks[static_cast<size_t>(m_trains[static_cast<size_t>(train)].track)].cycle;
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

void TrainSystem::rider_to_map(int train, double& x, double& y) const
{
    const TrainState s = state(train, clock);
    x = world::wrap_x(s.x + x);
    y = s.y + y;
}

TrainSystem::Local TrainSystem::to_local(const TrainState& s, double x, double y, double alt)
{
    const double dx = world::wrap_dx(x - s.x), dy = y - s.y;
    return s.axial ? Local{dy, -dx, alt - s.alt} : Local{dx, dy, alt - s.alt};
}

void TrainSystem::to_map(const TrainState& s, const Local& p, double& x, double& y, double& alt)
{
    x   = world::wrap_x(s.x + (s.axial ? -p.t : p.s));
    y   = s.y + (s.axial ? p.s : p.t);
    alt = s.alt + p.z;
}

// -- Bodies -----------------------------------------------------------------------------

void TrainSystem::gather(const TrainState& s, double x, double y, double alt, float reach,
                         std::vector<physics::Tri>& out) const
{
    const Local o = to_local(s, x, y, alt);
    // A train-local point relative to the body, in map axes.
    auto put = [&](double ps, double pt, double pz, float q[3]) {
        const float a = static_cast<float>(ps - o.s), b = static_cast<float>(pt - o.t);
        q[0] = s.axial ? -b : a;
        q[1] = s.axial ? a : b;
        q[2] = static_cast<float>(pz - o.z);
    };
    auto far = [&](double s0, double t0, double z0, double s1, double t1, double z1) {
        return s0 > o.s + reach || s1 < o.s - reach || t0 > o.t + reach || t1 < o.t - reach || z0 > o.z + reach
            || z1 < o.z - reach;
    };
    auto add_box = [&](const std::array<float, 6>& b) {
        if (far(b[0], b[1], b[2], b[3], b[4], b[5])) return;
        // Corner k has x from bit 0, y from bit 1, z from bit 2.
        static constexpr int k_faces[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4},
                                              {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
        for (const auto& f : k_faces) {
            float q[4][3];
            for (int k = 0; k < 4; ++k) put(b[f[k] & 1 ? 3 : 0], b[f[k] & 2 ? 4 : 1], b[f[k] & 4 ? 5 : 2], q[k]);
            append_quad(q, out);
        }
    };
    for (const std::array<float, 6>& b : m_boxes) add_box(b);
    for (const world::TrainDoor& d : m_doors) {
        if (s.open[d.y > 0 ? 0 : 1] > 0.5f) {
            for (const std::array<float, 4>& t : m_shape.steps)
                add_box({d.x - d.half, d.y > 0 ? t[0] : -t[1], t[2], d.x + d.half, d.y > 0 ? t[1] : -t[0], t[3]});
            continue;
        }
        // Shut until it is half open. A plane in the middle of the wall, so a body caught in the
        // doorway is put out on the side most of it is on.
        const double s0 = d.x - d.half - 0.03, s1 = d.x + d.half + 0.03;
        if (far(s0, d.y, d.z0, s1, d.y, d.z1)) continue;
        float q[4][3];
        put(s0, d.y, d.z0, q[0]);
        put(s1, d.y, d.z0, q[1]);
        put(s1, d.y, d.z1, q[2]);
        put(s0, d.y, d.z1, q[3]);
        append_quad(q, out);
    }
}

void TrainSystem::near(double x, double y, double alt, double time, double reach, std::vector<int>& out) const
{
    out.clear();
    for (const Track& t : m_tracks) {
        const double across = t.axial ? world::wrap_dx(x - t.across) : y - t.across;
        if (std::fabs(across) > m_shape.half_width + reach || alt > t.z + m_shape.roof + reach
            || alt + k_body_height < t.z + m_shape.underside - reach)
            continue;
        for (int k = t.first; k < t.first + t.count; ++k) {
            const Local p = to_local(state(k, time), x, y, alt);
            if (std::fabs(p.s) < 0.5 * m_shape.length + reach) out.push_back(k);
        }
    }
}

bool TrainSystem::holds(const Local& p, double slack) const
{
    // Through a door the feet leave with the body's middle past the skin; over the roof it takes
    // a jump higher than anyone's to be off it.
    return std::fabs(p.s) < 0.5 * m_shape.length + slack && std::fabs(p.t) < m_shape.half_width + slack
        && p.z > m_shape.floor - 0.3 && p.z < m_shape.roof + 0.6 + 6.0 * slack;
}

TrainSystem::Local TrainSystem::aisle() const
{
    // The middle of a car, clear of its doors' draughts.
    const world::TrainPlace& p = m_shape.train[m_shape.train.size() / 2];
    return {p.x, 0.0, m_shape.floor + 0.02};
}

} // namespace game
