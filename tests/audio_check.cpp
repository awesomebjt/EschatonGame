// physics_check's audio part: the sounds as the game plays them, mixed without a device. That every clip
// decodes; that a sound to the right of the view comes out on the right and fades with distance as it
// should; that footsteps keep pace and know grass from paving and metal; and that over a craft's day, and a
// train's stop, every door, ramp and trap door is heard when it starts to move, and nothing else is.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "audio/mixer.h"
#include "audio/soundscape.h"
#include "game/craft.h"
#include "game/hubs.h"
#include "game/trains.h"
#include "sim.h"
#include "world/craft_shape.h"
#include "world/formats.h"
#include "world/hub_interior.h"
#include "world/train_shape.h"
#include "world/wrap.h"

namespace {

const std::string k_audio = std::string(ASSETS_DIR) + "/audio";

// RMS of each channel over `secs` of the mix, after `skip` seconds (the spatializer's gain settling).
void ears(audio::Mixer& mixer, double skip, double secs, double& left, double& right)
{
    std::vector<float> buf(2 * 4800);
    const auto read = [&](double s, bool keep) {
        size_t frames = static_cast<size_t>(s * mixer.sample_rate());
        while (frames > 0) {
            const size_t n = mixer.read(buf.data(), std::min<size_t>(frames, 4800));
            if (n == 0) return;
            if (keep)
                for (size_t k = 0; k < n; ++k) {
                    left += double{buf[2 * k]} * buf[2 * k];
                    right += double{buf[2 * k + 1]} * buf[2 * k + 1];
                }
            frames -= n;
        }
    };
    left = right = 0;
    read(skip, false);
    read(secs, true);
    const double n = secs * mixer.sample_rate();
    left  = std::sqrt(left / n);
    right = std::sqrt(right / n);
}

double db(double a, double b) { return 20.0 * std::log10((a + 1e-12) / (b + 1e-12)); }

// Runs a soundscape over a stretch of the clock, reading the mix as a device would, and notes its loudest
// sample and whether any was not a number.
struct Run
{
    audio::Mixer                 mixer;
    audio::Soundscape            sound;
    std::vector<audio::CueEvent> log;
    double                       peak = 0, sum2 = 0;
    size_t                       samples = 0;
    bool                         nan = false;

    bool open(const world::Manifest& m)
    {
        if (!mixer.init(false) || !sound.open(mixer, k_audio)) return false;
        sound.set_world(m);
        sound.log = &log;
        return true;
    }

    void step(const audio::Scene& s, double dt)
    {
        sound.update(s, dt);
        std::vector<float> buf(2 * static_cast<size_t>(dt * mixer.sample_rate() + 1));
        const size_t n = mixer.read(buf.data(), buf.size() / 2);
        for (size_t k = 0; k < 2 * n; ++k) {
            const double v = buf[k];
            if (!std::isfinite(v)) nan = true;
            peak = std::max(peak, std::fabs(v));
            sum2 += v * v;
        }
        samples += 2 * n;
    }

    int count(audio::Cue c, int which = -2, bool heard_only = false) const
    {
        int n = 0;
        for (const audio::CueEvent& e : log)
            n += e.cue == c && (which == -2 || e.which == which) && (!heard_only || e.heard);
        return n;
    }
};

} // namespace

