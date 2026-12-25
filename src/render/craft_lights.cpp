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

// The landing light goes out as the fans run down on the pad, and comes on with them.
double landing(const game::CraftPose& p, double fans)
{
    return p.docked ? 0.0 : p.landed ? smoothstep(0.02, 0.4, fans) : 1.0;
}

constexpr double k_beacon_period = 1.2, k_strobe_period = 1.5;

} // namespace

std::array<CraftSpot, k_craft_spots> CraftLights::spots(const CameraPos& cam, const LightParams& light,
                                                        const game::CraftSystem& craft)
{
    constexpr double k_seen = 2500.0;                // m from the camera: a pool beyond is a few pixels
    constexpr double k_tilt = 0.89;                  // radians down from the nose
    constexpr float  k_reach = 160.0f, k_deck = 15.0f;
    std::array<CraftSpot, k_craft_spots> out{};
    if (!enabled || !craft.enabled()) return out;
    const double t = craft.clock;
    if (m_pads.empty()) {
        m_pads.resize(3);
        for (int c = 0; c < static_cast<int>(craft.count()); ++c) {
            using P = game::CraftPhase;
            const double at = craft.release(c) + craft.leg(P::Drop) + craft.leg(P::Out) + 0.5 * craft.leg(P::Pad);
            const game::CraftPose p = craft.pose(c, at);
            const size_t          k = static_cast<size_t>(craft.pad(c));
            if (k < m_pads.size() && p.landed) m_pads[k] = {p.o[0], p.o[1], p.o[2]};
        }
    }
    const double          cam_x = world::wrap_x(cam.x);
    const world::HubPoint eye   = craft.frame().from_map(cam_x, cam.y, cam.alt);
    const world::HubBasis b     = world::hub_basis(craft.frame(), cam_x, cam.y, cam.alt);
    const auto place = [&](const world::HubPoint& q, float to[3]) {
        for (int k = 0; k < 3; ++k) to[k] = static_cast<float>(b.origin[k] + q.x * b.x[k] + q.y * b.y[k] + q.z * b.z[k]);
    };
    std::array<double, k_craft_spots> far;
    far.fill(k_seen);
    const double level = 0.5 + 1.1 * std::clamp(static_cast<double>(light.beacons), 0.0, 1.0);
    for (int c = 0; c < static_cast<int>(craft.count()); ++c) {
        const game::CraftPose p  = craft.pose(c, t);
        const double          on = landing(p, craft.fans(c, t));
        if (on <= 0) continue;
        const double d = std::sqrt((eye.x - p.o[0]) * (eye.x - p.o[0]) + (eye.y - p.o[1]) * (eye.y - p.o[1])
                                   + (eye.z - p.o[2]) * (eye.z - p.o[2]));
        // The nearest few, nearest first.
        size_t i = 0;
        while (i < far.size() && d >= far[i]) ++i;
        if (i == far.size()) continue;
        for (size_t k = far.size() - 1; k > i; --k) far[k] = far[k - 1], out[k] = out[k - 1];
        far[i] = d;
        CraftSpot& s = out[i] = {};
        for (const world::CraftLight& l : craft.shape().lights) {
            if (l.kind != Kind::Landing) continue;
            const double at[3] = {l.at[0], l.at[1], l.at[2]};
            place(game::CraftSystem::to_hub(p, at), s.at);
            for (int k = 0; k < 3; ++k) {
                double a = 0;
                const double w[3] = {b.x[k], b.y[k], b.z[k]};
                for (int j = 0; j < 3; ++j) a += w[j] * (std::cos(k_tilt) * p.fwd[j] - std::sin(k_tilt) * p.up[j]);
                s.aim[k] = static_cast<float>(a);
            }
            s.reach    = k_reach;
            s.strength = static_cast<float>(level * on * (1.0 - smoothstep(0.8 * k_seen, k_seen, d)));
        }
        const world::HubPoint& pad = m_pads[std::min(static_cast<size_t>(craft.pad(c)), m_pads.size() - 1)];
        if (std::hypot(pad.x - p.o[0], pad.y - p.o[1], pad.z - p.o[2]) < 200.0) {
            place(pad, s.pad);
            s.deck = k_deck;
        }
    }
    return out;
}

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
            case Kind::Landing: b = landing(p, fans) * (0.03 * smoothstep(0.0, 0.2, ahead) + std::pow(std::max(ahead, 0.0), 10.0)); break;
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
