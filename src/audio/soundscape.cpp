#include "audio/soundscape.h"

#include <algorithm>
#include <cmath>
#include <optional>

#include "game/craft.h"
#include "game/hubs.h"
#include "game/trains.h"
#include "physics/collision_world.h"
#include "render/culling.h"
#include "world/formats.h"
#include "world/hub.h"
#include "world/wrap.h"

namespace audio {

namespace {

float step01(double e0, double e1, double x)
{
    const double t = std::clamp((x - e0) / (e1 - e0), 0.0, 1.0);
    return static_cast<float>(t * t * (3.0 - 2.0 * t));
}

float length(const Vec3& p) { return std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z); }

// How each placed sound falls off (Mixer: full within `near`, inverse distance beyond), and how far away it
// is still worth starting. Set so that a craft passing 200 m up is a whine you notice and a train's doors
// carry across a platform but not down the street.
constexpr Falloff k_hum_falloff{15, 1600};
constexpr Falloff k_fans_falloff{10, 3000};
constexpr Falloff k_door_falloff{2, 120};
constexpr Falloff k_ramp_falloff{3, 150};
constexpr Falloff k_trap_falloff{10, 600};
constexpr Falloff k_gate_falloff{2, 80};

constexpr double k_express = 139.0;   // m/s, the fastest train (game::TrainService::express): its hum's top pitch

// A clip moves this much in a frame when it is moving at all: doors and trap doors ease in, but even their
// first frame's step is well over this.
constexpr float k_still = 1e-6f;

} // namespace

bool Soundscape::open(Mixer& mixer, const std::string& dir)
{
    if (!mixer.ready()) return false;
    m_mixer = &mixer;
    auto clip = [&](const std::string& name, bool stream) { return mixer.load(dir + "/" + name, stream); };

    const char* surfaces[k_surfaces] = {"footsteps/concrete", "footsteps/grass", "footsteps/metal", "water/step"};
    const int   counts[k_surfaces]   = {5, 5, 4, 4};
    for (int s = 0; s < k_surfaces; ++s)
        for (int k = 1; k <= counts[s]; ++k)
            if (const int c = clip(std::string(surfaces[s]) + "_" + std::to_string(k) + ".ogg", false); c >= 0)
                m_steps[s].push_back(c);
    for (int k = 1; k <= 4; ++k)
        if (const int c = clip("mechanisms/door_slide_" + std::to_string(k) + ".ogg", false); c >= 0) m_doors.push_back(c);
    m_ramp  = clip("mechanisms/ramp_hydraulic.ogg", false);
    m_trap  = clip("mechanisms/trapdoor_hydraulic.ogg", false);
    m_fans  = clip("vehicles/craft_fans_loop.ogg", false);
    m_hum   = clip("vehicles/train_hum_loop.ogg", false);
    m_chime = clip("ambience/terminal_chime.ogg", false);
    m_wind  = clip("body/glide_wind_loop.ogg", false);
    const auto some = [&](std::vector<int>& into, const std::string& name, int n) {
        for (int k = 1; k <= n; ++k)
            if (const int c = clip(name + std::to_string(k) + ".ogg", false); c >= 0) into.push_back(c);
    };
    some(m_strokes, "water/stroke_", 4);
    some(m_splashes, "water/splash_", 3);
    some(m_plops, "water/plop_", 3);
    m_river = clip("water/river_loop.ogg", true);
    m_under = clip("water/under_loop.ogg", false);
    const char* hurts[4] = {"minor", "medium", "serious", "fatal"};
    for (int k = 0; k < 4; ++k) m_hurt[k] = clip("body/hurt_" + std::string(hurts[k]) + ".ogg", false);
    // Long: streamed rather than held decoded (the music alone would be 55 MB).
    m_bed_clip[k_city]     = clip("ambience/city_loop.ogg", true);
    m_bed_clip[k_forest]   = clip("ambience/forest_loop.ogg", true);
    m_bed_clip[k_terminal] = clip("ambience/terminal_loop.ogg", true);
    m_music                = clip("music/beat_one_loop.ogg", true);

    for (int b = 0; b < k_beds; ++b) m_bed[b] = mixer.start(m_bed_clip[b], Bus::World, true, 0.0f, 1.0f, std::nullopt);
    m_music_voice = mixer.start(m_music, Bus::Music, true, settings.music, 1.0f, std::nullopt);
    m_wind_voice  = mixer.start(m_wind, Bus::World, true, 0.0f, 1.0f, std::nullopt);
    m_river_voice = mixer.start(m_river, Bus::World, true, 0.0f, 1.0f, std::nullopt);
    m_under_voice = mixer.start(m_under, Bus::World, true, 0.0f, 1.0f, std::nullopt);
    return true;
}

