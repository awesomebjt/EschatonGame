#include "game/opening.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "game/craft.h"
#include "game/seats.h"

namespace game {

namespace {

constexpr double k_pace = 1.45;         // m/s
constexpr double k_sit  = 0.7;          // s to get down into the seat
constexpr double k_from = 12.5;         // m ahead of the craft's middle: past the gate, where the passengers wait

// His way from there to beside his row: the points where it bends, in the plane of the cabin's middle, y and z.
struct Way { double y[4], z[4], long_ = 0, part[3]; };

Way way_to(const world::CraftShape& shape, const world::Seat& q)
{
    // The ramp lies from the sill to the ground, as long as the door is high.
    const double length = shape.door[5] - shape.door[2];
    const double foot   = shape.hinge[0] + length * std::sin(std::fabs(double{shape.open}));
    Way w{{k_from, foot, shape.hinge[0], q.y}, {0, 0, shape.floor, shape.floor}, 0, {}};
    for (int k = 0; k < 3; ++k) w.long_ += w.part[k] = std::hypot(w.y[k + 1] - w.y[k], w.z[k + 1] - w.z[k]);
    return w;
}

} // namespace

std::optional<ArrivalFromEarth> arrive_from_earth(const CraftSystem& craft, double hour, double day)
{
    const int f = craft.ferry();
    if (f < 0) return std::nullopt;
    const world::CraftShape& shape = craft.shape(f);
    ArrivalFromEarth a;
    a.craft = f;
    double best = 1e9;
    for (int k = 0; k < 100; ++k) {
        const double in    = craft.release(f) + craft.start(f, CraftPhase::Arrive) + k * craft.cycle(f);
        const double wrong = std::fabs(std::remainder(in + craft.leg(f, CraftPhase::Arrive) - hour, day));
        if (in > k_visit_lead + k_approach && wrong < best - 1.0) best = wrong, a.hatch = in, a.clock = in - k_visit_lead - k_approach;
    }
    // The second row from the door, at the side.
    double front = -1e9, side = 0;
    for (const world::Seat& s : shape.seats) front = std::max(front, double(s.y)), side = std::max(side, double(s.x));
    a.seat = nearest_free_seat(shape.seats, craft_key(f), k_craft_riders, side, front - 1.0, true);
    if (a.seat < 0) return std::nullopt;
    return a;
}

std::optional<Opening> join_flight(const CraftSystem& craft, int which, int seat, double clock)
{
    const auto& seats = craft.shape(which).seats;
    if (which < 0 || which >= static_cast<int>(craft.count()) || seat < 0 || seat >= static_cast<int>(seats.size())) return std::nullopt;
    if (craft.bay_of(which) < 0 || craft.phase(which, clock) != CraftPhase::Bay) return std::nullopt;
    Opening o;
    o.craft    = which;
    o.seat     = seat;
    o.his_seat = seat_beside(seats, seat);
    if (o.his_seat < 0) return std::nullopt;
    const double out = craft.release(which) + craft.start(which, CraftPhase::Out), cycle = craft.cycle(which);
    o.out = out + cycle * std::ceil((clock - out) / cycle);
    // The nearer his row to the door, the sooner he is there.
    const double walk = way_to(craft.shape(which), seats[static_cast<size_t>(o.his_seat)]).long_ / k_pace + k_sit;
    o.walks  = o.out - clock > k_gate_shuts + k_his_walk;
    o.seated = o.walks ? clock + walk : clock;
    return o;
}

HisWalk his_walk(const world::CraftShape& shape, const Opening& o, double clock)
{
    const world::Seat& q    = shape.seats[static_cast<size_t>(o.his_seat)];
    const double       left = o.seated - clock;
    HisWalk h;
    if (left <= k_sit) {
        // Down from standing in the aisle beside the seat, eased.
        const double k = std::clamp(left / k_sit, 0.0, 1.0), e = k * k * (3 - 2 * k);
        h.sits = true;
        h.x    = q.x * (1 - e);
        h.y    = q.y;
        h.z    = q.z + 0.35 * e;
        h.fx   = q.fx;
        h.fy   = q.fy;
        return h;
    }
    const Way w    = way_to(shape, q);
    double    done = std::max(0.0, w.long_ - (left - k_sit) * k_pace);
    h.stride = 2.0 * std::numbers::pi * done / 1.39;        // vs_figure's stride
    h.fx     = 0;
    h.fy     = -1;
    for (int k = 0; k < 3; ++k) {
        if (done > w.part[k] && k < 2) {
            done -= w.part[k];
            continue;
        }
        const double u = std::min(1.0, done / w.part[k]);
        h.y = w.y[k] + u * (w.y[k + 1] - w.y[k]);
        h.z = w.z[k] + u * (w.z[k + 1] - w.z[k]);
        break;
    }
    return h;
}

} // namespace game
