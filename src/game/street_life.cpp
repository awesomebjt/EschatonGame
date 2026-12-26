#include "game/street_life.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <numbers>
#include <sstream>

#include "core/json.h"
#include "physics/character.h"
#include "physics/free_body.h"
#include "world/formats.h"
#include "world/wrap.h"

namespace game {

namespace {

constexpr double k_two_pi = 2.0 * std::numbers::pi;
constexpr int    k_record = 10;       // people.bin: u16 x, y; i16 z; u16 yaw; u8 kind, seed
constexpr uint8_t k_indoors = 0x80;   // in the kind
// Pigeons: how fast they fly, how far apart in a flock, how often their wings beat.
constexpr double k_bird_speed = 13.0;
constexpr double k_flap_hz    = 6.0;

std::vector<uint8_t> read_file(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
}

template <typename T> T get(const std::vector<uint8_t>& b, size_t at)
{
    T v;
    std::memcpy(&v, b.data() + at, sizeof v);
    return v;
}

// A number in [0, 1) from a seed and a salt.
double hash01(uint32_t seed, uint32_t salt)
{
    uint32_t h = seed * 0x9E3779B1u ^ (salt + 0x7F4A7C15u) * 0x85EBCA77u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return (h >> 8) * (1.0 / 16777216.0);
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

// A car as a box solid to the ground, relative to the body: (dx, dy, dz) its foot's middle from the
// body's feet.
// Someone standing, chest to back, shoulder to shoulder and to the crown, as a box like the cars'.
constexpr CarSize k_person{0.28f, 0.42f, 1.72f};

void car_box(double dx, double dy, double dz, float yaw, const CarSize& s, std::vector<physics::Tri>& out)
{
    const double f[2] = {std::sin(yaw), std::cos(yaw)}, r[2] = {f[1], -f[0]};
    const double hl = 0.5 * s.length, hw = 0.5 * s.width;
    static constexpr int k_faces[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4},
                                          {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
    for (const auto& face : k_faces) {
        float q[4][3];
        for (int k = 0; k < 4; ++k) {
            const int    c = face[k];
            const double a = c & 1 ? hw : -hw, b = c & 2 ? hl : -hl;
            q[k][0] = static_cast<float>(dx + r[0] * a + f[0] * b);
            q[k][1] = static_cast<float>(dy + r[1] * a + f[1] * b);
            q[k][2] = static_cast<float>(dz + (c & 4 ? s.height : 0.0));
        }
        append_quad(q, out);
    }
}

} // namespace

bool StreetLife::read_lanes(const std::string& path, std::vector<std::pair<uint32_t, Car>>& list)
{
    // "TRAF", version 1, lanes, cars; each lane's points; the cars.
    const std::vector<uint8_t> b = read_file(path);
    if (b.size() < 16 || std::memcmp(b.data(), "TRAF", 4) != 0 || get<uint32_t>(b, 4) != 1) return false;
    const size_t   lanes0 = m_lanes.size(), points0 = m_points.size(), along0 = m_along.size();
    const uint32_t lanes = get<uint32_t>(b, 8), cars = get<uint32_t>(b, 12);
    size_t at = 16;
    bool   ok = true;
    for (uint32_t k = 0; k < lanes && ok; ++k) {
        if (at + 8 > b.size()) { ok = false; break; }
        Lane l;
        l.points = get<uint32_t>(b, at);
        l.speed  = get<float>(b, at + 4);
        at += 8;
        if (l.points < 2 || at + size_t(l.points) * 12 > b.size()) { ok = false; break; }
        l.first = static_cast<uint32_t>(m_along.size());
        l.x0 = l.y0 = 1e30f;
        l.x1 = l.y1 = -1e30f;
        double s = 0;
        for (uint32_t p = 0; p < l.points; ++p, at += 12) {
            const float x = get<float>(b, at), y = get<float>(b, at + 4), z = get<float>(b, at + 8);
            if (p > 0) {
                const float* q = &m_points[m_points.size() - 3];
                s += std::hypot(x - q[0], y - q[1]);
            }
            m_points.insert(m_points.end(), {x, y, z});
            m_along.push_back(s);
            l.x0 = std::min(l.x0, x);
            l.x1 = std::max(l.x1, x);
            l.y0 = std::min(l.y0, y);
            l.y1 = std::max(l.y1, y);
        }
        const float* a = &m_points[size_t(l.first) * 3];
        const float* z = &m_points[m_points.size() - 3];
        l.length = s + std::hypot(a[0] - z[0], a[1] - z[1]);     // closed: back to the first
        m_lanes.push_back(l);
    }
    for (uint32_t k = 0; k < cars && ok; ++k, at += 12) {
        if (at + 12 > b.size()) { ok = false; break; }
        const size_t lane = lanes0 + get<uint32_t>(b, at);
        if (lane >= m_lanes.size()) { ok = false; break; }
        Car          car{get<float>(b, at + 4), b[at + 8], b[at + 9]};
        const double length = m_lanes[lane].length;     // onto the lane, so that cars_near can look them up by it
        car.s0 = static_cast<float>(car.s0 - length * std::floor(car.s0 / length));
        list.push_back({static_cast<uint32_t>(lane), car});
    }
    if (!ok) {
        std::fprintf(stderr, "street life: %s is short or damaged; nothing moves on its lanes\n", path.c_str());
        m_lanes.resize(lanes0);
        m_points.resize(points0);
        m_along.resize(along0);
        list.clear();
        return false;
    }
    std::stable_sort(list.begin(), list.end(), [](const auto& p, const auto& q) {
        return p.first != q.first ? p.first < q.first : p.second.s0 < q.second.s0;
    });
    return true;
}

void StreetLife::load(const std::string& world_dir, const world::Manifest& m)
{
    m_cols = m.columns;
    m_rows = m.rows;
    m_chunk_x = m.chunk_x;
    m_chunk_y = m.chunk_y;
    m_map_w = m.map_w;

    // The manifest's people and pigeons blocks.
    std::ifstream     in(world_dir + "/manifest.json", std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    const auto doc = json::parse(text.str());
    if (doc) {
        m_parked_riders = static_cast<float>((*doc)["people"]["parked_riders"].as_double());
        const json::Value& flocks = (*doc)["pigeons"]["flocks"];
        for (size_t k = 0; k < flocks.size(); ++k) {
            const json::Value& f = flocks[k];
            Flock fl;
            fl.x      = f["x"].as_double();
            fl.y      = f["y"].as_double();
            fl.wander = static_cast<float>(f["wander"].as_double());
            fl.loop   = static_cast<float>(f["loop"].as_double(80));
            fl.alt0   = static_cast<float>(f["alt"][0].as_double(40));
            fl.alt1   = static_cast<float>(f["alt"][1].as_double(190));
            fl.birds  = f["birds"].as_int();
            fl.seed   = static_cast<uint32_t>(f["seed"].as_int());
            if (fl.birds > 0) m_flocks.push_back(fl);
        }
    }

    // people.bin: "LIFE", version 2, columns, rows, count; offsets per chunk; the records.
    std::vector<uint8_t> b = read_file(world_dir + "/people.bin");
    if (b.size() >= 20 && std::memcmp(b.data(), "LIFE", 4) == 0 && get<uint32_t>(b, 4) == 2) {
        const uint32_t cols = get<uint32_t>(b, 8), rows = get<uint32_t>(b, 12), n = get<uint32_t>(b, 16);
        const size_t   base = 20 + 4 * (size_t(cols) * rows + 1);
        if (int(cols) == m_cols && int(rows) == m_rows && b.size() == base + size_t(n) * k_record) {
            m_offsets.resize(size_t(cols) * rows + 1);
            std::memcpy(m_offsets.data(), b.data() + 20, m_offsets.size() * 4);
            m_still.assign(b.begin() + static_cast<std::ptrdiff_t>(base), b.end());
            m_count = n;
        } else {
            std::fprintf(stderr, "street life: people.bin doesn't fit this world; rerun tools/street_life.py\n");
        }
    }

    std::vector<std::pair<uint32_t, Car>> list;
    if (read_lanes(world_dir + "/traffic.bin", list)) {
        for (const auto& [lane, car] : list) {
            Lane& l = m_lanes[lane];
            if (l.cars == 0) l.car_first = static_cast<uint32_t>(m_cars.size());
            ++l.cars;
            m_cars.push_back(car);
        }
        m_car_lanes = m_lanes.size();
        index_lanes();
    }

    // The boats, whose shapes are the marina's models.
    if (doc && m.marina) {
        const json::Value& types = (*doc)["boats"]["types"];
        for (size_t k = 0; k < types.size(); ++k) {
            BoatType b;
            b.name = types[k]["name"].as_string();
            for (size_t q = 0; q < m.marina->types.size(); ++q) {
                if (m.marina->types[q].name != b.name || m.marina->types[q].boxes.empty()) continue;
                b.module = static_cast<int>(q);
                b.boxes  = m.marina->types[q].boxes;
                b.length = 2.0f * -b.boxes[0][0];       // its hull is the first, from the stern
                b.width  = b.boxes[0][4] - b.boxes[0][1];
                b.deck   = b.boxes[0][5];
            }
            for (size_t q = 0; q < 4; ++q) b.lights[q] = static_cast<float>(types[k]["lights"][q].as_double());
            b.lit = types[k]["lit"].as_bool();
            const json::Value& crew = types[k]["crew"];
            for (size_t q = 0; q < crew.size(); ++q) {
                const auto n = [&](size_t i) { return static_cast<float>(crew[q][i].as_double()); };
                b.crew.push_back({n(0), n(1), n(2), n(3), n(4) != 0, n(5)});
            }
            m_boat_types.push_back(std::move(b));
        }
        list.clear();
        if (!m_boat_types.empty() && read_lanes(world_dir + "/boats.bin", list))
            for (const auto& q : list)
                if (q.second.kind < m_boat_types.size() && m_boat_types[q.second.kind].module >= 0) m_boats.push_back(q);
    }

    // walks.bin: "WALK", version, ways, points; each way's first point, how many and its people; the points; from version 2
    // each way's height.
    b = read_file(world_dir + "/walks.bin");
    if (b.size() >= 16 && std::memcmp(b.data(), "WALK", 4) == 0 && (get<uint32_t>(b, 4) == 1 || get<uint32_t>(b, 4) == 2)) {
        const uint32_t ways = get<uint32_t>(b, 8), points = get<uint32_t>(b, 12);
        const size_t   base = 16 + size_t(ways) * 12;
        const size_t   high = get<uint32_t>(b, 4) == 2 ? base + size_t(points) * 8 : 0;
        bool ok = b.size() == base + size_t(points) * 8 + (high ? size_t(ways) * 4 : 0);
        std::vector<std::pair<uint32_t, uint32_t>> in;      // (chunk, way)
        for (uint32_t k = 0; k < ways && ok; ++k) {
            Walk w;
            w.first  = get<uint32_t>(b, 16 + size_t(k) * 12);
            w.points = get<uint32_t>(b, 20 + size_t(k) * 12);
            w.people = get<uint32_t>(b, 24 + size_t(k) * 12);
            if (w.points < 3 || size_t(w.first) + w.points > points || w.first != m_walk_points.size()) { ok = false; break; }
            if (high) w.z = get<float>(b, high + size_t(k) * 4);
            w.x0 = w.y0 = 1e30f;
            w.x1 = w.y1 = -1e30f;
            float s = 0;
            for (uint32_t p = 0; p < w.points; ++p) {
                const size_t at = base + size_t(w.first + p) * 8;
                const float  px = get<float>(b, at), py = get<float>(b, at + 4);
                if (p) s += std::hypot(px - m_walk_points.back().x, py - m_walk_points.back().y);
                m_walk_points.push_back({px, py, s});
                w.x0 = std::min(w.x0, px);
                w.x1 = std::max(w.x1, px);
                w.y0 = std::min(w.y0, py);
                w.y1 = std::max(w.y1, py);
            }
            const WalkPoint& a = m_walk_points[w.first];
            w.length = s + std::hypot(a.x - m_walk_points.back().x, a.y - m_walk_points.back().y);
            for (int j = std::max(0, int(std::floor(w.y0 / m_chunk_y))); j <= std::min(m_rows - 1, int(std::floor(w.y1 / m_chunk_y))); ++j)
                for (int i = int(std::floor(w.x0 / m_chunk_x)); i <= int(std::floor(w.x1 / m_chunk_x)); ++i)
                    in.push_back({uint32_t(j * m_cols + ((i % m_cols) + m_cols) % m_cols), k});
            m_walkers += w.people;
            m_walks.push_back(w);
        }
        if (ok) {
            std::sort(in.begin(), in.end());
            m_walk_offsets.assign(size_t(m_cols) * m_rows + 1, 0);
            for (const auto& [c, k] : in) {
                ++m_walk_offsets[c + 1];
                m_walk_lists.push_back(k);
            }
            for (size_t c = 1; c < m_walk_offsets.size(); ++c) m_walk_offsets[c] += m_walk_offsets[c - 1];
        } else {
            std::fprintf(stderr, "street life: walks.bin is short or damaged; nobody walks\n");
            m_walks.clear();
            m_walk_points.clear();
            m_walkers = 0;
        }
    }
    if (!empty())
        std::printf("street life: %zu people and parked cars, %zu walking, %zu moving cars on %zu lanes, %zu boats, %zu flocks of pigeons\n",
                    m_count, m_walkers, m_cars.size(), m_car_lanes, m_boats.size(), m_flocks.size());
}

size_t StreetLife::pigeon_count() const
{
    size_t n = 0;
    for (const Flock& f : m_flocks) n += static_cast<size_t>(f.birds);
    return n;
}

// -- Standing still ------------------------------------------------------------------------

void StreetLife::still_near(double x, double y, double reach, std::vector<StillFigure>& out, double indoors,
                            const std::function<bool(double, double)>& seen) const
{
    if (m_still.empty()) return;
    const int i0 = static_cast<int>(std::floor((x - reach) / m_chunk_x));
    const int i1 = static_cast<int>(std::floor((x + reach) / m_chunk_x));
    const int j0 = std::max(0, static_cast<int>(std::floor((y - reach) / m_chunk_y)));
    const int j1 = std::min(m_rows - 1, static_cast<int>(std::floor((y + reach) / m_chunk_y)));
    const double r2 = reach * reach, in2 = std::min(r2, indoors * indoors);
    for (int j = j0; j <= j1; ++j) {
        for (int ii = i0; ii <= i1; ++ii) {
            const int    i = ((ii % m_cols) + m_cols) % m_cols;
            const size_t c = size_t(j) * m_cols + i;
            if (seen && !seen((i + 0.5) * m_chunk_x, (j + 0.5) * m_chunk_y)) continue;
            for (uint32_t k = m_offsets[c]; k < m_offsets[c + 1]; ++k) {
                const uint8_t* r = m_still.data() + size_t(k) * k_record;
                uint16_t rx, ry, yaw;
                int16_t  rz;
                std::memcpy(&rx, r, 2);
                std::memcpy(&ry, r + 2, 2);
                std::memcpy(&rz, r + 4, 2);
                std::memcpy(&yaw, r + 6, 2);
                StillFigure f;
                f.x = (i + rx / 65535.0) * m_chunk_x;
                f.y = (j + ry / 65535.0) * m_chunk_y;
                const double dx = world::wrap_dx(f.x - x), dy = f.y - y;
                f.indoors = (r[8] & k_indoors) != 0;
                if (dx * dx + dy * dy > (f.indoors ? in2 : r2)) continue;
                f.alt  = rz / 100.0;
                f.yaw  = static_cast<float>(yaw / 65536.0 * k_two_pi);
                f.kind = r[8] & uint8_t(~k_indoors);
                f.seed = r[9];
                out.push_back(f);
            }
        }
    }
}

// -- Traffic -------------------------------------------------------------------------------

void StreetLife::on_lane(const Lane& l, double s, double p[3]) const
{
    s = std::fmod(s, l.length);
    if (s < 0) s += l.length;
    const double* along = m_along.data() + l.first;
    const float*  pts   = m_points.data() + size_t(l.first) * 3;
    // The segment s is on: from point k to k + 1, the last back to the first.
    const size_t k = static_cast<size_t>(std::upper_bound(along, along + l.points, s) - along) - 1;
    const size_t n = k + 1 < l.points ? k + 1 : 0;
    const double s0 = along[k], s1 = n ? along[n] : l.length;
    const double u  = s1 > s0 ? (s - s0) / (s1 - s0) : 0.0;
    double bx = pts[n * 3], by = pts[n * 3 + 1];
    if (!n) bx = pts[k * 3] + world::wrap_dx(bx - pts[k * 3]);      // in case the lane's x ran past the wrap
    p[0] = pts[k * 3] + (bx - pts[k * 3]) * u;
    p[1] = pts[k * 3 + 1] + (by - pts[k * 3 + 1]) * u;
    p[2] = pts[k * 3 + 2] + (pts[n * 3 + 2] - pts[k * 3 + 2]) * u;
}

void StreetLife::index_lanes()
{
    constexpr double k_stretch = 120.0;
    std::vector<std::pair<uint32_t, Stretch>> in;       // (chunk, stretch)
    for (size_t k = 0; k < m_car_lanes; ++k) {
        const Lane&   l   = m_lanes[k];
        const double* a   = m_along.data() + l.first;
        const float*  pts = m_points.data() + size_t(l.first) * 3;
        const int     n   = std::max(1, static_cast<int>(std::ceil(l.length / k_stretch)));
        for (int q = 0; q < n; ++q) {
            const double s0 = l.length * q / n, s1 = q + 1 < n ? l.length * (q + 1) / n : l.length;
            double p[3];
            on_lane(l, s0, p);
            const double from = p[0];
            double x0 = 0, x1 = 0, y0 = p[1], y1 = p[1];
            const auto add = [&](double x, double y) {
                x0 = std::min(x0, world::wrap_dx(x - from)), x1 = std::max(x1, world::wrap_dx(x - from));
                y0 = std::min(y0, y), y1 = std::max(y1, y);
            };
            on_lane(l, s1, p);
            add(p[0], p[1]);
            for (size_t c = std::upper_bound(a, a + l.points, s0) - a; c < l.points && a[c] < s1; ++c)
                add(pts[c * 3], pts[c * 3 + 1]);
            Stretch h;
            h.lane = static_cast<uint32_t>(k);
            h.s0 = static_cast<float>(s0), h.s1 = static_cast<float>(s1);
            h.x  = static_cast<float>(world::wrap_x(from + 0.5 * (x0 + x1))), h.y = static_cast<float>(0.5 * (y0 + y1));
            h.hx = static_cast<float>(0.5 * (x1 - x0) + 0.01), h.hy = static_cast<float>(0.5 * (y1 - y0) + 0.01);
            m_stretch_reach = std::max({m_stretch_reach, h.hx, h.hy});
            const int i = std::clamp(static_cast<int>(h.x / m_chunk_x), 0, m_cols - 1);
            const int j = std::clamp(static_cast<int>(h.y / m_chunk_y), 0, m_rows - 1);
            in.push_back({static_cast<uint32_t>(size_t(j) * m_cols + i), h});
        }
    }
    std::stable_sort(in.begin(), in.end(), [](const auto& p, const auto& q) { return p.first < q.first; });
    m_stretch_offsets.assign(size_t(m_cols) * m_rows + 1, 0);
    for (const auto& [c, h] : in) {
        ++m_stretch_offsets[c + 1];
        m_stretches.push_back(h);
    }
    for (size_t c = 1; c < m_stretch_offsets.size(); ++c) m_stretch_offsets[c] += m_stretch_offsets[c - 1];
}

MovingCar StreetLife::car_at(const Lane& l, const Car& c, double t) const
{
    // A car's place, and its heading from a little behind it to a little ahead, which rounds the corners
    // between the lane's points.
    const double s = c.s0 + std::fmod(t * l.speed, l.length);
    double p[3], a[3], b[3];
    on_lane(l, s, p);
    on_lane(l, s + 1.6, a);
    on_lane(l, s - 1.6, b);
    MovingCar out;
    out.x     = world::wrap_x(p[0]);
    out.y     = p[1];
    out.alt   = p[2];
    out.yaw   = static_cast<float>(std::atan2(a[0] - b[0], a[1] - b[1]));
    out.pitch = static_cast<float>(std::atan2(a[2] - b[2], std::hypot(a[0] - b[0], a[1] - b[1])));
    out.speed = l.speed;
    out.kind  = c.kind;
    out.seed  = c.seed;
    return out;
}

void StreetLife::cars_near(double x, double y, double reach, double t, std::vector<MovingCar>& out) const
{
    if (m_stretches.empty()) return;
    const double r2 = reach * reach, wide = reach + m_stretch_reach;
    const int j0 = std::clamp(static_cast<int>(std::floor((y - wide) / m_chunk_y)), 0, m_rows - 1);
    const int j1 = std::clamp(static_cast<int>(std::floor((y + wide) / m_chunk_y)), 0, m_rows - 1);
    const int i0 = static_cast<int>(std::floor((x - wide) / m_chunk_x));
    const int i1 = std::min(static_cast<int>(std::floor((x + wide) / m_chunk_x)), i0 + m_cols - 1);
    for (int j = j0; j <= j1; ++j)
        for (int ii = i0; ii <= i1; ++ii) {
            const size_t c = size_t(j) * m_cols + ((ii % m_cols) + m_cols) % m_cols;
            for (uint32_t k = m_stretch_offsets[c]; k < m_stretch_offsets[c + 1]; ++k) {
                const Stretch& h  = m_stretches[k];
                const double   bx = std::max(0.0, std::fabs(world::wrap_dx(h.x - x)) - h.hx);
                const double   by = std::max(0.0, std::fabs(h.y - y) - h.hy);
                if (bx * bx + by * by > r2) continue;
                // Its cars are those that set out from s0 - gone to s1 - gone, round the lane.
                const Lane&  l    = m_lanes[h.lane];
                const double gone = std::fmod(t * l.speed, l.length);
                const Car*   cars = m_cars.data() + l.car_first;
                const auto   from = [&](double s) {
                    return std::lower_bound(cars, cars + l.cars, s, [](const Car& q, double v) { return q.s0 < v; }) - cars;
                };
                const auto take = [&](double a, double b) {
                    for (auto q = from(a), end = from(b); q < end; ++q) {
                        const MovingCar m = car_at(l, cars[q], t);
                        const double dx = world::wrap_dx(m.x - x), dy = m.y - y;
                        if (dx * dx + dy * dy <= r2) out.push_back(m);
                    }
                };
                double a = h.s0 - gone, b = h.s1 - gone;
                while (b <= 0) a += l.length, b += l.length;
                while (a >= l.length) a -= l.length, b -= l.length;
                if (a < 0) {
                    take(a + l.length, 2.0 * l.length);
                    take(0.0, b);
                } else {
                    take(a, std::min(b, l.length));
                    if (b > l.length) take(0.0, b - l.length);
                }
            }
        }
}

// -- Boats ---------------------------------------------------------------------------------

MovingBoat StreetLife::boat(uint32_t id, double t) const
{
    const auto& [lane, c] = m_boats[id];
    const Lane&  l = m_lanes[lane];
    // Longer than a car, it comes round over its length.
    const double s = c.s0 + std::fmod(t * l.speed, l.length), h = 0.35 * m_boat_types[c.kind].length;
    double p[3], a[3], b[3];
    on_lane(l, s, p);
    on_lane(l, s + h, a);
    on_lane(l, s - h, b);
    MovingBoat out;
    out.x     = world::wrap_x(p[0]);
    out.y     = p[1];
    out.yaw   = static_cast<float>(std::atan2(world::wrap_dx(a[0] - b[0]), a[1] - b[1]));
    out.speed = l.speed;
    out.type  = c.kind;
    out.seed  = c.seed;
    out.id    = id;
    // Bow up a little with the way on, and riding what ripples there are.
    const double u = k_two_pi * hash01(id, 31);
    out.alt   = p[2] + 0.02 * std::sin(1.7 * t + u) + 0.012 * std::sin(2.9 * t + 2.0 * u);
    out.pitch = static_cast<float>(0.022 + 0.006 * std::sin(1.3 * t + 3.0 * u));
    return out;
}

void StreetLife::boat_was(uint32_t id, double t, double back, double p[2]) const
{
    const auto& [lane, c] = m_boats[id];
    const Lane& l = m_lanes[lane];
    double q[3];
    on_lane(l, c.s0 + std::fmod(t * l.speed, l.length) - back, q);
    p[0] = world::wrap_x(q[0]), p[1] = q[1];
}

void StreetLife::boats_near(double x, double y, double reach, double t, std::vector<MovingBoat>& out) const
{
    // By lane: a few hundred boats on a few dozen.
    for (uint32_t k = 0; k < m_boats.size();) {
        const uint32_t lane = m_boats[k].first;
        const Lane&    l    = m_lanes[lane];
        const bool     off  = y < l.y0 - reach || y > l.y1 + reach
                              || std::fabs(world::wrap_dx(x - 0.5 * (l.x0 + l.x1))) > 0.5 * (l.x1 - l.x0) + reach;
        for (; k < m_boats.size() && m_boats[k].first == lane; ++k) {
            if (off) continue;
            const MovingBoat b  = boat(k, t);
            const double     dx = world::wrap_dx(b.x - x), dy = b.y - y;
            if (dx * dx + dy * dy <= reach * reach) out.push_back(b);
        }
    }
}

// -- Walking -------------------------------------------------------------------------------

void StreetLife::walkers_near(double x, double y, double reach, double t, std::vector<Walker>& out) const
{
    if (m_walks.empty()) return;
    constexpr double k_stride = 1.39;       // m, two steps: as far as vs_figure's legs swing
    const int j0 = std::max(0, static_cast<int>(std::floor((y - reach) / m_chunk_y)));
    const int j1 = std::min(m_rows - 1, static_cast<int>(std::floor((y + reach) / m_chunk_y)));
    const int i0 = static_cast<int>(std::floor((x - reach) / m_chunk_x));
    const int i1 = std::min(static_cast<int>(std::floor((x + reach) / m_chunk_x)), i0 + m_cols - 1);
    static thread_local std::vector<uint32_t> ways;
    ways.clear();
    for (int j = j0; j <= j1; ++j)
        for (int ii = i0; ii <= i1; ++ii) {
            const size_t c = size_t(j) * m_cols + ((ii % m_cols) + m_cols) % m_cols;
            ways.insert(ways.end(), m_walk_lists.begin() + m_walk_offsets[c], m_walk_lists.begin() + m_walk_offsets[c + 1]);
        }
    std::sort(ways.begin(), ways.end());        // a way through several chunks is in each one's list
    ways.erase(std::unique(ways.begin(), ways.end()), ways.end());
    const double r2 = reach * reach;
    for (const uint32_t k : ways) {
        const Walk&  w  = m_walks[k];
        const double cx = 0.5 * (w.x0 + w.x1), half = 0.5 * (w.x1 - w.x0);
        if (y < w.y0 - reach || y > w.y1 + reach || std::fabs(world::wrap_dx(x - cx)) > half + reach) continue;
        const WalkPoint* pts = m_walk_points.data() + w.first;
        const auto at = [&](double s, double p[2]) {
            s = std::fmod(s, w.length);
            if (s < 0) s += w.length;
            const size_t a = std::min<size_t>(static_cast<size_t>(std::upper_bound(pts, pts + w.points, s,
                [](double v, const WalkPoint& q) { return v < q.along; }) - pts), w.points) - 1;
            const size_t b  = a + 1 < w.points ? a + 1 : 0;
            const double s1 = b ? pts[b].along : w.length;
            const double u  = s1 > pts[a].along ? (s - pts[a].along) / (s1 - pts[a].along) : 0.0;
            p[0] = pts[a].x + (pts[b].x - pts[a].x) * u;
            p[1] = pts[a].y + (pts[b].y - pts[a].y) * u;
        };
        for (uint32_t q = 0; q < w.people; ++q) {
            uint32_t h = k * 2654435761u ^ (q + 0x9E37u) * 40503u;
            h ^= h >> 13;
            h *= 0x5bd1e995u;
            h ^= h >> 15;
            const double pace = 1.10 + 0.45 * ((h & 255u) / 255.0);
            const double from = (q + 0.8 * ((h >> 8 & 255u) / 255.0)) / w.people * w.length;
            const double gone = pace * t + (h >> 16 & 255u) / 255.0 * k_stride;
            // Their heading from a little behind to a little ahead, which rounds the corners.
            double p[2], a[2], c[2];
            at(from + std::fmod(gone, w.length), p);
            at(from + std::fmod(gone, w.length) + 0.35, a);
            at(from + std::fmod(gone, w.length) - 0.35, c);
            Walker one;
            one.x = 0.5 * p[0] + 0.25 * (a[0] + c[0]);
            one.y = 0.5 * p[1] + 0.25 * (a[1] + c[1]);
            const double dx = world::wrap_dx(one.x - x), dy = one.y - y;
            if (dx * dx + dy * dy > r2) continue;
            one.x     = world::wrap_x(one.x);
            one.alt   = w.z;
            one.yaw   = static_cast<float>(std::atan2(a[0] - c[0], a[1] - c[1]));
            one.phase = static_cast<float>(std::fmod(gone, k_stride) / k_stride * k_two_pi);
            one.seed  = static_cast<uint8_t>(h >> 24);
            out.push_back(one);
        }
    }
}

void StreetLife::gather(double x, double y, double alt, float reach, double t, std::vector<physics::Tri>& out,
                        std::vector<physics::MovingRange>* ranges) const
{
    // Anything within a car's half length more than the reach could touch.
    const double far = reach + 2.6;
    static thread_local std::vector<StillFigure> still;
    static thread_local std::vector<MovingCar>   cars;
    still.clear();
    cars.clear();
    still_near(x, y, far, still);
    cars_near(x, y, far, t, cars);
    for (const StillFigure& f : still) {
        const bool person = f.kind == 0;    // standing; whoever sits is in a seat, which is solid itself
        if (!person && f.kind != 4 && f.kind != 5) continue;
        const CarSize& s  = person ? k_person : size(f.kind);
        const double   dz = f.alt - alt;
        if (dz > reach || dz + s.height < -reach) continue;
        car_box(world::wrap_dx(f.x - x), f.y - y, dz, f.yaw, s, out);
    }
    for (const MovingCar& c : cars) {
        const double dz = c.alt - alt;
        if (dz > reach || dz + size(c.kind).height < -reach) continue;
        if (ranges) ranges->push_back({static_cast<uint32_t>(out.size()), {0, 0, 0}});
        car_box(world::wrap_dx(c.x - x), c.y - y, dz, c.yaw, size(c.kind), out);
        if (ranges)
            ranges->push_back({static_cast<uint32_t>(out.size()), {c.speed * std::sin(c.yaw), c.speed * std::cos(c.yaw), 0}});
    }
    static thread_local std::vector<MovingBoat> boats;
    boats.clear();
    if (!m_boats.empty() && alt < 12.0) boats_near(x, y, reach + 8.0, t, boats);
    for (const MovingBoat& b : boats) {
        const double f[2] = {std::sin(b.yaw), std::cos(b.yaw)};
        if (ranges) ranges->push_back({static_cast<uint32_t>(out.size()), {0, 0, 0}});
        for (const auto& q : m_boat_types[b.type].boxes) {
            const double dz = b.alt + q[2] - alt;
            if (dz > reach || dz + q[5] - q[2] < -reach) continue;
            const double u = 0.5 * (q[0] + q[3]), v = 0.5 * (q[1] + q[4]);     // its middle, ahead and to the left
            car_box(world::wrap_dx(b.x - x) + f[0] * u - f[1] * v, b.y - y + f[1] * u + f[0] * v, dz, b.yaw,
                    {q[3] - q[0], q[4] - q[1], q[5] - q[2]}, out);
        }
        if (ranges)
            ranges->push_back({static_cast<uint32_t>(out.size()), {b.speed * std::sin(b.yaw), b.speed * std::cos(b.yaw), 0}});
    }
}

float StreetLife::meet(double t, physics::CharacterBody& body, float radius) const
{
    static thread_local std::vector<MovingCar> cars;
    cars.clear();
    cars_near(body.x, body.y, 4.0, t, cars);
    float hit = 0;
    for (const MovingCar& c : cars) {
        const CarSize& s = size(c.kind);
        const double f[2] = {std::sin(c.yaw), std::cos(c.yaw)}, r[2] = {f[1], -f[0]};
        const double dx = world::wrap_dx(body.x - c.x), dy = body.y - c.y, dz = body.alt - c.alt;
        const double along = dx * f[0] + dy * f[1], side = dx * r[0] + dy * r[1];
        if (std::fabs(along) > 0.5 * s.length + radius || std::fabs(side) > 0.5 * s.width + radius
            || dz > s.height - 0.3 || dz < -1.6)
            continue;
        // Off to the side it is nearer, carried along a little: the capsule can't be left to find its own way
        // out of a box that moves 10 cm a step.
        const double out_side = side < 0 ? -1.0 : 1.0;
        const double w = out_side * (0.5 * s.width + radius + 0.02);
        body.x = world::wrap_x(c.x + f[0] * along + r[0] * w);
        body.y = c.y + f[1] * along + r[1] * w;
        const double ahead = 0.4 * c.speed, aside = 3.0 * out_side;
        body.v[0] = static_cast<float>(f[0] * ahead + r[0] * aside);
        body.v[1] = static_cast<float>(f[1] * ahead + r[1] * aside);
        body.v[2] = std::max(body.v[2], 2.0f);
        body.grounded = false;
        // Its front takes them at its whole speed (what the bonnet gives, off that); its side only brushes past.
        const bool front = along > 0.5 * s.length - 0.6;
        hit = std::max(hit, c.speed * (front ? 0.85f : 0.3f));
    }
    // A boat shoulders whoever is in the water, or standing in its way, aside.
    static thread_local std::vector<MovingBoat> boats;
    boats.clear();
    if (!m_boats.empty() && body.alt < 2.0) boats_near(body.x, body.y, 9.0, t, boats);
    for (const MovingBoat& b : boats) {
        const BoatType& s = m_boat_types[b.type];
        const double f[2] = {std::sin(b.yaw), std::cos(b.yaw)}, r[2] = {f[1], -f[0]};
        const double dx = world::wrap_dx(body.x - b.x), dy = body.y - b.y, dz = body.alt - b.alt;
        const double along = dx * f[0] + dy * f[1], side = dx * r[0] + dy * r[1];
        // Its beam, narrowing to the stem.
        const double half = 0.5 * s.width * std::clamp((0.5 * s.length - along) / (0.3 * s.length), 0.15, 1.0);
        if (std::fabs(along) > 0.5 * s.length + radius || std::fabs(side) > half + radius || dz > s.deck - 0.15 || dz < -2.2) continue;
        const double out_side = side < 0 ? -1.0 : 1.0, w = out_side * (half + radius + 0.03);
        body.x = world::wrap_x(b.x + f[0] * along + r[0] * w);
        body.y = b.y + f[1] * along + r[1] * w;
        body.v[0] = static_cast<float>(f[0] * 0.4 * b.speed + r[0] * 1.6 * out_side);
        body.v[1] = static_cast<float>(f[1] * 0.4 * b.speed + r[1] * 1.6 * out_side);
        hit = std::max(hit, b.speed * (along > 0.3 * s.length ? 0.85f : 0.2f));
    }
    return hit;
}

// -- Pigeons -------------------------------------------------------------------------------

void StreetLife::bird_place(const Flock& f, int bird, double t, double p[3]) const
{
    const uint32_t s = f.seed;
    // The flock's middle wanders about its home over minutes...
    const double p1 = 420.0 + 480.0 * hash01(s, 1), p2 = 260.0 + 300.0 * hash01(s, 2);
    const double u1 = k_two_pi * (t / p1 + hash01(s, 3)), u2 = k_two_pi * (t / p2 + hash01(s, 4));
    const double cx = f.x + f.wander * (0.7 * std::sin(u1) + 0.3 * std::sin(2.3 * u2));
    const double cy = f.y + f.wander * (0.7 * std::cos(0.83 * u1 + 1.0) + 0.3 * std::sin(u2));
    // ... and the flock wheels round it, one way or the other, rising and falling within its band.
    const double dir = hash01(s, 5) < 0.5 ? -1.0 : 1.0;
    const double phi = dir * k_bird_speed / f.loop * t + k_two_pi * hash01(s, 6);
    const double mid = 0.5 * (f.alt0 + f.alt1), amp = 0.4 * (f.alt1 - f.alt0);
    const double alt = mid + amp * std::sin(k_two_pi * (t / (90.0 + 80.0 * hash01(s, 7)) + hash01(s, 8)));
    // Each bird keeps its own place in the flock, drifting slowly about it: ahead or behind round the
    // circle, out or in, up or down.
    const uint32_t b = s * 131u + static_cast<uint32_t>(bird);
    const double lag = (hash01(b, 11) - 0.5) * 0.5 + 0.06 * std::sin(0.31 * t + k_two_pi * hash01(b, 12));
    const double out = (hash01(b, 13) - 0.5) * 14.0 + 3.0 * std::sin(0.23 * t + k_two_pi * hash01(b, 14));
    const double up  = (hash01(b, 15) - 0.5) * 7.0 + 1.5 * std::sin(0.37 * t + k_two_pi * hash01(b, 16));
    const double a = phi + dir * lag, rad = f.loop + out;
    p[0] = cx + rad * std::cos(a);
    p[1] = cy + rad * std::sin(a);
    p[2] = std::clamp(alt + up, static_cast<double>(f.alt0), static_cast<double>(f.alt1));
}

Pigeon StreetLife::bird_at(const Flock& f, int bird, double t) const
{
    double p[3], q[3];
    bird_place(f, bird, t, p);
    bird_place(f, bird, t + 0.2, q);
    const double dx = q[0] - p[0], dy = q[1] - p[1], dz = q[2] - p[2];
    const double h = std::hypot(dx, dy);
    Pigeon out;
    out.x     = world::wrap_x(p[0]);
    out.y     = p[1];
    out.alt   = p[2];
    out.yaw   = static_cast<float>(std::atan2(dx, dy));
    out.pitch = static_cast<float>(std::atan2(dz, h));
    // Leaning into the turn, as v²/r over g; the sign from which way it wheels.
    const double dir = hash01(f.seed, 5) < 0.5 ? -1.0 : 1.0;
    out.bank = static_cast<float>(-dir * std::atan(k_bird_speed * k_bird_speed / (f.loop * 9.8)));
    // Bursts of beating, then a glide with the wings a little raised.
    const uint32_t b = f.seed * 131u + static_cast<uint32_t>(bird);
    const double burst = std::sin(k_two_pi * (t / (2.5 + 2.0 * hash01(b, 21)) + hash01(b, 22)));
    out.flap = burst > -0.35 ? static_cast<float>(0.15 + 0.6 * std::sin(k_two_pi * (k_flap_hz * t + hash01(b, 23))))
                             : 0.18f;
    out.seed = static_cast<uint8_t>(b & 0xFF);
    return out;
}

void StreetLife::pigeons_near(double x, double y, double reach, double t, std::vector<Pigeon>& out) const
{
    const double r2 = reach * reach;
    for (const Flock& f : m_flocks) {
        const double room = reach + f.wander + f.loop + 20.0;
        const double dx = world::wrap_dx(f.x - x), dy = f.y - y;
        if (dx * dx + dy * dy > room * room) continue;
        for (int k = 0; k < f.birds; ++k) {
            const Pigeon p = bird_at(f, k, t);
            const double ex = world::wrap_dx(p.x - x), ey = p.y - y;
            if (ex * ex + ey * ey <= r2) out.push_back(p);
        }
    }
}

} // namespace game