void Soundscape::set_world(const world::Manifest& m)
{
    if (m_mixer) {
        for (const TrainVoice& t : m_train) m_mixer->stop(t.hum);
        for (const CraftVoice& c : m_craft) m_mixer->stop(c.fans);
        for (const Tail& t : m_tails) m_mixer->stop(t.voice);
    }
    m_train.clear();
    m_craft.clear();
    m_tails.clear();
    m_radius     = m.radius;
    m_strips     = m.strips;
    m_have_clock = false;
}

void Soundscape::close()
{
    if (!m_mixer) return;
    for (Voice v : m_bed) m_mixer->stop(v);
    m_mixer->stop(m_river_voice);
    m_mixer->stop(m_under_voice);
    m_mixer->stop(m_music_voice);
    for (const TrainVoice& t : m_train) m_mixer->stop(t.hum);
    for (const CraftVoice& c : m_craft) m_mixer->stop(c.fans);
    for (const Tail& t : m_tails) m_mixer->stop(t.voice);
    m_train.clear();
    m_craft.clear();
    m_tails.clear();
    m_mixer = nullptr;
}

float Soundscape::uniform(float a, float b) { return std::uniform_real_distribution<float>(a, b)(m_rng); }

void Soundscape::cue(Cue c, int which, double clock, bool heard)
{
    if (log) log->push_back({c, which, clock, heard});
}

Vec3 Soundscape::at_map(const Scene& s, double x, double y, double alt) const
{
    float p[3];
    render::cyl_position(m_radius, s.cam_alt, world::wrap_dx(x - s.cam_x), y - s.cam_y, alt, p);
    return {p[0], p[1], p[2]};
}

Vec3 Soundscape::at_hub(const Scene& s, const world::HubPoint& p) const
{
    const world::HubBasis b = world::hub_basis(s.crafts->frame(), s.cam_x, s.cam_y, s.cam_alt);
    double r[3];
    for (int k = 0; k < 3; ++k) r[k] = b.origin[k] + p.x * b.x[k] + p.y * b.y[k] + p.z * b.z[k];
    return {static_cast<float>(r[0]), static_cast<float>(r[1]), static_cast<float>(r[2])};
}

void Soundscape::update(const Scene& s, double dt)
{
    if (!m_mixer || !m_mixer->ready()) return;
    m_mixer->master(settings.mute ? 0.0f : settings.master);
    m_mixer->set(m_music_voice, settings.music, 1.0f);
    if (s.active != m_world_on) {
        m_mixer->bus_gain(Bus::World, s.active ? 1.0f : 0.0f, 0.4f);
        m_world_on = s.active;
    }
    m_mixer->listener(s.forward, s.up);

    // A clock that has run on by about a frame: whatever moves now has just started to. After a jump (the
    // console set it, or the world has just loaded) everything is only noted where it is.
    const double dc      = s.clock - m_clock;
    const bool   flowing = m_have_clock && s.active && dc >= 0 && dc < 0.5;
    m_clock      = s.clock;
    m_have_clock = true;
    m_eye[0] = s.cam_x, m_eye[1] = s.cam_y, m_eye[2] = s.cam_alt;

    if (m_radius > 0) {
        footsteps(s, dt);
        beds(s, dt);
        trains(s, dt, flowing);
        crafts(s, dt, flowing);
        tails(s);
        water(s, dt);
    }
    wind(s, dt);
    m_mixer->collect();
}

