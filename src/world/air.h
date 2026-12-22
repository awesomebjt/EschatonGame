#pragma once

#include <cmath>

namespace world {

// The habitat's air: what one falls through (physics/character.cpp) and what the haze is made of
// (render's FogParams, shaders/fog.sh).
//
// It turns with the habitat, so r metres from the axis it moves spinward at ω r: 198 m/s at the
// floor, next to nothing beside the light column. In the habitat's own frame, which positions and
// velocities are in, that is standing still, and drag is simply against a body's velocity.
//
// Its own weight presses it outward. The centrifugal gradient makes that
//   density = floor density · exp(−(R / 2H)(1 − r² / R²))
// with H the scale height: 21% thinner at the axis than at the floor.
struct Air
{
    static constexpr double k_pressure     = 1.5;      // atmospheres at the floor
    static constexpr double k_scale_height = 8400.0;   // m: kT / mg at 15 °C and 1 g
    static constexpr double k_atmosphere   = 1.225;    // kg/m³ at 1 atm and 15 °C

    // kg/m³ at `alt` metres off the floor of a habitat of this radius.
    static double density(double alt, double radius)
    {
        const double q = (radius - alt) / radius;
        return k_atmosphere * k_pressure * std::exp(-radius / (2.0 * k_scale_height) * (1.0 - q * q));
    }
};

} // namespace world
