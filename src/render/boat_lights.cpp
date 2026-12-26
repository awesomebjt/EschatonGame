#include "render/boat_lights.h"

#include <algorithm>
#include <cmath>

#include "game/street_life.h"
#include "render/world_renderer.h"
#include "world/wrap.h"

namespace render {

void BoatLights::submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, const FogParams& fog, const LightParams& light,
                        const game::StreetLife& life, double t)
{
    const double dark = std::clamp(static_cast<double>(light.beacons), 0.0, 1.0);
    if (dark < 0.05 || life.boat_count() == 0) return;
    constexpr double k_reach = 6000.0;      // m on the map: beyond, one of a city's lights
    constexpr double k_range = 1800.0;      // where distance has halved one
    static std::vector<game::MovingBoat> boats;
    static std::vector<PointLight>       out;
    boats.clear();
    out.clear();
    const double cam_x = world::wrap_x(cam.x);
    life.boats_near(cam_x, cam.y, k_reach, t, boats);
    float beta[3];
    fog.extinction(beta);
    const double falloff = fog.falloff(m_radius);
    for (const game::MovingBoat& b : boats) {
        const auto&  q    = life.boat_types()[b.type].lights;
        const double half = 0.5 * life.boat_types()[b.type].length;
        const double f[2] = {std::sin(b.yaw), std::cos(b.yaw)}, r[2] = {f[1], -f[0]};
        struct Light { double ahead, right, up, from, to; float rgb[3]; };      // seen from bearings `from` to `to`, degrees
        const Light lights[] = {{q[3], -q[1], q[2], -112.5, 1.0, {1.0f, 0.05f, 0.03f}}, {q[3], q[1], q[2], -1.0, 112.5, {0.05f, 1.0f, 0.32f}},
                                {0.0, 0.0, q[0], -112.5, 112.5, {1.0f, 0.95f, 0.84f}}, {0.1 - half, 0.0, 1.2, 112.5, 247.5, {1.0f, 0.95f, 0.84f}}};
        for (const Light& l : lights) {
            const double dx = world::wrap_dx(b.x - cam_x) + f[0] * l.ahead + r[0] * l.right, dy = b.y - cam.y + f[1] * l.ahead + r[1] * l.right;
            const double alt = b.alt + l.up;
            double bearing = std::atan2(-(dx * r[0] + dy * r[1]), -(dx * f[0] + dy * f[1])) * 57.29577951;     // of the eye from its bow
            if (l.to > 180 && bearing < 0) bearing += 360;
            const double seen = std::clamp((bearing - l.from) / 3.0, 0.0, 1.0) * std::clamp((l.to - bearing) / 3.0, 0.0, 1.0);
            if (seen <= 0) continue;
            const double th = dx / m_radius, rr = m_radius - alt, sh = std::sin(0.5 * th);      // as MonumentLights
            const double eye[3] = {rr * std::sin(th), alt - cam.alt + 2.0 * rr * sh * sh, dy};
            const double d   = std::sqrt(eye[0] * eye[0] + eye[1] * eye[1] + eye[2] * eye[2]);
            const double v   = 1.5 * dark * seen / (1.0 + (d / k_range) * (d / k_range));
            if (v < 0.01) continue;
            const double air = air_path(eye, m_radius, cam.alt, falloff);
            float rgb[3];
            for (int k = 0; k < 3; ++k) rgb[k] = static_cast<float>(l.rgb[k] * v * std::exp(-beta[k] * air));
            out.push_back({static_cast<float>(dx), static_cast<float>(dy), static_cast<float>(alt), 0.055f, rgb[0], rgb[1], rgb[2], 1.1f});
        }
    }
    m_points.submit(view, cam, m_radius, reversed_z, out);
}

} // namespace render
