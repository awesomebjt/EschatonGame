#include "game/opening.h"

#include <cmath>
#include <limits>

#include "game/craft.h"
#include "game/hubs.h"
#include "game/seats.h"

namespace game {

std::optional<Opening> plan_opening(const CraftSystem& craft, const HubSystem& hubs, int pad, double day, double lead)
{
    constexpr double k_abreast = 0.7;       // m: closer than this two seats of a row are a pair
    constexpr double k_wanted_row = 3.2;    // m ahead of the craft's middle: windows ahead to look out of, clear of the wings
    constexpr double k_row_worth  = 60.0;   // s nearer noon that a row a metre nearer that is worth
    const auto& seats = craft.shape().seats;
    std::optional<Opening> best;
    double best_off = std::numeric_limits<double>::max();
    for (int c = 0; c < static_cast<int>(craft.count()); ++c) {
        if (craft.service(c) != CraftService::Pads || craft.pad(c) != pad) continue;
        Opening o;
        double  row = std::numeric_limits<double>::max();
        for (int a = 0; a < static_cast<int>(seats.size()); ++a) {
            if (!seat_taken(craft_key(c), a, k_craft_riders)) continue;
            const world::Seat& q = seats[static_cast<size_t>(a)];
            for (int w = 0; w < static_cast<int>(seats.size()); ++w) {
                const world::Seat& p = seats[static_cast<size_t>(w)];
                if (p.x < 0) continue;      // on the right: the left looks out on the end dome half the way
                if (p.y != q.y || std::fabs(p.x) <= std::fabs(q.x) || std::fabs(p.x - q.x) > k_abreast) continue;
                if (seat_taken(craft_key(c), w, k_craft_riders) || std::fabs(p.y - k_wanted_row) >= row) continue;
                row        = std::fabs(p.y - k_wanted_row);
                o.seat     = w;
                o.his_seat = a;
            }
        }
        if (o.seat < 0) continue;
        // Halfway down at noon, or as near as one of a day's worth of flights comes to it. Never before the clock's 0.
        const double half = 0.5 * craft.leg(c, CraftPhase::Out);
        for (int n = 0; n < 24; ++n) {
            const double t   = craft.release(c) + craft.start(c, CraftPhase::Out) + n * craft.cycle(c);
            const double off = std::fabs(std::remainder(t + half, day)) + k_row_worth * row;
            if (t < lead || off >= best_off) continue;
            best_off  = off;
            o.craft   = c;
            o.out     = t;
            o.start   = t - lead;
            best      = o;
        }
    }
    if (!best) return best;
    // In front of its bay's gate, on the side away from the trap door. The drum turns, so the place is asked for where it is now.
    constexpr double k_back = 4.2;      // m from the glass; the bulkhead with its doorway is 6 m from it
    const int        bay    = craft.bay_of(best->craft);
    const double     now    = hubs.clock;
    const auto       gate   = craft.gate_point(bay, now);
    const double     away   = craft.trap_point(bay, now).z > gate.z ? -1.0 : 1.0;
    const auto       at     = [&](double back) {
        double x, y, alt;
        craft.frame().to_map({gate.x, gate.y, gate.z + away * back}, x, y, alt);
        return hubs.find(x, y, alt);
    };
    const auto near = at(0.5), far = at(k_back);
    if (!near || !far) return std::nullopt;
    best->gate.at     = *far;
    best->gate.at.alt = 0;
    best->gate.yaw    = std::atan2(near->x - far->x, near->y - far->y);
    return best;
}

} // namespace game
