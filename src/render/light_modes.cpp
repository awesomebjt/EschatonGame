#include "render/light_modes.h"

#include <algorithm>
#include <cmath>

namespace render {

namespace {

// Day is white at full strength, the world as authored. Dawn and dusk are warm and
// dimmer, dusk the deeper amber. They stay milder than a real sunrise's ~3,000 K:
// on Earth a blue sky fills the shadows, but here the column is the only light, so
// its colour tints everything, the haze included, and anything warmer turns sepia.
// Night is a cool silver at a quarter of day's level with half the colour left, as
// moonlight looks to the eye, and a mist with a dark veil (LightParams::air) that
// takes the far side overhead nearly to black, so the monuments' lights read as
// stars. The lights come on at dusk and are still fading at dawn. The levels are
// display values, not physics: real moonlight is ~1/400,000 of daylight.
constexpr LightPreset k_presets[] = {
    //                         kelvin   level  sat    mist     air    beacons lamps
    {LightMode::Dawn,  "dawn",  4200.0f, 0.80f, 1.00f, 0.0f,    1.00f, 0.20f,  0.25f},
    {LightMode::Day,   "day",   6600.0f, 1.00f, 1.00f, 0.0f,    1.00f, 0.00f,  0.00f},
    {LightMode::Dusk,  "dusk",  3500.0f, 0.70f, 1.00f, 0.0f,    1.00f, 0.50f,  0.50f},
    {LightMode::Night, "night", 9000.0f, 0.25f, 0.50f, 3.0e-4f, 0.10f, 1.00f,  1.00f},
};

float smooth(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

} // namespace

std::span<const LightPreset> light_presets()
{
    return k_presets;
}

const LightPreset& light_preset(LightMode mode)
{
    for (const LightPreset& p : k_presets)
        if (p.mode == mode) return p;
    return k_presets[1];
}

std::optional<LightMode> light_mode_named(std::string_view name)
{
    for (const LightPreset& p : k_presets)
        if (name == p.name) return p.mode;
    return std::nullopt;
}

// Helland's fit, 0..255 per channel.
static void helland(double kelvin, double out[3])
{
    const double t = std::clamp(kelvin, 1000.0, 40000.0) / 100.0;
    double r, g, b;
    if (t <= 66.0) {
        r = 255.0;
        g = 99.4708025861 * std::log(t) - 161.1195681661;
        b = t <= 19.0 ? 0.0 : 138.5177312231 * std::log(t - 10.0) - 305.0447927307;
    } else {
        r = 329.698727446 * std::pow(t - 60.0, -0.1332047592);
        g = 288.1221695283 * std::pow(t - 60.0, -0.0755148492);
        b = 255.0;
    }
    out[0] = std::clamp(r, 0.0, 255.0);
    out[1] = std::clamp(g, 0.0, 255.0);
    out[2] = std::clamp(b, 0.0, 255.0);
}

void kelvin_rgb(float kelvin, float out[3])
{
    // Relative to the fit's own 6600 K (which is ~1% short of white in blue), so
    // the day preset is exactly the world as authored.
    double c[3], w[3];
    helland(kelvin, c);
    helland(6600.0, w);
    for (int k = 0; k < 3; ++k) c[k] /= w[k];
    const double peak = std::max({c[0], c[1], c[2], 1e-6});
    for (int k = 0; k < 3; ++k) out[k] = float(c[k] / peak);
}

LightParams light_params(float kelvin, float intensity, const LightParams& base)
{
    LightParams p = base;
    kelvin_rgb(kelvin, p.rgb);
    for (float& c : p.rgb) c *= intensity;
    return p;
}

LightParams light_params(const LightPreset& preset)
{
    LightParams base;
    base.saturation = preset.saturation;
    base.mist       = preset.mist;
    base.air        = preset.air;
    base.beacons    = preset.beacons;
    base.lamps      = preset.lamps;
    return light_params(preset.kelvin, preset.intensity, base);
}

LightParams light_cycle(double t, double period, const char** name)
{
    // The order of a day from noon, each mode fading into the next.
    static constexpr LightMode k_order[4] = {LightMode::Day, LightMode::Dusk, LightMode::Night, LightMode::Dawn};
    const double quarter = period / 4.0;
    double       s       = std::fmod(t, period);
    if (s < 0) s += period;
    const int   k = std::min(static_cast<int>(s / quarter), 3);
    const float f = smooth(static_cast<float>((s - k * quarter) / quarter));
    const LightParams a = light_params(light_preset(k_order[k]));
    const LightParams b = light_params(light_preset(k_order[(k + 1) % 4]));
    if (name) *name = light_preset(k_order[f < 0.5f ? k : (k + 1) % 4]).name;
    auto mix = [f](float x, float y) { return x + (y - x) * f; };
    LightParams out = a;
    for (int c = 0; c < 3; ++c) out.rgb[c] = mix(a.rgb[c], b.rgb[c]);
    out.saturation = mix(a.saturation, b.saturation);
    out.mist       = mix(a.mist, b.mist);
    out.air        = mix(a.air, b.air);
    out.beacons    = mix(a.beacons, b.beacons);
    out.lamps      = mix(a.lamps, b.lamps);
    return out;
}

void LightControl::set(LightParams& live, const LightParams& target, float seconds, const char* name)
{
    m_period = 0;
    m_name  = name;
    m_from  = live;
    m_to    = target;
    m_total = std::max(seconds, 0.0f);
    m_left  = m_total;
    if (m_total == 0.0f) live = target;
}

void LightControl::set(LightParams& live, LightMode mode, float seconds)
{
    const LightPreset& p = light_preset(mode);
    set(live, light_params(p), seconds, p.name);
}

void LightControl::update(double dt, LightParams& live, double clock)
{
    if (m_period > 0) {
        live = light_cycle(clock, m_period, &m_name);
        return;
    }
    if (m_left <= 0.0f) return;
    m_left = std::max(m_left - float(dt), 0.0f);
    const float s = smooth(1.0f - m_left / m_total);
    auto mix = [s](float a, float b) { return a + (b - a) * s; };
    for (int k = 0; k < 3; ++k) live.rgb[k] = mix(m_from.rgb[k], m_to.rgb[k]);
    live.saturation = mix(m_from.saturation, m_to.saturation);
    live.mist       = mix(m_from.mist, m_to.mist);
    live.air        = mix(m_from.air, m_to.air);
    live.beacons    = mix(m_from.beacons, m_to.beacons);
    live.lamps      = mix(m_from.lamps, m_to.lamps);
}

} // namespace render