void check_audio(const world::Manifest& m, const physics::CollisionWorld& cw)
{
    char buf[512];

    // -- Every clip decodes ------------------------------------------------------------------------------
    {
        audio::Mixer mixer;
        const bool ok = mixer.init(false);
        int files = 0, loaded = 0;
        std::string bad;
        std::error_code ec;
        for (const auto& e : std::filesystem::recursive_directory_iterator(k_audio, ec)) {
            if (e.path().extension() != ".ogg") continue;
            ++files;
            if (ok && mixer.load(e.path().string(), false) >= 0) ++loaded;
            else bad = e.path().filename().string();
        }
        std::snprintf(buf, sizeof buf, "%d of %d in assets/audio%s%s", loaded, files, bad.empty() ? "" : "; not ",
                      bad.c_str());
        check(ok && files >= 27 && loaded == files, "every sound decodes", buf);
    }

    // -- Left, right and distance ------------------------------------------------------------------------
    {
        audio::Mixer mixer;
        const bool ok  = mixer.init(false);
        const int  hum = ok ? mixer.load(k_audio + "/vehicles/train_hum_loop.ogg", false) : -1;
        // The game's look and its right (main.cpp's cam_forward, and update_camera's strafe) at a yaw.
        auto look = [&](float yaw, audio::Vec3& right) {
            right = {std::cos(yaw), 0.0f, -std::sin(yaw)};
            mixer.listener({std::sin(yaw), 0.0f, std::cos(yaw)}, {0.0f, 1.0f, 0.0f});
        };
        double worst = 1e9;
        std::string where;
        for (const float yaw : {0.0f, 1.5708f, 2.4f, -0.7f}) {
            audio::Vec3 r;
            look(yaw, r);
            for (const float side : {1.0f, -1.0f}) {
                const audio::Voice v = mixer.start(hum, audio::Bus::World, true, 1.0f, 1.0f, audio::Falloff{15, 1600},
                                                   {10 * side * r.x, 0, 10 * side * r.z});
                double l, rr;
                ears(mixer, 0.1, 0.3, l, rr);
                mixer.stop(v);
                const double lead = side > 0 ? db(rr, l) : db(l, rr);   // the near ear over the far
                if (lead < worst) {
                    worst = lead;
                    std::snprintf(buf, sizeof buf, "yaw %.1f, on the %s", yaw, side > 0 ? "right" : "left");
                    where = buf;
                }
            }
        }
        std::snprintf(buf, sizeof buf, "the near ear at least %.1f dB louder (%s)", worst, where.c_str());
        check(ok && hum >= 0 && worst > 6.0, "a sound on the right is heard there", buf);

        // The same stretch of the hum each time, 15 m and 150 m ahead.
        audio::Vec3 r;
        look(0, r);
        double near_l, near_r, far_l, far_r;
        audio::Voice v = mixer.start(hum, audio::Bus::World, true, 1.0f, 1.0f, audio::Falloff{15, 1600}, {0, 0, 15});
        ears(mixer, 0.1, 0.5, near_l, near_r);
        mixer.stop(v);
        v = mixer.start(hum, audio::Bus::World, true, 1.0f, 1.0f, audio::Falloff{15, 1600}, {0, 0, 150});
        ears(mixer, 0.1, 0.5, far_l, far_r);
        mixer.stop(v);
        const double fall = db(near_l + near_r, far_l + far_r);
        std::snprintf(buf, sizeof buf, "%.1f dB quieter at 150 m than at 15 m (inverse distance: 20)", fall);
        check(ok && std::fabs(fall - 20.0) < 1.0, "sounds fall off with distance", buf);
    }

    // -- Footsteps ---------------------------------------------------------------------------------------
    {
        // A street and a lawn near the middle of the map.
        double road[3] = {0, 0, 0}, lawn[3] = {0, 0, 0};
        bool have_road = false, have_lawn = false;
        for (double y = 0.5 * m.map_h; y < 0.5 * m.map_h + 3000 && !(have_road && have_lawn); y += 7.3)
            for (double x = 1000; x < m.map_w && !(have_road && have_lawn); x += 997.1) {
                const auto hit = cw.raycast_down(x, y, 60.0);
                if (!hit || hit->building) continue;
                if (!have_lawn && hit->surface == world::k_surface_grass) {
                    lawn[0] = x, lawn[1] = y, lawn[2] = hit->alt;
                    have_lawn = true;
                } else if (!have_road && hit->surface == world::k_surface_road && hit->alt < 0.0) {
                    road[0] = x, road[1] = y, road[2] = hit->alt;   // sunk below the pavement: a roadway
                    have_road = true;
                }
            }
        Run run;
        const bool ok = have_road && have_lawn && run.open(m);
        auto walk = [&](const double at[3], float speed, int hub, double secs) {
            audio::Scene s;
            s.cam_x = at[0], s.cam_y = at[1], s.cam_alt = at[2] + 1.65;
            s.walking = true, s.grounded = true;
            s.feet_x = at[0], s.feet_y = at[1], s.feet_alt = at[2];
            s.v[1] = speed;
            s.hub = hub;
            s.collision = &cw;
            const size_t before = run.log.size();
            for (double t = 0; t < secs; t += 1.0 / 60) run.step(s, 1.0 / 60);
            int steps = 0, surface = -1;
            for (size_t k = before; k < run.log.size(); ++k)
                if (run.log[k].cue == audio::Cue::Step) {
                    ++steps;
                    surface = run.log[k].which;
                }
            return std::pair{steps, surface};
        };
        if (ok) {
            const auto [walked, on_road] = walk(road, 4.0f, -1, 10.0);
            const auto [sprinted, on_lawn] = walk(lawn, 8.0f, -1, 10.0);
            const auto [still, unused] = walk(road, 0.0f, -1, 3.0);
            const auto [in_hub, on_metal] = walk(road, 4.0f, 0, 5.0);
            std::snprintf(buf, sizeof buf, "walking %d steps in 10 s, sprinting %d, standing %d; on a road %s, a lawn %s, "
                          "in a hub %s", walked, sprinted, still, on_road == 0 ? "concrete" : "not concrete",
                          on_lawn == 1 ? "grass" : "not grass", on_metal == 2 ? "metal" : "not metal");
            (void)unused;
            check(walked >= 20 && walked <= 25 && sprinted >= 28 && sprinted <= 33 && still == 0 && on_road == 0
                      && on_lawn == 1 && on_metal == 2,
                  "footsteps keep pace and know the ground", buf);
        } else {
            check(false, "footsteps keep pace and know the ground", "no road or lawn found, or no mixer");
        }
    }

    // -- The beds: a strip, a wood, and neither ------------------------------------------------------
    if (!m.strips.empty()) {
        // Mid-strip; in the forest strip at the y = 0 end; in the old city a kilometre beside the first
        // strip, wherever there is no tree within 40 m.
        const auto& r = m.strips[0];
        const double strip[2] = {0.5 * (r[0] + r[2]), 0.5 * (r[1] + r[3])};
        double wood[2] = {-1, -1}, town[2] = {-1, -1};
        for (double x = 0; x < m.map_w && wood[0] < 0; x += 251) {
            if (cw.trees_near(x, 750, 40) >= 100) wood[0] = x, wood[1] = 750;
        }
        for (double y = r[1] + 1000; y < r[3] && town[0] < 0; y += 97)
            if (cw.trees_near(r[2] + 1000, y, 60) == 0) town[0] = r[2] + 1000, town[1] = y;
        Run run;
        const bool ok = wood[0] >= 0 && town[0] >= 0 && run.open(m);
        auto stand = [&](const double at[2], float daylight) {
            audio::Scene s;
            s.cam_x = at[0], s.cam_y = at[1];
            const auto hit = cw.raycast_down(at[0], at[1], 100.0);
            s.cam_alt = (hit ? hit->alt : 0.0) + 1.65;
            s.daylight = daylight;
            s.collision = &cw;
            for (double t = 0; t < 6; t += 1.0 / 30) run.step(s, 1.0 / 30);
            return run.sound.levels();
        };
        if (ok) {
            const auto in_strip = stand(strip, 1.0f), in_wood = stand(wood, 1.0f), at_night = stand(wood, 0.25f),
                       in_town = stand(town, 1.0f);
            std::snprintf(buf, sizeof buf, "city/birds: mid-strip %.2f/%.2f, in a wood %.2f/%.2f (at night %.2f), in "
                          "the old city %.2f/%.2f", in_strip.city, in_strip.forest, in_wood.city, in_wood.forest,
                          at_night.forest, in_town.city, in_town.forest);
            check(in_strip.city > 0.95f && in_strip.forest < 0.05f && in_wood.forest > 0.95f && in_wood.city < 0.05f
                      && at_night.forest < 0.05f && in_town.city < 0.05f && in_town.forest < 0.05f,
                  "the city and the birds are where they should be", buf);
        } else {
            check(false, "the city and the birds are where they should be", "no wood or open town found, or no mixer");
        }
    }

    // -- The wind of a glide, and the hurts ----------------------------------------------------------------
    {
        Run run;
        if (run.open(m)) {
            audio::Scene s;
            s.cam_x = 0.5 * m.map_w, s.cam_y = 0.5 * m.map_h, s.cam_alt = 400;
            s.walking = true, s.feet_x = s.cam_x, s.feet_y = s.cam_y, s.feet_alt = 398;
            s.grounded = false, s.airspeed = 42, s.suit = true;
            for (double t = 0; t < 2; t += 1.0 / 30) run.step(s, 1.0 / 30);
            const float gliding = run.sound.levels().wind;
            s.grounded = true, s.airspeed = 0, s.suit = false;
            for (double t = 0; t < 2; t += 1.0 / 30) run.step(s, 1.0 / 30);
            const float standing = run.sound.levels().wind;
            const size_t before = run.samples;
            const double sum_before = run.sum2;
            for (int k = 1; k <= 4; ++k) {
                run.sound.hurt(k, 0.0);
                for (double t = 0; t < 1.5; t += 1.0 / 30) run.step(s, 1.0 / 30);
            }
            const double rms = std::sqrt((run.sum2 - sum_before) / std::max<size_t>(1, run.samples - before));
            std::snprintf(buf, sizeof buf, "wind %.2f gliding at 42 m/s, %.2f standing; 4 hurts heard of 4, rms %.3f",
                          gliding, standing, rms);
            check(gliding > 0.7f && standing < 0.05f && run.count(audio::Cue::Hurt, -2, true) == 4 && rms > 0.01
                      && !run.nan, "the glide's wind and the hurts", buf);
        } else {
            check(false, "the glide's wind and the hurts", "no mixer");
        }
    }

    // -- Thrown things: what they hit, and a catch -------------------------------------------------------------
    {
        Run run;
        if (run.open(m)) {
            audio::Scene s;
            s.cam_x = 0.5 * m.map_w, s.cam_y = 0.5 * m.map_h, s.cam_alt = 1.7;
            for (double t = 0; t < 0.5; t += 1.0 / 30) run.step(s, 1.0 / 30);
            const size_t before = run.samples;
            const double sum_before = run.sum2;
            for (int k = 0; k < 6; ++k) {
                run.sound.knock(k, 8.0f, k == 5, s.cam_x + 2, s.cam_y, 0.2, 10.0 + k);
                for (double t = 0; t < 0.5; t += 1.0 / 30) run.step(s, 1.0 / 30);
            }
            const double rms = std::sqrt((run.sum2 - sum_before) / std::max<size_t>(1, run.samples - before));
            const int heard = static_cast<int>(run.count(audio::Cue::Knock, -2, true));
            std::snprintf(buf, sizeof buf, "%d heard of 6, rms %.4f", heard, rms);
            check(heard == 6 && !run.nan, "thrown things are heard to land and be caught", buf);
        } else {
            check(false, "thrown things are heard to land and be caught", "no mixer");
        }
    }

    // -- The water: wading, swimming, diving, the bank, and things going in ---------------------------------------
    {
        double bank[2] = {-1, -1};
        for (double y = 0.5 * m.map_h; y < 0.5 * m.map_h + 6000 && bank[0] < 0; y += 11)
            for (double x = 500; x < m.map_w && bank[0] < 0; x += 503)
                if (const auto w = cw.water(x, y); w && w->depth > 4) bank[0] = x, bank[1] = y;
        Run run;
        if (bank[0] >= 0 && run.open(m)) {
            audio::Scene s;
            s.cam_x = bank[0], s.cam_y = bank[1], s.cam_alt = -2.8, s.collision = &cw, s.walking = true, s.grounded = true;
            s.feet_x = s.cam_x, s.feet_y = s.cam_y, s.feet_alt = -4.0, s.wet = 0.6f, s.v[1] = 2.0f;
            const auto go = [&](double secs) {
                const size_t from = run.samples;
                const double sum  = run.sum2;
                for (double t = 0; t < secs; t += 1.0 / 60) run.step(s, 1.0 / 60);
                return std::sqrt((run.sum2 - sum) / std::max<size_t>(1, run.samples - from));
            };
            go(5);
            const int waded = run.count(audio::Cue::Step, 3), dry = run.count(audio::Cue::Step) - waded;
            s.grounded = false, s.swimming = true, s.wet = 1.5f;
            go(8);
            const int   strokes = run.count(audio::Cue::Stroke, 0);
            const float river = run.sound.levels().river;
            s.v[1] = 0, s.under = true;
            go(2);
            const float under = run.sound.levels().under;
            run.sound.splash(6.0f, 0.45f, s.cam_x, s.cam_y, -3, 100.0);
            run.sound.splash(6.0f, 0.04f, s.cam_x, s.cam_y, -3, 101.0);
            go(1);
            s.under = s.swimming = false, s.wet = 0, s.cam_alt = 500, s.feet_alt = 498;
            go(5);
            const auto off = run.sound.levels();
            std::snprintf(buf, sizeof buf, "%d wading steps (%d dry), %d strokes in 8 s, river %.2f, under %.2f; %d large and %d small splash; "
                          "500 m up %.2f, %.2f", waded, dry, strokes, river, under, run.count(audio::Cue::Splash, 1),
                          run.count(audio::Cue::Splash, 0), off.river, off.under);
            check(waded >= 6 && dry == 0 && strokes >= 7 && strokes <= 13 && river > 0.8f && under > 0.95f
                      && run.count(audio::Cue::Splash, 1) == 1 && run.count(audio::Cue::Splash, 0) == 1 && off.river < 0.05f
                      && off.under == 0 && !run.nan, "the water is heard", buf);
        } else {
            check(false, "the water is heard", "no deep water found, or no mixer");
        }

        // What muffling takes: the high of a sound, not its low. The hum is 86 Hz; half of the woods' sound lies under 500, so
        // the filter is set lower for it, where a
        // second-order one takes 8.5 dB by the clip's spectrum.
        audio::Mixer mixer;
        const bool ok  = mixer.init(false);
        double lost[2] = {0, 0};
        const char* clips[2] = {"/vehicles/train_hum_loop.ogg", "/ambience/forest_loop.ogg"};
        for (int k = 0; k < 2 && ok; ++k) {
            const int c = mixer.load(k_audio + clips[k], false);
            double level[2];
            for (int muffled = 0; muffled < 2; ++muffled) {
                mixer.muffle(!muffled ? 0.0f : k == 0 ? 495.0f : 60.0f);
                const audio::Voice v = mixer.start(c, audio::Bus::World, true, 1.0f, 1.0f, std::nullopt);
                double l, r;
                ears(mixer, 0.3, 2.0, l, r);
                mixer.stop(v);
                level[muffled] = l + r;
            }
            lost[k] = db(level[0], level[1]);
        }
        std::snprintf(buf, sizeof buf, "a hum loses %.1f dB at 495 Hz, a wood %.1f at 60", lost[0], lost[1]);
        check(ok && lost[0] < 0.5 && std::fabs(lost[1] - 8.5) < 1.5, "water muffles the world", buf);
    }

    // -- A craft's day, heard from the terminal -------------------------------------------------------
    const std::string dir = std::string(ASSETS_DIR) + "/models/";
    if (m.hubs && m.hubs->flights) {
        const auto shape = world::load_craft_shape(dir + "craft");
        std::vector<std::string> names;
        for (const world::HubEnd& e : m.hubs->ends) names.push_back(e.name);
        const auto interior = world::load_hub_interior(dir + "hub", names);
        game::HubSystem   hubs;
        game::CraftSystem craft;
        Run run;
        const bool made = shape && interior && hubs.create(m, *interior) && craft.create(m, *shape, hubs) && run.open(m);
        const auto start = made ? hubs.spawn() : std::nullopt;
        if (made && start) {
            const double t0 = craft.release(0) - 30.0, t1 = t0 + craft.cycle() + 60.0, dt = 1.0 / 20;
            float  fans_bay = 0, fans_out = 1, fans_jump = 0, prev_fans = 0;
            double terminal = 0;
            int    whining = 0;
            for (double t = t0; t < t1; t += dt) {
                hubs.clock = craft.clock = t;
                audio::Scene s;
                s.clock = t;
                hubs.to_map(start->at, s.cam_x, s.cam_y, s.cam_alt);
                s.cam_alt += 1.65;
                s.walking = true, s.grounded = true;
                s.hub = start->at.hub;
                s.crafts = &craft, s.hubs = &hubs, s.collision = &cw;
                run.step(s, dt);
                const float f = craft.fans(0, t);
                const game::CraftPhase ph = craft.phase(0, t);
                if (ph == game::CraftPhase::Bay) fans_bay = std::max(fans_bay, f);
                if (ph == game::CraftPhase::Out) fans_out = std::min(fans_out, f);
                if (t > t0) fans_jump = std::max(fans_jump, std::fabs(f - prev_fans));
                prev_fans = f;
                whining = std::max(whining, run.sound.levels().crafts);
                terminal = run.sound.levels().terminal;
            }
            std::snprintf(buf, sizeof buf, "0 in its bay (%.2f), 1 flying out (%.2f), at most %.3f a step; %d whining at once",
                          fans_bay, fans_out, fans_jump, whining);
            check(fans_bay == 0 && fans_out == 1 && fans_jump < 0.05f && whining >= 1, "the craft's fans spool", buf);

            // Each craft, over one whole cycle inside the run (whatever part of its day that starts in): its
            // ramp down and up in its bay and on its pad; its trap door open for the drop and shut after; its
            // gate open and shut. The trap door's times are from its nearest release.
            const double w0 = t0 + 1.0, w1 = w0 + craft.cycle();
            bool all = true;
            std::string worst;
            // A bay's doors are heard once a release, for every craft that takes turns in it (their cues
            // carry the bay's number, in the slot of the craft with that number).
            // The gallery's doorways are numbered after the bays; and a direct flight's day is longer than this one, so
            // what its ramp does in it is counted from its poses.
            const int bays = craft.bays(), per_bay = 3;
            for (int c = 0; c < static_cast<int>(craft.count()); ++c) {
                int ramp = 0, trap = 0, gate = 0;
                double open_at = -1, shut_at = -1, worst_off = 0;
                for (const audio::CueEvent& e : run.log) {
                    if (e.which != c || e.clock < w0 || e.clock >= w1) continue;
                    ramp += e.cue == audio::Cue::Ramp;
                    gate += e.cue == audio::Cue::Gate;
                    if (e.cue == audio::Cue::TrapDoor) {
                        ++trap;
                        // From the nearest release of the bay's craft.
                        double rel = 1e9;
                        for (int k = 0; k < static_cast<int>(craft.count()); ++k) {
                            if (craft.bay_of(k) != c) continue;
                            const double from = e.clock - craft.release(k);
                            const double r = from - craft.cycle(k) * std::round(from / craft.cycle(k));
                            if (std::fabs(r) < std::fabs(rel)) rel = r;
                        }
                        (rel < 0 ? open_at : shut_at) = rel;
                        worst_off = std::max(worst_off, std::fabs(rel < 0 ? rel + 9.0 : rel - 4.0));
                    }
                }
                const int doors = c < bays ? 2 * per_bay : 0;
                int berth = 0, ramps = 4;
                if (c >= bays && c < bays + craft.berths()) berth = c == bays + craft.berths() - 1 ? 2 * per_bay : 4;
                if (craft.service(c) == game::CraftService::Direct) {
                    ramps = 0;
                    bool was = true;
                    for (double t = w0 - dt; t < w1; t += dt) {
                        const bool moves = std::fabs(craft.pose(c, t).door - craft.pose(c, t - dt).door) > 1e-4f;
                        ramps += moves && !was;
                        was = moves;
                    }
                }
                const bool good = std::abs(ramp - ramps) <= (ramps == 4 ? 0 : 1) && trap == doors && gate == doors + berth && worst_off < 0.1;
                if (!good && worst.empty()) {
                    std::snprintf(buf, sizeof buf, "craft %d: %d ramp, %d trap door (opening %.2f s, shutting %+.2f s "
                                  "from its release), %d gate", c, ramp, trap, open_at, shut_at, gate);
                    worst = buf;
                }
                all = all && good;
            }
            std::snprintf(buf, sizeof buf, "%s; %d heard from the reception", worst.empty()
                              ? "each craft's ramp ×4; each bay's trap door and gate ×2 a release (9 s before it, 4 s after), a berth's a stay" : worst.c_str(),
                          run.count(audio::Cue::TrapDoor, -2, true) + run.count(audio::Cue::Gate, -2, true));
            check(all, "the craft's doors are heard moving", buf);

            // From the menu back to the game: the world's sounds fade out and must come back (the music off,
            // so that what is heard is only theirs).
            {
                Run quiet;
                if (quiet.open(m)) {
                    quiet.sound.settings.music = 0;
                    audio::Scene s;
                    hubs.to_map(start->at, s.cam_x, s.cam_y, s.cam_alt);
                    s.cam_alt += 1.65;
                    s.walking = true, s.grounded = true, s.hub = start->at.hub;
                    s.crafts = &craft, s.hubs = &hubs, s.collision = &cw;
                    double level[3];
                    for (int stage = 0; stage < 3; ++stage) {
                        s.active = stage != 1;   // in the game, in the menu, in the game again
                        for (double t = 0; t < 3; t += 1.0 / 30) {
                            s.clock = t0 + 3 * stage + t;
                            hubs.clock = craft.clock = s.clock;
                            if (t >= 2) quiet.sum2 = 0, quiet.samples = 0;   // the last second only
                            quiet.step(s, 1.0 / 30);
                        }
                        level[stage] = 20 * std::log10(std::sqrt(quiet.sum2 / std::max<size_t>(1, quiet.samples)) + 1e-9);
                    }
                    std::snprintf(buf, sizeof buf, "in the reception %.1f dB, in the menu %.1f dB, back in it %.1f dB",
                                  level[0], level[1], level[2]);
                    check(level[0] > -50 && level[1] < -80 && std::fabs(level[2] - level[0]) < 3,
                          "the world falls quiet in the menu and comes back", buf);
                }
            }

            std::snprintf(buf, sizeof buf, "terminal bed %.2f, %d chimes in %.0f s; mix peak %.2f, rms %.3f%s",
                          terminal, run.count(audio::Cue::Chime), t1 - t0, run.peak,
                          std::sqrt(run.sum2 / std::max<size_t>(1, run.samples)), run.nan ? ", NaN!" : "");
            check(terminal > 0.95 && run.count(audio::Cue::Chime) >= 3 && run.peak < 1.5 && !run.nan
                      && run.sum2 > 0, "the terminal sounds like one", buf);
        } else {
            check(false, "the craft's fans spool", "no hubs, craft or mixer");
        }
    }

    // -- A train's stop, from its platform ---------------------------------------------------------------
    {
        game::TrainSystem ts;
        auto shape = world::load_train_shape(dir + "trains");
        Run run;
        if (shape && ts.create(m, std::move(*shape)) && run.open(m)) {
            // The first moment train 0's doors start to open.
            double t_open = -1;
            for (double t = 0.25; t < 600 && t_open < 0; t += 0.25) {
                const game::TrainState was = ts.state(0, t - 0.25), st = ts.state(0, t);
                if (was.open[0] + was.open[1] == 0 && st.open[0] + st.open[1] > 0) t_open = t;
            }
            const game::TrainState st = ts.state(0, std::max(0.0, t_open));
            int humming = 0;
            for (double t = t_open - 40; t < t_open + 40; t += 1.0 / 20) {
                audio::Scene s;
                s.clock = t;
                s.cam_x = st.x, s.cam_y = st.y, s.cam_alt = st.alt + 3;   // beside it, about a platform's height up
                s.trains = &ts, s.collision = &cw;
                run.step(s, 1.0 / 20);
                humming = std::max(humming, run.sound.levels().trains);
            }
            const int doors = run.count(audio::Cue::TrainDoor, 0, true);
            std::snprintf(buf, sizeof buf, "train 0's doors opening at %.2f s: %d door cues heard (open, shut), %d trains humming "
                          "at most", t_open, doors, humming);
            check(t_open >= 0 && doors >= 2 && doors <= 4 && humming >= 1, "a train is heard stopping", buf);
        } else {
            check(m.lines.empty(), "a train is heard stopping", "no trains or no mixer");
        }
    }
}
