#pragma once

#include <array>
#include <string>
#include <utility>
#include <vector>

#include "world/world_loader.h"

namespace game {

// The plant rooms under the skyscrapers (tools/cellar_shapes.py; docs/decisions/0048-cellars-and-the-first-work-order.md):
// where they are, the lifts down to them, and what in them can be looked at closely.
class Cellars
{
public:
    void   create(const world::Manifest& m, const std::vector<std::vector<world::BridgeInstance>>& modules);
    size_t count() const { return m_at.size(); }

    // The one a point is in, its lift's car included; -1 for none.
    int  in(double x, double y, double alt) const;
    // The one whose lift is nearest to a place on the map; -1 if there are none.
    int  nearest(double x, double y) const;
    // The one whose lift's doors in the lobby are looked at from (x, y, alt) along `dir`, within reach; -1.
    int  lift_in_view(double x, double y, double alt, const double dir[3]) const;
    // Whether one stands in cellar c's lift.
    bool in_car(int c, double x, double y, double alt) const;
    // What of cellar c is looked at, by its name in the manifest; empty for nothing.
    std::string point_in_view(int c, double x, double y, double alt, const double dir[3]) const;

    // Before the lift's doors in the lobby, or in it below, facing out: feet, and the camera's yaw.
    struct Place { double x = 0, y = 0, alt = 0; float yaw = 0; };
    Place lobby(int c) const { return place(c, "lobby"); }
    Place car(int c) const { return place(c, "car"); }
    // One of its points on the map, `alt` its own.
    Place place(int c, const std::string& point) const;

private:
    struct Cellar { double x, y, z, cos_r, sin_r; };
    std::array<double, 3>       local(const Cellar& c, double x, double y, double alt) const;
    const std::array<float, 4>* point(const std::string& name) const;

    std::vector<Cellar>                                      m_at;      // by y
    std::array<float, 6>                                     m_room{};
    std::vector<std::pair<std::string, std::array<float, 4>>> m_points;
};

} // namespace game
