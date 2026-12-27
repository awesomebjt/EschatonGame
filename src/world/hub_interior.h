#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "world/screen.h"

namespace world {

// A box (x0, x1, y0, y1, z0, z1).
using HubBox = std::array<float, 6>;

// One kind of furniture: its collision boxes in its own frame (x across it, its front toward −y,
// z up from the floor), and whether it is bent onto the floor vertex by vertex (paint on it) rather
// than standing on it rigidly, as buildings do.
struct HubProp
{
    std::string         name;
    std::vector<HubBox> boxes;
    bool                curve = false;
    std::vector<Screen> screens;            // what the game writes on it
};

// A piece of furniture in place: at (x, y) of the drum's map, its local x turned `heading` radians
// from the map's x toward its y.
struct HubPlaced
{
    int    prop = 0;
    double x = 0, y = 0, heading = 0;
};

// Somebody who waits there to be talked to: what the story calls them, which model of the crowd's they look like, and where.
struct HubPerson
{
    std::string name, look;
    uint8_t     seed = 0;                   // their colours
    bool        sits = false;
    double      x = 0, y = 0, z = 0, yaw = 0;   // in the drum's map; the yaw as the view's
};

struct HubEndInterior
{
    std::string            name;
    bool                   lit = false;   // the south hub is dark
    std::vector<HubBox>    walls;         // the floor, ceiling, steel wall, bulkhead and glass; the map's axes
    std::vector<HubPlaced> props;
    std::vector<HubPerson> people;
    bool                   has_spawn = false;
    double                 spawn[3]  = {0, 0, 0};   // x, y and the view's yaw
};

// What stands on the hubs' drums' floors and what one walks into there (interior.json beside the hub
// models, tools/hub_interior.py), in each drum's own map (world::DrumMap).
struct HubInterior
{
    double floor_radius = 0;
    double wrap         = 0;          // the floor's circumference
    double ceiling      = 0;          // its height over the floor
    double depth[2]     = {0, 0};     // the walkable length, in from the apex
    double light_from   = 0;          // where the light column's glow begins, past its cap
    std::vector<HubProp>        props;
    std::vector<HubEndInterior> ends; // as the manifest's hubs.ends

    int prop_index(const std::string& name) const;
};

// interior.json from `dir` (assets/models/hub/). Empty, with a message, if it is missing or doesn't
// fit `ends` (the manifest's hubs' names, in order): nothing in the hubs then collides.
std::optional<HubInterior> load_hub_interior(const std::string& dir, const std::vector<std::string>& ends);

// A placed prop's box in the drum's map: the eight corners of the oriented box, x and y turned by the
// heading about (x, y); z as it is.
void placed_box_corners(const HubPlaced& p, const HubBox& b, double out[8][3]);

} // namespace world