void Soundscape::water(const Scene& s, double dt)
{
    // The river goes by, louder the more of it there is within a stone's throw.
    const bool inside = s.hub >= 0 || s.craft >= 0 || s.train >= 0;
    m_river_wait -= dt;
    if (m_river_wait <= 0) {
        m_river_wait = 0.2;
        m_river_near = 0;
        if (s.collision && !inside && s.cam_alt < 40)
            for (const float r : {0.0f, 3.0f, 7.0f, 13.0f, 22.0f}) {
                float most = 0;
                for (int k = 0; k < 8 && most == 0; ++k)
                    if (s.collision->water(s.cam_x + r * std::cos(0.7854 * k), s.cam_y + r * std::sin(0.7854 * k))) most = 1;
                if (most > 0) {
                    m_river_near = (1.0f - r / 34.0f) * (1.0f - step01(4, 34, s.cam_alt));
                    break;
                }
            }
    }
    const float ease = static_cast<float>(1.0 - std::exp(-dt / 0.7));
    m_river_gain += (m_river_near * (s.under ? 0.3f : 1.0f) - m_river_gain) * ease;
    m_mixer->set(m_river_voice, 0.55f * m_river_gain, 1.0f);

    // With the ears under, only the low of the world above comes through, and the water's own murmur is near.
    m_under_gain += ((s.under ? 1.0f : 0.0f) - m_under_gain) * static_cast<float>(1.0 - std::exp(-dt / 0.12));
    if (m_under_gain < 0.01f) m_under_gain = 0;
    m_mixer->set(m_under_voice, 0.8f * m_under_gain, 1.0f);
    m_mixer->muffle(m_under_gain > 0 ? 9000.0f * std::pow(0.055f, m_under_gain) : 0.0f);

    // A stroke every metre and a half, none too quick.
    if (!s.walking || !s.active || !s.swimming) {
        m_stroke_left = 0.4;
        return;
    }
    const double speed = std::hypot(s.v[0], s.v[1], s.v[2]);
    if (speed < 0.4) return;
    m_stroke_left -= std::min(speed, 2.4) * dt;
    if (m_stroke_left <= 0 && !m_strokes.empty()) {
        m_stroke_left = 1.6;
        m_mixer->start(m_strokes[m_rng() % m_strokes.size()], Bus::World, false, s.under ? 0.5f : 0.8f,
                       (s.under ? 0.7f : 1.0f) * uniform(0.9f, 1.08f), std::nullopt);
        cue(Cue::Stroke, s.under ? 1 : 0, s.clock, true);
    }
}

void Soundscape::splash(float speed, float radius, double x, double y, double alt, double clock)
{
    if (!m_mixer || m_radius <= 0 || !m_world_on) return;
    const float loud = step01(0.3f, 7.0f, speed) * std::min(1.0f, 0.35f + 2.0f * radius);
    if (loud < 0.04f || (clock >= m_splash_at && clock - m_splash_at < 0.03)) return;
    const bool  large = radius > 0.16f && speed > 2.0f;
    const auto& clips = large ? m_splashes : m_plops;
    if (clips.empty()) return;
    m_splash_at = clock;
    Scene at;
    at.cam_x = m_eye[0], at.cam_y = m_eye[1], at.cam_alt = m_eye[2];
    const Vec3 p = at_map(at, x, y, alt);
    if (length(p) > 250.0f) return;
    // Larger, lower.
    const float pitch = std::clamp(1.25f - (large ? 0.5f : 2.2f) * radius, 0.75f, 1.25f) * uniform(0.94f, 1.06f);
    m_mixer->start(clips[m_rng() % clips.size()], Bus::World, false, loud, pitch, Falloff{large ? 6.0f : 3.0f, 250.0f}, p);
    cue(Cue::Splash, large ? 1 : 0, clock, true);
}

void Soundscape::wind(const Scene& s, double dt)
{
    // The air rushing past: from a long jump's 8 m/s up, full at a glide's 45. A suit's fabric flutters,
    // so it is louder in one; and faster, higher.
    const bool  out = s.active && s.walking && !s.grounded && s.hub < 0 && s.craft < 0;
    const float target = out ? step01(8, 45, s.airspeed) * (s.suit ? 0.9f : 0.6f) : 0.0f;
    m_wind_gain += (target - m_wind_gain) * static_cast<float>(std::min(1.0, dt / 0.25));
    m_mixer->set(m_wind_voice, m_wind_gain, 0.8f + 0.5f * step01(10, 70, s.airspeed));
}

void Soundscape::hurt(int level, double clock)
{
    if (!m_mixer || level < 1 || level > 4) return;
    m_mixer->start(m_hurt[level - 1], Bus::World, false, 1.0f, uniform(0.97f, 1.03f), std::nullopt);
    cue(Cue::Hurt, level, clock, m_hurt[level - 1] >= 0);
}

