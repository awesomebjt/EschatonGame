#pragma once

#include <cmath>

namespace physics {

// Pseudoforces in the habitat's rotating frame, in local map axes: x around the
// circumference (the direction the floor moves), y along the axis, z up (toward
// the axis).
//
// With the floor moving toward +x the angular velocity is −ω ŷ, so
//   Coriolis    a = −2 ω⃗ × v = 2ω (v_z, 0, −v_x)
//   centrifugal a = −ω² r ẑ, r = R − alt
// Moving spinward (+x) presses you into the floor; rising drifts you spinward;
// motion along the axis is untouched. The second cylinder counter-rotates: its
// floor moves toward −x, spin = −1, and the first two are the other way about.
// Its spinward is −x: code that means "toward +x" says so, or takes `spin`.
//
// These axes turn with a body that moves around the circumference, which adds
//   a = (v_x v_z / r, 0, −v_x² / r)
// so a body at rest on something moving at v_x weighs (ωr + v_x)² / r. It is nothing to a
// walker (4 mm/s² at 4 m/s) and a fifth of a g on a train at 90 m/s.
struct RotatingFrame
{
    double omega = 0;    // rad/s
    double radius = 0;   // floor radius, m
    double spin = 1;     // +1: floor moves toward +x

    // `spin`: which way it turns, world::Manifest::spin.
    static RotatingFrame for_radius(double radius, double spin = 1.0, double g = 9.81)
    {
        return {std::sqrt(g / radius), radius, spin < 0 ? -1.0 : 1.0};
    }
    // rad/s, below 0 where the floor moves toward −x.
    double rate() const { return omega * spin; }

    // Acceleration on a free body at `alt` metres off the floor moving at `v`.
    void acceleration(double alt, const float v[3], double out[3]) const
    {
        const double w = rate();
        const double r = radius - alt;
        out[0] = (2.0 * w + v[0] / r) * v[2];
        out[1] = 0.0;
        out[2] = -(2.0 * w + v[0] / r) * v[0] - omega * omega * r;
    }
};

} // namespace physics
