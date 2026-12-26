#pragma once

#include <cmath>

#include "physics/collision_world.h"

namespace physics {

// The small-frame contact maths that the walking capsule (character.cpp) and the floating body
// (float_body.cpp) share.
struct V3
{
    float x, y, z;
};

inline V3    operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3    operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3    operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3    cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(V3 a) { return std::sqrt(dot(a, a)); }
inline V3    load(const float* p) { return {p[0], p[1], p[2]}; }

struct Contact
{
    V3    normal;   // out of the surface, toward the capsule
    float depth;
    V3    point{0, 0, 0};    // on the triangle
    float face_z = 0;        // |z| of the triangle's own normal: 1 is level
};

// Closest point on triangle abc to p.
V3 closest_on_triangle(V3 p, V3 a, V3 b, V3 c);

// Penetration of the capsule (segment s0s1, radius r) into triangle abc, if any.
bool capsule_triangle(V3 s0, V3 s1, float r, const Tri& t, Contact& out);

} // namespace physics