void Soundscape::knock(int kind, float speed, bool caught, double x, double y, double alt, double clock)
{
    if (!m_mixer || m_radius <= 0 || !m_world_on) return;
    // A stone clicks, the balls thud, higher for the small and hard, and paper and what is full of air only pat.
    struct Voicing { int surface; float pitch, loud; };
    static constexpr Voicing k_voicing[] = {{k_concrete, 1.7f, 1.0f}, {k_concrete, 0.9f, 0.8f}, {k_concrete, 1.35f, 0.8f},
                                            {k_grass, 0.75f, 0.7f},   {k_grass, 1.5f, 0.25f},   {k_grass, 1.1f, 0.2f}};
    if (kind < 0 || kind >= static_cast<int>(std::size(k_voicing))) return;
    const Voicing& v = k_voicing[kind];
    const auto& clips = m_steps[caught ? k_grass : v.surface];
    const float loud  = v.loud * step01(0.0f, 9.0f, speed) * (caught ? 1.6f : 1.0f);
    // A hundred bouncing at once are not a hundred voices.
    if (clips.empty() || loud < 0.03f || (clock >= m_knock_at && clock - m_knock_at < 0.02)) return;
    m_knock_at = clock;
    Scene at;
    at.cam_x = m_eye[0], at.cam_y = m_eye[1], at.cam_alt = m_eye[2];
    const Vec3 p = at_map(at, x, y, alt);
    if (std::hypot(p.x, p.y, p.z) > 120.0f) return;
    m_mixer->start(clips[m_rng() % clips.size()], Bus::World, false, loud, v.pitch * uniform(0.94f, 1.06f), Falloff{3.0f, 120.0f}, p);
    cue(Cue::Knock, kind, clock, true);
}

void Soundscape::footsteps(const Scene& s, double dt)
{
    if (!s.walking || !s.active || s.swimming) {
        m_stride_left  = 0;
        m_air          = 0;
        m_was_grounded = true;
        return;
    }
    const double speed  = std::hypot(s.v[0], s.v[1]);
    // About 2.2 steps a second walking (4 m/s), 3 sprinting (8 m/s): longer strides, but not twice as long.
    const double stride = 0.9 + 0.22 * std::max(speed, 1.0);

    auto step = [&](float loud, Cue c) {
        int surface = k_concrete;
        if (s.hub >= 0 || s.craft >= 0 || s.train >= 0) {
            surface = k_metal;
        } else if (s.wet > 0.06f) {
            surface = k_water;
        } else if (s.collision) {
            const auto hit = s.collision->raycast_down(s.feet_x, s.feet_y, s.feet_alt + 0.3);
            // The forests' earth paths are soft underfoot too.
            if (hit && !hit->building
                && (hit->surface == world::k_surface_grass || hit->surface == world::k_surface_dirt))
                surface = k_grass;
        }
        const std::vector<int>& clips = m_steps[surface];
        if (clips.empty()) return;
        // Never the same clip twice running: a repeat is what gives footsteps away as samples.
        int k = static_cast<int>(m_rng() % clips.size());
        if (clips.size() > 1 && clips[static_cast<size_t>(k)] == m_last_step) k = (k + 1) % static_cast<int>(clips.size());
        m_last_step = clips[static_cast<size_t>(k)];
        // The files are levelled by peak, and grass is the softest of them.
        constexpr float k_gain[k_surfaces] = {0.55f, 0.95f, 0.5f, 0.7f};
        const float g = k_gain[surface] * loud * (0.75f + 0.25f * static_cast<float>(std::min(1.0, speed / 8.0)));
        m_mixer->start(m_last_step, Bus::World, false, g, uniform(0.94f, 1.06f), std::nullopt);
        cue(c, surface, s.clock, true);
    };

    if (!s.grounded) {
        m_air += dt;
        m_was_grounded = false;
        return;
    }
    if (!m_was_grounded && m_air > 0.3) {
        step(1.3f, Cue::Land);
        m_stride_left = 0.5 * stride;
    }
    m_air          = 0;
    m_was_grounded = true;
    if (speed < 0.6) {
        m_stride_left = 0.3 * stride;   // the first step comes soon after setting off
        return;
    }
    m_stride_left -= speed * dt;
    if (m_stride_left <= 0) {
        step(1.0f, Cue::Step);
        m_stride_left = std::max(m_stride_left + stride, 0.3 * stride);
    }
}

