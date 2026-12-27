#pragma once

#include <cmath>

namespace world {

// The habitat's air: what one falls through (physics/character.cpp) and what the haze is made of
// (render's FogParams, shaders/fog.sh).
//
// It turns with the habitat, so r metres from the axis it moves spinward at ω r: 198 m/s at the
// floor, next to nothing beside the light column. In the habitat's own frame, which positions and
// velocities are in, that is standing still but for a light wind aloft (`wind`), and drag is against a body's velocity
// through it.
//
// Its own weight presses it outward. The centrifugal gradient makes that
//   density = floor density · exp(−(R / 2H)(1 − r² / R²))
// with H the scale height: 21% thinner at the axis than at the floor.
struct Air
{
    static constexpr double k_pressure     = 1.5;      // atmospheres at the floor
    static constexpr double k_scale_height = 8400.0;   // m: kT / mg at 15 °C and 1 g
    static constexpr double k_atmosphere   = 1.225;    // kg/m³ at 1 atm and 15 °C
    static constexpr double k_wind         = 5.0;      // m/s spinward aloft, which carries the clouds (CloudParams::wind_x)

    // How fast the air goes spinward over the floor, m/s: still in the streets, the clouds' wind from 1,000 m up, and
    // still again toward the axis, where it has nowhere to go.
    // `spin` (physics::RotatingFrame) gives it its sign along map x.
    static double wind(double alt, double spin)
    {
        const auto step = [](double a, double b, double x) {
            const double t = x <= a ? 0.0 : x >= b ? 1.0 : (x - a) / (b - a);
            return t * t * (3.0 - 2.0 * t);
        };
        return spin * k_wind * step(150.0, 1000.0, alt) * (1.0 - step(2300.0, 3300.0, alt));
    }

    // kg/m³ at `alt` metres off the floor of a habitat of this radius.
    static double density(double alt, double radius)
    {
        const double q = (radius - alt) / radius;
        return k_atmosphere * k_pressure * std::exp(-radius / (2.0 * k_scale_height) * (1.0 - q * q));
    }
};

} // namespace world
