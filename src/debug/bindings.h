#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include <entt/entity/fwd.hpp>

namespace audio { class Mixer; class Soundscape; }
#include "game/toolbox.h"

namespace game { class TrainSystem; class HubSystem; class CraftSystem; class SignSystem; struct MapView; struct PlayerInput; class Talk; struct Story; class Notebook; class Saves; class Cellars; }
namespace net { class Client; }
namespace physics { class CollisionWorld; struct RotatingFrame; }
namespace world { struct HubManifest; }
namespace render { struct CameraPos; class CloudRenderer; class FigureRenderer; class LightControl; class MonumentLights; class TrainRenderer; class TreeRenderer; class WorldRenderer; }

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
    render::FigureRenderer*         figures   = nullptr;   // people, pigeons and cars (Figures)
    render::MonumentLights*         beacons   = nullptr;   // the monuments' night lights (Beacons)
    game::TrainSystem*              trains    = nullptr;
    const render::TrainRenderer*    train_models = nullptr;
    // Where the walk loop last put the camera; it takes any other place for a console teleport.
    render::CameraPos*              cam_written = nullptr;

    bool*                           telemetry = nullptr;   // the lines of numbers at the top (F3)
    bool*                           tablet    = nullptr;   // held up (TAB)
    double*                         map_across = nullptr;  // metres of floor over its screen
    bool*                           map_north = nullptr;   // north up on it, not the way one looks
    game::MapView*                  map_view  = nullptr;   // where on it one looks about, and the place marked
    float*                          fov       = nullptr;   // degrees, top to bottom

    // Set once the world loads, like radius.
    double                          column_gap = 0;        // how far short of each apex the light column stops
    const world::HubManifest*       hubs      = nullptr;   // the hubs at the apexes, if the world has them
    const game::HubSystem*          hub_walk  = nullptr;   // their drums, if their interiors loaded
    const game::CraftSystem*        craft     = nullptr;   // the passenger craft, if they loaded
    const game::SignSystem*  signs     = nullptr;   // for the streets' names
    // The drums' and the craft's copies of the trains' clock, which main.cpp refreshes once a frame:
    // set with it, so that what is asked or placed after a change of clock in the same frame agrees.
    double*                         hub_clock   = nullptr;
    double*                         craft_clock = nullptr;

    bool*                           water     = nullptr;   // drawn near by as water one sees into
    bool*                           mirrors   = nullptr;   // ... that reflects its banks
    game::PlayerInput*              held      = nullptr;   // movement keys held by the console (Player.hold)
    // The story (Story): starting it (false if this world or a session won't have it), its conversation, and what is kept.
    std::function<bool()>           start_story;
    std::function<void()>           use;                    // E (Player.use)
    game::Talk*                     talk  = nullptr;
    int*                            talk_choice = nullptr;  // the answer the arrows are on, from 0
    game::Story*                    story = nullptr;
    // The tools the player has, and switching one whatever the story says (Tools).
    game::Toolbox*                  toolbox = nullptr;
    std::function<void(game::Tool, bool)> switch_tool;
    // The first work order (Story.order, .look) without the flight, the notebook (Story.compare, Hud.notebook), the cellars.
    std::function<bool()>                   give_order;
    std::function<bool(const std::string&)> look_at;
    std::function<bool(const std::string&)> talk_to;        // somebody in the hub
    // The saved games (Save): under a name, which is filled in if it is empty; by one. What went wrong, or nothing.
    std::function<std::string(std::string&)>       save_game;
    std::function<std::string(const std::string&)> load_game;
    const game::Saves*                      saves = nullptr;
    game::Notebook*                         notebook = nullptr;
    bool*                                   notebook_page = nullptr;
    const game::Cellars*                    cellars = nullptr;
    // The sounds (Audio), if there is an output to play them on.
    audio::Soundscape*              sound = nullptr;
    const audio::Mixer*             mixer = nullptr;
};

// Defines Camera, Player, Fog, Light, Clouds, Trees, Trains, Hub, Craft, Players, Hud and the top-level helpers (me, teleport,
// look, screenshot, quit, help, clear) in the console's VM.
void install_bindings(Console& console, DebugHost& host);

} // namespace debug