void Soundscape::beds(const Scene& s, double dt)
{
    // Inside or under water, the habitat's sounds are dulled: none reach the drum, some a craft's cabin or a train.
    const float indoor = s.under ? 0.3f : s.hub >= 0 ? 0.0f : s.craft >= 0 ? 0.35f : s.train >= 0 ? 0.5f : 1.0f;

    // The city: within a skyscraper strip, fading over 400 m outside it, and with height.
    float city = 0;
    if (!m_strips.empty()) {
        double d = 1e18;
        for (const auto& r : m_strips) {
            const double mid = 0.5 * (r[0] + r[2]), half = 0.5 * (r[2] - r[0]);
            const double dx  = std::max(0.0, std::fabs(world::wrap_dx(s.cam_x - mid)) - half);
            const double dy  = std::max({0.0, r[1] - s.cam_y, s.cam_y - r[3]});
            d = std::min(d, std::hypot(dx, dy));
        }
        city = (1.0f - step01(0, 400, d)) * (1.0f - step01(150, 900, s.cam_alt));
    }

    // Birdsong: as many trees round about as in a wood (one to 25 m² is ~200 within 40 m; a park has one or
    // two), near the ground, by day.
    m_tree_wait -= dt;
    if (m_tree_wait <= 0) {
        m_tree_wait = 0.25;
        m_trees = s.collision && s.cam_alt < 200 ? s.collision->trees_near(s.cam_x, s.cam_y, 40.0) : 0;
    }
    const float forest = step01(4, 60, m_trees) * (1.0f - step01(40, 160, s.cam_alt)) * step01(0.3, 0.75, s.daylight);

    // The passenger terminal: the lit drum, or a craft waiting in its bay, its door open onto the gates.
    float terminal = 0;
    if (s.hub >= 0 && s.hubs && s.hubs->lit(s.hub)) terminal = 1;
    else if (s.craft >= 0 && s.crafts && s.crafts->pose(s.craft, s.clock).docked) terminal = 0.5f;

    const float target[k_beds] = {city * indoor, forest * indoor, terminal};
    constexpr float k_level[k_beds] = {0.5f, 0.6f, 0.6f};
    const float ease = static_cast<float>(1.0 - std::exp(-dt / 1.2));   // ~1 s fades as one walks in or out
    for (int b = 0; b < k_beds; ++b) {
        m_bed_gain[b] += (target[b] - m_bed_gain[b]) * ease;
        m_mixer->set(m_bed[b], m_bed_gain[b] * k_level[b], 1.0f);
    }

    // An announcement's chime now and then, heard all through the terminal.
    if (m_bed_gain[k_terminal] > 0.6f && s.active) {
        m_chime_in -= dt;
        if (m_chime_in <= 0) {
            m_mixer->start(m_chime, Bus::World, false, 0.45f, 1.0f, std::nullopt);
            cue(Cue::Chime, -1, s.clock, true);
            m_chime_in = uniform(80, 180);
        }
    }
}

