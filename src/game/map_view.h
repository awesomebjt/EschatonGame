#pragma once

#include <string>
#include <vector>

namespace game {

// What the player does with the tablet's map (docs/decisions/0038-tablet-map.md), in map metres.
struct MapView
{
    double dx = 0, dy = 0;          // how far the middle of the view is moved off them
    bool   marked = false;          // they have marked a place, and are shown the way to it
    double mark_x = 0, mark_y = 0;

    struct Place { std::string name; double x = 0, y = 0; };
    std::vector<Place> places;      // the landmarks named on it
};

} // namespace game
