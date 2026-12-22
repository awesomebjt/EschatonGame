#pragma once

#include <cmath>

#include "world/wrap.h"

namespace world {

// The frame of a straight, rigid thing standing on the floor at map x = anchor (the maglev's
// scaffolds): X metres toward +x from the plane through the axis there, Z metres up along that plane.
// On the floor it is the map; beside the axis, where a metre round is thirty on the map, it isn't.
struct RigidPoint { double x = 0, z = 0; };

inline RigidPoint to_rigid(double radius, double anchor, double map_x, double alt)
{
    const double phi = wrap_dx(map_x - anchor) / radius, r = radius - alt;
    return {r * std::sin(phi), radius - r * std::cos(phi)};
}

inline void from_rigid(double radius, double anchor, RigidPoint p, double& map_x, double& alt)
{
    const double up = radius - p.z;
    map_x = wrap_x(anchor + radius * std::atan2(p.x, up));
    alt   = radius - std::hypot(p.x, up);
}

} // namespace world
