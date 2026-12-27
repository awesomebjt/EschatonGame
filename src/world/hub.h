#pragma once

#include <cmath>
#include <numbers>

#include "world/wrap.h"

namespace world {

// The frame of a hub at an apex (docs/decisions/0015-hubs-at-the-apexes.md): Cartesian, in true
// metres, the origin at the apex on the axis, z along the axis into the habitat, x and y across it,
// right-handed. Map space can't stand in for it: it is polar, and near the axis a metre round is
// many on the map.
//
// Both go through the habitat's own Cartesian frame H, which turns with it: H = (r sin θ, −r cos θ,
// map y), θ = map x / R, r = R − alt, so the floor under map x = 0 is at (0, −R) and the floor
// moves toward +H.x as it spins. With s = HubEnd::inward (−1 at the north end, where going in is
// going down map y), a hub has
//     x = H.x,   y = s·H.y,   z = s·(H.z − apex_y).
struct HubPoint { double x = 0, y = 0, z = 0; };

struct HubFrame
{
    double radius = 0;      // the habitat's, R
    double apex_y = 0;      // map y of the apex
    int    inward = 1;      // HubEnd::inward

    HubPoint from_map(double map_x, double map_y, double alt) const
    {
        const double theta = map_x / radius, r = radius - alt;
        const double s     = inward;
        return {r * std::sin(theta), -s * r * std::cos(theta), s * (map_y - apex_y)};
    }

    void to_map(const HubPoint& p, double& map_x, double& map_y, double& alt) const
    {
        const double s = inward;
        const double hx = p.x, hy = s * p.y;
        map_x = wrap_x(radius * std::atan2(hx, -hy));
        alt   = radius - std::hypot(hx, hy);
        map_y = apex_y + s * p.z;
    }

    // A direction in the hub's frame, in the local map axes (spinward, along +map y, up toward the
    // axis) at map x.
    void dir_to_local(const HubPoint& d, double map_x, double out[3]) const
    {
        const double theta = map_x / radius, s = inward;
        const double hx = d.x, hy = s * d.y, hz = s * d.z;
        out[0] = hx * std::cos(theta) + hy * std::sin(theta);
        out[1] = hz;
        out[2] = hy * std::cos(theta) - hx * std::sin(theta);
    }

    // The other way: a direction in the local map axes at map x, in the hub's frame.
    HubPoint dir_from_local(const double l[3], double map_x) const
    {
        const double theta = map_x / radius, s = inward;
        const double hx = l[0] * std::cos(theta) - l[2] * std::sin(theta);
        const double hy = l[0] * std::sin(theta) + l[2] * std::cos(theta);
        return {hx, s * hy, s * l[1]};
    }
};

// A hub's axes and origin in render space (shaders/cylinder.sh: the camera at the origin and at
// θ = 0, +x around, +y toward the axis, +z along +map y), for a camera at map (x, y, alt). Not a
// mirror: map space's axes (x around, y along, z up) are, so what is drawn in this frame culls the
// other way round from the buildings.
struct HubBasis
{
    double x[3], y[3], z[3], origin[3];
};

inline HubBasis hub_basis(const HubFrame& f, double cam_x, double cam_y, double cam_alt)
{
    const double theta = cam_x / f.radius, c = std::cos(theta), sn = std::sin(theta), s = f.inward;
    return {{c, -sn, 0}, {s * sn, s * c, 0}, {0, 0, s}, {0, f.radius - cam_alt, f.apex_y - cam_y}};
}

// How far the drum has turned about the hub's z, relative to the shell, at time t (s, the server's
// clock in a session): it spins `spin` rad/s and the habitat `omega`, the same way (both below 0 where the floor runs toward −x), so it gains
// spin − omega on the shell. In the hub's frame that way round is −z at the north end, where the
// frame is the habitat's turned over.
inline double drum_angle(double spin, double omega, int inward, double t)
{
    const double turns = (spin - omega) * t;
    constexpr double k_turn = 2.0 * std::numbers::pi;
    return inward * (turns - k_turn * std::floor(turns / k_turn));
}

// A hub point turned by `angle` about the hub's z: the drum's own frame (its models') to the hub's.
inline HubPoint turn_about_z(const HubPoint& p, double angle)
{
    const double c = std::cos(angle), sn = std::sin(angle);
    return {c * p.x - sn * p.y, sn * p.x + c * p.y, p.z};
}

// A drum's own map (tools/hub_interior.py), where its walkers are simulated and its furniture laid
// out: the habitat's map space shrunk onto the drum. x is metres round its floor the way map x runs,
// which is spinward in the first cylinder and against it in the second, wrapping at 2π × floor_radius; y is map y less the apex's; alt is up from
// its floor, toward the axis. So its axes point where the habitat's local map axes do, and a view's
// yaw and pitch, and its up, carry over unchanged; it is a mirror of the hub's frame, as map space
// is of H.
//
// In the drum's own frame, at s = inward, a point is at angle α = s·x / floor_radius about z, at
// ρ = floor_radius − alt from the axis, and z = s·y.
struct DrumMap
{
    double floor_radius = 0;
    int    inward       = 1;

    double wrap() const { return 2.0 * std::numbers::pi * floor_radius; }

    HubPoint to_drum(double x, double y, double alt) const
    {
        const double a = inward * x / floor_radius, rho = floor_radius - alt;
        return {rho * std::cos(a), rho * std::sin(a), inward * y};
    }

    void from_drum(const HubPoint& p, double& x, double& y, double& alt) const
    {
        const double w = wrap();
        x   = std::fmod(inward * std::atan2(p.y, p.x) * floor_radius + w, w);
        y   = inward * p.z;
        alt = floor_radius - std::hypot(p.x, p.y);
    }

    // The map's axes at x, in the drum's frame: round (x), along (y), up.
    void axes(double x, double ax[3], double ay[3], double up[3]) const
    {
        const double a = inward * x / floor_radius, c = std::cos(a), sn = std::sin(a);
        ax[0] = -inward * sn; ax[1] = inward * c; ax[2] = 0;
        ay[0] = 0;            ay[1] = 0;          ay[2] = inward;
        up[0] = -c;           up[1] = -sn;        up[2] = 0;
    }
};

} // namespace world
