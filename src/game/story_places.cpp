#include "game/story_places.h"

#include <cmath>
#include <functional>
#include <vector>

#include "world/wrap.h"

namespace game {

namespace {

using Point = std::array<double, 2>;

double apart(const Point& a, const Point& b) { return std::hypot(world::wrap_dx(a[0] - b[0]), a[1] - b[1]); }

// The modules of the types whose names begin with `type`.
void gather(const world::Manifest& m, const std::vector<world::BridgeType>& types, const std::vector<std::vector<world::BridgeInstance>>& modules,
            const char* type, std::vector<Point>& out)
{
    for (size_t t = 0; t < modules.size() && t < types.size(); ++t)
        if (types[t].name.rfind(type, 0) == 0)
            for (const world::BridgeInstance& q : modules[t])
                out.push_back({world::wrap_x((q.col + 0.5) * m.chunk_x + q.x), (q.row + 0.5) * m.chunk_y + q.y});
}

StoryPlaces::Place nearest(const std::vector<Point>& of, const Point& to, double least, double most, const std::function<bool(const Point&)>& fits = {})
{
    StoryPlaces::Place best;
    for (const Point& p : of) {
        const double d = apart(p, to);
        if (d < least || d >= most || (fits && !fits(p))) continue;
        best = p;
        most = d;
    }
    return best;
}

} // namespace

StoryPlaces find_story_places(const world::WorldData& w, int pad)
{
    const world::Manifest& m = w.manifest;
    StoryPlaces            out;
    if (!m.lobbies || pad < 0 || static_cast<size_t>(pad) >= m.pads.size()) return out;
    std::vector<Point> lobbies, diners;
    // A lobby with shops round it, not under the pad.
    gather(m, m.lobbies->types, w.lobbies, "lobby_", lobbies);
    const world::LandingPad& at = m.pads[static_cast<size_t>(pad)];
    out.job = nearest(lobbies, {at.x, at.y}, 220.0, 1e9);
    if (!out.job || !m.diners) return out;
    gather(m, m.diners->types, w.diners, "diner_room", diners);
    // The nearest lobby that is one of the tallest towers', a few blocks from that one, with a diner of the old city's in
    // walking distance. (A tower that is all offices has a hall instead, so there are flats over these.)
    constexpr double k_tall = 360.0, k_blocks = 200.0, k_far = 6000.0, k_walk = 350.0;
    double           best   = k_far;
    for (size_t t = 0; t < w.buildings.size() && t < m.building_types.size(); ++t) {
        const world::BuildingType& type = m.building_types[t];
        if (!type.tower || type.height < k_tall) continue;
        for (const world::BuildingInstance& b : w.buildings[t]) {
            const Point  at = {world::wrap_x((b.col + 0.5) * m.chunk_x + b.x), (b.row + 0.5) * m.chunk_y + b.y};
            const double c = std::cos(b.rot), s = std::sin(b.rot);
            if (apart(at, *out.job) > best + 100.0) continue;
            const auto lobby = nearest(lobbies, at, 0.0, 100.0, [&](const Point& p) {
                const double dx = world::wrap_dx(p[0] - at[0]), dy = p[1] - at[1], x = c * dx + s * dy, y = -s * dx + c * dy;
                return x > type.plot[0][0] && x < type.plot[1][0] && y > -1.0 && y < type.plot[2][1];
            });
            if (!lobby || apart(*lobby, *out.job) >= best || apart(*lobby, *out.job) < k_blocks) continue;
            const auto diner = nearest(diners, *lobby, 0.0, k_walk);
            if (!diner) continue;
            best           = apart(*lobby, *out.job);
            out.flat       = lobby;
            out.flat_tower = type.height;
            out.diner      = diner;
        }
    }
    return out;
}

} // namespace game
