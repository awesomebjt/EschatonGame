#include "render/craft_lights.h"

#include <algorithm>
#include <cmath>

#include "game/craft.h"
#include "render/world_renderer.h"
#include "world/wrap.h"

namespace render {

namespace {

using Kind = world::CraftLight::Kind;

// level: its brightness at night (over 1 saturates the core and widens the halo) and by day; core_m and
// core_px as MonumentLights has them; range: where distance has halved it. Real ones are seen from
// 5 km (navigation lights) to 30 (strobes); these are a little stronger, to stand out from the city.
struct LightClass
{
    float night, day, core_m, core_px, range;
    float rgb[3];
};
constexpr LightClass k_class[] = {
    {2.4f, 0.80f, 0.15f, 1.60f, 10000.0f, {1.00f, 0.05f, 0.03f}},   // left
    {2.4f, 0.80f, 0.15f, 1.60f, 10000.0f, {0.05f, 1.00f, 0.32f}},   // right
    {2.0f, 0.70f, 0.15f, 1.50f, 10000.0f, {1.00f, 0.96f, 0.88f}},   // tail
    {4.5f, 2.00f, 0.22f, 2.10f, 16000.0f, {1.00f, 0.07f, 0.03f}},   // beacon
    {7.0f, 3.50f, 0.25f, 2.50f, 24000.0f, {0.92f, 0.96f, 1.00f}},   // strobe
    {6.0f, 3.00f, 0.30f, 2.50f, 24000.0f, {1.00f, 0.97f, 0.90f}},   // landing
};

double smoothstep(double a, double b, double x)
{
    const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// A flash of `len` seconds from `at`, `u` seconds into its period; no shorter than a few frames, or some
// frames would miss it.
double flash(double u, double at, double len)
{
    return smoothstep(at, at + 0.2 * len, u) * (1.0 - smoothstep(at + 0.4 * len, at + len, u));
}

constexpr double k_beacon_period = 1.2, k_strobe_period = 1.5;

} // namespace

void CraftLights::submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, const FogParams& fog,
                         const LightParams& light, const game::CraftSystem& craft)
{
    m_drawn = 0;
    if (!enabled || !craft.enabled()) return;
    float beta[3];
    fog.extinction(beta);
    const double falloff = fog.falloff(m_radius);
    const double R       = m_radius;
    const double cam_x   = world::wrap_x(cam.x);
    const double t       = craft.clock;
    const double dark    = std::clamp(static_cast<double>(light.beacons), 0.0, 1.0);
    const world::HubPoint eye = craft.frame().from_map(cam_x, cam.y, cam.alt);

    std::vector<PointLight> out;
    out.reserve(craft.count() * craft.shape().lights.size());
    for (int c = 0; c < static_cast<int>(craft.count()); ++c) {
        const game::CraftPose p      = craft.pose(c, t);
        const bool            flying = !p.docked && !p.landed;
        const double          fans   = craft.fans(c, t);
        // Each craft at a place of its own in the beat.
        const double phase = std::fmod(c * 0.6180339887, 1.0);
        for (const world::CraftLight& l : craft.shape().lights) {
            const double at[3] = {l.at[0], l.at[1], l.at[2]};
            const world::HubPoint q = game::CraftSystem::to_hub(p, at);
            // The way to the eye, in the craft's axes.
            const double e[3] = {eye.x - q.x, eye.y - q.y, eye.z - q.z};
            const double d    = std::max(std::sqrt(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]), 1e-3);
            double right = 0, ahead = 0;
            for (int k = 0; k < 3; ++k) {
                right += e[k] * p.right[k] / d;
                ahead += e[k] * p.fwd[k] / d;
            }
            const double bearing = std::atan2(right, ahead) * 57.29577951;   // 0 ahead, 90 to its right
            double b = 1;
            switch (l.kind) {
            case Kind::Left:   b = smoothstep(-113.0, -107.0, bearing) * (1.0 - smoothstep(-1.0, 2.0, bearing)); break;
            case Kind::Right:  b = smoothstep(-2.0, 1.0, bearing) * (1.0 - smoothstep(107.0, 113.0, bearing)); break;
            case Kind::Tail:   b = smoothstep(107.0, 113.0, std::abs(bearing)); break;
            case Kind::Beacon: b = fans * flash(std::fmod(t + phase * k_beacon_period, k_beacon_period), 0.0, 0.35); break;
            case Kind::Strobe: {
                const double u = std::fmod(t + phase * k_strobe_period, k_strobe_period);
                b = flying ? flash(u, 0.0, 0.11) + flash(u, 0.2, 0.11) : 0.0;
                break;
            }
            case Kind::Landing: b = flying ? 0.03 * smoothstep(0.0, 0.2, ahead) + std::pow(std::max(ahead, 0.0), 10.0) : 0.0; break;
            }
            const LightClass& k = k_class[static_cast<size_t>(l.kind)];
            b *= (k.day + (k.night - k.day) * dark) / (1.0 + (d / k.range) * (d / k.range));
            if (b < 0.004) continue;

            double x, y, alt;
            craft.frame().to_map(q, x, y, alt);
            const double dx = world::wrap_dx(x - cam_x), dy = y - cam.y;
            const double th = dx / R, r = R - alt, sh = std::sin(0.5 * th);   // as MonumentLights
            const double at_eye[3] = {r * std::sin(th), alt - cam.alt + 2.0 * r * sh * sh, dy};
            const double air = air_path(at_eye, R, cam.alt, falloff);
            float rgb[3];
            for (int i = 0; i < 3; ++i) rgb[i] = static_cast<float>(k.rgb[i] * b * std::exp(-beta[i] * air));
            out.push_back({static_cast<float>(dx), static_cast<float>(dy), static_cast<float>(alt), k.core_m,
                           rgb[0], rgb[1], rgb[2], k.core_px});
        }
    }
    m_drawn = m_points.submit(view, cam, R, reversed_z, out);
}

} // namespace render
