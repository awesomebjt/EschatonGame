#include "game/cellars.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "world/wrap.h"

namespace game {

namespace {

constexpr double k_reach = 2.3;     // m from the eyes
constexpr double k_most  = 14.0;    // m from the lift that anything of a cellar is

// How far off the look a point lies, in widths `r` of its own; over 1 is a miss.
double miss(const std::array<double, 3>& eye, const std::array<double, 3>& dir, const std::array<float, 4>& p, double reach)
{
    const double d[3] = {p[0] - eye[0], p[1] - eye[1], p[2] - eye[2]};
    const double t    = d[0] * dir[0] + d[1] * dir[1] + d[2] * dir[2];
    if (t < 0.05 || t > reach) return 2.0;
    double off = 0;
    for (int k = 0; k < 3; ++k) off += (d[k] - t * dir[k]) * (d[k] - t * dir[k]);
    return std::sqrt(off) / p[3];
}

} // namespace

void Cellars::create(const world::Manifest& m, const std::vector<std::vector<world::BridgeInstance>>& modules)
{
    m_at.clear();
    m_points.clear();
    if (!m.cellars || m.cellars->types.empty() || modules.empty()) return;
    m_room   = m.cellars->types[0].room;
    m_points = m.cellars->types[0].points;
    if (!point("lobby") || !point("car")) return;
    for (const world::BridgeInstance& b : modules[0])
        m_at.push_back({world::wrap_x((b.col + 0.5) * m.chunk_x + b.x), (b.row + 0.5) * m.chunk_y + b.y, b.z, std::cos(b.rot), std::sin(b.rot)});
    std::sort(m_at.begin(), m_at.end(), [](const Cellar& a, const Cellar& b) { return a.y < b.y; });
}

std::array<double, 3> Cellars::local(const Cellar& c, double x, double y, double alt) const
{
    const double dx = world::wrap_dx(x - c.x), dy = y - c.y;
    return {c.cos_r * dx + c.sin_r * dy, -c.sin_r * dx + c.cos_r * dy, alt - c.z};
}

const std::array<float, 4>* Cellars::point(const std::string& name) const
{
    for (const auto& [n, p] : m_points)
        if (n == name) return &p;
    return nullptr;
}

int Cellars::in(double x, double y, double alt) const
{
    if (m_at.empty() || alt > m_at.front().z) return -1;        // the lobbies are all on the ground
    auto it = std::lower_bound(m_at.begin(), m_at.end(), y - k_most, [](const Cellar& c, double v) { return c.y < v; });
    for (; it != m_at.end() && it->y < y + k_most; ++it) {
        const auto p = local(*it, x, y, alt);
        if (p[0] >= m_room[0] && p[0] <= m_room[3] && p[1] >= m_room[1] && p[1] <= m_room[4] && p[2] >= m_room[2] - 0.1 && p[2] <= m_room[5])
            return static_cast<int>(it - m_at.begin());
    }
    return -1;
}

int Cellars::nearest(double x, double y) const
{
    int    best = -1;
    double most = std::numeric_limits<double>::max();
    for (size_t k = 0; k < m_at.size(); ++k) {
        const double d = std::hypot(world::wrap_dx(m_at[k].x - x), m_at[k].y - y);
        if (d < most) most = d, best = static_cast<int>(k);
    }
    return best;
}

int Cellars::lift_in_view(double x, double y, double alt, const double dir[3]) const
{
    if (m_at.empty() || alt > m_at.front().z + 4.0 || alt < m_at.front().z) return -1;
    auto it = std::lower_bound(m_at.begin(), m_at.end(), y - 4.0, [](const Cellar& c, double v) { return c.y < v; });
    for (; it != m_at.end() && it->y < y + 4.0; ++it) {
        const auto eye = local(*it, x, y, alt);
        if (std::fabs(eye[0]) > 3.0 || eye[1] > 0 || eye[1] < -3.0) continue;
        const std::array<double, 3> d{it->cos_r * dir[0] + it->sin_r * dir[1], -it->sin_r * dir[0] + it->cos_r * dir[1], dir[2]};
        if (d[1] <= 0.1) continue;
        // Where the look meets the wall the doors are in.
        const double t = -eye[1] / d[1], at = eye[0] + t * d[0], z = eye[2] + t * d[2];
        if (t < 2.6 && std::fabs(at) < 0.95 && z > 0 && z < 2.8) return static_cast<int>(it - m_at.begin());
    }
    return -1;
}

bool Cellars::in_car(int c, double x, double y, double alt) const
{
    if (c < 0 || c >= static_cast<int>(m_at.size())) return false;
    const auto p = local(m_at[static_cast<size_t>(c)], x, y, alt);
    return p[1] > 0.1 && in(x, y, alt) == c;
}

std::string Cellars::point_in_view(int c, double x, double y, double alt, const double dir[3]) const
{
    if (c < 0 || c >= static_cast<int>(m_at.size())) return {};
    const Cellar& at  = m_at[static_cast<size_t>(c)];
    const auto    eye = local(at, x, y, alt);
    const std::array<double, 3> d{at.cos_r * dir[0] + at.sin_r * dir[1], -at.sin_r * dir[0] + at.cos_r * dir[1], dir[2]};
    std::string best;
    double      off = 1.0;
    for (const auto& [name, p] : m_points) {
        if (p[3] <= 0) continue;
        if (const double q = miss(eye, d, p, k_reach); q < off) off = q, best = name;
    }
    return best;
}

Cellars::Place Cellars::place(int c, const std::string& name) const
{
    const auto* p = point(name);
    if (!p || c < 0 || c >= static_cast<int>(m_at.size())) return {};
    const Cellar& at = m_at[static_cast<size_t>(c)];
    Place         out;
    out.x   = world::wrap_x(at.x + at.cos_r * (*p)[0] - at.sin_r * (*p)[1]);
    out.y   = at.y + at.sin_r * (*p)[0] + at.cos_r * (*p)[1];
    out.alt = at.z + (*p)[2];
    out.yaw = static_cast<float>(std::atan2(at.sin_r, -at.cos_r));      // the room's -y
    return out;
}

} // namespace game
