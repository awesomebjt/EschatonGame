#pragma once

#include <cmath>

namespace world {

// The habitat's hull: the cylinder from y = 0 to map_h, closed at each end by a
// hemisphere of the cylinder's radius R (a gas-tank shape). In map coordinates a
// point beyond an end is inside the hull while its distance from that cap's centre
// (on the axis, in the end plane) is at most R; between the ends, everything below
// the axis is inside.
struct HullPush
{
    bool   moved = false;
    double n_y = 0, n_alt = 0;   // outward hull normal at the result, map (y, alt) components
};

// Moves (y, alt) back inside the hull by at least `margin` metres if a cap has been
// crossed, and reports the outward normal so callers can drop velocity into the hull.
inline HullPush clamp_to_hull(double& y, double& alt, double radius, double map_h, double margin)
{
    HullPush out;
    const double sign = y < 0.0 ? -1.0 : 1.0;
    const double u    = y < 0.0 ? -y : y - map_h;     // metres beyond the nearer end
    if (u <= 0.0) return out;
    const double rho = radius - alt;                  // distance from the axis
    const double d   = std::hypot(u, rho);
    const double lim = radius - margin;
    if (d <= lim || d <= 0.0) return out;
    const double k = lim / d;
    y          = y < 0.0 ? -u * k : map_h + u * k;
    alt        = radius - rho * k;
    out.moved  = true;
    out.n_y    = sign * u / d;
    out.n_alt  = -rho / d;
    return out;
}

// Altitude of the cap's inner surface `u` metres beyond an end (0 at the end, R at
// the pole).
inline double cap_altitude(double u, double radius)
{
    if (u <= 0.0) return 0.0;
    if (u >= radius) return radius;
    return radius - std::sqrt(radius * radius - u * u);
}

// How high free flight may go at map y: 100 m short of the axis, clear of the light column,
// while it runs overhead; beyond its ends, which stop `column_gap` short of each apex, nearly to
// the axis, into the hubs. Not to it: map space is polar, and there every direction is up.
inline double flight_ceiling(double y, double radius, double map_h, double column_gap)
{
    const double u = y < 0.0 ? -y : y - map_h;     // metres beyond the nearer end
    return u > radius - column_gap ? radius - 0.5 : radius - 100.0;
}

} // namespace world
