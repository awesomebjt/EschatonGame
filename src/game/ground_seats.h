#pragma once

#include <cstddef>
#include <optional>
#include <vector>

#include "world/formats.h"
#include "world/world_loader.h"

namespace game {

class StreetLife;

// A place to sit that stands still: a bench, or a chair, booth, stool or sofa in a diner, restaurant or hall (a module
// type's `seats`, tools/module_seats.py). In map metres, z of the cushion.
struct GroundSeat
{
    double x = 0, y = 0;
    float  z = 0, floor = 0;    // floor: what its feet stand on
    float  yaw = 0;             // the way one faces, as the camera's
};

class GroundSeats
{
public:
    // Adds the seats of one block's modules.
    void   add(const world::Manifest& m, const world::BridgeManifest& block, const std::vector<std::vector<world::BridgeInstance>>& modules);
    void   clear() { m_seats.clear(); m_sorted = true; }
    size_t count() const { return m_seats.size(); }

    // The free seat the eyes at map (x, y, alt) are on, looking along `dir` (map axes), within reach. Taken is a seat
    // that street life has someone on.
    std::optional<GroundSeat> in_view(double x, double y, double alt, const double dir[3], const StreetLife* life,
                                      double reach = 2.5) const;

private:
    mutable std::vector<GroundSeat> m_seats;    // by y, once asked
    mutable bool                    m_sorted = true;
};

} // namespace game
