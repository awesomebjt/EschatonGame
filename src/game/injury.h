#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace game {

// How badly a collision hurts, by the speed it takes away (physics::CharacterBody::impact): the change of
// velocity across it, so a landing's fall speed, or the part of a speed straight into a wall. It
// costs health, which rest brings back; with none left they are out cold, and come to in the hub
// (docs/decisions/0020-wingsuit-and-injury.md).
//
// The thresholds are a fall's on Earth, where the injury literature measures them:
//   minor    8 m/s, a fall of 3.3 m: bruises, a turned ankle
//   medium  12 m/s, 7 m (two storeys): a broken bone
//   serious 17 m/s, 15 m (four or five): the height at which half of those who fall die
//   fatal   24 m/s, 29 m: few survive it. A wingsuit's glide, 42 m/s, is far past it, as it is on Earth,
//           where flyers land under a parachute; here a flare at the last moment can bring the fall down
//           to 4–5 m/s, a hard landing.
enum class Hurt : uint8_t { none, minor, medium, serious, fatal };

inline constexpr float k_hurt_speed[4] = {8.0f, 12.0f, 17.0f, 24.0f};

inline Hurt hurt_of(float impact)
{
    int level = 0;
    while (level < 4 && impact >= k_hurt_speed[level]) ++level;
    return static_cast<Hurt>(level);
}

// What each takes of a health of 100, and how it comes back: after so long without a hurt, so much a second.
inline constexpr float  k_hurt_cost[5] = {0.0f, 8.0f, 30.0f, 60.0f, 100.0f};
inline constexpr double k_heal_after   = 8.0;
inline constexpr float  k_heal_rate    = 1.5f;
// Out cold for so long before they come to; the picture is black for the last of it.
inline constexpr double k_down_time    = 5.0;

// Under water: a breath lasts so long, comes back so many times as fast, and without one so much health goes a second.
inline constexpr float k_breath_time = 45.0f;
inline constexpr float k_breathe     = 8.0f;
inline constexpr float k_drown_rate  = 9.0f;

inline const char* hurt_name(Hurt h)
{
    static const char* names[] = {"none", "minor", "medium", "serious", "fatal"};
    return names[static_cast<int>(h)];
}

// How strongly the screen pulses red t seconds after a hurt (the alpha at its edges): a quick rise and a
// fall, longer and stronger the worse it is; a second throb for a serious hurt, a third for a fatal one,
// after which a red veil lingers for several seconds.
inline float hurt_pulse(Hurt h, double t, float speed)
{
    static const float peak[5] = {0.0f, 0.22f, 0.38f, 0.55f, 0.8f};
    static const float fall[5] = {1.0f, 0.25f, 0.45f, 0.8f, 1.6f};
    const int k = static_cast<int>(h);
    if (k == 0 || t < 0) return 0.0f;
    const auto beat = [&](double u) { return u < 0 ? 0.0 : std::min(u / 0.05, 1.0) * std::exp(-u / fall[k]); };
    double a = beat(t);
    if (h >= Hurt::serious) a += 0.6 * beat(t - 0.7);
    if (h == Hurt::fatal) a = std::max(a + 0.5 * beat(t - 1.4), 0.55 * std::exp(-t / 5.0));
    // Graded within the level too, by where in it the speed lies.
    const float lo = k_hurt_speed[k - 1], hi = k < 4 ? k_hurt_speed[k] : 40.0f;
    const float in = std::clamp((speed - lo) / (hi - lo), 0.0f, 1.0f);
    return peak[k] * (0.85f + 0.35f * in) * static_cast<float>(std::min(a, 1.0));
}

} // namespace game
