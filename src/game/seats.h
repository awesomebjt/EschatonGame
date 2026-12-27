#pragma once

#include <cstdint>
#include <vector>

#include "world/train_shape.h"

namespace game {

// Who sits where. The seats in the trains and craft are partly taken by people who ride them, a share of
// each vehicle's seats chosen by a hash of the vehicle and the seat, so every client agrees without a word
// sent and the player can't sit on anyone (game::sit, render::PeopleRenderer).
inline constexpr float k_train_riders = 0.35f;
inline constexpr float k_craft_riders = 0.40f;

inline uint32_t train_key(int train) { return static_cast<uint32_t>(train); }
inline uint32_t craft_key(int craft) { return 0x40000000u + static_cast<uint32_t>(craft); }

bool seat_taken(uint32_t vehicle, int seat, float share);

// The seat next to one, no aisle between them; -1 if there is none.
int seat_beside(const std::vector<world::Seat>& seats, int seat);

// Whether somebody rides there. With `pairs`, nobody rides beside a free seat, so that whoever sits down has a free one next to them:
// the story keeps the craft like that until Thad Martin has taken it (game/opening.h).
bool rider_in(const std::vector<world::Seat>& seats, uint32_t vehicle, int seat, float share, bool pairs);

// The free seat the eyes are on within `reach`: eye and look direction in the vehicle's own metres (those
// the seats are in). −1 for none.
int seat_in_view(const std::vector<world::Seat>& seats, uint32_t vehicle, float share, const double eye[3],
                 const double dir[3], double reach = 2.5, bool pairs = false);

// The free seat nearest a place in the vehicle; −1 if every one is taken.
int nearest_free_seat(const std::vector<world::Seat>& seats, uint32_t vehicle, float share, double x, double y, bool pairs = false);

} // namespace game