void Soundscape::trains(const Scene& s, double dt, bool flowing)
{
    if (!s.trains || !s.trains->enabled || s.trains->count() == 0) return;
    const game::TrainSystem& ts = *s.trains;
    m_train.resize(ts.count());
    const float ease = static_cast<float>(1.0 - std::exp(-dt / 0.3));
    for (int i = 0; i < static_cast<int>(ts.count()); ++i) {
        TrainVoice&              tv    = m_train[static_cast<size_t>(i)];
        const game::TrainState   st    = ts.state(i, s.clock);
        const world::TrainShape& shape = ts.shape(i);

        // From the point of its length nearest the ears, halfway up its side.
        game::TrainSystem::Local near = game::TrainSystem::to_local(st, s.cam_x, s.cam_y, s.cam_alt);
        near.s = std::clamp(near.s, -0.5 * shape.length, 0.5 * shape.length);
        near.t = 0;
        near.z = 0.5 * (shape.floor + shape.roof);
        double x, y, alt;
        game::TrainSystem::to_map(st, near, x, y, alt);
        const Vec3  at    = at_map(s, x, y, alt);
        const float dist  = length(at);
        const double speed = std::fabs(st.v);
        const float fast  = static_cast<float>(std::min(1.0, speed / k_express));
        float target = step01(0.5, 15, speed) * (0.55f + 0.45f * fast);
        if (s.train == i) target *= 0.6f;   // from inside its car
        tv.gain += (target - tv.gain) * ease;

        const bool want = dist < k_hum_falloff.far && tv.gain > 0.01f;
        if (want && !tv.hum) tv.hum = m_mixer->start(m_hum, Bus::World, true, 0.0f, 1.0f, k_hum_falloff, at);
        if (!want && tv.hum) {
            m_mixer->stop(tv.hum);
            tv.hum = 0;
        }
        if (tv.hum) {
            m_mixer->set(tv.hum, tv.gain, 0.8f + 0.5f * fast);
            m_mixer->place(tv.hum, at);
        }

        // Its doors: a slide at the two nearest on a side as they start to open or shut.
        for (int side = 0; side < 2; ++side) {
            const bool moving = flowing && std::fabs(st.open[side] - tv.open[side]) > k_still;
            if (moving && !tv.moving[side] && dist < 2 * k_door_falloff.far) {
                struct Near { float d; double x, y, alt; };
                std::vector<Near> doors;
                for (const world::TrainDoor& d : ts.doors(i)) {
                    if ((d.y > 0) != (side == 0)) continue;
                    double dx, dy, dz;
                    game::TrainSystem::to_map(st, {d.x, d.y, 0.5 * (d.z0 + d.z1)}, dx, dy, dz);
                    doors.push_back({length(at_map(s, dx, dy, dz)), dx, dy, dz});
                }
                std::sort(doors.begin(), doors.end(), [](const Near& a, const Near& b) { return a.d < b.d; });
                bool heard = false;
                for (size_t k = 0; k < std::min<size_t>(2, doors.size()); ++k) {
                    if (doors[k].d > k_door_falloff.far || m_doors.empty()) continue;
                    const Voice v = m_mixer->start(m_doors[m_rng() % m_doors.size()], Bus::World, false, 0.9f,
                                                   uniform(0.95f, 1.05f), k_door_falloff,
                                                   at_map(s, doors[k].x, doors[k].y, doors[k].alt));
                    if (v) m_tails.push_back({v, Follow::Map, i, doors[k].x, doors[k].y, doors[k].alt});
                    heard = true;
                }
                cue(Cue::TrainDoor, i, s.clock, heard);
            }
            tv.moving[side] = moving;
            tv.open[side]   = st.open[side];
        }
    }
}

