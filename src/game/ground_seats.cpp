#include "game/ground_seats.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "game/street_life.h"
#include "world/wrap.h"

namespace game {

void GroundSeats::add(const world::Manifest& m, const world::BridgeManifest& block,
                      const std::vector<std::vector<world::BridgeInstance>>& modules)
{
    for (size_t t = 0; t < block.types.size() && t < modules.size(); ++t)
        for (const std::array<float, 4>& s : block.types[t].seats)
            for (const world::BridgeInstance& b : modules[t]) {
                const double c = std::cos(b.rot), n = std::sin(b.rot), to = b.rot + s[3] * std::numbers::pi / 180.0;
                GroundSeat q;
                q.x     = world::wrap_x((b.col + 0.5) * m.chunk_x + b.x + c * s[0] - n * s[1]);
                q.y     = (b.row + 0.5) * m.chunk_y + b.y + n * s[0] + c * s[1];
                q.floor = b.z;
                q.z     = b.z + s[2];
                q.yaw   = static_cast<float>(std::atan2(std::cos(to), std::sin(to)));   // from +y, as the camera's
                m_seats.push_back(q);
            }
    m_sorted = m_seats.empty();
}

std::optional<GroundSeat> GroundSeats::in_view(double x, double y, double alt, const double dir[3], const StreetLife* life,
                                               double reach) const
{
    if (!m_sorted) {
        std::sort(m_seats.begin(), m_seats.end(), [](const GroundSeat& a, const GroundSeat& b) { return a.y < b.y; });
        m_sorted = true;
    }
    // As seat_in_view (game/seats.h): what is over the cushion, within half a seat's width of the look.
    constexpr double k_aim = 0.35, k_over = 0.30;
    std::vector<std::pair<double, const GroundSeat*>> seen;
    auto it = std::lower_bound(m_seats.begin(), m_seats.end(), y - reach - 1.0, [](const GroundSeat& s, double v) { return s.y < v; });
    for (; it != m_seats.end() && it->y < y + reach + 1.0; ++it) {
        const double p[3] = {world::wrap_dx(it->x - x), it->y - y, it->z + k_over - alt};
        const double t = p[0] * dir[0] + p[1] * dir[1] + p[2] * dir[2];
        if (t < 0.2 || t > reach) continue;
        const double off[3] = {p[0] - t * dir[0], p[1] - t * dir[1], p[2] - t * dir[2]};
        if (off[0] * off[0] + off[1] * off[1] + off[2] * off[2] <= k_aim * k_aim) seen.push_back({t, &*it});
    }
    std::sort(seen.begin(), seen.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    static thread_local std::vector<StillFigure> near;
    for (const auto& [t, s] : seen) {
        near.clear();
        if (life) life->still_near(s->x, s->y, 0.5, near);
        const bool taken = std::any_of(near.begin(), near.end(), [&](const StillFigure& f) {
            return f.kind == 1 && std::fabs(f.alt - s->z) < 0.4;
        });
        if (!taken) return *s;
    }
    return std::nullopt;
}

} // namespace game
