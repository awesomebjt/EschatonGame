#pragma once

// What physics_check's files share: the tally, and a player who walks the real world without a
// window, through the same ECS code as the game's.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "game/hubs.h"
#include "game/player.h"
#include "game/street_life.h"
#include "game/trains.h"
#include "physics/character.h"
#include "physics/collision_world.h"
#include "physics/rotating_frame.h"
#include "world/world_loader.h"

inline int g_failures = 0;

inline void check(bool ok, const char* name, const char* detail)
{
    std::printf("%s  %-34s %s\n", ok ? "PASS" : "FAIL", name, detail);
    if (!ok) ++g_failures;
}

struct Sim
{
    entt::registry                 reg;
    entt::entity                   player = entt::null;
    const physics::CollisionWorld& world;
    physics::RotatingFrame         frame;
    double                         map_h;
    float                          worst_penetration = 0;
    double                         min_clearance     = 1e9;   // feet above the ground under them
    game::TrainSystem*             trains = nullptr;          // run() advances their clock
    game::HubSystem*               hubs   = nullptr;          // and the drums', with theirs
    const game::StreetLife*        life   = nullptr;          // the cars, on the trains' clock

    Sim(const physics::CollisionWorld& w, const world::Manifest& m)
        : world(w), frame(physics::RotatingFrame::for_radius(m.radius, m.spin)), map_h(m.map_h)
    {
        player = game::spawn_player(reg, m.radius, 0, 0, 0);
    }

    game::PlayerView view() const { return game::player_view(reg, player, frame.radius); }

    void place(double x, double y, double alt) { game::place_player(reg, player, frame.radius, x, y, alt, trains, hubs); }
    game::DrumPlace in_hub() const { return game::player_hub(reg, player); }

    // Runs `secs` of 120 Hz steps, sampling penetration after each frame-sized slice.
    void run(double secs, float forward = 0, float right = 0, float yaw = 0, bool jump = false,
             bool sprint = false)
    {
        game::PlayerInput in;
        in.forward = forward;
        in.right   = right;
        in.yaw     = yaw;
        in.sprint  = sprint;
        in.pitch   = -forward;    // as main.cpp: in the wingsuit S pulls up, D banks right
        in.bank    = right;
        if (jump) game::queue_jump(reg, player);
        std::vector<physics::Tri> tris;
        for (double t = 0; t < secs - 1e-9; t += 1.0 / 60.0) {
            const double dt = std::min(1.0 / 60.0, secs - t);
            if (trains) trains->clock += dt;
            if (hubs) hubs->clock = trains ? trains->clock : hubs->clock + dt;
            game::update_player(reg, player, in, world, frame, map_h, dt, trains, hubs, nullptr, 0, life);
            tris.clear();
            if (const game::DrumPlace h = in_hub(); h.hub >= 0) {
                hubs->collision(h.hub).gather(h.x, h.y, h.alt, 1.0f, tris);
                worst_penetration = std::max(worst_penetration, physics::capsule_penetration(tris, {}));
                continue;
            }
            const game::PlayerView v = view();
            world.gather(v.x, v.y, v.alt, 1.0f, tris);
            worst_penetration = std::max(worst_penetration, physics::capsule_penetration(tris, {}));
            if (auto g = world.raycast_down(v.x, v.y, v.alt + 0.5))
                min_clearance = std::min(min_clearance, v.alt - g->alt);
        }
    }
};

// river_check.cpp: the riverwalks and marinas.
void check_river(const world::Manifest& m, const physics::CollisionWorld& cw, const world::WorldData& w, const game::StreetLife& life);

// maglev_check.cpp: the trains, their timetable and the stations.
void check_trains(const world::Manifest& m, const physics::CollisionWorld& cw, game::TrainSystem& ts);

// hub_check.cpp: the hubs' frame and their drums; walking in them.
void check_hubs(const world::Manifest& m);
void check_hub_walk(const world::Manifest& m, const physics::CollisionWorld& cw);

// float_check.cpp: weightless beside the axis, and the Heat Works' rooms.
void check_float(const world::Manifest& m, const physics::CollisionWorld& cw, const char* world_dir);

// craft_check.cpp: the passenger craft, their flights, and riding them.
void check_signs(const world::WorldData& w);
void check_craft(const world::Manifest& m, const physics::CollisionWorld& cw, const char* world_dir);
void check_ferry(const world::Manifest& m, const physics::CollisionWorld& cw);

// life_check.cpp: the people, cars and pigeons.
void check_life(const world::Manifest& m, const physics::CollisionWorld& cw, const std::string& world_dir);

// suit_check.cpp: the wingsuit, and how hard a collision hurts.
void check_suit(const world::Manifest& m, const physics::CollisionWorld& cw);

// thrown_check.cpp: thrown and floating things.
void check_thrown(const world::Manifest& m, const physics::CollisionWorld& cw);

// catch_check.cpp: catching them, and two games playing catch over a server.
void check_catch(const world::Manifest& m, const physics::CollisionWorld& cw);

// water_check.cpp: the river's and lakes' bed, swimming, and what floats.
void check_water(const world::Manifest& m, const physics::CollisionWorld& cw);

// audio_check.cpp: the sounds, mixed without a device.
void check_audio(const world::WorldData& w, const physics::CollisionWorld& cw, const std::string& world_dir);

// talk_check.cpp
void check_talk(const world::Manifest& m, const physics::CollisionWorld& cw);
void check_cellars(const world::WorldData& w, const physics::CollisionWorld& cw);

// save_check.cpp: saved games, and the story's addresses.
void check_saves(const world::WorldData& w, const physics::CollisionWorld& cw);