void Soundscape::crafts(const Scene& s, double dt, bool flowing)
{
    if (!s.crafts || !s.crafts->enabled()) return;
    const game::CraftSystem& cs    = *s.crafts;
    const world::CraftShape& shape = cs.shape();
    m_craft.resize(cs.count());
    const float ease = static_cast<float>(1.0 - std::exp(-dt / 0.3));
    for (int c = 0; c < static_cast<int>(cs.count()); ++c) {
        CraftVoice&           cv = m_craft[static_cast<size_t>(c)];
        const game::CraftPose p  = cs.pose(c, s.clock);

        // Its fans, from its middle: spooling with its thrust, rising in pitch with its speed.
        const double     mid[3] = {0, 0, shape.middle};
        const Vec3       at     = at_hub(s, game::CraftSystem::to_hub(p, mid));
        const float      dist   = length(at);
        const float      thrust = cs.fans(c, s.clock);
        const double     speed  = std::sqrt(p.v[0] * p.v[0] + p.v[1] * p.v[1] + p.v[2] * p.v[2]);
        float target = thrust * (0.6f + 0.4f * step01(0, 40, speed));
        if (s.craft == c) target *= 0.5f;   // from its cabin
        cv.gain += (target - cv.gain) * ease;
        const bool want = dist < k_fans_falloff.far && cv.gain > 0.01f;
        if (want && !cv.fans) cv.fans = m_mixer->start(m_fans, Bus::World, true, 0.0f, 1.0f, k_fans_falloff, at);
        if (!want && cv.fans) {
            m_mixer->stop(cv.fans);
            cv.fans = 0;
        }
        if (cv.fans) {
            m_mixer->set(cv.fans, cv.gain, 0.85f + 0.25f * thrust + 0.2f * step01(0, 60, speed));
            m_mixer->place(cv.fans, at);
        }

        // What sets off a one-shot: a value that starts to move this frame.
        auto starts = [&](float now, float& was, bool& moving) {
            const bool m = flowing && std::fabs(now - was) > k_still;
            const bool start = m && !moving;
            moving = m;
            was    = now;
            return start;
        };
        auto play = [&](Cue kind, int clip, const Falloff& f, Follow follow, const Vec3& from, float pitch) {
            const bool heard = length(from) < f.far && clip >= 0;
            if (heard)
                if (const Voice v = m_mixer->start(clip, Bus::World, false, 1.0f, pitch, f, from))
                    m_tails.push_back({v, follow, c, 0, 0, 0});
            cue(kind, c, s.clock, heard);
        };

        // Its nose ramp, hinged at its sill, down or up.
        if (starts(p.door, cv.door, cv.door_moving)) {
            const double hinge[3] = {0, shape.hinge[0], shape.hinge[1]};
            play(Cue::Ramp, m_ramp, k_ramp_falloff, Follow::Ramp, at_hub(s, game::CraftSystem::to_hub(p, hinge)), 1.0f);
        }
        // Bay c's trap door and gate, once for the bay however many craft take turns in it (the
        // first `bays` craft's slots keep their state).
        if (c >= cs.bays()) continue;
        const game::BayState b = cs.bay(c, s.clock);
        if (starts(b.leaves, cv.leaves, cv.leaves_moving))
            play(Cue::TrapDoor, m_trap, k_trap_falloff, Follow::Trap, at_hub(s, cs.trap_point(c, s.clock)), 1.0f);
        if (starts(b.gate, cv.gate, cv.gate_moving) && !m_doors.empty())
            play(Cue::Gate, m_doors[m_rng() % m_doors.size()], k_gate_falloff, Follow::Gate,
                 at_hub(s, cs.gate_point(c, s.clock)), uniform(0.9f, 1.0f));
    }
    // The gallery's doorways, where they are for good; numbered after the bays.
    m_berth.resize(static_cast<size_t>(cs.berths()));
    for (int b = 0; b < cs.berths(); ++b) {
        CraftVoice& bv  = m_berth[static_cast<size_t>(b)];
        const float now = cs.berth_gate(b, s.clock);
        const bool  moving = flowing && std::fabs(now - bv.gate) > k_still, start = moving && !bv.gate_moving;
        bv.gate = now, bv.gate_moving = moving;
        if (!start || m_doors.empty()) continue;
        double x, y, alt;
        cs.frame().to_map(cs.berth_point(b), x, y, alt);
        const Vec3 at    = at_map(s, x, y, alt);
        const bool heard = length(at) < k_gate_falloff.far;
        if (heard)
            if (const Voice v = m_mixer->start(m_doors[m_rng() % m_doors.size()], Bus::World, false, 1.0f, uniform(0.9f, 1.0f),
                                               k_gate_falloff, at))
                m_tails.push_back({v, Follow::Map, b, x, y, alt});
        cue(Cue::Gate, cs.bays() + b, s.clock, heard);
    }
}

void Soundscape::tails(const Scene& s)
{
    std::erase_if(m_tails, [&](const Tail& t) {
        if (!m_mixer->playing(t.voice)) return true;
        Vec3 at;
        switch (t.follow) {
        case Follow::Map: at = at_map(s, t.x, t.y, t.alt); break;
        case Follow::Trap:
        case Follow::Gate:
        case Follow::Ramp:
            if (!s.crafts || !s.crafts->enabled()) return true;
            if (t.follow == Follow::Trap) {
                at = at_hub(s, s.crafts->trap_point(t.which, s.clock));
            } else if (t.follow == Follow::Gate) {
                at = at_hub(s, s.crafts->gate_point(t.which, s.clock));
            } else {
                const world::CraftShape& shape = s.crafts->shape();
                const double hinge[3] = {0, shape.hinge[0], shape.hinge[1]};
                at = at_hub(s, game::CraftSystem::to_hub(s.crafts->pose(t.which, s.clock), hinge));
            }
            break;
        }
        m_mixer->place(t.voice, at);
        return false;
    });
}

Soundscape::Levels Soundscape::levels() const
{
    Levels l;
    l.city     = m_bed_gain[k_city];
    l.forest   = m_bed_gain[k_forest];
    l.terminal = m_bed_gain[k_terminal];
    l.wind     = m_wind_gain;
    l.river    = m_river_gain;
    l.under    = m_under_gain;
    for (const TrainVoice& t : m_train) l.trains += t.hum != 0;
    for (const CraftVoice& c : m_craft) l.crafts += c.fans != 0;
    l.voices = m_mixer ? m_mixer->voices() : 0;
    return l;
}

} // namespace audio
