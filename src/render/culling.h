#pragma once

#include <algorithm>
#include <cmath>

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
