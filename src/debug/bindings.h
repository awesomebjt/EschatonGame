#pragma once

#include <cstdint>

#include <entt/entity/fwd.hpp>

namespace game { class TrainSystem; }
namespace net { class Client; }
namespace physics { class CollisionWorld; struct RotatingFrame; }
namespace render { struct CameraPos; class CloudRenderer; class LightControl; class MonumentLights; class TrainRenderer; class TreeRenderer; class WorldRenderer; }

namespace debug {

class Console;

// Game state the console's Ruby commands may read and change. Pointers into
// main.cpp's globals; they must outlive the console.
struct DebugHost
{
    render::CameraPos*     cam       = nullptr;
    float*                 yaw       = nullptr;   // radians
    float*                 pitch     = nullptr;   // radians, clamped to ±pitch_max
    float                  pitch_max = 0;
    double*                fly_speed = nullptr;   // m/s
    double                 radius    = 0;         // set once the world loads
    double                 map_h     = 0;
    render::WorldRenderer* world     = nullptr;
    bool*                  running   = nullptr;

    // Player (null until the world loads).
    entt::registry*                 registry  = nullptr;
    entt::entity*                   player    = nullptr;
    bool*                           noclip    = nullptr;
    const physics::CollisionWorld*  collision = nullptr;
    const physics::RotatingFrame*   frame     = nullptr;
    render::CloudRenderer*          clouds    = nullptr;

    // Multiplayer: the session (idle when not connected) and its clock.
    const net::Client*              net       = nullptr;
    const double*                   net_time  = nullptr;   // seconds

    render::TreeRenderer*           trees     = nullptr;
    render::LightControl*           light     = nullptr;   // the column's mode (Light)
    render::MonumentLights*         beacons   = nullptr;   // the monuments' night lights (Beacons)
    game::TrainSystem*              trains    = nullptr;
    const render::TrainRenderer*    train_models = nullptr;
    // Where the walk loop last put the camera; it takes any other place for a console teleport.
    render::CameraPos*              cam_written = nullptr;

    bool*                           telemetry = nullptr;   // the lines of numbers at the top (F3)
    bool*                           tablet    = nullptr;   // held up (TAB)
    // Calls an elevator or a tram to a stop as its button there would: applied at once, or sent to
    // the server in a session. False if that does nothing (it is there, or on its way).
    bool                          (*call)(int train, int stop) = nullptr;
};

// Defines Camera, Player, Fog, Light, Clouds, Trees, Trains, Players, Hud and the top-level helpers (me, teleport,
// look, screenshot, quit, help, clear) in the console's VM.
void install_bindings(Console& console, DebugHost& host);

} // namespace debug
