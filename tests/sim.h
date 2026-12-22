#pragma once

// What physics_check's files share: the tally, and a player who walks the real world without a
// window, through the same ECS code as the game's.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "game/player.h"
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

    Sim(const physics::CollisionWorld& w, const world::Manifest& m)
        : world(w), frame(physics::RotatingFrame::for_radius(m.radius)), map_h(m.map_h)
    {
        player = game::spawn_player(reg, m.radius, 0, 0, 0);
    }

    game::PlayerView view() const { return game::player_view(reg, player, frame.radius); }

    void place(double x, double y, double alt) { game::place_player(reg, player, frame.radius, x, y, alt); }

    // Runs `secs` of 120 Hz steps, sampling penetration after each frame-sized slice.
    void run(double secs, float forward = 0, float right = 0, float yaw = 0, bool jump = false,
             bool sprint = false)
    {
        game::PlayerInput in;
        in.forward = forward;
        in.right   = right;
        in.yaw     = yaw;
        in.sprint  = sprint;
        if (jump) game::queue_jump(reg, player);
        std::vector<physics::Tri> tris;
        for (double t = 0; t < secs - 1e-9; t += 1.0 / 60.0) {
            const double dt = std::min(1.0 / 60.0, secs - t);
            if (trains) trains->clock += dt;
            game::update_player(reg, player, in, world, frame, map_h, dt, trains);
            const game::PlayerView v = view();
            tris.clear();
            world.gather(v.x, v.y, v.alt, 1.0f, tris);
            worst_penetration = std::max(worst_penetration, physics::capsule_penetration(tris, {}));
            if (auto g = world.raycast_down(v.x, v.y, v.alt + 0.5))
                min_clearance = std::min(min_clearance, v.alt - g->alt);
        }
    }
};

// maglev_check.cpp: the trains, their timetable and the stations; and the elevators and trams.
void check_trains(const world::Manifest& m, const physics::CollisionWorld& cw, game::TrainSystem& ts);
// `ends`: bit 0 the way up at the near end of the cylinder, bit 1 at the far one.
// The north end's elevators and trams: part "mast" (up and down by elevator), "arm" (out by tram to the
// hatch), "cage" (leaps at the arm's bars), "back" (the tram home); anything else all of them.
void check_scaffold(const world::Manifest& m, const physics::CollisionWorld& cw, game::TrainSystem& ts, const std::string& part);
