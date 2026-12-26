#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>

namespace render {

// Render-space position (shaders/cylinder.sh) of a map-space offset from the camera.
inline void cyl_position(double R, double cam_alt, double dx, double dy, double z, float out[3])
{
    const double theta = dx / R;
    const double r     = R - z;
    const double sh    = std::sin(0.5 * theta);
    out[0] = static_cast<float>(r * std::sin(theta));
    out[1] = static_cast<float>(z - cam_alt + 2.0 * r * sh * sh);
    out[2] = static_cast<float>(dy);
}

// For drawing things as water mirrors them: the water's altitude, and how far from the camera anything is mirrored.
struct Mirrored
{
    float level = 0, reach = 0;
};

// The four side planes of a view-projection matrix (bx: row vectors, clip = v · M),
// as (a, b, c, d) with a unit normal pointing into the frustum. Near and far are
// left out: the projection is infinite, and nothing in the habitat is more than
// ~40 km away.
inline void frustum_planes(const float m[16], float planes[4][4])
{
    for (int p = 0; p < 4; ++p) {
        const int   axis = p / 2;              // 0: x, 1: y
        const float sign = (p % 2) ? -1.0f : 1.0f;
        float n = 0;
        for (int k = 0; k < 4; ++k) {
            planes[p][k] = m[k * 4 + 3] + sign * m[k * 4 + axis];
            if (k < 3) n += planes[p][k] * planes[p][k];
        }
        n = 1.0f / std::sqrt(std::max(n, 1e-20f));
        for (int k = 0; k < 4; ++k) planes[p][k] *= n;
    }
}

inline bool sphere_visible(const float planes[4][4], const float c[3], float radius)
{
    for (int p = 0; p < 4; ++p)
        if (planes[p][0] * c[0] + planes[p][1] * c[1] + planes[p][2] * c[2] + planes[p][3] < -radius)
            return false;
    return true;
}

// What is in view, for culling: the camera's, made from its matrix, or outdoors as it shows through the openings of the
// place one is in (openings.h), a narrower view to each.
class Sight
{
public:
    static constexpr int k_most = 16;

    Sight() = default;
    Sight(const float view_proj[16]) { add(view_proj); }       // implicit: a camera's matrix will do for one

    void add(const float view_proj[16])
    {
        if (m_count < k_most) frustum_planes(view_proj, m_views[static_cast<size_t>(m_count++)].planes);
    }
    bool none() const { return m_count == 0; }
    bool full() const { return m_count == k_most; }

    bool sees(const float c[3], float radius) const
    {
        for (int k = 0; k < m_count; ++k)
            if (sphere_visible(m_views[static_cast<size_t>(k)].planes, c, radius)) return true;
        return false;
    }

private:
    struct View { float planes[4][4]; };
    std::array<View, k_most> m_views;
    int                      m_count = 0;
};

// A sphere round something on the cylinder: its centre in map space (or relative to a chunk's
// or a group's centre), its radius in render-space metres. The cylinder looks the same from
// everywhere on it, so a sphere worked out once holds wherever the camera goes.
struct CylSphere
{
    double x = 0, y = 0, z = 0;
    float  radius = -1;   // negative: nothing in it
};

// Round everything within a box of map space, less than half the circumference wide. A point's
// distance from the centre grows with its offsets around and along, and along a radius it is
// largest at one of the ends, so the box's corners decide.
inline CylSphere cyl_box_sphere(double R, const double lo[3], const double hi[3])
{
    CylSphere s;
    s.x = 0.5 * (lo[0] + hi[0]);
    s.y = 0.5 * (lo[1] + hi[1]);
    const double hx = hi[0] - s.x, hy = hi[1] - s.y;
    // Halfway up between the floor's lowest point, in the middle, and the top of the sides,
    // which the curve lifts.
    s.z = 0.5 * (lo[2] + hi[2] + (R - hi[2]) * (1.0 - std::cos(hx / R)));
    for (const double z : {lo[2], hi[2]}) {
        float p[3];
        cyl_position(R, s.z, hx, hy, z, p);
        s.radius = std::max(s.radius, std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]));
    }
    return s;
}

// Chunk position uniform (u_camChunk) for a point in map space.
inline void chunk_uniform(double x, double y, double chunk_x, double chunk_y, float out[4])
{
    const double col = std::floor(x / chunk_x);
    const double row = std::floor(y / chunk_y);
    out[0] = static_cast<float>(col);
    out[1] = static_cast<float>(row);
    out[2] = static_cast<float>(x - (col + 0.5) * chunk_x);
    out[3] = static_cast<float>(y - (row + 0.5) * chunk_y);
}

} // namespace render
