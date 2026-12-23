#pragma once

// The light column's modes: dawn, day, dusk and night, each a colour temperature, a
// strength and a saturation, and the control that switches or fades between them.
// The column is the habitat's only light, so this is its whole day and night.
// By default the day runs on the world clock (light_cycle); the console can stop it and
// pick a mode (Light.mode, Light.fade_to), or start it again (Light.cycle).

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "render/world_renderer.h"   // LightParams

namespace render {

enum class LightMode : uint8_t { Dawn, Day, Dusk, Night };

struct LightPreset
{
    LightMode   mode;
    const char* name;
    float       kelvin;       // colour temperature
    float       intensity;    // strength of the brightest channel, 1 = full day
    float       saturation;   // the rest as in LightParams
    float       mist;
    float       air;
    float       beacons;
    float       lamps;
};

// Every mode, in the order of a day.
std::span<const LightPreset> light_presets();
const LightPreset&           light_preset(LightMode mode);
std::optional<LightMode>     light_mode_named(std::string_view name);

// A blackbody's colour as display RGB, scaled so its brightest channel is 1: 6600 K
// is white, lower is warmer, higher bluer. Tanner Helland's fit to the CIE colour
// matching data; good to a few percent over 1,000–40,000 K (clamped to that range).
void kelvin_rgb(float kelvin, float out[3]);

// A light of this colour temperature and strength; everything else as in `base`.
LightParams light_params(float kelvin, float intensity, const LightParams& base = {});
LightParams light_params(const LightPreset& preset);

// The day as a pure function of the clock, so every player in a session sees the same light: from
// noon at t = 0 to dusk, night, dawn and day again, each fading into the next over a quarter of
// `period` and starting the next as soon as it is reached. `name` (may be null) is the nearest mode's.
LightParams light_cycle(double t, double period, const char** name = nullptr);

// What the column is doing: a mode or a custom light, reached at once or by a fade.
// Holds no pointer to the live LightParams; callers pass it in.
class LightControl
{
public:
    // Moves live to target over `seconds` (0: at once). name labels it: a mode's
    // name, or "custom". A new call replaces a fade in progress, starting from
    // wherever that fade had got to.
    void set(LightParams& live, const LightParams& target, float seconds, const char* name);
    void set(LightParams& live, LightMode mode, float seconds);

    // Advances a fade and writes it into live. Does nothing when no fade runs, so
    // live can be edited directly in between. While the day runs, live is the cycle's at `clock`.
    void update(double dt, LightParams& live, double clock = 0);

    // The day on the clock: period seconds (0 stops it, leaving the light where it is). Any set()
    // stops it too.
    void   cycle(double period) { m_period = period > 0 ? period : 0; }
    double cycle_period() const { return m_period; }

    const char*        mode() const { return m_name; }
    float              fade_left() const { return m_left; }   // seconds
    const LightParams& target() const { return m_to; }

private:
    LightParams m_from, m_to;
    float       m_total = 0, m_left = 0;
    const char* m_name  = "day";
    double      m_period = 0;
};

} // namespace render
