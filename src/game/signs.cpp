#include "game/signs.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

#include "world/wrap.h"

namespace game {

namespace {

constexpr double k_pi = std::numbers::pi;

constexpr SignColor k_ground{0.012f, 0.014f, 0.020f};
constexpr SignColor k_band{0.045f, 0.052f, 0.070f};     // every other row
constexpr SignColor k_white{0.95f, 0.95f, 0.92f};
constexpr SignColor k_grey{0.46f, 0.49f, 0.54f};
constexpr SignColor k_amber{1.00f, 0.66f, 0.10f};       // coming
constexpr SignColor k_green{0.30f, 0.92f, 0.42f};       // here
constexpr SignColor k_red{1.00f, 0.30f, 0.20f};         // here, its door shut
constexpr SignColor k_loop{0.05f, 0.52f, 0.50f};
constexpr SignColor k_local{0.14f, 0.46f, 0.20f};
constexpr SignColor k_express{0.66f, 0.12f, 0.12f};
constexpr SignColor k_air{0.30f, 0.34f, 0.40f};

// How far off a sign is still written, in its heights: there a row is down to two or three pixels.
constexpr double k_far = 85.0;

SignColor lit(SignColor c, float k) { return {std::min(1.0f, c[0] * k), std::min(1.0f, c[1] * k), std::min(1.0f, c[2] * k)}; }

std::string letter(int zone) { return std::string(1, static_cast<char>('A' + zone)); }

const char* status(const SignLine& l) { return l.here ? l.shut ? "DOORS SHUT" : "DEPARTS" : "ARRIVES"; }
SignColor   status_color(const SignLine& l) { return l.here ? l.shut ? k_red : k_green : k_amber; }

} // namespace

std::string SignSystem::clock_text(double seconds)
{
    const int s = std::max(0, static_cast<int>(std::ceil(seconds - 1e-6)));
    char buf[24];
    std::snprintf(buf, sizeof buf, "%d:%02d", s / 60, s % 60);
    return buf;
}

// -- Where they are -------------------------------------------------------------------

int SignSystem::station_at(double x, double y, double within) const
{
    for (size_t k = 0; k < m_stations.size(); ++k)
        if (std::hypot(world::wrap_dx(x - m_stations[k].x), y - m_stations[k].y) < within) return static_cast<int>(k);
    return -1;
}

int SignSystem::zone_at(double x) const
{
    int    zone = 0;
    double best = 1e18;
    for (const Station& s : m_stations)
        if (const double d = std::fabs(world::wrap_dx(x - s.x)); d < best) best = d, zone = s.zone;
    return zone;
}

std::string SignSystem::station_name(int station) const
{
    const Station& s = m_stations[static_cast<size_t>(station)];
    return letter(s.zone) + std::to_string(s.index + 1);
}

void SignSystem::create(const world::Manifest& m, const std::vector<std::vector<world::BridgeInstance>>& platforms,
                        const world::HubInterior* interior, const TrainSystem& trains, const CraftSystem& craft,
                        const HubSystem& hubs)
{
    m_signs.clear();
    m_stations.clear();
    m_trains = &trains;
    m_craft  = &craft;
    m_hubs   = &hubs;
    m_radius = m.radius;

    for (const world::StationPlot& p : m.stations) {
        Station s{world::wrap_x(p.x), p.y, p.zone, p.index, true, -1};
        for (const world::StationPlot& q : m.stations) s.last = s.last && !(q.zone == p.zone && q.index > p.index);
        for (size_t k = 0; k < craft.pads().size() && craft.enabled(); ++k)
            if (std::hypot(world::wrap_dx(craft.pads()[k].x - p.x), craft.pads()[k].y - p.y) < 150.0) s.pad = static_cast<int>(k);
        m_stations.push_back(s);
    }

    // The stations': the boards are modules of theirs, and what is written on each goes by where it is.
    const std::vector<TrainSystem::Halt>& halts = trains.halts();
    if (m.platforms && !halts.empty()) {
        for (size_t type = 0; type < m.platforms->types.size() && type < platforms.size(); ++type) {
            const world::BridgeType& t = m.platforms->types[type];
            for (const world::BridgeInstance& b : platforms[type]) {
                if (t.screens.empty()) break;
                const double x = (b.col + 0.5) * m.chunk_x + b.x, y = (b.row + 0.5) * m.chunk_y + b.y;
                const double c = std::cos(b.rot), sn = std::sin(b.rot);
                const int    station = station_at(x, y, 150.0);
                if (station < 0) continue;
                const Station& at = m_stations[static_cast<size_t>(station)];
                for (const world::Screen& q : t.screens) {
                    Sign s;
                    s.kind  = t.name == "sign_hang" || t.name == "sign_isle" ? Kind::Platform : Kind::Station;
                    s.where = Where::Map;
                    s.x     = world::wrap_x(x + c * q.x - sn * q.y);
                    s.y     = y + sn * q.x + c * q.y;
                    s.z     = b.z + q.z;
                    const double a = b.rot + q.facing * k_pi / 180.0;
                    s.n[0] = std::cos(a);
                    s.n[1] = std::sin(a);
                    s.width  = q.width;
                    s.height = q.height;
                    s.index  = station;
                    for (size_t h = 0; h < halts.size(); ++h) {
                        const TrainSystem::Halt& halt = halts[h];
                        const double dx = std::fabs(world::wrap_dx(halt.x - x)), dy = std::fabs(halt.y - y);
                        if (s.kind == Kind::Station) {
                            // Along the line it is the station's; across it, one of its tracks.
                            if (std::hypot(world::wrap_dx(halt.x - at.x), halt.y - at.y) < 20.0 && !halt.turns) s.halts.push_back(h);
                            continue;
                        }
                        // A platform's own tracks are within 5 m of its middle, on its level.
                        if (s.z < halt.alt || s.z > halt.alt + 4.5) continue;
                        if (halt.axial ? dx < 5.5 && std::fabs(halt.y - at.y) < 1.0
                                       : dy < 5.5 && std::fabs(world::wrap_dx(halt.x - at.x)) < 1.0)
                            s.halts.push_back(h);
                    }
                    // The lines round first, then the locals north and south, the express last.
                    std::stable_sort(s.halts.begin(), s.halts.end(), [&](size_t p, size_t r) {
                        const auto key = [&](const TrainSystem::Halt& v) { return static_cast<int>(v.service) * 2 + (v.way < 0); };
                        return key(halts[p]) < key(halts[r]);
                    });
                    m_signs.push_back(std::move(s));
                }
            }
        }
    }

    if (!craft.enabled() || !m.hubs) return;
    m_drum      = craft.hub();
    m_frames[0] = craft.frame();
    for (const world::HubEnd& e : m.hubs->ends)
        if (e.inward != m_frames[0].inward) m_frames[1] = {m.radius, e.apex_y, e.inward};

    // The hub's: on its furniture, and on the bays' decks.
    if (interior && m_drum < static_cast<int>(interior->ends.size())) {
        const double sector = interior->wrap / craft.bays();
        for (const world::HubPlaced& p : interior->ends[static_cast<size_t>(m_drum)].props) {
            const world::HubProp& prop = interior->props[static_cast<size_t>(p.prop)];
            const double c = std::cos(p.heading), sn = std::sin(p.heading);
            for (size_t k = 0; k < prop.screens.size(); ++k) {
                const world::Screen& q = prop.screens[k];
                Sign s;
                s.kind  = prop.name == "door_sign" || prop.name == "gate_sign" ? k ? Kind::Number : Kind::Door : Kind::Departures;
                s.where = Where::Drum;
                s.x     = p.x + c * q.x - sn * q.y;
                s.y     = p.y + sn * q.x + c * q.y;
                s.z     = q.z;
                const double a = p.heading + q.facing * k_pi / 180.0;
                s.n[0] = std::cos(a);
                s.n[1] = std::sin(a);
                s.width  = q.width;
                s.height = q.height;
                s.index  = static_cast<int>(std::lround(p.x / sector)) % craft.bays();
                m_signs.push_back(std::move(s));
            }
        }
        // Either side of each trap door, to be read from the gates: up is away from them, along the axis.
        const world::HubHangar& g = m.hubs->hangar;
        const double way = m_frames[0].inward;
        for (int k = 0; k < craft.bays(); ++k)
            for (const double side : {-1.0, 1.0}) {
                Sign s;
                s.kind  = Kind::Floor;
                s.where = Where::Drum;
                s.x     = sector * k + side * (g.trap_half + 2.2);
                s.y     = way * (g.gate_z + 4.0);
                s.z     = 0.07;         // clear of the deck's facets
                s.n[2]  = 1;
                s.u[1]  = way;
                s.u[2]  = 0;
                s.width = s.height = 3.0f;
                s.index = k;
                m_signs.push_back(s);
            }
    }

    // The gallery's: over the doorways, facing in along the axis.
    const world::HubWorks& w = craft.works();
    for (int k = 0; k < craft.berths() && w.berth_sign[1] > w.berth_sign[0]; ++k) {
        const double a = w.berth_at[static_cast<size_t>(k)] * k_pi / 180.0, r = 0.5 * (w.berth_sign[0] + w.berth_sign[1]);
        Sign s;
        s.kind  = Kind::Berth;
        s.where = Where::South;
        s.x     = r * std::cos(a);
        s.y     = r * std::sin(a);
        s.z     = w.berth_sign[3];
        s.n[2]  = -1;
        s.u[0]  = -std::cos(a);
        s.u[1]  = -std::sin(a);
        s.u[2]  = 0;
        s.width  = 2 * w.berth_sign[2] - 0.1f;
        s.height = w.berth_sign[1] - w.berth_sign[0] - 0.1f;
        s.index  = k;
        m_signs.push_back(s);
    }
}

// -- What they say --------------------------------------------------------------------

SignColor SignSystem::strip_color(int zone) const
{
    // The craft's liveries, one to a strip and the gallery's after them.
    const auto& c = m_craft->shape().accents;
    return c[static_cast<size_t>(std::clamp(zone, 0, static_cast<int>(c.size()) - 1))];
}

SignLine SignSystem::pad_line(int bay, double t) const
{
    SignLine l;
    l.line = std::to_string(bay + 1);
    const CraftSystem::Visit v = m_craft->at_bay(bay, t);
    if ((l.called = v.craft >= 0)) {
        const int pad = m_craft->pad(v.craft);
        l.to   = pad >= 0 ? "STRIP " + letter(zone_at(m_craft->pads()[static_cast<size_t>(pad)].x)) : "HEAT WORKS";
        l.from = pad >= 0 ? "STATION " + station_name(station_at(m_craft->pads()[static_cast<size_t>(pad)].x,
                                                                m_craft->pads()[static_cast<size_t>(pad)].y, 150.0))
                          : "GALLERY";
        l.rgb  = strip_color(m_craft->livery(v.craft));
        l.here = v.here;
        l.shut = v.here && v.left < 60.0 && m_craft->bay(bay, t).gate < 0.5f;
        l.left = v.left;
        l.next = v.next;
    }
    return l;
}

SignLine SignSystem::aircraft_line(int pad, double t) const
{
    SignLine l;
    l.from = "ROOF PAD";
    l.rgb  = k_air;
    const CraftSystem::Visit v = m_craft->at_pad(pad, t);
    if ((l.called = v.craft >= 0)) {
        const bool shuttle = m_craft->service(v.craft) == CraftService::Shuttle;
        l.line = shuttle ? "SHUTTLE" : "AIRCRAFT";
        l.to   = shuttle ? "HEAT WORKS" : "NORTH HUB, PAD " + std::to_string(m_craft->bay_of(v.craft) + 1);
        l.here = v.here;
        l.shut = v.here && m_craft->pose(v.craft, t).door < 0.5f && v.left < 0.5 * m_craft->leg(v.craft, CraftPhase::Pad);
        l.left = v.left;
        l.next = v.next;
    }
    return l;
}

SignLine SignSystem::berth_line(int berth, double t) const
{
    SignLine l;
    l.line = std::to_string(berth + 1);
    const CraftSystem::Visit v = m_craft->at_berth(berth, t);
    if ((l.called = v.craft >= 0)) {
        const int pad = m_craft->pad(v.craft);
        l.to   = pad >= 0 ? "STRIP " + letter(zone_at(m_craft->pads()[static_cast<size_t>(pad)].x)) : "NORTH HUB";
        l.from = pad >= 0 ? "STATION " + station_name(station_at(m_craft->pads()[static_cast<size_t>(pad)].x,
                                                                m_craft->pads()[static_cast<size_t>(pad)].y, 150.0))
                          : "PAD " + std::to_string(m_craft->bay_of(v.craft) + 1);
        l.rgb  = strip_color(pad >= 0 ? zone_at(m_craft->pads()[static_cast<size_t>(pad)].x) : m_craft->livery(v.craft));
        l.here = v.here;
        l.shut = v.here && m_craft->berth_gate(berth, t) < 0.5f && v.left < 0.5 * m_craft->leg(v.craft, CraftPhase::Berth);
        l.left = v.left;
        l.next = v.next;
    }
    return l;
}

SignLine SignSystem::train_line(const TrainSystem::Halt& h, double t) const
{
    SignLine l;
    if (h.axial) {
        const bool express = h.service == Service::Express;
        l.line = express ? "EXPRESS" : "LOCAL";
        l.rgb  = express ? k_express : k_local;
        l.from = "UPPER LEVEL";
        const int end = station_at(h.x, h.to, 20.0);
        l.to = h.turns ? "TURNS BACK HERE"
                       : (h.way > 0 ? "NORTH TO " : "SOUTH TO ") + (end >= 0 ? station_name(end) : std::string("END"));
    } else {
        l.line = "LATERAL";
        l.rgb  = k_loop;
        l.from = "LOWER LEVEL";
        l.to   = "TO STRIP " + letter(zone_at(h.to));
    }
    const TrainSystem::Call c = m_trains->call(h, t);
    l.here = c.here;
    l.left = c.left;
    l.next = c.next;
    return l;
}

std::vector<SignLine> SignSystem::lines(const Sign& s, double t) const
{
    std::vector<SignLine> out;
    switch (s.kind) {
    case Kind::Departures:
        for (int k = 0; k < m_craft->bays(); ++k) out.push_back(pad_line(k, t));
        break;
    case Kind::Door:
    case Kind::Number:
    case Kind::Floor: out.push_back(pad_line(s.index, t)); break;
    case Kind::Berth: out.push_back(berth_line(s.index, t)); break;
    case Kind::Platform:
    case Kind::Station:
        for (const size_t h : s.halts) out.push_back(train_line(m_trains->halts()[h], t));
        if (const int pad = m_stations[static_cast<size_t>(s.index)].pad; s.kind == Kind::Station && pad >= 0)
            out.push_back(aircraft_line(pad, t));
        break;
    }
    return out;
}

// -- How they are laid out ---------------------------------------------------------------

// A title, a line of headings and a row each, `room` of them. The columns' left edges are shares of the width:
// the line (on its colour), where to, where from, the status, and the times, which end at the right.
void SignSystem::table(const Sign& s, const std::vector<SignLine>& rows, const std::string& title, const std::string& corner,
                       const char* const heads[5], const float cols[5], int room, SignFace& out) const
{
    const float w = s.width, h = s.height, x0 = -0.5f * w, m = 0.018f * w;
    const float unit = h / (static_cast<float>(room) + 2.15f);      // the title is 1.4 of a row, the headings 0.75
    float y = 0.5f * h;
    out.texts.push_back({x0 + m, y - 0.72f * unit, 0.62f * unit, 0.70f * w, SignText::Left, k_white, title});
    out.texts.push_back({-x0 - m, y - 0.72f * unit, 0.62f * unit, 0.26f * w, SignText::Right, k_white, corner});
    y -= 1.4f * unit;
    const auto col = [&](int k) { return x0 + cols[k] * w; };
    const auto wide = [&](int k) { return ((k < 4 ? cols[k + 1] : 1.0f) - cols[k]) * w - m; };
    for (int k = 0; k < 4; ++k)
        out.texts.push_back({col(k) + (k ? 0.0f : m), y - 0.36f * unit, 0.30f * unit, wide(k), SignText::Left, k_grey, heads[k]});
    out.texts.push_back({-x0 - m, y - 0.36f * unit, 0.30f * unit, 0, SignText::Right, k_grey, heads[4]});
    y -= 0.75f * unit;
    const float cap = 0.52f * unit;
    for (size_t k = 0; k < rows.size() && k < static_cast<size_t>(room); ++k, y -= unit) {
        const SignLine& l = rows[k];
        const float mid = y - 0.5f * unit;
        if (k % 2 == 0) out.bars.push_back({x0, y - unit, -x0, y, k_band});
        out.bars.push_back({col(0) + 0.5f * m, y - 0.92f * unit, col(1) - m, y - 0.08f * unit, l.rgb});
        out.texts.push_back({0.5f * (col(0) + col(1) - 0.5f * m), mid, cap, wide(0) - 0.6f * m, SignText::Middle, k_white, l.line});
        if (!l.called) {
            out.texts.push_back({col(1), mid, cap, 0, SignText::Left, k_grey, "NO SERVICE"});
            continue;
        }
        const SignColor c = status_color(l);
        out.texts.push_back({col(1), mid, cap, wide(1), SignText::Left, k_white, l.to});
        out.texts.push_back({col(2), mid, 0.8f * cap, wide(2), SignText::Left, k_grey, l.from});
        out.texts.push_back({col(3), mid, cap, wide(3), SignText::Left, c, status(l)});
        // The time against the end of its own column, the one after it against the board's.
        out.texts.push_back({col(4) + 0.5f * wide(4), mid, 1.15f * cap, 0, SignText::Right, c, clock_text(l.left)});
        out.texts.push_back({-x0 - m, mid, 0.8f * cap, 0, SignText::Right, k_grey, clock_text(l.next)});
    }
}

void SignSystem::compose(const Sign& s, double t, SignFace& out) const
{
    const float w = s.width, h = s.height, x0 = -0.5f * w, m = 0.03f * w;
    if (s.kind != Kind::Floor) out.bars.push_back({x0, -0.5f * h, -x0, 0.5f * h, k_ground});
    const std::vector<SignLine> rows = lines(s, t);
    if (rows.empty()) return;
    const SignLine& l = rows.front();

    switch (s.kind) {
    case Kind::Departures: {
        static const char* const heads[] = {"PAD", "TO", "", "STATUS", "TIME   THEN"};
        static const float       cols[]  = {0.0f, 0.115f, 0.37f, 0.555f, 0.745f};
        table(s, rows, "DEPARTURES", "NORTH HUB", heads, cols, static_cast<int>(rows.size()), out);
        break;
    }
    case Kind::Station: {
        static const char* const heads[] = {"LINE", "TO", "FROM", "STATUS", "TIME   THEN"};
        static const float       cols[]  = {0.0f, 0.18f, 0.44f, 0.60f, 0.765f};
        table(s, rows, "STATION " + station_name(s.index), "STRIP " + letter(m_stations[static_cast<size_t>(s.index)].zone),
              heads, cols, static_cast<int>(rows.size()), out);
        break;
    }
    case Kind::Platform: {
        // One train: large, with the one after it and the station's name beneath. Two (the islands'): a line each.
        const float n = static_cast<float>(std::max<size_t>(rows.size(), 1)), tall = rows.size() > 1 ? h / n : 0.64f * h;
        for (size_t k = 0; k < rows.size(); ++k) {
            const SignLine& r = rows[k];
            const float top = 0.5f * h - static_cast<float>(k) * tall, mid = top - 0.5f * tall, cap = 0.5f * tall;
            const SignColor c = status_color(r);
            out.bars.push_back({x0, top - tall + 0.012f, x0 + 0.235f * w, top - 0.006f, r.rgb});
            out.texts.push_back({x0 + 0.1175f * w, mid, cap, 0.205f * w, SignText::Middle, k_white, r.line});
            out.texts.push_back({x0 + 0.26f * w, mid, cap, 0.35f * w, SignText::Left, k_white, r.to});
            out.texts.push_back({x0 + 0.635f * w, mid, 0.8f * cap, 0.185f * w, SignText::Left, c, status(r)});
            out.texts.push_back({-x0 - 0.5f * m, mid, 1.15f * cap, 0.16f * w, SignText::Right, c, clock_text(r.left)});
        }
        if (rows.size() == 1) {
            const float mid = -0.5f * h + 0.17f * h, cap = 0.17f * h;
            out.texts.push_back({x0 + 0.5f * m, mid, cap, 0.4f * w, SignText::Left, k_white, "STATION " + station_name(s.index)});
            out.texts.push_back({-x0 - 0.5f * m, mid, cap, 0.5f * w, SignText::Right, k_grey, "NEXT AFTER " + clock_text(l.next)});
        }
        break;
    }
    case Kind::Door:
    case Kind::Berth: {
        const float chip = 0.30f * w;
        out.bars.push_back({x0, -0.5f * h, x0 + chip, 0.5f * h, l.rgb});
        out.texts.push_back({x0 + 0.31f * chip, 0, 0.20f * h, 0.50f * chip, SignText::Middle, k_white, s.kind == Kind::Door ? "PAD" : "BERTH"});
        out.texts.push_back({x0 + 0.79f * chip, 0, 0.60f * h, 0, SignText::Middle, k_white, l.line});
        if (!l.called) break;
        const float     left = x0 + chip + m, top = 0.22f * h, low = -0.24f * h;
        const SignColor c = status_color(l);
        out.texts.push_back({left, top, 0.30f * h, 0.36f * w, SignText::Left, k_white, l.to});
        out.texts.push_back({-x0 - m, top, 0.20f * h, 0.24f * w, SignText::Right, k_grey, l.from});
        out.texts.push_back({left, low, 0.24f * h, 0.34f * w, SignText::Left, c, status(l)});
        out.texts.push_back({-x0 - m, low, 0.32f * h, 0.24f * w, SignText::Right, c, clock_text(l.left)});
        break;
    }
    case Kind::Number:
        out.bars.push_back({x0, -0.5f * h, -x0, 0.5f * h, l.rgb});
        out.texts.push_back({0, 0, 0.62f * h, 0.9f * w, SignText::Middle, k_white, "PAD " + l.line});
        break;
    case Kind::Floor:
        out.bars.push_back({x0, -0.5f * h, -x0, -0.44f * h, lit(l.rgb, 1.3f)});
        out.texts.push_back({0, 0.04f * h, 0.72f * h, 0, SignText::Middle, k_white, l.line});
        break;
    }
}

// -- To render space ------------------------------------------------------------------------

bool SignSystem::place(const Sign& s, double cam_x, double cam_y, double cam_alt, double t, SignFace& out) const
{
    double at[3], n[3], u[3];
    if (s.where == Where::Map) {
        const double theta = world::wrap_dx(s.x - cam_x) / m_radius, c = std::cos(theta), sn = std::sin(theta), r = m_radius - s.z;
        const double half  = std::sin(0.5 * theta);
        at[0] = r * sn;
        at[1] = s.z - cam_alt + 2.0 * r * half * half;
        at[2] = s.y - cam_y;
        const auto turn = [&](const double d[3], double o[3]) {
            o[0] = d[0] * c - d[2] * sn;
            o[1] = d[0] * sn + d[2] * c;
            o[2] = d[1];
        };
        turn(s.n, n);
        turn(s.u, u);
    } else {
        const world::HubFrame& f = m_frames[s.where == Where::South ? 1 : 0];
        const world::HubBasis  b = world::hub_basis(f, cam_x, cam_y, cam_alt);
        const auto vec = [&](const world::HubPoint& p, double o[3]) {
            for (int k = 0; k < 3; ++k) o[k] = p.x * b.x[k] + p.y * b.y[k] + p.z * b.z[k];
        };
        world::HubPoint p{s.x, s.y, s.z}, pn{s.n[0], s.n[1], s.n[2]}, pu{s.u[0], s.u[1], s.u[2]};
        if (s.where == Where::Drum) {
            const world::DrumMap& map = m_hubs->map(m_drum);
            const double turned = m_hubs->angle(m_drum, t);
            double ax[3], ay[3], up[3];
            map.axes(s.x, ax, ay, up);
            const auto local = [&](const double d[3]) {
                return world::turn_about_z({d[0] * ax[0] + d[1] * ay[0] + d[2] * up[0], d[0] * ax[1] + d[1] * ay[1] + d[2] * up[1],
                                            d[0] * ax[2] + d[1] * ay[2] + d[2] * up[2]}, turned);
            };
            p  = world::turn_about_z(map.to_drum(s.x, s.y, s.z), turned);
            pn = local(s.n);
            pu = local(s.u);
        }
        vec(p, at);
        vec(pn, n);
        vec(pu, u);
        for (int k = 0; k < 3; ++k) at[k] += b.origin[k];
    }
    // Seen from in front, and near enough to read.
    const double dist = std::hypot(at[0], at[1], at[2]), far = k_far * s.height;
    if (dist > far || n[0] * at[0] + n[1] * at[1] + n[2] * at[2] > -0.02 * dist) return false;
    // The reader looks along −n; render space is left-handed, so their right is up × look.
    const double right[3] = {n[1] * u[2] - n[2] * u[1], n[2] * u[0] - n[0] * u[2], n[0] * u[1] - n[1] * u[0]};
    for (int k = 0; k < 3; ++k) {
        out.at[k]    = static_cast<float>(at[k]);
        out.right[k] = static_cast<float>(right[k]);
        out.up[k]    = static_cast<float>(u[k]);
    }
    out.fade = static_cast<float>(std::clamp((far - dist) / (0.2 * far), 0.0, 1.0));
    return true;
}

void SignSystem::gather(double cam_x, double cam_y, double cam_alt, double t, std::vector<SignFace>& out) const
{
    // Which are worth placing at all: the hubs' only from inside or beside them, the stations' by the map.
    const auto near_end = [&](const world::HubFrame& f) {
        return f.radius > 0 && std::fabs(cam_y - f.apex_y) < 700.0 && m_radius - cam_alt < 400.0;
    };
    const bool hub = near_end(m_frames[0]), south = near_end(m_frames[1]);
    for (const Sign& s : m_signs) {
        if (s.where == Where::Map ? std::fabs(s.y - cam_y) > 400.0 || std::fabs(world::wrap_dx(s.x - cam_x)) > 400.0
                                  : !(s.where == Where::Drum ? hub : south))
            continue;
        SignFace f;
        if (!place(s, cam_x, cam_y, cam_alt, t, f)) continue;
        compose(s, t, f);
        out.push_back(std::move(f));
    }
}

} // namespace game
