#include "game/seats.h"

#include <cmath>
#include <limits>

namespace game {

bool seat_taken(uint32_t vehicle, int seat, float share)
{
    uint32_t h = vehicle * 0x9E3779B1u ^ (static_cast<uint32_t>(seat) + 0x7F4A7C15u) * 0x85EBCA77u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return static_cast<float>(h >> 8) * (1.0f / 16777216.0f) < share;
}

int seat_beside(const std::vector<world::Seat>& seats, int seat)
{
    constexpr double k_abreast = 0.7;       // m
    const world::Seat& p = seats[static_cast<size_t>(seat)];
    for (int k = 0; k < static_cast<int>(seats.size()); ++k) {
        const world::Seat& q = seats[static_cast<size_t>(k)];
        if (k != seat && q.y == p.y && q.x * p.x > 0 && std::fabs(q.x - p.x) < k_abreast) return k;
    }
    return -1;
}

bool rider_in(const std::vector<world::Seat>& seats, uint32_t vehicle, int seat, float share, bool pairs)
{
    if (!seat_taken(vehicle, seat, share)) return false;
    const int next = pairs ? seat_beside(seats, seat) : -1;
    return next < 0 || seat_taken(vehicle, next, share);
}

int seat_in_view(const std::vector<world::Seat>& seats, uint32_t vehicle, float share, const double eye[3],
                 const double dir[3], double reach, bool pairs)
{
    // A seat is what is over its cushion, where someone's middle would be: the nearest along the look of
    // those the look passes within half a seat's width of.
    constexpr double k_aim = 0.35, k_over = 0.30;
    int    best = -1;
    double best_t = std::numeric_limits<double>::max();
    for (size_t k = 0; k < seats.size(); ++k) {
        const world::Seat& q = seats[k];
        const double p[3] = {q.x - eye[0], q.y - eye[1], q.z + k_over - eye[2]};
        const double t = p[0] * dir[0] + p[1] * dir[1] + p[2] * dir[2];
        if (t < 0.2 || t > reach || t >= best_t) continue;
        const double off[3] = {p[0] - t * dir[0], p[1] - t * dir[1], p[2] - t * dir[2]};
        if (off[0] * off[0] + off[1] * off[1] + off[2] * off[2] > k_aim * k_aim) continue;
        if (rider_in(seats, vehicle, static_cast<int>(k), share, pairs)) continue;
        best   = static_cast<int>(k);
        best_t = t;
    }
    return best;
}

int nearest_free_seat(const std::vector<world::Seat>& seats, uint32_t vehicle, float share, double x, double y, bool pairs)
{
    int    best = -1;
    double best_d = std::numeric_limits<double>::max();
    for (size_t k = 0; k < seats.size(); ++k) {
        const double d = std::hypot(seats[k].x - x, seats[k].y - y);
        if (d < best_d && !rider_in(seats, vehicle, static_cast<int>(k), share, pairs)) {
            best   = static_cast<int>(k);
            best_d = d;
        }
    }
    return best;
}

} // namespace game
