#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <fstream>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <functional>
#include <map>
#include <thread>
#include <memory>
#include <future>
#include <optional>
#include <string>
#include <vector>

#ifdef __GLIBC__
#include <malloc.h>
#endif

#include <bgfx/bgfx.h>
#include <bimg/bimg.h>
#include <bx/file.h>
#include <bx/math.h>
#include <SDL3/SDL.h>
#include <entt/entt.hpp>

#include "audio/mixer.h"
#include "audio/soundscape.h"
#include "core/film.h"
#include "core/settings.h"
#include "core/spans.h"
#include "input/input.h"
#include "debug/bindings.h"
#include "debug/console.h"
#include "ecs/components/physics.h"
#include "ecs/components/player.h"
#include "game/craft.h"
#include "game/cellars.h"
#include "game/notebook.h"
#include "game/opening.h"
#include "game/player.h"
#include "game/ground_seats.h"
#include "game/hubs.h"
#include "game/map_view.h"
#include "game/injury.h"
#include "game/save.h"
#include "game/seats.h"
#include "game/signs.h"
#include "game/talk.h"
#include "game/story_places.h"
#include "game/street_life.h"
#include "game/thrown.h"
#include "game/toolbox.h"
#include "game/thrown_link.h"
#include "game/trains.h"
#include "net/client.h"
#include "net/dedicated.h"
#include "physics/collision_world.h"
#include "physics/rotating_frame.h"
#include "render/avatar_renderer.h"
#include "render/ball_renderer.h"
#include "render/cloud_renderer.h"
#include "render/crt_text.h"
#include "render/sign_renderer.h"
#include "render/light_modes.h"
#include "render/boat_lights.h"
#include "render/craft_lights.h"
#include "render/monument_lights.h"
#include "render/openings.h"
#include "render/lamp_lights.h"
#include "render/marking_renderer.h"
#include "render/pipe_renderer.h"
#include "render/sky_window.h"
#include "render/outside.h"
#include "render/shader.h"
#include "render/bridge_renderer.h"
#include "render/craft_renderer.h"
#include "render/figure_renderer.h"
#include "render/head_lights.h"
#include "render/tablet_renderer.h"
#include "render/screen_tint.h"
#include "render/hub_renderer.h"
#include "render/train_renderer.h"
#include "render/tree_renderer.h"
#include "render/water_renderer.h"
#include "render/world_renderer.h"
#include "world/bridge_models.h"
#include "world/building_models.h"
#include "world/craft_models.h"
#include "world/craft_shape.h"
#include "world/facades.h"
#include "world/figure_models.h"
#include "world/hull.h"
#include "world/hub_interior.h"
#include "world/markings.h"
#include "world/pipes.h"
#include "world/train_models.h"
#include "world/train_shape.h"
#include "world/tree_models.h"
#include "world/world_loader.h"
#include "world/wrap.h"

// The window, 1280 x 720 but for a film (--film-size).
static uint32_t g_width  = 1280;
static uint32_t g_height =  720;

// bgfx's embedded debug font is 8 px wide × 16 px tall.
static uint16_t g_cols = 1280 / 8;   // 160
static uint16_t g_rows =  720 / 16;  // 45

// Return the column that left-aligns a string of `len` chars at the centre.
static uint16_t cx(uint16_t len) { return (g_cols - len) / 2; }

enum class Screen { Title, Menu, Name, SaveName, Load, Credits, Game };

// Scene state — created once on first Game entry, destroyed on shutdown.
static render::WorldRenderer g_world;
static render::CloudRenderer g_clouds;
static constexpr double     k_day_length = 1200.0;   // s: the light's day, noon to noon
static render::LightControl  g_light;    // the column's mode and fades; drives g_world.light
static render::MonumentLights g_beacons; // the monuments' lights at night
static render::TreeRenderer  g_trees;
static render::BridgeRenderer g_bridges;   // their stonework; the roadways are terrain
static render::BridgeRenderer g_maglev;    // the lines' guideway and pillars
static render::BridgeRenderer g_stations;  // their platforms, ramps and roofs
// The transfer tables' decks among the stations' modules: which, the table, and where it was loaded.
struct TableDeck { size_t type = 0, module = 0; int table = 0; float x = 0; };
static std::vector<TableDeck> g_table_decks;
static render::BridgeRenderer g_props;     // the parks' benches
static render::BridgeRenderer g_shops, g_eateries, g_lobbies;   // the skyscrapers' ground floors
static render::BridgeRenderer g_cellar_models;                  // and what is under them, drawn only from down there
static render::BridgeRenderer g_fronts;                         // and the old city's
static render::BridgeRenderer g_cathedrals;
static render::BridgeRenderer g_riverwalk, g_marina;
static render::BridgeRenderer g_diners;    // the corner diners: rooms, fronts and terraces
static render::BridgeRenderer g_street_signs;  // the posts and blades on the streets' corners
static render::BridgeRenderer g_lamps;     // the street and park lamps' posts
static render::LampLights     g_lamp_lights;   // their glow at night (and their pools, via g_trees)
static render::MarkingRenderer g_markings; // the lines, crossings and manholes on the roads
static render::BridgeRenderer g_landmarks; // the roundabouts' statues and domed halls
static render::BridgeRenderer g_features;  // the strips' stadiums, park, fairs and zoos
static render::TrainRenderer g_train_models;
static render::TabletRenderer g_tablet;    // in the player's left hand (TAB)
static render::ScreenTint     g_tint;      // red when the player is hurt
// Views render in id order. The clouds have a view of their own after the world's
// because bgfx sorts a view's blended draws by program, not by submission, and they
// must cover the monuments' lights (blended too, in the world's view).
static constexpr bgfx::ViewId k_view_mirror      = 0;   // the banks upside down, for the water (render target)
static constexpr bgfx::ViewId k_view_world       = 1;
static constexpr bgfx::ViewId k_view_water       = 2;   // the water's surface near by, over the world; same camera and target
static constexpr bgfx::ViewId k_view_glow        = 3;   // the lights' halos, over the water as well
static constexpr bgfx::ViewId k_view_clouds      = 4;   // same camera and target, no clear
static constexpr bgfx::ViewId k_view_tree_shadow = 5;   // the trees' shade window (render target)
static constexpr bgfx::ViewId k_view_held        = 6;   // what the player holds, over the world (depth cleared)
static constexpr bgfx::ViewId k_view_hurt        = 7;   // the red pulse of a hurt, over the world and the tablet
static constexpr bgfx::ViewId k_view_plate       = 8;   // the plan the river reflects (render target, drawn once)
static constexpr bgfx::ViewId k_view_ui          = 9;   // the amber title, menu and pause screen, over the world
static constexpr bgfx::ViewId k_view_headlights  = 11; // the cars' beams from above (render target, for the next frame)
static constexpr bgfx::ViewId k_view_console     = 10;   // over everything, the menus included
static std::vector<world::Manifest::Site> g_sites;      // the strips' parks, fairs and the like, for the tablet's map
static game::SignSystem       g_signs;                  // the boards at the stations and the hubs
static render::SignRenderer   g_sign_faces;             // ... and what is written on them
static std::vector<game::SignFace> g_sign_list;
static render::CrtText        g_crt;                    // their text
static bool                  g_scene_loaded = false;
static bool                  g_load_failed  = false;

// Camera position in map space. Walking, it sits at the player's eyes; in noclip
// it flies free. --pos sets it (the player then falls from there).
static render::CameraPos g_cam;
static bool              g_cam_from_args = false;
static bool              g_view_from_args = false;

// The player: a capsule colliding with the static world in the rotating frame.
static entt::registry          g_registry;
static entt::entity            g_player = entt::null;
static physics::CollisionWorld g_collision;
static physics::RotatingFrame  g_frame;
static game::TrainSystem       g_trains;
static game::HubSystem         g_hub_walk;   // the hubs' drums as somewhere to walk; its clock is g_trains'.
static render::HubRenderer      g_hubs;      // the hubs at the apexes
static render::Outside          g_outside;   // the cylinders from outside, and all of the sky: out of the ferry's windows
static render::SkyWindow        g_sky;       // the Moon and the stars, out of the Heat Works' window
static render::PipeRenderer     g_pipes;     // the cooling's pipes on the struts and the domes
static game::CraftSystem       g_craft;     // the passenger craft from the north hub; its clock is g_trains'.
static render::HeadLights      g_head_lights;     // the moving cars' beams on the road
static std::vector<render::HeadBeam> g_beams;     // this frame's
static render::BoatLights      g_boat_lights;
static render::CraftLights     g_craft_lights;    // their navigation lights, beacons and strobes
static render::CraftRenderer   g_craft_models;
static bool                    g_noclip = false;     // F toggles free-fly
static render::CameraPos       g_cam_written;        // camera as the player last set it

// Camera orientation controlled by mouselook, relative to the local "up" (toward
// the axis). Yaw 0 looks along the axis (+Y in map space); yaw wraps freely.
// Pitch tilts up/down, clamped to straight down / straight up.
static float g_cam_yaw              = 0.0f;
static float g_cam_pitch            = 0.0f;
static constexpr float k_mouse_sens = 0.002f;          // radians per pixel
static constexpr float k_stick_turn = 3.2f;            // radians a second, with the right stick all the way over
static input::Input    g_input;                         // keys, buttons and sticks as actions
static game::GroundSeats g_ground_seats;     // the benches, and the chairs in diners, restaurants and halls
static core::Settings  g_settings;                      // kept between runs (settings.json), but for scripted ones
static std::string     g_settings_path;

// The wingsuit's view (update_player): the heading it last turned with, how long the mouse has been still,
// and the view's roll, which follows the bank.
static float  g_suit_heading = 0.0f;
static bool   g_suit_was     = false;
static double g_mouse_still  = 0.0;
static float  g_view_roll    = 0.0f;

// Floating beside the axis (ecs::Floating) one faces any way: g_cam_yaw, g_cam_pitch and g_view_roll then only follow
// the body; where they don't, somebody (the console) has looked elsewhere.
static bool g_afloat = false;

// The red pulse of the last hurt (game/injury.h): its level, the time since it, and the injury count seen.
static int      g_hurt_level = 0;
static double   g_hurt_time  = 1e9;
static uint32_t g_hurt_seen  = 0;
static constexpr float k_pitch_max  = bx::kPiHalf;

// The HUD: F3 shows the numbers along the top; TAB raises the tablet, and the eyes go down to it.
static bool             g_telemetry    = false;
static bool             g_tablet_up    = false;
static float            g_tablet_raise = 0.0f;         // 0..1, following g_tablet_up
static constexpr float  k_tablet_time  = 0.35f;        // s to raise or lower it
static constexpr float  k_tablet_gaze  = 0.21f;        // radians the eyes drop to it (12°)
// Its map: metres of floor across the screen, as asked for (the wheel) and as it follows; and whether north is up (N) or
// the way one looks.
static double           g_map_across = 800.0, g_map_across_now = 800.0;
static bool             g_map_north  = false;
static constexpr double k_map_near = 250.0, k_map_far = 24000.0;
static game::MapView    g_map_view;                    // looking about it (the arrows), and the place marked (M)
static render::TabletMap g_tablet_map;

// What E would act on: the thing the eyes are on within reach, and what pressing E would do. Nothing
// offers itself yet (the elevators' and trams' buttons went with them); the hubs' doors and the
// flying craft will.
struct Target
{
    std::string           prompt;   // "[E] open the door"
    std::function<void()> act;
};
static std::optional<Target> g_target;

// The story (docs/STORY.md): what it remembers, who is talking, and, until he is gone from it, the opening's flight.
static game::Story                  g_story;
static game::Talk                   g_talk;
static int                          g_talk_choice = 0;      // the answer the arrows are on
static std::optional<game::Opening> g_opening;              // the first flight, from sitting down in it until its craft has left again
static bool                         g_he_left = false;      // Thad Martin has got off
static bool                         g_story_wanted = false; // NEW STORY: once the world is there
static constexpr int                k_story_pad = 2;        // Trantor's
static constexpr double             k_story_clock = 1000.0; // the hour at which it opens: morning, and ten minutes before it gets dark
static constexpr double             k_story_light = 1200.0; // the day it is an hour of (light_cycle)
static constexpr double             k_story_seat = 27.0;    // s before the first flight when whoever is aboard, but in no seat, is put in one
static bool                         g_boarding   = false;   // Thad Martin is on his way to his seat
// The people in the hub (docs/story/00-the-arrival.md): their scenes, whom the player is talking to, and how each has turned to them.
static std::vector<game::TalkScene> g_hub_scenes;
static int                          g_talk_to = -1;         // of g_hub_walk.people()
static std::vector<float>           g_person_turn;
static float                        g_story_dark = 0.0f;    // the fade that hides it, 0 to 1
static std::string                  g_task;                 // what the player is to do now: task_text's name for it
static double                       g_task_time  = 1e9;     // s since it was given
static game::StoryPlaces            g_places;               // the first work order's address, the player's flat, Thad Martin's diner
static game::Saves                  g_saves;
static std::optional<game::SaveGame> g_load_wanted;         // picked in the menu: once the world is there
static double                       g_saved_clock = -1;     // the trains' clock when the game was last saved or loaded
static std::string                  g_cylinder;             // the world's name and seed: a save fits no other
static int                          g_seed = 0;
static std::string                  g_title;                // what it is called
// The cylinder beside it, where the ferry goes: what it is called, and its folder, empty if it isn't installed.
static std::string                  g_twin_title, g_twin_dir;
// The cylinder the game began in, whose the story is. In the other nobody of it is met, and none of its places are.
static std::string                  g_home;
static bool at_home() { return g_home.empty() || g_home == g_cylinder; }

// The cellars, the lifts to them, and the notebook on the tablet (docs/decisions/0048-cellars-and-the-first-work-order.md).
static game::Cellars  g_cellars;
static int            g_first_cellar = -1;      // the first work order's
static std::optional<size_t> g_first_needle;    // of its supply thermometer, among the cellars' second type
struct LiftRide { int cellar = -1; bool down = false; double t = 0; };
static LiftRide       g_lift;                   // under way while its cellar is one
static float          g_lift_dark = 0.0f;       // the picture is dark while it runs
static game::Notebook g_notebook;
static game::Toolbox  g_toolbox;                // the tools the player has been given, or the console switched on
static uint32_t       g_tools_seen = ~0u;       // those the story gave, as of the last frame: a new one is told of
static std::string    g_tool_notice;            // what is said of one
static double         g_tool_notice_left = 0;   // s
static bool           g_notebook_page = false;  // what the tablet shows, instead of the map
static float          g_notebook_near = 0.0f;   // 0..1: how far it has come up to be read
static std::string    g_note_said;              // what came of the last comparison
static double         g_note_time = 1e9;        // s since

static constexpr double k_start_altitude = 200.0;      // noclip fallback if no street is found
static double           g_fly_speed       = 40.0;      // m/s; Shift ×10, console-settable
static double           g_cylinder_radius = 0.0;       // from the manifest
static double           g_map_h           = 0.0;
static double           g_column_radius   = 0.0;       // the light column's
static double           g_column_gap      = 0.0;       // how far short of each apex the column stops
static std::optional<world::HubManifest> g_hub_shape; // the manifest's hubs, for the console

// Drop-down Ruby console (Shift+`) and the game state its commands can reach.
static debug::Console   g_console;
static debug::DebugHost g_debug_host;
struct StartupLine { const char* code; bool show; };
static std::vector<StartupLine> g_console_lines;   // --console / --exec, run once the world loads
static bool                     g_startup_done = false;
static uint64_t                 g_startup_at   = 0;   // ns, when the world finished loading

// Where the world data lives; see resolve_data_dirs. Shaders are held by render::shader_dir().
static std::string g_world_dir;
static std::string g_assets_dir;
static std::string g_shader_dir_arg;

// --shot: render one frame of the world to a PNG and exit (for headless checks).
static const char* g_shot_path = nullptr;

// --film: a video, drawn at its own pace (core::Film). The console's Film.path says where the camera is.
static core::Film  g_film;
static bool        g_bench     = false;     // --bench
static const char* g_film_path = nullptr;
static int         g_film_fps = 60, g_film_blur = 4;
static double      g_film_secs = 10;
constexpr double   k_film_lead = 1.0;     // s run before the first frame, for the sounds to settle
static const char* g_script_path = nullptr;
static float       g_fov = 70.0f;         // degrees, top to bottom

// Multiplayer. --server runs headless and never reaches the window code;
// --connect joins one once the world has loaded.
static bool                  g_server_mode = false;
static uint16_t              g_port        = net::k_default_port;
static std::string           g_connect_host;
static uint16_t              g_connect_port = net::k_default_port;
static net::Invite           g_connect_invite{};
static net::Client           g_net;
static double                g_net_time = 0;     // seconds, the clock g_net runs on
static render::AvatarRenderer g_avatars;
static std::vector<render::Avatar> g_avatar_list;
static void under_canopy(render::Avatar& a, float yaw, const float v[3], float bank, float open);

// Thrown things (game/thrown.h): the kind in hand, and how long the button has been down.
static render::BallRenderer g_balls;
static render::WaterRenderer g_water;
static game::PlayerInput     g_held_keys;    // the console's (Player.hold)
static double g_scene_time = 0;     // s the picture has run: what sways and flows goes by it
static game::ThrownLink     g_thrown_link;            // in a session
static game::Talk           g_guide;                  // what the guide of the ride in from Earth is saying (update_guide)
static int                  g_guide_said = -1;        // < 0: not begun
static std::set<int>        g_pouches_taken;          // of the ferry's (world::CraftShape::pouches), this ride
static std::vector<game::OtherPlayer> g_others;       // its other players, as drawn
static bool                 g_holding = false;        // a caught one is in hand
static int                  g_in_hand      = game::k_hand_ball;   // what of game::Toolbox's: a tool, or a kind to throw
static double               g_wheel        = 0.0;    // of a notch, turned but not yet acted on
static double               g_throw_held   = -1.0;   // s; < 0: not winding up
static double               g_throw_notice = 0.0;    // s left of saying what is in hand
static constexpr double     k_throw_windup = 0.8;    // s to the hardest throw

// People on the pavements, platforms, benches and in the seats of trains, craft and cars; the cars, parked
// and moving; the pigeons (game/street_life.h, render/figure_renderer.h).
static game::StreetLife                    g_life;
static std::vector<audio::Belfry>          g_belfries;     // from the load to start_scene, which hands them to the soundscape
static world::FigureModels                 g_figure_models;
static render::FigureRenderer              g_figures;
static std::vector<render::FigureInstance> g_figure_list;

// Sound: the output device, and what plays on it (src/audio/). --mute, and --shot, open no device.
static audio::Mixer      g_mixer;
static audio::Soundscape g_sound;
static bool              g_mute_arg = false;

// -----------------------------------------------------------------------
// bgfx callback: forwards traces and writes screenshots as PNG
// -----------------------------------------------------------------------

struct BgfxCallback final : public bgfx::CallbackI
{
    bool shot_done = false;
    std::atomic<uint32_t> asserts{0};      // --bench fails on any
    std::atomic<uint32_t> film_pictures{0};

    void fatal(const char* file, uint16_t line, bgfx::Fatal::Enum code, const char* str) override
    {
        fprintf(stderr, "bgfx fatal %s:%u: %s\n", file, line, str);
        if (code != bgfx::Fatal::DebugCheck) abort();
        ++asserts;
    }
    void traceVargs(const char* /*file*/, uint16_t /*line*/, const char* format, va_list args) override
    {
        vfprintf(stderr, format, args);
    }
    void profilerBegin(const char*, uint32_t, const char*, uint16_t) override {}
    void profilerBeginLiteral(const char*, uint32_t, const char*, uint16_t) override {}
    void profilerEnd() override {}
    // Compiled pipelines, kept between runs in the user's cache folder: a driver that keeps none itself
    // takes half a second over the first frame. The driver checks that what it reads is its own.
    static std::filesystem::path cache_file(uint64_t id)
    {
        static const std::filesystem::path dir = [] {
            std::filesystem::path d;
            if (const char* c = std::getenv("XDG_CACHE_HOME"); c && *c) d = c;
            else if (const char* l = std::getenv("LOCALAPPDATA"); l && *l) d = l;
            else if (const char* h = std::getenv("HOME"); h && *h) d = std::filesystem::path(h) / ".cache";
            if (d.empty()) return d;
            d /= "eschaton";
            d /= "pipelines";
            std::error_code e;
            std::filesystem::create_directories(d, e);
            return e ? std::filesystem::path() : d;
        }();
        if (dir.empty()) return {};
        char name[24];
        std::snprintf(name, sizeof name, "%016llx.bin", static_cast<unsigned long long>(id));
        return dir / name;
    }
    uint32_t cacheReadSize(uint64_t id) override
    {
        std::error_code e;
        const auto f = cache_file(id);
        const auto n = f.empty() ? 0 : std::filesystem::file_size(f, e);
        return e ? 0 : static_cast<uint32_t>(n);
    }
    bool cacheRead(uint64_t id, void* data, uint32_t size) override
    {
        std::ifstream in(cache_file(id), std::ios::binary);
        return in && in.read(static_cast<char*>(data), size) && in.gcount() == static_cast<std::streamsize>(size);
    }
    void cacheWrite(uint64_t id, const void* data, uint32_t size) override
    {
        const auto f = cache_file(id);
        if (f.empty()) return;
        // Beside it, then in its place, so that a crash can't leave half a file; two games at once each write their own.
        auto part = f;
        part += "." + std::to_string(SDL_GetTicksNS()) + ".part";
        std::error_code e;
        {
            std::ofstream out(part, std::ios::binary);
            if (!out.write(static_cast<const char*>(data), size)) e = std::make_error_code(std::errc::io_error);
        }
        if (!e) std::filesystem::rename(part, f, e);
        if (e) std::filesystem::remove(part, e);
    }
    void screenShot(const char* path, uint32_t width, uint32_t height, uint32_t pitch,
                    bgfx::TextureFormat::Enum format, const void* data, uint32_t /*size*/,
                    bool yflip) override
    {
        if (g_film.is_open()) {
            g_film.frame(static_cast<const uint8_t*>(data), width, height, pitch, format == bgfx::TextureFormat::BGRA8, yflip);
            ++film_pictures;
            return;
        }
        bx::FileWriter writer;
        bx::Error      err;
        if (bx::open(&writer, bx::FilePath(path), false, &err)) {
            bimg::imageWritePng(&writer, width, height, pitch, data,
                                static_cast<bimg::TextureFormat::Enum>(format), yflip, &err);
            bx::close(&writer);
        }
        if (err.isOk()) printf("screenshot: %s (%ux%u)\n", path, width, height);
        else            fprintf(stderr, "screenshot: failed to write %s\n", path);
        shot_done = true;
    }
    void captureBegin(uint32_t, uint32_t, uint32_t, bgfx::TextureFormat::Enum, bool) override {}
    void captureEnd() override {}
    void captureFrame(const void*, uint32_t) override {}
};

static BgfxCallback g_bgfx_callback;

// -----------------------------------------------------------------------
// Scene setup
// -----------------------------------------------------------------------

// Loads every chunk of the cylinder and uploads it. Blocking: a few seconds.
// Which of the stations' modules are the transfer tables' decks, and which table each one is: the one whose
// middle it stands on (the deck waits on the table's track, as the manifest gives it).
static void find_table_decks(const world::Manifest& m)
{
    g_table_decks.clear();
    if (!m.platforms) return;
    for (size_t type = 0; type < m.platforms->types.size(); ++type) {
        if (m.platforms->types[type].name != "table_deck") continue;
        const auto& list = g_stations.instances(type);
        for (size_t k = 0; k < list.size(); ++k) {
            const world::BridgeInstance& b = list[k];
            const double x = (b.col + 0.5) * m.chunk_x + b.x, y = (b.row + 0.5) * m.chunk_y + b.y;
            for (size_t q = 0; q < m.tables.size(); ++q)
                if (std::fabs(world::wrap_dx(x - m.tables[q].x)) < 1.0 && std::fabs(y - m.tables[q].y) < 1.0)
                    g_table_decks.push_back({type, k, static_cast<int>(q), b.x});
        }
    }
}

// Slides each deck to where its table is at the trains' clock.
static void move_table_decks()
{
    for (const TableDeck& d : g_table_decks) {
        if (d.table >= static_cast<int>(g_trains.tables())) continue;
        const world::TransferTable& g = g_trains.table(d.table);
        g_stations.instances(d.type)[d.module].x
            = d.x + static_cast<float>(world::wrap_dx(g_trains.table_x(d.table, g_trains.clock) - g.x));
    }
}

// The fairs' rides (features of type with a `spin`): each instance's heading, wheel angle or place as it was
// loaded, which the clock turns from.
struct Ride
{
    size_t                type;
    float                 spin, axle_z, orbit;
    bool                  axle;
    std::vector<std::array<float, 5>> base;   // x, y, z, rot, slope (a car's angle round its wheel)
};
static std::vector<Ride> g_rides;

static void find_rides(const world::Manifest& m)
{
    g_rides.clear();
    if (!m.features || !g_features.ready()) return;
    for (size_t t = 0; t < m.features->types.size(); ++t) {
        const world::BridgeType& bt = m.features->types[t];
        if (bt.spin == 0) continue;
        Ride r{t, bt.spin, bt.axle_z, bt.orbit, bt.axle, {}};
        for (world::BridgeInstance& b : g_features.instances(t)) {
            r.base.push_back({b.x, b.y, b.z, b.rot, b.slope});
            if (bt.orbit > 0) b.slope = 0;   // a car hangs level: its slope is its angle, not a shear
        }
        if (bt.axle && bt.orbit == 0) g_features.spin(t, bt.axle_z);
        g_rides.push_back(std::move(r));
    }
}

// Every ride turned to the clock: a pure function of it, so everyone in a session sees the same.
static void move_rides()
{
    const double t = g_trains.clock;
    for (const Ride& r : g_rides) {
        std::vector<world::BridgeInstance>& list = g_features.instances(r.type);
        const double turn = std::fmod(r.spin * t, 2.0 * 3.14159265358979);
        for (size_t k = 0; k < list.size() && k < r.base.size(); ++k) {
            const auto& b = r.base[k];
            world::BridgeInstance& in = list[k];
            if (r.orbit > 0) {
                // Round the axle in the wheel's plane (module y, z), the car hanging under its pivot.
                const double a = b[4] + turn;
                const double oy = r.orbit * std::cos(a);
                in.x = static_cast<float>(b[0] - std::sin(b[3]) * oy);
                in.y = static_cast<float>(b[1] + std::cos(b[3]) * oy);
                in.z = static_cast<float>(b[2] + r.axle_z + r.orbit * std::sin(a));
            } else if (r.axle) {
                in.slope = static_cast<float>(b[4] + turn);
            } else {
                in.rot = static_cast<float>(b[3] + turn);
            }
        }
    }
}

// The boats under way are more of the marina's models, moved with the clock: each one's index among its type's.
static std::vector<size_t> g_boat_modules;
static std::vector<uint8_t> g_boat_out;     // 1: among what is drawn; the rest lie out of the world
static double              g_boat_chunk[2] = {502, 500};

static void find_boats(const world::Manifest& m)
{
    g_boat_modules.clear();
    g_boat_out.assign(g_life.boat_count(), 1);
    g_boat_chunk[0] = m.chunk_x, g_boat_chunk[1] = m.chunk_y;
    if (!g_marina.ready() || !g_boat_lights.create(m.radius)) return;
    for (uint32_t k = 0; k < g_life.boat_count(); ++k)
        g_boat_modules.push_back(g_marina.add(static_cast<size_t>(g_life.boat_types()[g_life.boat(k, 0).type].module), {0, 0, 0, 0, 0, 0, 1, 0}));
}

static void move_boats()
{
    constexpr double k_turn = 2.0 * std::numbers::pi, k_reach = 1800.0;
    constexpr float  k_nowhere = -4000.0f;      // chunks along the axis: farther than any are drawn
    g_water.trails.clear();
    if (g_boat_modules.empty()) return;
    const auto instance = [](uint32_t k) -> world::BridgeInstance& {
        return g_marina.instances(static_cast<size_t>(g_life.boat_types()[g_life.boat_type(k)].module))[g_boat_modules[k]];
    };
    // Those too far to be drawn stay out of the way, unmoved: from most of the habitat that is all of them.
    static std::vector<game::MovingBoat> near;
    static std::vector<uint8_t>          out;
    near.clear();
    // How far round the floor `far` reaches: farther the higher one is, all the way from the axis.
    const double floor = g_cylinder_radius, eye = std::max(floor - g_cam.alt, 1.0), far = g_marina.far;
    const double round = floor * std::acos(std::clamp((floor * floor + eye * eye - far * far) / (2.0 * floor * eye), -1.0, 1.0));
    g_life.boats_near(g_cam.x, g_cam.y, std::max(far, round) + 50.0, g_trains.clock, near);
    out.assign(g_boat_modules.size(), 0);
    for (const game::MovingBoat& b : near) out[b.id] = 1;
    for (uint32_t k = 0; k < out.size(); ++k)
        if (g_boat_out[k] && !out[k]) instance(k).row = k_nowhere;
    g_boat_out.swap(out);
    for (const game::MovingBoat& b : near) {
        const uint32_t         k    = b.id;
        const game::BoatType&  type = g_life.boat_types()[b.type];
        world::BridgeInstance& in   = instance(k);
        in.col = static_cast<float>(std::floor(b.x / g_boat_chunk[0]));
        in.row = static_cast<float>(std::floor(b.y / g_boat_chunk[1]));
        in.x   = static_cast<float>(b.x - (in.col + 0.5) * g_boat_chunk[0]);
        in.y   = static_cast<float>(b.y - (in.row + 0.5) * g_boat_chunk[1]);
        in.z   = static_cast<float>(b.alt);
        // Its heading from map x, as the modules have it, with whole turns for its colour (docs/WORLD_PIPELINE.md).
        double rot = 0.5 * std::numbers::pi - b.yaw;
        rot -= k_turn * std::floor((rot + 0.3) / k_turn);
        in.rot   = static_cast<float>(rot + k_turn * (b.seed % world::k_accents));
        in.slope = std::tan(b.pitch);
        const double dx = world::wrap_dx(b.x - g_cam.x), dy = b.y - g_cam.y, dz = b.alt - g_cam.alt;
        if (dx * dx + dy * dy + dz * dz > k_reach * k_reach) continue;
        render::WaterRenderer::Trail t;
        t.beam = type.width;
        for (int q = 0; q < render::WaterRenderer::Trail::k_points; ++q) {
            double p[2];
            g_life.boat_was(k, g_trains.clock, q * render::WaterRenderer::Trail::k_step - 0.42 * type.length, p);
            t.x[q] = p[0], t.y[q] = p[1];
        }
        g_water.trails.push_back(t);
    }
}

// The skyscrapers keep the light off their ground floors, which are rooms one looks and walks into: a cover to
// each tower, a little inside its walls so that none of its shade falls on the pavement.
static void shade_ground_floors(const world::WorldData& w)
{
    constexpr float k_inside = 1.75f;     // the walls stand 1.25 m inside the plot at the sides and back
    constexpr float k_underside = 7.7f;   // the shopfronts' heads are at 7.2 m
    const world::Manifest& m = w.manifest;
    for (size_t t = 0; t < w.buildings.size() && t < m.building_types.size(); ++t) {
        const world::BuildingType& type = m.building_types[t];
        if (!type.tower) continue;
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        for (const auto& p : type.plot) {
            x0 = std::min(x0, p[0]), x1 = std::max(x1, p[0]);
            y0 = std::min(y0, p[1]), y1 = std::max(y1, p[1]);
        }
        y0 += 0.5f;
        const float h = 0.5f * (x1 - x0) - k_inside, mx = 0.5f * (x0 + x1), my = 0.5f * (y0 + y1 - k_inside);
        for (const world::BuildingInstance& b : w.buildings[t]) {
            const float c = std::cos(b.rot), s = std::sin(b.rot);
            g_trees.covers.push_back({(b.col + 0.5) * m.chunk_x + b.x + c * mx - s * my,
                                      (b.row + 0.5) * m.chunk_y + b.y + s * mx + c * my, h * c, h * s,
                                      0.5f * (y1 - k_inside - y0), b.z + k_underside, b.z + k_underside});
        }
    }
}

// The world loads on a thread of its own from the moment the game starts, behind the title and the menu
// (docs/decisions/0046-loading-in-the-background.md). Until it is done, that thread alone touches the scene's globals.
static std::thread                    g_loader;
static std::atomic<int>               g_load_percent{0};
enum class Load : int { Running, Done, Failed };
static std::atomic<Load>              g_load{Load::Running};
static std::optional<world::Manifest> g_loaded;            // what start_scene needs of it

// How far the load is, for the loading card, and what each part of it took.
class LoadClock
{
public:
    void done(const char* what, int percent)
    {
        const uint64_t now = SDL_GetTicksNS();
        char part[48];
        std::snprintf(part, sizeof part, "%s%s %.2f", m_parts.empty() ? "" : ", ", what, (now - m_last) * 1e-9);
        m_parts += part;
        m_last = now;
        g_load_percent = percent;
    }
    void report() const { printf("load: %.2f s (%s)\n", (m_last - m_start) * 1e-9, m_parts.c_str()); }

private:
    uint64_t    m_start = SDL_GetTicksNS(), m_last = m_start;
    std::string m_parts;
};

// The folder a cylinder's world is in, among those beside the one being played: none if it isn't there. The first few
// thousand bytes of its manifest say which it is (tools/cylinder.py); the whole is megabytes.
static std::string find_world(const std::string& name, int seed)
{
    if (name.empty()) return {};
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path  here = fs::absolute(g_world_dir, ec).lexically_normal();
    const fs::path  up   = (here.has_filename() ? here : here.parent_path()).parent_path();
    for (const char* in : {"world", "", "worlds"})
        for (const fs::path& top : {up, up.parent_path()}) {
            const fs::path dir = *in && std::string_view(in) == "world" ? top / in : top / in / name;
            std::ifstream  f(dir / "manifest.json", std::ios::binary);
            std::string    head(8192, '\0');
            f.read(head.data(), static_cast<std::streamsize>(head.size()));
            head.resize(static_cast<size_t>(f.gcount()));
            if (head.find("\"name\": \"" + name + "\",\n  \"title\"") == std::string::npos) continue;
            const std::string key = "\"cylinder.seed\": ";
            const size_t      at  = head.find(key);
            if (at != std::string::npos && std::atoi(head.c_str() + at + key.size()) == seed) return dir.string();
        }
    return {};
}

static bool load_scene()
{
    LoadClock clock;
    auto world = world::load_world(g_world_dir);
    if (!world) {
        fprintf(stderr, "load_scene: failed to load world from %s\n", g_world_dir.c_str());
        return false;
    }
    // Detailed LOD0 buildings; optional, each type falls back to the prototype greybox.
    const auto models = world::load_building_models(g_assets_dir + "/models/buildings", *world);
    if (models.loaded)
        printf("buildings: %zu of %zu types at LOD0 from Forma models (%.1fM triangles)\n", models.loaded,
               world->prototypes.size(), models.triangles / 1e6);
    if (const size_t blocks = world::assign_facades(*world))
        printf("facades: %zu blocks in %zu finishes\n", blocks, world->manifest.facades.size());
    clock.done("files", 28);

    // Side by side with the rest, which none of them needs: they only read the world, before anything is taken out of it.
    const world::Manifest& m = world->manifest;
    // Before the renderers take the modules out of it.
    g_cylinder   = m.cylinder;
    g_seed       = m.seed;
    g_title      = m.title;
    g_twin_title = m.twin_title;
    g_twin_dir   = find_world(m.twin, m.twin_seed);
    g_places     = at_home() ? game::find_story_places(*world, k_story_pad) : game::StoryPlaces{};
    std::future<bool> collision = std::async(std::launch::async, [&] { return g_collision.build(*world); });
    std::future<bool> clouds    = std::async(std::launch::async, [&] { return g_clouds.create(m.radius, m.map_w, m.map_h, m.spin); });
    std::future<void> life      = std::async(std::launch::async, [&] { g_life.load(g_world_dir, m); });

    if (!g_world.create(*world, g_assets_dir)) {
        fprintf(stderr, "load_scene: failed to create world GPU resources\n");
        return false;
    }
    g_water.create(*world);     // none in a world older than its water.bin: its water is the ground's

    g_cylinder_radius = m.radius;
    g_map_h           = m.map_h;
    g_column_gap      = m.column_gap;
    g_column_radius   = m.column_radius;
    g_debug_host.radius     = m.radius;
    g_debug_host.map_h      = m.map_h;
    g_debug_host.column_gap = m.column_gap;
    g_hub_shape             = m.hubs;
    g_debug_host.hubs       = g_hub_shape ? &*g_hub_shape : nullptr;

    clock.done("ground and buildings", 50);
    if (!collision.get()) {
        fprintf(stderr, "load_scene: failed to build collision\n");
        return false;
    }
    g_frame = physics::RotatingFrame::for_radius(m.radius, m.spin);
    clock.done("the rest of the collision", 55);

    // Trees: drawn if their models are there (they collide either way). The renderer
    // takes the tree list, the largest part of the world in memory.
    if (!world->trees.empty()) {
        const size_t count = world->trees.instances.size();
        if (auto tm = world::load_tree_models(g_assets_dir + "/models/trees", world->trees.species)) {
            if (g_trees.create(m, std::move(world->trees), *tm))
                printf("trees: %zu in %zu species\n", count, tm->species.size());
        }
    }

    // Bridges and the maglev: collision either way (and the bridges' roadways, which are terrain);
    // the rest needs its models.
    const auto load_modules = [&](const std::optional<world::BridgeManifest>& block,
                                  std::vector<std::vector<world::BridgeInstance>>& modules, const char* what,
                                  render::BridgeRenderer& renderer, float underside) {
        if (!block) return;
        const auto models = world::load_bridge_models(g_assets_dir + "/models/" + what, block->types, what);
        if (!models) return;
        size_t count = 0;
        for (const auto& list : modules) count += list.size();
        render::BridgeRenderer::shade_covers(m, *block, modules, *models, g_trees.covers, underside);
        if (renderer.create(m, std::move(modules), *models))
            printf("%s: %zu modules of %zu types\n", what, count, models->types.size());
    };
    // The arches' crown is 1 m below the roadway (CROWN in tools/bridge_shapes.py).
    load_modules(m.bridges, world->bridges, "bridges", g_bridges, 1.0f);
    load_modules(m.maglev, world->maglev, "maglev", g_maglev, 0.0f);
    const auto platforms = world->platforms;    // the boards among them, for the signs, once all they tell of is there
    load_modules(m.platforms, world->platforms, "stations", g_stations, 0.0f);
    g_ground_seats.clear();
    for (const auto& [block, modules] : {std::pair{&m.props, &world->props}, std::pair{&m.diners, &world->diners},
                                         std::pair{&m.eateries, &world->eateries}, std::pair{&m.lobbies, &world->lobbies},
                                         std::pair{&m.fronts, &world->fronts}, std::pair{&m.cathedrals, &world->cathedrals},
                                         std::pair{&m.riverwalk, &world->riverwalk}, std::pair{&m.marina, &world->marina}})
        if (*block) g_ground_seats.add(m, **block, *modules);
    load_modules(m.props, world->props, "props", g_props, 0.0f);
    g_props.far = 600.0f;   // a bench is under two pixels beyond
    if (m.lamps && g_lamp_lights.create(m, *m.lamps, world->lamps)) {
        g_trees.lamps = g_lamp_lights.pools();
        printf("lamps: %u lights\n", g_lamp_lights.count());
    }
    load_modules(m.lamps, world->lamps, "lamps", g_lamps, 0.0f);
    // What falls out of the diners', restaurants' and lobbies' windows and the riverwalks' pavilions on the pavement at night.
    for (const auto& [block, modules] : {std::pair{&m.diners, &world->diners}, std::pair{&m.eateries, &world->eateries},
                                         std::pair{&m.lobbies, &world->lobbies}, std::pair{&m.riverwalk, &world->riverwalk}}) {
        if (!*block) continue;
        const auto spill = render::LampLights::pools_of(m, **block, *modules);
        g_trees.lamps.insert(g_trees.lamps.end(), spill.begin(), spill.end());
    }
    load_modules(m.diners, world->diners, "diner", g_diners, 0.0f);
    g_diners.far = 3000.0f;   // where a lit window is a couple of pixels
    if (m.lobbies) shade_ground_floors(*world);
    g_cellars.create(m, world->cellars);
    g_first_cellar = g_places.job ? g_cellars.nearest((*g_places.job)[0], (*g_places.job)[1]) : -1;
    load_modules(m.cellars, world->cellars, "cellars", g_cellar_models, 0.0f);
    g_cellar_models.far = 60.0f;
    g_first_needle = {};
    if (m.cellars && m.cellars->types.size() > 1 && g_cellar_models.ready()) {
        g_cellar_models.spin(1, 0.0f);
        const auto at = g_cellars.place(g_first_cellar, "gauge");
        double     best = 1.0;
        const auto& needles = g_cellar_models.instances(1);
        for (size_t k = 0; g_first_cellar >= 0 && k < needles.size(); ++k) {
            const world::BridgeInstance& q = needles[k];
            const double d = std::hypot(world::wrap_dx((q.col + 0.5) * m.chunk_x + q.x - at.x), (q.row + 0.5) * m.chunk_y + q.y - at.y);
            if (d < best) best = d, g_first_needle = k;
        }
    }
    load_modules(m.shops, world->shops, "shops", g_shops, 0.0f);
    load_modules(m.eateries, world->eateries, "eateries", g_eateries, 0.0f);
    load_modules(m.lobbies, world->lobbies, "lobbies", g_lobbies, 0.0f);
    load_modules(m.fronts, world->fronts, "fronts", g_fronts, 0.0f);
    // The towers' shells are open below only to their LOD1's end (400 m and the hysteresis); beyond, fs_building
    // draws the shopfronts.
    for (render::BridgeRenderer* r : {&g_shops, &g_eateries, &g_lobbies, &g_fronts}) r->far = 620.0f;
    const auto sign_names   = world->sign_names;
    const auto monuments    = world->landmarks;
    const auto street_signs = world->street_signs;      // for their names, as the platforms
    load_modules(m.street_signs, world->street_signs, "street_signs", g_street_signs, 0.0f);
    g_street_signs.far = 260.0f;
    g_lamps.far = 450.0f;   // a post is a pixel wide beyond; the glow goes on
    load_modules(m.landmarks, world->landmarks, "landmarks", g_landmarks, 0.0f);
    load_modules(m.features, world->features, "features", g_features, 0.0f);
    load_modules(m.cathedrals, world->cathedrals, "cathedrals", g_cathedrals, 0.0f);
    load_modules(m.riverwalk, world->riverwalk, "riverwalk", g_riverwalk, 0.0f);
    g_riverwalk.far = 4000.0f;  // a pavilion there is a few pixels, its lit windows among them
    load_modules(m.marina, world->marina, "marina", g_marina, 0.0f);
    g_marina.far = 4000.0f;
    clock.done("trees and modules", 75);
    g_map_view.places.clear();
    for (const world::Manifest::Marina& at : m.marinas) g_map_view.places.push_back({"MARINA", at.x, at.y});
    g_belfries.clear();
    for (size_t k = 0; k < world->cathedrals.size(); ++k) {
        float top = 0;
        for (const auto& box : m.cathedrals->types[k].boxes) top = std::max(top, box[5]);
        for (const world::BridgeInstance& b : world->cathedrals[k]) {   // its front is the middle of the west end: 40 m on is over the nave
            const double x = (b.col + 0.5) * m.chunk_x + b.x - 40.0 * std::sin(b.rot), y = (b.row + 0.5) * m.chunk_y + b.y + 40.0 * std::cos(b.rot);
            g_map_view.places.push_back({"CATHEDRAL", x, y});
            g_belfries.push_back({x, y, 0.7 * top, static_cast<int>(k)});
        }
    }
    if (const auto markings = world::load_markings(g_world_dir, m); markings && g_markings.create(m, *markings))
        printf("road markings: %u\n", g_markings.count());
    find_rides(m);
    find_table_decks(m);
    if (m.maglev) {
        const std::string dir = g_assets_dir + "/models/";
        auto shape = world::load_train_shape(dir + "trains");
        if (shape && g_trains.create(m, *shape)) {
            printf("trains: %zu\n", g_trains.count());
            std::vector<world::TrainModels> models;
            if (auto tm = world::load_train_models(dir + "trains", *shape)) models.push_back(std::move(*tm));
            if (models.empty() || !g_train_models.create(m, g_trains, models))
                fprintf(stderr, "load_scene: no train models or shaders; trains run unseen\n");
        }
    }

    std::optional<world::HubInterior> interior;
    if (m.hubs) {
        const std::string dir = g_assets_dir + "/models/hub";
        std::vector<std::string> names;
        for (const world::HubEnd& e : m.hubs->ends) names.push_back(e.name);
        interior = world::load_hub_interior(dir, names);
        if (interior && g_hub_walk.create(m, *interior)) {
            size_t tris = 0;
            for (size_t k = 0; k < g_hub_walk.count(); ++k) tris += g_hub_walk.collision(static_cast<int>(k)).triangles();
            printf("hub drums: %zu, %zu collision triangles\n", g_hub_walk.count(), tris);
        }
        if (auto models = world::load_hub_models(dir)) {
            const auto pipes = world::load_pipes(g_world_dir, m);
            g_hub_walk.add_solids(m, *models, pipes ? &*pipes : nullptr);
            if (g_hubs.create(m, std::move(*models), interior ? &*interior : nullptr))
                printf("hubs: %zu\n", m.hubs->ends.size());
            else
                fprintf(stderr, "load_scene: hub shaders missing; the hubs aren't drawn\n");
        }
    }
    g_sky.create(m, g_assets_dir);
    g_outside.create(m, g_assets_dir);
    if (const auto pipes = world::load_pipes(g_world_dir, m); pipes && !g_pipes.create(m, *pipes))
        fprintf(stderr, "load_scene: pipe shaders missing; the pipes aren't drawn\n");
    g_debug_host.hub_walk  = &g_hub_walk;
    g_debug_host.hub_clock = &g_hub_walk.clock;

    // The passenger craft, once the drums they dock in are known.
    if (m.hubs && m.hubs->flights && g_hub_walk.count()) {
        const std::string dir = g_assets_dir + "/models/craft", ferry_dir = g_assets_dir + "/models/ferry";
        const auto ferry = m.hubs->ferry ? world::load_craft_shape(ferry_dir) : std::nullopt;
        if (auto shape = world::load_craft_shape(dir); shape && g_craft.create(m, *shape, g_hub_walk, ferry ? &*ferry : nullptr)) {
            const auto ferry_models = ferry ? world::load_craft_models(ferry_dir, *ferry) : std::nullopt;
            if (auto models = world::load_craft_models(dir, *shape)) {
                if (!g_craft_models.create(m, g_craft, *models, ferry_models ? &*ferry_models : nullptr))
                    fprintf(stderr, "load_scene: craft shaders missing; the craft fly unseen\n");
                else if (g_head_lights.create(), !g_craft_lights.create(m.radius))
                    fprintf(stderr, "load_scene: beacon shaders missing; the craft fly without lights\n");
            }
        }
    }
    g_sites = m.sites;
    g_signs.create(m, platforms, street_signs, sign_names, monuments, interior ? &*interior : nullptr, g_trains, g_craft, g_hub_walk);
    printf("signs: %zu, and %zu on street corners\n", g_signs.signs().size(), g_signs.corners().size());
    g_debug_host.craft       = &g_craft;
    g_debug_host.signs       = &g_signs;
    g_debug_host.craft_clock = &g_craft.clock;

    // Street life: decoration, but the cars collide.
    clock.done("trains, hubs and signs", 85);
    life.get();
    find_boats(m);
    if (auto figures = world::load_figure_models(g_assets_dir + "/models/figures")) {
        g_figure_models = std::move(*figures);
        const auto size_of = [](const world::FigureModel& f) {
            return game::CarSize{f.length, f.width, f.height};
        };
        g_life.set_sizes(size_of(g_figure_models[world::Figure::Car]), size_of(g_figure_models[world::Figure::Van]));
        if (!g_figures.create(m.radius, g_figure_models))
            fprintf(stderr, "load_scene: figure shaders missing; no people, pigeons or cars drawn\n");
    }

    // Clouds are decoration: without them the world still runs.
    clock.done("street life", 90);
    if (!clouds.get())
        fprintf(stderr, "load_scene: cloud shaders missing; no clouds\n");
    if (!g_beacons.create(*world))
        fprintf(stderr, "load_scene: beacon shaders missing; no monument lights\n");
    // The day: noon when the clock starts, then dusk, night, dawn and noon again, fading for 300 s
    // into each (Light.cycle; a mode set from the console stops it).
    g_light.cycle(k_day_length);
    const ecs::CapsuleCollider capsule;   // other players are drawn as the same capsule
    if (!g_avatars.create(m.radius, capsule.radius, capsule.height))
        fprintf(stderr, "load_scene: avatar shaders missing; other players are invisible\n");
    if (!g_balls.create(m.radius))
        fprintf(stderr, "load_scene: ball shaders missing; thrown things are invisible\n");
    if (!g_tablet.create(g_world_dir + "/minimap"))
        fprintf(stderr, "load_scene: held-object shaders missing; no tablet\n");
    g_tint.init();
    clock.done("clouds", 95);
    g_trees.finish();
    clock.done("the trees' shade", 100);

    const render::WorldStats& st = g_world.stats();
    printf("world: %zu chunks, %llu terrain tris, %llu buildings, %zu monuments\nclouds: %zu clouds, %zu puffs\n",
           m.chunks.size(), static_cast<unsigned long long>(st.terrain_triangles),
           static_cast<unsigned long long>(st.building_instances), world->monument_count,
           g_clouds.cloud_count(), g_clouds.puff_count());
    clock.report();
    g_loaded = std::move(world->manifest);
    return true;
}

// Once load_scene is done, on the main thread: what it shares with the rest of the game, the player foremost.
static void start_scene()
{
    const world::Manifest& m = *g_loaded;
    if (g_home.empty()) g_home = g_cylinder;
    for (const auto& [word, at] : {std::pair{"job", g_places.job}, std::pair{"flat", g_places.flat}, std::pair{"diner", g_places.diner}})
        if (at) g_story.words[word] = g_signs.address((*at)[0], (*at)[1]);
    g_sound.set_world(m, std::move(g_belfries));

    // Start in the north hub's reception, waiting for a craft down; or, in a world without hubs, on a
    // street near the middle of the map; or wherever --pos says.
    double px = 0.5 * m.map_w, py = 0.5 * m.map_h, palt = 0;
    std::optional<game::HubSystem::Spawn> hub_start;
    g_hub_walk.clock = g_trains.clock;
    g_craft.clock    = g_trains.clock;
    if (g_cam_from_args) {
        px   = g_cam.x;
        py   = g_cam.y;
        palt = g_cam.alt - game::k_eye_height;
    } else if ((hub_start = g_hub_walk.spawn())) {
        // placed below, once the player exists
    } else if (!game::find_spawn(g_collision, px, py, palt)) {
        fprintf(stderr, "load_scene: no street near the map centre; starting in noclip\n");
        g_noclip  = true;
        g_cam     = {px, py, k_start_altitude};
    }
    g_player = game::spawn_player(g_registry, m.radius, px, py, palt);
    if (hub_start) {
        game::place_in_hub(g_registry, g_player, m.radius, g_hub_walk, hub_start->at);
        if (!g_view_from_args) {
            g_cam_yaw   = static_cast<float>(hub_start->yaw);
            g_cam_pitch = 0.0f;
        }
        if (g_noclip) g_cam = game::player_eye(g_registry, g_player, m.radius);
    } else if (g_cam_from_args) {
        // --pos in a drum stands there.
        game::place_player(g_registry, g_player, m.radius, px, py, palt, nullptr, &g_hub_walk);
    }
    if (!g_noclip) g_cam = g_cam_written = game::player_eye(g_registry, g_player, m.radius);

    // Join after the load, not before: the load blocks for seconds, long enough
    // for the server to start counting a silent client as gone.
    if (!g_connect_host.empty() && g_net.status() == net::Client::Status::Idle) {
        if (g_net.connect(g_connect_host, g_connect_port, g_connect_invite))
            printf("net: connecting to %s\n", g_net.endpoint().c_str());
        else
            fprintf(stderr, "net: cannot resolve %s\n", g_connect_host.c_str());
    }
    g_loaded.reset();
}

// -----------------------------------------------------------------------
// The story
// -----------------------------------------------------------------------

static void set_task(const char* task)
{
    if (task == g_task) return;
    g_task      = task;
    g_task_time = 0;
}

// What a task says. The name is what is kept, so that the words can change, and the keys, without a saved game minding.
static std::string task_text(const std::string& task)
{
    const auto key   = [](input::Action a) { return "[" + g_input.label(a) + "]"; };
    const auto place = [](const char* word) { return g_story.fill("{" + std::string(word) + "}"); };
    if (task == "board")
        return "Work order 1 is under " + place("job") + ", in Trantor. Take a craft down from the gates: any will do, and the boards say where each one goes. "
               "There are people here to talk to first, if you like.";
    if (task == "order_1") {
        const bool far = g_places.job && std::hypot(world::wrap_dx(g_cam.x - (*g_places.job)[0]), g_cam.y - (*g_places.job)[1]) > 3000.0;
        return "Work order 1: the cooling under " + place("job") + (far ? ", in Trantor. The trains go there from here" : "") + ". It is marked on your tablet "
               + key(input::Action::Tablet) + ".";
    }
    if (task == "address_1") return "This is the address. The lift with the red lamp, at the back of the lobby, goes down to the cellar.";
    if (task == "cellar_1")
        return "The supply reads warm, they say. Look round, see to it, and sign the card on the exchanger. What you find goes into your notebook "
               + key(input::Action::Notebook) + ".";
    if (task == "flat")
        return "Work order 1 is done. Your flat is high in the tower at " + place("flat") + ", and marked on your tablet " + key(input::Action::Tablet)
               + ". Thad Martin's number and his diner are in your notebook " + key(input::Action::Notebook) + ".";
    if (task == "flat_found") return "This is the tower. Your flat is a long way up. The story goes no further here yet.";
    if (task == "diner_found") return "This is the diner on Thad Martin's card. He isn't in. The story goes no further here yet.";
    return {};
}

// What the story has given the player, a bit for each tool.
static uint32_t tools_given()
{
    uint32_t given = 0;
    for (size_t k = 0; k < game::k_tools; ++k)
        if (game::Toolbox::given(g_story, static_cast<game::Tool>(k))) given |= 1u << k;
    return given;
}

static void say_of_tool(std::string what)
{
    g_tool_notice      = std::move(what);
    g_tool_notice_left = 6.0;
}

// Switches one on or off, whatever the story says: the console's (Tools). A suit switched off in the air is folded away.
static void switch_tool(game::Tool t, bool on)
{
    g_toolbox.set(t, on);
    g_tool_notice_left = 0;     // what it says may no longer be so
    if (t == game::Tool::Wingsuit && !on && g_player != entt::null && game::player_view(g_registry, g_player, g_cylinder_radius).suit)
        game::toggle_suit(g_registry, g_player, g_cam_yaw);
}

// Q. What one hasn't been given one can't put on, but what is on comes off.
static void use_suit()
{
    const bool on = game::player_view(g_registry, g_player, g_cylinder_radius).suit;
    if (!on && !g_toolbox.has(g_story, game::Tool::Wingsuit)) say_of_tool("You have no wingsuit");
    else game::toggle_suit(g_registry, g_player, g_cam_yaw);
}

// Takes one of what there is to hold in hand: a tool, or a thing to throw.
static void take_in_hand(int slot)
{
    if (!g_toolbox.can_hold(g_story, slot)) {
        say_of_tool(std::string("You have no ") + game::spec(game::k_handheld[static_cast<size_t>(slot)]).name);
        return;
    }
    // Whatever was caught is let go of, for this instead.
    if (!g_noclip && g_player != entt::null) game::throw_held(g_registry, g_player, g_cylinder_radius, g_cam_yaw, g_cam_pitch, 0.0f, &g_craft);
    g_in_hand          = slot;
    g_throw_held       = -1.0;
    g_throw_notice     = 2.0;
    g_tool_notice_left = 0;
}

// Tells the player of a tool that somebody has just given them, once they are done talking.
static void update_tools(double dt)
{
    g_tool_notice_left = std::max(0.0, g_tool_notice_left - dt);
    if (!g_toolbox.can_hold(g_story, g_in_hand)) g_in_hand = game::k_hand_ball;     // taken away, or another game loaded
    if (g_talk.active()) return;
    const uint32_t given = tools_given(), fresh = given & ~g_tools_seen;
    g_tools_seen = given;
    for (size_t k = 0; k < game::k_tools; ++k)
        if (fresh >> k & 1) {
            const auto t = static_cast<game::Tool>(k);
            const int  slot = game::hand_slot(t);
            say_of_tool(std::string("The ") + game::spec(t).name + " is yours. ["
                        + (slot < 0 ? g_input.label(input::Action::Suit) + "] puts it on, in the air"
                                    : g_input.label(static_cast<input::Action>(static_cast<int>(input::Action::Pick1) + slot)) + "] takes it in hand"));
        }
}

static void draw_tool_notice()
{
    if (g_tool_notice_left <= 0) return;
    if (!g_crt.ready()) {
        bgfx::dbgTextPrintf(2, 12, 0x8E, " %s ", g_tool_notice.c_str());
        return;
    }
    const float s = g_height / 720.0f, px = 26 * s, wide = 0.5f * g_crt.width(g_tool_notice, px) + 16 * s, x = 0.5f * g_width, y = 0.64f * g_height;
    g_crt.panel(x - wide, y - 0.9f * px, x + wide, y + 0.9f * px, 0.55f);
    g_crt.print(g_tool_notice, x, y, px, 0.9f);
}

// The scenes of the people in the hub: false if they can't be read, or if there is nobody there to have them with.
static bool load_hub_scenes()
{
    g_hub_scenes.clear();
    for (const char* name : {"arrival", "lounge"})
        if (auto s = game::TalkScene::load(g_assets_dir + "/story/" + name + ".talk")) g_hub_scenes.push_back(std::move(*s));
    g_person_turn.assign(g_hub_walk.people().size(), 0.0f);
    g_talk_to = -1;
    return g_hub_scenes.size() == 2 && !g_hub_walk.people().empty();
}

// The scene that a person in the hub has their say in, if any.
static const game::TalkScene* scene_of(const std::string& person)
{
    for (const game::TalkScene& s : g_hub_scenes)
        if (s.find(person) >= 0) return &s;
    return nullptr;
}

// What the player knows them by.
static std::string known_as(const std::string& person)
{
    if (const game::TalkScene* s = scene_of(person))
        for (const auto& who : s->speakers)
            if (who.tag == person) return who.stranger.empty() || g_story.has("met_" + person) ? who.name : who.stranger;
    return person;
}

// Starts talking to somebody in the hub, from the beginning or, another time, from there.
static bool talk_to(const std::string& person)
{
    const game::TalkScene* s = scene_of(person);
    if (!s || g_talk.active()) return false;
    const auto& people = g_hub_walk.people();
    for (size_t k = 0; k < people.size(); ++k)
        if (people[k].name == person) g_talk_to = static_cast<int>(k);
    g_talk.start(*s, g_story, g_story.has("talked_" + person) ? person + "_again" : person);
    g_talk_choice = 0;
    return true;
}

// Who is in the hub: whoever the Corporation sends is always there, the passengers until the player has flown.
static void update_hub_people()
{
    uint32_t    here   = 0;
    const auto& people = g_hub_walk.people();
    for (size_t k = 0; k < people.size() && k < 32 && at_home(); ++k)
        if (g_story.has("arrived") && (people[k].name == "ruth" || !g_story.has("met_him"))) here |= 1u << k;
    g_hub_walk.present = here;
}

// Until he has sat down beside the player, there is a free seat beside every free seat.
static bool seats_in_pairs() { return g_opening || (g_story.has("arrived") && !g_story.has("met_him")); }

static bool rides(int craft, int seat)
{
    return game::rider_in(g_craft.shape(craft).seats, game::craft_key(craft), seat, game::k_craft_riders, seats_in_pairs());
}

// Starts it at the arrival: the player stands in the hub's lounge, where somebody has come to meet them. Not in a session,
// whose clock is the server's; nor in a world without the craft.
static void set_ferry_doors()
{
    // The story opens the ferry when it gets there; without one it is open, and so is the way home. Those from Earth, the player
    // among them as it starts, are let off all the same, and so is whoever rides along.
    const int f = g_craft.ferry();
    g_craft.lounge_shut = at_home() && !game::ferry_open(g_story);
    const auto a        = g_story.has("arrived") && at_home() ? game::arrive_from_earth(g_craft, k_story_clock, k_story_light) : std::nullopt;
    g_craft.from_earth  = a ? g_craft.docking(a->hatch) : game::CraftSystem::Docking{};
    if (f >= 0 && game::player_craft(g_registry, g_player).craft == f) g_craft.lets_off = g_craft.docking(g_craft.clock);
}

static bool start_story()
{
    if (g_net.status() != net::Client::Status::Idle || !g_craft.enabled() || g_player == entt::null || !at_home()) return false;
    const auto at = g_hub_walk.spawn();
    if (!at || !load_hub_scenes() || !game::TalkScene::load(g_assets_dir + "/story/flight_down.talk")) return false;
    // Off the ship from Earth, in the ferry that brings its passengers in (docs/decisions/0050-the-arrival.md).
    const auto in = game::arrive_from_earth(g_craft, k_story_clock, k_story_light);
    if (in) g_craft.from_earth = g_craft.docking(in->hatch);        // it isn't in the lock then
    g_trains.clock = g_hub_walk.clock = g_craft.clock = in ? in->clock : k_story_clock;
    g_noclip     = false;
    g_cam_yaw    = static_cast<float>(at->yaw);
    if (in) {
        const world::Seat& seat = g_craft.shape(in->craft).seats[static_cast<size_t>(in->seat)];
        game::board_craft(g_registry, g_player, g_cylinder_radius, g_craft, {in->craft, seat.x, seat.y, seat.z});
        g_cam_yaw = game::sit(g_registry, g_player, nullptr, &g_craft, in->seat) + 1.15f;       // half out of the window
    } else game::place_in_hub(g_registry, g_player, g_cylinder_radius, g_hub_walk, at->at);
    g_cam_pitch  = 0.0f;
    g_cam        = g_cam_written = game::player_eye(g_registry, g_player, g_cylinder_radius, &g_craft);
    game::Story fresh;
    fresh.first_name = g_story.first_name;
    fresh.words      = g_story.words;
    g_story          = std::move(fresh);
    g_story.marks.insert("arrived");
    g_tools_seen = tools_given();
    g_opening.reset();
    g_he_left    = false;
    g_boarding   = false;
    g_story_dark = 1.0f;        // it opens out of the dark
    g_talk.stop();
    g_guide.stop();
    g_pouches_taken.clear();
    g_notebook.load(g_assets_dir + "/story/notebook.pairs");
    g_notebook.selected = 0;
    g_notebook.held     = -1;
    g_map_view.marked   = false;
    set_task("");
    update_hub_people();
    set_ferry_doors();
    return in || talk_to("ruth");
}

static int riding_craft();

// Whether the guide is aboard: from the start of the ride in from Earth until the ferry has gone out again.
static bool guide_aboard()
{
    const auto& v = g_craft.from_earth;
    return v.until > 0 && g_craft.clock >= v.from - game::k_approach && g_craft.clock < v.until + 100.0;
}

// The guide talks to everybody aboard by the ride's own clock, and nobody has to listen: one's hands are free. Whoever comes
// back to a saved game hears the next thing.
static void update_guide(double dt)
{
    const bool   hears = guide_aboard() && riding_craft() == g_craft.ferry() && !g_talk.active() && !g_story.has("talked_ruth");
    const double at    = g_craft.clock - (g_craft.from_earth.from - game::k_approach);
    if (!hears) {
        g_guide.stop();
        g_guide_said = -1;
        return;
    }
    if (!g_guide.active()) {
        if (g_guide_said >= 0) return;                  // it has all been said
        auto scene = game::TalkScene::load(g_assets_dir + "/story/guide.talk");
        g_guide_said = 1;
        if (!scene) return;
        std::string from;
        for (const auto& n : scene->nodes)
            if (from.empty() && n.at && *n.at >= at - 3.0) from = n.name;
        if (from.empty()) return;
        g_guide.start(std::move(*scene), g_story, from);
    }
    g_guide.update(dt, at, g_craft.clock);
}

// Whoever the Corporation sends speaks first, once the player is off the ferry and near enough.
static void update_welcome()
{
    if (!g_story.has("arrived") || g_story.has("talked_ruth") || g_talk.active() || g_noclip || !at_home()) return;
    if (game::player_craft(g_registry, g_player).craft >= 0) return;
    const game::DrumPlace me = game::player_hub(g_registry, g_player);
    for (const auto& p : g_hub_walk.people())
        if (p.name == "ruth" && me.hub == p.at.hub
            && std::hypot(std::remainder(p.at.x - me.x, g_hub_walk.wrap(me.hub)), p.at.y - me.y) < game::k_welcome) talk_to("ruth");
}

// Whether the clock waits for the conversation: on the pad, before the craft would shut its door on it.
static bool story_holds_clock()
{
    if (!g_opening || !g_talk.active()) return false;
    double left = 0;
    const game::CraftPhase p = g_craft.phase(g_opening->craft, g_trains.clock, &left);
    return (p == game::CraftPhase::Pad || p == game::CraftPhase::Berth) && left < 14.0;
}

static const char* const k_first_scene = "/story/first_cellar.talk";

// Marks one of the story's places on the tablet's map.
static void mark_place(const game::StoryPlaces::Place& at)
{
    if (!at) return;
    g_map_view.marked = true;
    g_map_view.mark_x = (*at)[0];
    g_map_view.mark_y = (*at)[1];
}

// The place that an entry of the notebook tells of, by its id.
static game::StoryPlaces::Place place_of(const std::string& claim)
{
    return claim == "order" ? g_places.job : claim == "flat" ? g_places.flat : claim == "diner" ? g_places.diner : std::nullopt;
}

// The first work order: an address, and what to do there.
static void give_first_order(const char* task)
{
    if (!g_places.job || g_first_cellar < 0) return;
    set_task(task);
    mark_place(g_places.job);
    g_story.marks.insert("work_order_1");
    g_story.marks.insert("sent");
}

// Looks at something in the first work order's cellar: what is said of it is its node of the scene.
static bool look_at(const std::string& point)
{
    auto scene = game::TalkScene::load(g_assets_dir + k_first_scene);
    if (!scene || scene->find(point) < 0) return false;
    g_talk.start(std::move(*scene), g_story, point);
    g_talk_choice = 0;
    return true;
}

// What the player is to do next about it, as they get there, see to it and leave.
static void follow_first_order()
{
    if (!g_story.has("work_order_1") || !g_places.job || g_talk.active() || g_lift.cellar >= 0) return;
    const auto once = [](const char* mark) { return g_story.marks.insert(mark).second; };
    const bool down = g_cellars.in(g_cam.x, g_cam.y, g_cam.alt) == g_first_cellar;
    // Out of the hub some other way than by a craft.
    if (g_task == "board" && !g_noclip && game::player_hub(g_registry, g_player).hub < 0 && game::player_craft(g_registry, g_player).craft < 0) set_task("order_1");
    const auto at   = [&](const game::StoryPlaces::Place& p) {
        return !down && p && g_cam.alt < 6.0 && g_cam.alt > 0 && std::hypot(world::wrap_dx(g_cam.x - (*p)[0]), g_cam.y - (*p)[1]) < 9.0;
    };
    if (at(g_places.job) && once("found_address")) set_task("address_1");
    if (down && !g_story.has("read_order")) {
        look_at("order");
        return;
    }
    if (down && once("in_first_cellar")) set_task("cellar_1");
    if (g_story.has("work_order_1_done") && once("told_done")) {
        g_map_view.marked = false;
        mark_place(g_places.flat);
        set_task("flat");
    }
    if (g_story.has("told_done") && at(g_places.flat) && once("found_flat")) set_task("flat_found");
    if (g_story.has("met_him") && at(g_places.diner) && once("found_diner")) set_task("diner_found");
}

// The first flight from the hub, whichever it is: once the player has sat down in a craft in its bay, Thad Martin comes aboard and takes
// the seat beside theirs. Whoever is still standing shortly before it leaves is in a seat after a moment's dark, and he beside them; so is
// he where there is no time left for the walk.
static void update_boarding(double dt)
{
    const int aboard = game::player_craft(g_registry, g_player).craft;
    if (!g_opening) {
        if (aboard < 0 || g_noclip || g_craft.phase(aboard, g_trains.clock) != game::CraftPhase::Bay) return;
        const int seat = game::player_seat(g_registry, g_player);
        if (seat >= 0) {
            g_opening = game::join_flight(g_craft, aboard, seat, g_trains.clock);
            if (!g_opening) return;
            g_boarding = true;
            g_he_left  = false;
            game::strap_in(g_registry, g_player);
            set_task("");
        } else {
            double left = 0;
            g_craft.phase(aboard, g_trains.clock, &left);
            left += g_craft.leg(aboard, game::CraftPhase::Drop);
            if (left > k_story_seat) return;
            g_story_dark += static_cast<float>(dt) / 0.6f;
            if (g_story_dark < 1.0f) return;
            g_story_dark = 1.0f;
            const auto& at   = g_craft.shape(aboard);
            const auto  here = game::player_craft(g_registry, g_player);
            const int   free = game::nearest_free_seat(at.seats, game::craft_key(aboard), game::k_craft_riders, here.x, here.y, true);
            if (free < 0) return;
            g_cam_yaw   = game::sit(g_registry, g_player, nullptr, &g_craft, free);
            g_cam_pitch = 0.0f;
            g_cam       = g_cam_written = game::player_eye(g_registry, g_player, g_cylinder_radius, &g_craft);
            return;
        }
    }
    // Late: it is dark while he sits down.
    if (!g_opening->walks && g_story_dark < 1.0f) {
        g_story_dark = std::min(1.0f, g_story_dark + static_cast<float>(dt) / 0.4f);
        return;
    }
    if (g_trains.clock < g_opening->seated) {
        g_story_dark = std::max(0.0f, g_story_dark - static_cast<float>(dt) / 0.8f);
        return;
    }
    g_boarding = false;
    const auto& seats = g_craft.shape(g_opening->craft).seats;
    if (std::fabs(seats[static_cast<size_t>(g_opening->seat)].x) > std::fabs(seats[static_cast<size_t>(g_opening->his_seat)].x)) g_story.marks.insert("at_window");
    if (auto scene = game::TalkScene::load(g_assets_dir + "/story/flight_down.talk")) g_talk.start(std::move(*scene), g_story);
}

static void update_story(double dt)
{
    g_task_time += dt;
    update_tools(dt);
    update_hub_people();
    update_welcome();
    update_guide(dt);
    if (!g_talk.active() && g_story.has("sent") && !g_story.has("met_him") && (!g_opening || g_boarding)) {
        const float dark = g_story_dark;
        update_boarding(dt);
        if (g_opening ? g_boarding : g_story_dark > dark) return;
    }
    g_story_dark = std::max(0.0f, g_story_dark - static_cast<float>(dt) / 0.8f);
    static std::string at;
    const bool talking = g_talk.active();
    g_talk.update(dt, g_opening ? g_trains.clock - g_opening->out : 0.0, g_trains.clock);
    if (g_talk.node() != at) {
        at            = g_talk.node();
        g_talk_choice = 0;
    }
    if (talking && !g_talk.active()) {
        g_talk_to = -1;
        // Sent off to it; and down, or on the way, when he has said what he had to.
        if (g_story.has("work_order_1") && !g_story.has("sent")) give_first_order("board");
        else if (g_opening && !g_story.has("work_order_1_done")) set_task("order_1");
    }
    follow_first_order();
    if (!g_opening || g_talk.active()) return;
    // The figures don't walk off a craft: he is gone when nobody is looking.
    const game::CraftPose p      = g_craft.pose(g_opening->craft, g_trains.clock);
    const bool            aboard = game::player_craft(g_registry, g_player).craft == g_opening->craft;
    if (!g_he_left && (p.landed || p.berthed) && p.door >= 1) {
        const auto&        seats = g_craft.shape(g_opening->craft).seats;
        const world::Seat& his   = seats[static_cast<size_t>(g_opening->his_seat)];
        const game::CraftPlace me = game::player_craft(g_registry, g_player);
        const double to = std::atan2(his.x - me.x, his.y - me.y);
        g_he_left = !aboard || std::fabs(std::remainder(to - g_cam_yaw, double(bx::kPi2))) > 1.3;
    }
    // From its next flight on the seat is anybody's.
    if (g_he_left && !aboard && !p.landed && !p.berthed) g_opening.reset();
}

// -----------------------------------------------------------------------
// Saved games (docs/decisions/0049-saved-games.md)
// -----------------------------------------------------------------------

static int riding_craft();

// Why the game can't be saved just now; empty if it can.
static std::string cannot_save()
{
    if (!g_scene_loaded || g_player == entt::null) return "There is nothing to save yet";
    if (g_net.status() != net::Client::Status::Idle) return "A session with others can't be saved";
    if (g_talk.active()) return "Not in the middle of a conversation";
    if (g_lift.cellar >= 0) return "Not in the lift";
    if (g_registry.get<ecs::Injury>(g_player).down >= 0) return "Not while you are out cold";
    return {};
}

// Where the player is, in a few words, for the list of saves.
static std::string whereabouts()
{
    if (!g_noclip) {
        if (game::player_hub(g_registry, g_player).hub >= 0) return "The north hub";
        if (const int c = riding_craft(); c >= 0) return g_craft.pose(c, g_craft.clock).docked ? "A craft at the hub" : "Aboard a craft";
        if (game::player_ride(g_registry, g_player).train >= 0) return "Aboard a train";
        if (game::player_floating(g_registry, g_player)) return "Beside the axis";
    }
    const std::string address = g_signs.address(g_cam.x, g_cam.y);
    if (address.empty()) return g_cam.alt > 300 ? "In the air" : "Out of the city";
    return (g_cellars.in(g_cam.x, g_cam.y, g_cam.alt) >= 0 ? "Under " : g_cam.alt > 300 ? "Over " : "") + address;
}

// The game as it is.
static game::SaveGame game_now()
{
    game::SaveGame s;
    s.where    = whereabouts();
    s.saved_at = static_cast<int64_t>(std::time(nullptr));
    s.cylinder = g_cylinder;
    s.seed     = g_seed;
    s.home     = g_home;
    for (const auto& [word, to] : {std::pair{"job", &s.job}, std::pair{"flat", &s.flat}, std::pair{"diner", &s.diner}})
        if (const auto w = g_story.words.find(word); w != g_story.words.end()) *to = w->second;
    s.clock    = g_trains.clock;
    s.story    = g_story;
    s.task     = g_task;
    s.opening  = g_opening.has_value();
    s.boarding = g_opening && g_boarding;
    if (g_opening) s.flight = *g_opening;
    s.he_left  = g_he_left;
    game::save_body(g_registry, g_player, s);
    s.yaw    = g_cam_yaw;
    s.pitch  = g_cam_pitch;
    s.noclip = g_noclip;
    s.cam[0] = g_cam.x, s.cam[1] = g_cam.y, s.cam[2] = g_cam.alt;
    s.marked = g_map_view.marked;
    s.mark[0] = g_map_view.mark_x, s.mark[1] = g_map_view.mark_y;
    s.north  = g_map_north;
    s.across = g_map_across;
    return s;
}

// Saves the game under a name of the player's. Why not, or nothing.
static std::string save_game(const std::string& name)
{
    if (std::string why = cannot_save(); !why.empty()) return why;
    game::SaveGame s = game_now();
    s.name = name;
    std::string error;
    if (!g_saves.add(s, error)) {
        fprintf(stderr, "saves: %s\n", error.c_str());
        return "It couldn't be written";
    }
    g_saved_clock = g_trains.clock;
    return {};
}

// Whether a saved game is of another world than the one loaded, or of this with the story in the other.
static const std::string& home_of(const game::SaveGame& s) { return s.home.empty() ? s.cylinder : s.home; }
static bool elsewhere(const game::SaveGame& s) { return s.cylinder != g_cylinder || s.seed != g_seed || home_of(s) != g_home; }

// Goes back to a saved game. Why not, or nothing; then all is as it was.
static std::string load_game(const game::SaveGame& s)
{
    if (!g_scene_loaded || g_player == entt::null) return "The world isn't there yet";
    if (g_net.status() != net::Client::Status::Idle) return "Not in a session with others";
    if (elsewhere(s)) return "That is from another cylinder";
    std::optional<game::Opening> opening;
    if (s.opening) {
        const int seats = static_cast<int>(g_craft.shape(s.flight.craft).seats.size());
        const auto fits = [&](int k) { return k >= 0 && k < seats; };
        if (s.flight.craft < 0 || s.flight.craft >= static_cast<int>(g_craft.count()) || !fits(s.flight.seat) || !fits(s.flight.his_seat)) return "Its flight isn't there";
        opening = s.flight;
    }
    if (s.story.has("arrived") && at_home())
        if (const auto in = game::arrive_from_earth(g_craft, k_story_clock, k_story_light)) g_craft.from_earth = g_craft.docking(in->hatch);
    if (!game::restore_body(g_registry, g_player, s, g_trains, g_hub_walk, g_craft)) return "It is from an older world";
    g_trains.clock = g_hub_walk.clock = g_craft.clock = s.clock;
    auto words    = std::move(g_story.words);
    g_story       = s.story;
    g_story.words = std::move(words);
    if (!at_home())
        for (const auto& [word, to] : {std::pair{"job", &s.job}, std::pair{"flat", &s.flat}, std::pair{"diner", &s.diner}})
            if (!to->empty()) g_story.words[word] = *to;
    g_opening     = opening;
    g_boarding    = s.boarding;
    g_he_left     = s.he_left;
    load_hub_scenes();
    update_hub_people();
    g_tools_seen  = tools_given();      // these aren't new
    g_task        = s.task;
    g_task_time   = 0;
    g_talk.stop();
    g_lift        = {};
    g_story_dark  = 0.0f;
    g_lift_dark   = 1.0f;       // it comes up out of the dark, as from the lift
    g_notebook.load(g_assets_dir + "/story/notebook.pairs");
    g_notebook.selected = 0;
    g_notebook.held     = -1;
    g_note_time         = 1e9;
    // Nothing thrown is kept, nor what was in hand.
    game::clear_thrown(g_registry);
    g_throw_held = -1.0;
    g_tablet_up  = false;
    g_map_view.dx = g_map_view.dy = 0;
    g_map_view.marked = s.marked;
    g_map_view.mark_x = s.mark[0], g_map_view.mark_y = s.mark[1];
    g_map_north  = s.north;
    g_map_across = std::clamp(s.across, k_map_near, k_map_far);
    // The view, and what update_player remembers of the last frame.
    g_noclip    = s.noclip;
    g_cam_yaw   = s.yaw;
    g_cam_pitch = std::clamp(s.pitch, -k_pitch_max, k_pitch_max);
    g_cam       = g_noclip ? render::CameraPos{s.cam[0], s.cam[1], s.cam[2]} : game::player_eye(g_registry, g_player, g_cylinder_radius, &g_craft);
    g_cam_written  = g_cam;
    g_suit_heading = s.body.suit.heading;
    g_suit_was     = s.body.suit.on;
    g_afloat       = s.body.floating.on;
    g_view_roll    = 0.0f;
    g_hurt_seen    = s.body.injury.count;
    g_hurt_time    = 1e9;
    g_saved_clock  = s.clock;
    return {};
}

// What the player is to do: for a while after it is given, and whenever the tablet is up.
static void draw_task()
{
    const std::string task = task_text(g_task);
    if (task.empty() || g_talk.active() || (g_task_time > 14.0 && !g_tablet_up)) return;
    if (!g_crt.ready()) {
        bgfx::dbgTextPrintf(2, 10, 0x8E, " %s ", task.c_str());
        return;
    }
    const float s = g_height / 720.0f, px = 24 * s, pad = 14 * s, x = 34 * s, y = 34 * s;
    const auto  lines = g_crt.wrap(task, px, 385 * s);
    float       wide  = 0;
    for (const std::string& l : lines) wide = std::max(wide, g_crt.width(l, px));
    g_crt.panel(x - pad, y - pad, x + wide + pad, y + lines.size() * 1.25f * px + 0.6f * pad, 0.55f);
    for (size_t k = 0; k < lines.size(); ++k) g_crt.print_from(lines[k], x, y + (0.5f + 1.25f * k) * px, px, 0.85f);
}

// Whether an action went to the conversation. While somebody talks the number keys answer; so do the arrows and E.
static bool talk_input(input::Action a)
{
    using input::Action;
    if (!g_talk.active()) return false;
    const int n = static_cast<int>(g_talk.answers().size());
    if (a >= Action::Pick1 && a <= Action::Pick9) {
        g_talk.pick(static_cast<size_t>(a) - static_cast<size_t>(Action::Pick1));
        return true;
    }
    if (a == Action::Use || a == Action::Jump) {
        if (n > 0) g_talk.pick(static_cast<size_t>(std::min(g_talk_choice, n - 1)));
        else g_talk.go_on();
        return true;
    }
    if (n == 0) return false;
    const int step = a == Action::MapUp || a == Action::MapIn ? -1 : a == Action::MapDown || a == Action::MapOut ? 1 : 0;
    g_talk_choice = (g_talk_choice + step + n) % n;
    return step != 0;
}

// Who says what, and what can be answered, low on the screen.
static void draw_talk()
{
    // The guide's are smaller: one is looking at something else.
    const bool        aside = !g_talk.active();
    const game::Talk& talk  = aside ? g_guide : g_talk;
    if (!talk.active() || talk.line().empty()) return;
    const auto        answers = talk.answers();
    const std::string who     = talk.speaker();
    if (!g_crt.ready()) {
        uint16_t row = static_cast<uint16_t>(g_rows - 4 - answers.size());
        bgfx::dbgTextPrintf(4, row++, 0x8E, " %s: %s ", who.c_str(), talk.line().c_str());
        for (size_t k = 0; k < answers.size(); ++k) bgfx::dbgTextPrintf(6, row++, 0x8F, " %d  %s ", static_cast<int>(k + 1), answers[k]->text.c_str());
        return;
    }
    const float s = g_height / 720.0f, line_px = (aside ? 23 : 29) * s, answer_px = 25 * s, pad = 22 * s;
    const float who_px = (aside ? 18 : 21) * s, who_high = who.empty() ? 0.0f : who_px;        // nobody, where it is only what one sees
    const float room = std::min((aside ? 760.0f : 920.0f) * s, g_width - 80.0f * s), x = 0.5f * (g_width - room);
    const auto  said = g_crt.wrap(talk.line(), line_px, room);
    std::vector<std::vector<std::string>> offers;
    const float indent = g_crt.width("0  ", answer_px);
    float       high   = who_high * 1.35f + said.size() * line_px * 1.25f;
    for (const auto* a : answers) {
        offers.push_back(g_crt.wrap(a->text, answer_px, room - indent));
        high += offers.back().size() * answer_px * 1.3f;
    }
    if (!offers.empty()) high += 0.6f * answer_px;
    const bool more = offers.empty() && talk.waits();         // it stays until they have read it
    if (more) high += 1.3f * who_px;
    float y = g_height - 34 * s - pad - high;
    g_crt.panel(x - 1.4f * pad, y - pad, x + room + 1.4f * pad, y + high + pad, 0.62f);
    y += 0.5f * who_high;
    if (!who.empty()) g_crt.print_from(who, x, y, who_px, 0.55f);
    y += 0.85f * who_high + 0.5f * line_px;
    for (const std::string& l : said) {
        g_crt.print_from(l, x, y, line_px);
        y += 1.25f * line_px;
    }
    if (more) {
        const std::string go = "[" + g_input.label(input::Action::Use) + "]";
        g_crt.print_from(go, x + room - g_crt.width(go, who_px), y - 0.2f * who_px, who_px, 0.55f);
    }
    y += 0.6f * answer_px - 0.5f * (line_px - answer_px);
    for (size_t k = 0; k < offers.size(); ++k) {
        const float level = static_cast<int>(k) == g_talk_choice ? 1.0f : 0.6f;
        g_crt.print_from(std::to_string(k + 1), x, y, answer_px, level);
        for (const std::string& l : offers[k]) {
            g_crt.print_from(l, x + indent, y, answer_px, level);
            y += 1.3f * answer_px;
        }
    }
}

// -----------------------------------------------------------------------
// Street life: who and what to draw this frame
// -----------------------------------------------------------------------

// Someone in a seat of a car: the car's axes, the seat's place on them.
static void seat_in_car(const render::FigureInstance& car, const world::Seat& q, uint8_t seed)
{
    render::FigureInstance f = car;
    f.kind = world::Figure::Drive;
    f.seed = seed;
    const double o[3] = {q.x, q.y, q.z};
    double d[3];
    for (int k = 0; k < 3; ++k) d[k] = car.right[k] * o[0] + car.fwd[k] * o[1] + car.up[k] * o[2];
    f.x   = world::wrap_x(car.x + d[0]);
    f.y   = car.y + d[1];
    f.alt = car.alt + d[2];
    g_figure_list.push_back(f);
}

// `view_proj`: those out of view aren't gathered (their cars' beams are: they light what is in it).
static void gather_figures(const render::Sight& view_proj)
{
    g_figure_list.clear();
    g_beams.clear();
    if (!g_figures.ready()) return;
    const double t = g_trains.clock;
    const auto& car_seats = [](uint8_t kind) -> const std::vector<world::Seat>& {
        return g_figure_models[kind == 5 ? world::Figure::Van : world::Figure::Car].seats;
    };
    const auto rider_seed = [](uint32_t a, uint32_t b) {
        uint32_t h = a * 2654435761u ^ (b + 0x9E37u) * 40503u;
        h ^= h >> 13;
        return static_cast<uint8_t>(h * 0x5bd1e995u >> 24);
    };

    // Near the floor: the people and cars that stand still, the moving cars and the pigeons.
    // As far as a car can be seen (FigureRenderer::far): from a tower's roof or a craft coming in, the
    // streets below are full.
    constexpr double k_reach = 1100.0;
    const auto seen = [&](double x, double y, double alt, float r) {
        float p[3];
        render::cyl_position(g_cylinder_radius, g_cam.alt, world::wrap_dx(x - g_cam.x), y - g_cam.y, alt, p);
        return view_proj.sees(p, r);
    };
    if (g_cam.alt < k_reach) {
        static std::vector<game::StillFigure> still;
        static std::vector<game::MovingCar>   cars;
        static std::vector<game::Pigeon>      birds;
        still.clear();
        cars.clear();
        birds.clear();
        const double reach = std::sqrt(std::max(0.0, k_reach * k_reach - g_cam.alt * g_cam.alt));
        const float chunk = g_life.chunk_radius();
        g_life.still_near(g_cam.x, g_cam.y, reach, still, 260.0,
                          [&](double x, double y) { return seen(x, y, 5.0, chunk); });
        g_life.cars_near(g_cam.x, g_cam.y, reach, t, cars);
        for (const game::StillFigure& s : still) {
            const double far = g_figures.far[s.kind], dx = world::wrap_dx(s.x - g_cam.x), dy = s.y - g_cam.y;
            if (dx * dx + dy * dy > far * far || !seen(s.x, s.y, s.alt + 0.8, 3.2f)) continue;
            render::FigureInstance f;
            f.kind = static_cast<world::Figure>(s.kind);
            f.seed = s.seed;
            f.x = s.x;
            f.y = s.y;
            f.alt = s.alt;
            f.face(s.yaw);
            f.indoors = s.indoors;
            // No two people the same height: 1.64 to 1.85 m.
            if (f.kind == world::Figure::Stand) f.scale = 0.93f + 0.12f * static_cast<float>((s.seed * 37u) & 255u) / 255.0f;
            g_figure_list.push_back(f);
            if ((s.kind == 4 || s.kind == 5) && g_life.parked_rider(s.seed) && !car_seats(s.kind).empty())
                seat_in_car(f, car_seats(s.kind)[0], rider_seed(s.seed, 1));
        }
        for (size_t k = 0; k < cars.size(); ++k) {
            const game::MovingCar& c = cars[k];
            render::FigureInstance f;
            f.kind = static_cast<world::Figure>(c.kind);
            f.seed = c.seed;
            f.x = c.x;
            f.y = c.y;
            f.alt = c.alt;
            f.face(c.yaw, c.pitch);
            f.lights = 0.5f + 0.5f * g_world.light.lamps;    // running lights by day
            const double nose = 0.5 * g_life.size(c.kind).length + 0.1;
            g_beams.push_back({world::wrap_x(c.x + f.fwd[0] * nose), c.y + f.fwd[1] * nose, c.alt + f.fwd[2] * nose, c.yaw});
            if (!seen(c.x, c.y, c.alt + 0.8, 3.2f)) continue;
            g_figure_list.push_back(f);
            const auto& seats = car_seats(c.kind);
            for (size_t q = 0; q < seats.size(); ++q)    // a driver, and now and then a passenger or more
                if (q == 0 || ((c.seed >> q) & 3) == 0) seat_in_car(f, seats[q], rider_seed(c.seed, uint32_t(q) + 7));
        }
        static std::vector<game::Walker> walkers;
        walkers.clear();
        g_life.walkers_near(g_cam.x, g_cam.y, std::min<double>(reach, g_figures.far[static_cast<size_t>(world::Figure::Walk)]), t, walkers);
        for (const game::Walker& w : walkers) {
            if (!seen(w.x, w.y, w.alt + 0.9, 1.2f)) continue;
            render::FigureInstance f;
            f.kind = world::Figure::Walk;
            f.seed = w.seed;
            f.x = w.x;
            f.y = w.y;
            f.alt = w.alt;
            f.face(w.yaw);
            f.flap  = w.phase;
            f.scale = 0.93f + 0.12f * static_cast<float>((w.seed * 37u) & 255u) / 255.0f;
            g_figure_list.push_back(f);
        }
        static std::vector<game::MovingBoat> boats;
        boats.clear();
        g_life.boats_near(g_cam.x, g_cam.y, std::min(reach, 300.0), t, boats);
        for (const game::MovingBoat& b : boats) {
            if (!seen(b.x, b.y, b.alt + 1.5, 9.0f)) continue;
            const game::BoatType& type = g_life.boat_types()[b.type];
            const double fx = std::sin(b.yaw), fy = std::cos(b.yaw);
            for (size_t q = 0; q < type.crew.size(); ++q) {
                const game::BoatType::Crew& c = type.crew[q];
                const uint8_t seed = rider_seed(0x20000000u + b.id, static_cast<uint32_t>(q));
                if (rider_seed(0x21000000u + b.id, static_cast<uint32_t>(q)) >= 256.0f * c.share) continue;
                render::FigureInstance f;
                f.kind = c.sits ? world::Figure::Sit : world::Figure::Stand;
                f.seed = seed;
                f.x    = world::wrap_x(b.x + fx * c.x - fy * c.y);
                f.y    = b.y + fy * c.x + fx * c.y;
                f.alt  = b.alt + c.z + std::tan(b.pitch) * c.x;
                f.face(b.yaw - c.turn / 57.29578f);
                f.indoors = type.lit && g_world.light.lamps > 0.3f;
                if (!c.sits) f.scale = 0.92f + 0.08f * static_cast<float>(seed) / 255.0f;
                g_figure_list.push_back(f);
            }
        }
        g_life.pigeons_near(g_cam.x, g_cam.y, 500.0, t, birds);
        for (const game::Pigeon& b : birds) {
            render::FigureInstance f;
            f.kind = world::Figure::Pigeon;
            f.seed = b.seed;
            f.x = b.x;
            f.y = b.y;
            f.alt = b.alt;
            f.face(b.yaw, b.pitch, b.bank);
            f.flap = b.flap;
            g_figure_list.push_back(f);
        }
    }

    // Riders in the taken seats of the trains near the eyes (game/seats.h: the same seats the player
    // can't take).
    if (g_trains.enabled && g_trains.count()) {
        static std::vector<int> near;
        near.clear();
        g_trains.near(g_cam.x, g_cam.y, g_cam.alt, t, 200.0, near);
        for (int k : near) {
            const game::TrainState st    = g_trains.state(k, t);
            const auto&            seats = g_trains.seats(k);
            for (size_t q = 0; q < seats.size(); ++q) {
                if (!game::seat_taken(game::train_key(k), static_cast<int>(q), game::k_train_riders)) continue;
                const world::Seat& s = seats[q];
                render::FigureInstance f;
                f.kind = world::Figure::Sit;
                f.seed = rider_seed(static_cast<uint32_t>(k), static_cast<uint32_t>(q));
                f.indoors = true;
                game::TrainSystem::to_map(st, {s.x, s.y, s.z}, f.x, f.y, f.alt);
                // Train-local s, t to the map's x, y (TrainSystem::to_map).
                const double dx = st.axial ? -s.fy : s.fx, dy = st.axial ? s.fx : s.fy;
                f.face(static_cast<float>(std::atan2(dx, dy)));
                g_figure_list.push_back(f);
            }
        }
    }

    // Those who wait in the hub to be talked to. Whoever is talking turns to the player, one who sits only so far.
    for (size_t k = 0; g_hub_walk.present >> k; ++k) {
        if (!(g_hub_walk.present >> k & 1)) continue;
        const game::HubSystem::Person& p = g_hub_walk.people()[k];
        const game::DrumPlace         me = game::player_hub(g_registry, g_player);
        float to = 0;
        if (static_cast<int>(k) == g_talk_to && g_talk.active() && me.hub == p.at.hub) {
            const double W = g_hub_walk.wrap(me.hub);
            to = static_cast<float>(std::remainder(std::atan2(std::remainder(me.x - p.at.x, W), me.y - p.at.y) - p.yaw, double(bx::kPi2)));
            if (p.sits) to = bx::clamp(to, -0.8f, 0.8f);
        }
        g_person_turn[k] += (to - g_person_turn[k]) * 0.12f;
        render::FigureInstance f;
        f.kind    = p.sits ? world::Figure::Sit : world::Figure::Stand;
        f.seed    = p.seed;
        f.variant = static_cast<int8_t>(g_figure_models[f.kind].variant(p.look));
        f.indoors = true;
        g_hub_walk.to_map(p.at, f.x, f.y, f.alt);
        if (std::fabs(f.y - g_cam.y) > 150.0) continue;
        // The drum's axes are the map's where it is (world::DrumMap).
        f.face(static_cast<float>(p.yaw) + g_person_turn[k]);
        g_figure_list.push_back(f);
    }

    // And in the craft near the eyes, along the cabin's axes, whatever its attitude.
    for (size_t c = 0; c < g_craft.count(); ++c) {
        const int               ci = static_cast<int>(c);
        const game::CraftPose   p  = g_craft.pose(ci, t);
        const world::HubFrame&  fr = g_craft.frame();
        double ox, oy, oalt;
        fr.to_map({p.o[0], p.o[1], p.o[2]}, ox, oy, oalt);
        const double dx = world::wrap_dx(ox - g_cam.x), dy = oy - g_cam.y, dz = oalt - g_cam.alt;
        // Near the axis map distances shrink round the circumference; measure in the hub's frame there.
        const world::HubPoint e = fr.from_map(g_cam.x, g_cam.y, g_cam.alt);
        const double hd = std::hypot(std::hypot(e.x - p.o[0], e.y - p.o[1]), e.z - p.o[2]);
        if (std::min(std::sqrt(dx * dx + dy * dy + dz * dz), hd) > 200.0) continue;
        // Along the cabin's axes: right, forward and up for whoever faces (fx, fy) there.
        const auto stand_along = [&](render::FigureInstance& f, double fx, double fy) {
            const double axes[3][3] = {{fy, -fx, 0}, {fx, fy, 0}, {0, 0, 1}};
            float* out[3] = {f.right, f.fwd, f.up};
            for (int a = 0; a < 3; ++a) {
                double h[3], l[3];
                game::CraftSystem::dir_to_hub(p, axes[a], h);
                fr.dir_to_local({h[0], h[1], h[2]}, f.x, l);
                for (int k = 0; k < 3; ++k) out[a][k] = static_cast<float>(l[k]);
            }
        };
        if (ci == g_craft.ferry() && guide_aboard()) {
            render::FigureInstance f;
            f.kind    = world::Figure::Stand;
            f.seed    = game::k_guide_seed;
            f.variant = static_cast<int8_t>(g_figure_models[f.kind].variant(game::k_guide_look));
            f.indoors = true;
            const double at[3] = {game::k_guide_at[0], game::k_guide_at[1], g_craft.shape(ci).floor};
            fr.to_map(game::CraftSystem::to_hub(p, at), f.x, f.y, f.alt);
            stand_along(f, 0.35, -1.0 / 1.0675);        // to the aisle's middle
            g_figure_list.push_back(f);
        }
        const auto& seats = g_craft.shape(ci).seats;
        for (size_t q = 0; q < seats.size(); ++q) {
            const bool his = g_opening && g_opening->craft == ci && g_opening->his_seat == static_cast<int>(q);
            if (his ? g_he_left || (g_boarding && !g_opening->walks) : !rides(ci, static_cast<int>(q))) continue;
            world::Seat s = seats[q];
            render::FigureInstance f;
            f.kind = world::Figure::Sit;
            f.seed = his ? game::k_thad_martin : rider_seed(0x40000000u + static_cast<uint32_t>(c), static_cast<uint32_t>(q));
            f.indoors = true;
            if (his) {
                const game::HisWalk w = game::his_walk(g_craft.shape(ci), *g_opening, t);
                if (!w.sits) f.kind = world::Figure::Walk, f.flap = static_cast<float>(w.stride);
                f.variant = static_cast<int8_t>(g_figure_models[f.kind].variant(game::k_his_look));
                s.x = static_cast<float>(w.x), s.y = static_cast<float>(w.y), s.z = static_cast<float>(w.z);
                s.fx = static_cast<float>(w.fx), s.fy = static_cast<float>(w.fy);
            }
            const double at[3] = {s.x, s.y, s.z};
            fr.to_map(game::CraftSystem::to_hub(p, at), f.x, f.y, f.alt);
            // Whoever is talking to the player in the next seat turns to them.
            const world::Seat* to = his && g_talk.active() ? &seats[static_cast<size_t>(g_opening->seat)] : nullptr;
            const double turn = to ? std::copysign(0.8, to->x - s.x) : 0.0;
            const double fx = s.fx * std::cos(turn) + s.fy * std::sin(turn), fy = s.fy * std::cos(turn) - s.fx * std::sin(turn);
            stand_along(f, fx, fy);
            g_figure_list.push_back(f);
        }
    }
}

// -----------------------------------------------------------------------
// Camera
// -----------------------------------------------------------------------

// The tablet's map a step (a notch of the wheel) nearer or, below 0, further.
static void zoom_map(double steps)
{
    g_map_across = std::clamp(g_map_across * std::pow(1.25, -steps), k_map_near, k_map_far);
}

// The arrows move the tablet's map, up on the screen for Up, half its width a second; lowering it takes it back over the player.
static void move_map(double dt)
{
    using input::Action;
    game::MapView& v = g_map_view;
    if (!g_tablet_up) v.dx = v.dy = 0;
    const double right = g_input.held(Action::MapRight) - g_input.held(Action::MapLeft), up = g_input.held(Action::MapUp) - g_input.held(Action::MapDown);
    if (!g_tablet_up || (right == 0 && up == 0)) return;
    const double turn = g_tablet_map.turn, step = 0.5 * g_map_across_now * dt;
    v.dx += step * (right * std::cos(turn) + up * std::sin(turn));
    v.dy += step * (up * std::cos(turn) - right * std::sin(turn));
    v.dy = std::clamp(g_cam.y + v.dy, 0.0, g_map_h) - g_cam.y;
}

// M: marks the place in the middle of the map, or takes away the mark if it is there.
static void mark_map()
{
    game::MapView& v = g_map_view;
    const double x = world::wrap_x(g_cam.x + v.dx), y = g_cam.y + v.dy;
    v.marked = !(v.marked && std::hypot(world::wrap_dx(x - v.mark_x), y - v.mark_y) < 0.04 * g_map_across);
    if (v.marked) v.mark_x = x, v.mark_y = y;
}

// Raises the tablet with the map or the notebook on it, turns it from one to the other, or lowers it.
static void show_tablet(bool notebook)
{
    g_tablet_up     = !g_tablet_up || g_notebook_page != notebook;
    g_notebook_page = g_tablet_up ? notebook : g_notebook_page;
    if (!g_tablet_up) g_notebook.held = -1;
}

// Whether an action went to the notebook: the arrows go through it, E picks an entry to set against another.
static bool notebook_input(input::Action a)
{
    using input::Action;
    if (!g_tablet_up || !g_notebook_page) return false;
    const int step = a == Action::MapUp || a == Action::MapIn ? -1 : a == Action::MapDown || a == Action::MapOut ? 1 : 0;
    if (step != 0) {
        g_notebook.select(step, g_story);
        return true;
    }
    if (a == Action::MapMark) {     // where it tells of, on the map
        g_notebook.select(0, g_story);
        const auto at = g_story.claims.empty() ? std::nullopt : place_of(g_story.claims[g_notebook.selected].id);
        if (at) {
            mark_place(at);
            g_map_view.dx = g_map_view.dy = 0;
            show_tablet(false);
        }
        return true;
    }
    if (a != Action::Use || g_story.claims.empty()) return false;
    if (const std::string said = g_notebook.pick(g_story, g_trains.clock); !said.empty()) {
        g_note_said = said;
        g_note_time = 0;
    }
    return true;
}

static render::TabletPage g_tablet_page;

// The notebook's page, from the claims.
static void fill_notebook()
{
    render::TabletPage& p = g_tablet_page;
    g_notebook.select(0, g_story);
    p.title  = "NOTEBOOK";
    p.corner = g_story.first_name.empty() ? "Byrne" : g_story.first_name + " Byrne";
    p.rows.clear();
    for (size_t k = 0; k < g_story.claims.size(); ++k) {
        const game::Claim& c = g_story.claims[k];
        std::string who = c.kind == game::Claim::Kind::Seen ? "Seen" : c.kind == game::Claim::Kind::Thought ? "?" : g_story.teller(c);
        p.rows.push_back({std::move(who), c.text, c.kind == game::Claim::Kind::Thought, static_cast<int>(k) == g_notebook.held});
    }
    p.selected = static_cast<int>(g_notebook.selected);
    const std::string use = "[" + g_input.label(input::Action::Use) + "]";
    p.foot = g_story.claims.empty()   ? "Nothing yet. What you are told and what you find is written down here."
             : g_note_time < 6.0      ? g_note_said
             : g_notebook.held >= 0   ? use + " set it against the marked one"
             : place_of(g_story.claims[g_notebook.selected].id)
                 ? use + " set it against another    [" + g_input.label(input::Action::MapMark) + "] show it on the map"
                                      : "Up, down: read    " + use + " mark one to set against another";
}

// Where the eyes look: the mouse's pitch, less a little while the tablet is up.
static float view_pitch()
{
    const float e = g_tablet_raise * g_tablet_raise * (3.0f - 2.0f * g_tablet_raise);
    return bx::clamp(g_cam_pitch - k_tablet_gaze * e, -k_pitch_max, k_pitch_max);
}

// Render space is camera-relative with +Y toward the axis, +Z along the axis
// (map +Y) and +X around the circumference (map +X); see shaders/cylinder.sh.
static bx::Vec3 cam_forward()
{
    const float pitch = view_pitch();
    const float cp = bx::cos(pitch);
    return {cp * bx::sin(g_cam_yaw), bx::sin(pitch), cp * bx::cos(g_cam_yaw)};
}

static void follow_float_look();

// Turns the head by so many radians, right and up: what the mouse and the right stick do.
static void turn_head(float right, float up)
{
    if (g_settings.invert) up = -up;
    g_mouse_still = 0.0;
    if (!g_noclip && g_player != entt::null && game::player_floating(g_registry, g_player)) {
        // Next to weightless, the whole body turns, about its own axes; with the roll key held, over sideways.
        const bool rolling = g_input.held(input::Action::Roll) > 0.5f;
        game::float_turn(g_registry, g_player, rolling ? 0.0f : right, rolling ? 0.0f : up, rolling ? right : 0.0f);
        follow_float_look();
        return;
    }
    g_cam_yaw   = std::remainder(g_cam_yaw + right, bx::kPi2);   // keep in [-π, π]
    g_cam_pitch = std::clamp(g_cam_pitch + up, -k_pitch_max, k_pitch_max);
}

// Free-fly movement. A render-space step converts back to map space at the
// camera's own radius: circumferential metres there are R / (R − alt) map metres.
static void update_camera(double dt)
{
    using input::Action;
    const bx::Vec3 f = cam_forward();
    const bx::Vec3 right{bx::cos(g_cam_yaw), 0.0f, -bx::sin(g_cam_yaw)};

    float mx = 0, my = 0, mz = 0;
    auto add = [&](const bx::Vec3& v, float s) { mx += v.x * s; my += v.y * s; mz += v.z * s; };
    add(f, g_input.held(Action::Forward) - g_input.held(Action::Back));
    add(right, g_input.held(Action::Right) - g_input.held(Action::Left));
    my += g_input.held(Action::Jump) - g_input.held(Action::Down);

    const double len = std::sqrt(double(mx) * mx + double(my) * my + double(mz) * mz);
    if (len < 1e-6) return;
    const double speed = g_fly_speed * (1.0 + 9.0 * g_input.held(Action::Sprint)) * dt * std::min(len, 1.0) / len;

    const double R = g_cylinder_radius;
    g_cam.x   = world::wrap_x(g_cam.x + mx * speed * R / (R - g_cam.alt));
    g_cam.y   = bx::clamp(g_cam.y + mz * speed, -R, g_map_h + R);
    g_cam.alt = bx::clamp(g_cam.alt + my * speed, physics::flight_floor(g_collision, g_cam.x, g_cam.y), world::flight_ceiling(g_cam.y, R, g_map_h, g_column_gap));
    // Free-fly may go out over the mountains into the caps' bowls, not through them.
    world::clamp_to_hull(g_cam.y, g_cam.alt, R, g_map_h, 5.0);
}

// Aboard a craft, the look is in its cabin's axes; elsewhere in the map's. Getting on or off, the eyes
// keep looking where they did.
static void carry_look(int from, int to)
{
    const double x = g_cam.x, t = g_craft.clock;
    double d[3];
    if (from >= 0) {
        g_craft.look_from_cabin(from, g_cam_yaw, g_cam_pitch, x, t, d);
    } else {
        const double cp = std::cos(g_cam_pitch);
        d[0] = std::sin(g_cam_yaw) * cp;
        d[1] = std::cos(g_cam_yaw) * cp;
        d[2] = std::sin(g_cam_pitch);
    }
    if (to >= 0) {
        g_craft.look_in_cabin(to, d, x, t, g_cam_yaw, g_cam_pitch);
    } else {
        g_cam_yaw   = static_cast<float>(std::atan2(d[0], d[1]));
        g_cam_pitch = static_cast<float>(std::asin(std::clamp(d[2], -1.0, 1.0)));
    }
    g_cam_pitch = bx::clamp(g_cam_pitch, -k_pitch_max, k_pitch_max);
}

// The craft the player rides, walking; −1 if none.
static int riding_craft()
{
    if (g_noclip || g_player == entt::null || !g_craft.enabled()) return -1;
    return game::player_craft(g_registry, g_player).craft;
}

static void follow_float_look()
{
    const game::Look l = game::float_look(g_registry, g_player, g_cylinder_radius);
    g_cam_yaw   = l.yaw;
    g_cam_pitch = l.pitch;
    g_view_roll = l.roll;
}

// Walking: feed WASD to the player's controller and put the camera at its eyes.
static void update_player(double dt, bool take_input)
{
    // The console moves the camera (teleport, Camera.x = ...); carry the player along.
    if (g_cam.x != g_cam_written.x || g_cam.y != g_cam_written.y || g_cam.alt != g_cam_written.alt)
        game::place_player(g_registry, g_player, g_cylinder_radius, g_cam.x, g_cam.y,
                           g_cam.alt - game::k_eye_height, &g_trains, &g_hub_walk);

    game::PlayerInput in;
    in.yaw  = g_cam_yaw;
    in.gaze = g_cam_pitch;
    if (game::player_floating(g_registry, g_player)) {
        const game::Look l = game::float_look(g_registry, g_player, g_cylinder_radius);
        if (g_cam_yaw != l.yaw || g_cam_pitch != l.pitch)
            game::set_float_look(g_registry, g_player, g_cylinder_radius, g_cam_yaw, g_cam_pitch);
    }
    if (take_input) {
        using input::Action;
        in.forward = g_input.held(Action::Forward) - g_input.held(Action::Back);
        in.right   = g_input.held(Action::Right) - g_input.held(Action::Left);
        in.sprint  = g_input.held(Action::Sprint) > 0.5f;
        in.rise    = g_input.held(Action::Jump) - g_input.held(Action::Down);
    }
    in.forward = bx::clamp(in.forward + g_held_keys.forward, -1.0f, 1.0f);
    in.right   = bx::clamp(in.right + g_held_keys.right, -1.0f, 1.0f);
    in.rise    = bx::clamp(in.rise + g_held_keys.rise, -1.0f, 1.0f);
    in.sprint |= g_held_keys.sprint;
    // The wingsuit's: S pulls up, W dives; D banks right.
    in.pitch   = -in.forward;
    in.bank    = in.right;
    const int aboard = game::player_craft(g_registry, g_player).craft;
    game::update_player(g_registry, g_player, in, g_collision, g_frame, g_map_h, dt, &g_trains, &g_hub_walk,
                        &g_craft, g_column_gap, &g_life);
    if (const int now = game::player_craft(g_registry, g_player).craft; now != aboard) carry_look(aboard, now);

    // In the wingsuit the view turns with the heading, rolls with the bank and, once the mouse has been
    // still for 0.7 s, eases back to look along the flight; the mouse looks round meanwhile.
    const game::PlayerView pv = game::player_view(g_registry, g_player, g_cylinder_radius);
    // Coming upright again after floating takes a little longer than a bank.
    static bool s_righting = false;
    s_righting = s_righting && g_view_roll != 0.0f && !pv.suit;
    const float roll_k = 1.0f - std::exp(-static_cast<float>(dt) / (s_righting ? 0.5f : 0.12f));
    if (pv.suit) {
        if (!g_suit_was) g_suit_heading = pv.heading;
        g_cam_yaw = std::remainder(g_cam_yaw + std::remainder(pv.heading - g_suit_heading, bx::kPi2), bx::kPi2);
        g_suit_heading = pv.heading;
        g_mouse_still += dt;
        if (g_mouse_still > 0.7 && !g_shot_path) {
            const float k    = 1.0f - std::exp(-static_cast<float>(dt) / 0.5f);
            const float path = std::atan2(pv.v[2], std::hypot(pv.v[0], pv.v[1]));
            g_cam_yaw   += std::remainder(pv.heading - g_cam_yaw, bx::kPi2) * k;
            g_cam_pitch += (bx::clamp(0.8f * path, -1.0f, 0.4f) - g_cam_pitch) * k;
        }
        // Looking to the side, the wings' tilt is a slope along the look, not a roll about it; behind, it is the other way.
        g_view_roll += (pv.bank * std::cos(g_cam_yaw - pv.heading) - g_view_roll) * roll_k;
    } else if (pv.floating) {
        follow_float_look();
        s_righting = true;
    } else {
        g_view_roll -= g_view_roll * roll_k;
        if (std::fabs(g_view_roll) < 1e-4f) g_view_roll = 0.0f;
    }
    g_suit_was = pv.suit;
    g_afloat   = pv.floating;

    // A new hurt: its sound, and the red pulse starts over.
    const auto& injury = g_registry.get<ecs::Injury>(g_player);
    if (injury.count != g_hurt_seen) {
        g_hurt_seen  = injury.count;
        g_hurt_level = injury.level;
        g_hurt_time  = 0.0;
        g_sound.hurt(injury.level, g_trains.clock);
    }
    // Out cold: they come to in the hub, patched up.
    if (injury.down > game::k_down_time) {
        if (const auto start = g_hub_walk.spawn()) {
            game::place_in_hub(g_registry, g_player, g_cylinder_radius, g_hub_walk, start->at);
            g_cam_yaw   = static_cast<float>(start->yaw);
            g_cam_pitch = 0.0f;
        }
        auto& inj  = g_registry.get<ecs::Injury>(g_player);
        inj.down   = -1;
        inj.health = 60;
        inj.since  = 1e9;
    }
    g_cam = g_cam_written = game::player_eye(g_registry, g_player, g_cylinder_radius, &g_craft);
}

// Throws what is in hand the way one looks; in free flight, from the camera.
static void throw_in_hand(float power)
{
    if (g_player == entt::null) return;
    if (!g_noclip && game::held_thrown(g_registry) != entt::null) {
        game::throw_held(g_registry, g_player, g_cylinder_radius, g_cam_yaw, g_cam_pitch, power, &g_craft);
        g_holding = false;
        g_throw_notice = 0.0;
        return;
    }
    if (g_in_hand < game::k_hand_throw) return;     // a tool
    const auto kind = static_cast<game::ThrownKind>(g_in_hand - game::k_hand_throw);
    if (!g_noclip) {
        game::throw_one(g_registry, g_player, g_cylinder_radius, kind, g_cam_yaw, g_cam_pitch, power, &g_craft);
        return;
    }
    const float speed = game::thrown_spec(kind).speed * power, c = std::cos(g_cam_pitch);
    const float v[3]  = {speed * std::sin(g_cam_yaw) * c, speed * std::cos(g_cam_yaw) * c, speed * std::sin(g_cam_pitch)};
    game::spawn_thrown(g_registry, g_cylinder_radius, kind, g_cam.x, g_cam.y, g_cam.alt - 0.1, v);
}

static void update_thrown(double dt)
{
    if (g_console.is_open()) g_throw_held = -1.0;   // which takes the button's release
    if (g_throw_held >= 0) g_throw_held += dt;
    g_throw_notice = std::max(0.0, g_throw_notice - dt);
    game::ThrownWorld w;
    w.collision     = &g_collision;
    w.frame         = &g_frame;
    w.map_h         = g_map_h;
    w.column_gap    = g_column_gap;
    w.column_radius = g_column_radius;
    w.clock         = g_trains.clock;
    w.trains        = &g_trains;
    w.hubs          = &g_hub_walk;
    w.craft         = &g_craft;
    w.life          = &g_life;
    w.yaw           = g_cam_yaw;
    w.pitch         = g_cam_pitch;
    w.roll          = g_afloat ? g_view_roll : 0.0f;
    w.others        = &g_others;
    // In free flight the player's body is wherever it was left: nothing to throw round.
    game::update_thrown(g_registry, g_noclip ? entt::entity{entt::null} : g_player, w, dt);
    g_thrown_link.sync(g_registry, g_net, g_net_time, w);
    // What they hit, and what lands in a hand, is heard.
    for (auto [e, thing, at] : g_registry.view<game::Thrown, ecs::CylindricalPosition>().each()) {
        const bool caught = thing.holder != game::k_nobody && thing.since <= dt;
        if (thing.hit > 0.8f || caught)
            g_sound.knock(static_cast<int>(thing.kind), caught ? 2.0f : thing.hit, caught, at.theta * g_cylinder_radius, at.z,
                          g_cylinder_radius - at.r, g_trains.clock);
    }
    const bool holding = game::held_thrown(g_registry) != entt::null;
    if (holding && !g_holding) g_throw_notice = 2.0;
    g_holding = holding;
}

// What is in the water stirs it: the player, the others, whatever was thrown.
static void update_water(double dt)
{
    g_scene_time += dt;
    if (!g_water.ready()) return;
    const auto splash = [&](double x, double y, float speed, float wide, float radius) {
        g_water.splash(x, y, speed, wide);
        g_sound.splash(speed, radius, x, y, g_water.level(), g_trains.clock);
    };
    // How deep something sits whose top is `top` m over the feet, at feet `wet` m under: nothing once the water has
    // closed over it by half a metre.
    const auto stir = [&](uint32_t id, double x, double y, float wet, float top, float radius, float draft, const float v[3]) {
        const float over = std::max(wet - top, 0.0f);
        const float felt = draft * std::min(wet / 0.4f, 1.0f) * std::exp(-4.0f * over);
        if (felt < 0.004f) return;
        g_water.wake.body(id, x, y, radius, felt);
        const float speed = std::hypot(v[0], v[1]);
        if (speed > 1.2f && over < 0.2f)
            g_water.wake.foam(x - 0.25 * v[0], y - 0.25 * v[1], 0.8f * radius, std::min(0.22f * (speed - 0.9f), 0.7f));
    };
    if (!g_noclip && g_player != entt::null) {
        const game::PlayerView pv = game::player_view(g_registry, g_player, g_cylinder_radius);
        if (pv.splash > 0) splash(pv.x, pv.y, pv.splash, 0.45f, 0.45f);
        if (pv.wet > 0) {
            stir(1, pv.x, pv.y, pv.wet, 1.8f, pv.swimming ? 0.42f : 0.28f, pv.swimming ? 0.62f : 0.40f, pv.v);
            // Hands and feet at the surface throw up a little.
            static double stroke = 0;
            const float speed = std::hypot(pv.v[0], pv.v[1]);
            stroke += dt * speed;
            if (stroke > (pv.swimming ? 1.5 : 0.7) && speed > 1.0f && pv.wet > 0.15f && pv.wet < 1.75f) {
                stroke = 0;
                const float up[3] = {0.6f * pv.v[0], 0.6f * pv.v[1], 0.6f + 0.35f * speed};
                const double side = static_cast<int>(g_scene_time * 2.0) % 2 ? 0.35 : -0.35;
                const double c = std::cos(g_cam_yaw), s = std::sin(g_cam_yaw), on = pv.swimming ? 0.55 : 0.15;
                g_water.spray(pv.x + side * c + on * s, pv.y - side * s + on * c, up, pv.swimming ? 9 : 5, 0.045f);
            }
        }
    }
    for (size_t k = 0; k < g_others.size(); ++k) {
        const game::OtherPlayer& o = g_others[k];
        if (o.feet.pax.train >= 0 || o.feet.hub.hub >= 0 || o.feet.aboard.craft >= 0) continue;
        const double x = o.feet.pos.theta * g_cylinder_radius, y = o.feet.pos.z, alt = g_cylinder_radius - o.feet.pos.r;
        const physics::Water here = g_collision.water(x, y).value_or(physics::Water{});
        const float wet = here.depth > 0 ? static_cast<float>(here.level - alt) : 0.0f;
        // How fast from where they were: what is sent of it isn't kept here.
        static std::array<std::array<double, 3>, net::k_max_players> was{};
        auto& w = was[static_cast<size_t>(o.color)];
        const float d = static_cast<float>(std::max(dt, 1e-3));
        const float v[3] = {static_cast<float>(world::wrap_dx(x - w[0])) / d, static_cast<float>(y - w[1]) / d, 0};
        if (w[2] <= 0 && wet > 0.3f && std::fabs(v[0]) < 60 && std::fabs(v[1]) < 60) splash(x, y, 4.0f, 0.45f, 0.45f);
        if (wet > 0) stir(2 + static_cast<uint32_t>(o.color), x, y, wet, 1.8f, 0.42f, 0.62f, v);
        w = {x, y, wet};
    }
    // The boats going by, each three bodies in line.
    static std::vector<game::MovingBoat> boats;
    boats.clear();
    if (g_cam.alt < 60) g_life.boats_near(g_cam.x, g_cam.y, 45.0, g_trains.clock, boats);
    for (const game::MovingBoat& b : boats) {
        const game::BoatType& type = g_life.boat_types()[b.type];
        const double f[2] = {std::sin(b.yaw), std::cos(b.yaw)};
        for (int k = -1; k <= 1; ++k)
            g_water.wake.body(3000000u + 3 * b.id + static_cast<uint32_t>(k + 1), b.x + f[0] * 0.27 * k * type.length, b.y + f[1] * 0.27 * k * type.length,
                              (k > 0 ? 0.32f : 0.42f) * type.width, k > 0 ? 0.16f : 0.22f);
    }
    static std::vector<game::ThrownView> views;
    game::thrown_views(g_registry, g_cylinder_radius, views);
    for (const game::ThrownView& v : views) {
        if (v.splash > 0) splash(v.x, v.y, v.splash, 1.5f * v.radius, v.radius);
        if (v.wet > 0) stir(100 + static_cast<uint32_t>(entt::to_entity(v.entity)), v.x, v.y, v.wet, 2.0f * v.radius, 1.4f * v.radius, 1.6f * v.radius, v.v);
    }
    g_water.update(dt, g_cam);
}

// `turn`, a quaternion in a cabin's axes, in the local map axes at map x.
static void turn_with_cabin(const game::CraftPose& p, double map_x, float turn[4])
{
    double m[3][3];     // m[k]: the cabin's axis k along the map's
    const double* axes[3] = {p.right, p.fwd, p.up};
    for (int k = 0; k < 3; ++k) g_craft.frame().dir_to_local({axes[k][0], axes[k][1], axes[k][2]}, map_x, m[k]);
    // Of a rotation, the quaternion from whichever of its parts is large.
    const double tr = m[0][0] + m[1][1] + m[2][2];
    double q[4];
    if (tr > 0) {
        const double s = 2.0 * std::sqrt(tr + 1.0);
        q[3] = 0.25 * s, q[0] = (m[1][2] - m[2][1]) / s, q[1] = (m[2][0] - m[0][2]) / s, q[2] = (m[0][1] - m[1][0]) / s;
    } else {
        const int i = m[0][0] > m[1][1] && m[0][0] > m[2][2] ? 0 : m[1][1] > m[2][2] ? 1 : 2, j = (i + 1) % 3, k = (i + 2) % 3;
        const double s = 2.0 * std::sqrt(std::max(1e-12, 1.0 + m[i][i] - m[j][j] - m[k][k]));
        q[i] = 0.25 * s, q[3] = (m[j][k] - m[k][j]) / s, q[j] = (m[i][j] + m[j][i]) / s, q[k] = (m[i][k] + m[k][i]) / s;
    }
    const double r[4] = {turn[0], turn[1], turn[2], turn[3]};
    turn[0] = static_cast<float>(q[3] * r[0] + q[0] * r[3] + q[1] * r[2] - q[2] * r[1]);
    turn[1] = static_cast<float>(q[3] * r[1] - q[0] * r[2] + q[1] * r[3] + q[2] * r[0]);
    turn[2] = static_cast<float>(q[3] * r[2] + q[0] * r[1] - q[1] * r[0] + q[2] * r[3]);
    turn[3] = static_cast<float>(q[3] * r[3] - q[0] * r[0] - q[1] * r[1] - q[2] * r[2]);
}

static void submit_balls(bool reversed_z)
{
    static std::vector<game::ThrownView> views;
    static std::vector<render::Ball>     balls;
    game::thrown_views(g_registry, g_cylinder_radius, views);
    balls.clear();
    for (const game::ThrownView& v : views) {
        const game::ThrownSpec& spec = game::thrown_spec(v.kind);
        render::Ball b;
        b.x = v.x, b.y = v.y, b.alt = v.alt;
        b.radius  = v.radius;
        b.pattern = spec.pattern;
        std::copy(v.turn, v.turn + 4, b.turn);
        if (const int c = g_registry.get<ecs::InCraft>(v.entity).craft; c >= 0) turn_with_cabin(g_craft.pose(c, g_craft.clock), b.x, b.turn);
        for (int k = 0; k < 2; ++k) std::copy(spec.rgb[k], spec.rgb[k] + 3, b.rgb[k]);
        balls.push_back(b);
    }
    // What nobody has taken from the ferry's pockets.
    if (const int f = g_craft.ferry(); f >= 0 && riding_craft() == f) {
        const game::CraftPose p = g_craft.pose(f, g_craft.clock);
        const auto& pouches = g_craft.shape(f).pouches;
        for (size_t k = 0; k < pouches.size(); ++k) {
            if (g_pouches_taken.count(static_cast<int>(k))) continue;
            const game::ThrownSpec& spec = game::thrown_spec(pouches[k].food ? game::ThrownKind::food : game::ThrownKind::drink);
            const double at[3] = {pouches[k].at[0], pouches[k].at[1], pouches[k].at[2]};
            render::Ball b;
            g_craft.frame().to_map(game::CraftSystem::to_hub(p, at), b.x, b.y, b.alt);
            b.radius  = spec.shape.radius;
            b.pattern = spec.pattern;
            turn_with_cabin(p, b.x, b.turn);
            for (int i = 0; i < 2; ++i) std::copy(spec.rgb[i], spec.rgb[i] + 3, b.rgb[i]);
            balls.push_back(b);
        }
    } else if (f >= 0 && !g_pouches_taken.empty()) {
        g_pouches_taken.clear();        // filled again for the next ride
    }
    g_balls.submit(k_view_world, g_cam, reversed_z, g_world.fog, g_world.light, g_world.tree_shadow, world::kMapW, g_map_h, balls);
}

static void set_noclip(bool on)
{
    if (g_noclip == on || g_player == entt::null) return;
    // Free-fly looks along the map's axes: out of a craft's cabin's.
    if (on && riding_craft() >= 0) carry_look(riding_craft(), -1);
    // Leaving noclip drops the player in where the camera is.
    if (!on)
        game::place_player(g_registry, g_player, g_cylinder_radius, g_cam.x, g_cam.y,
                           g_cam.alt - game::k_eye_height, &g_trains, &g_hub_walk);
    g_noclip = on;
}

// -----------------------------------------------------------------------
// Scene rendering (called each Game frame)
// -----------------------------------------------------------------------

// The look and its up in render space, for the view and for the ears.
static void view_axes(bx::Vec3& at, bx::Vec3& up)
{
    at = cam_forward();
    const float sp = bx::sin(view_pitch());
    const float cp = bx::cos(view_pitch());
    const float sy = bx::sin(g_cam_yaw);
    const float cy = bx::cos(g_cam_yaw);
    // Up is world +Y tilted by pitch, so it stays perpendicular to the look
    // direction and mtxLookAt doesn't degenerate at straight up/down.
    up = {-sp * sy, cp, -sp * cy};
    // The wingsuit's bank rolls the view about the look: right, the up tilts to the right.
    if (g_view_roll != 0.0f) {
        const float cr = bx::cos(g_view_roll), sr = bx::sin(g_view_roll);
        up = {up.x * cr + cy * sr, up.y * cr, up.z * cr - sy * sr};
    }
    // Aboard a craft, the look and its up are in the cabin's axes, which turn as it does. Render space at
    // the eye has the local map axes x, z, y.
    if (const int c = riding_craft(); c >= 0) {
        double f[3], u[3];
        g_craft.view_axes(c, g_cam_yaw, view_pitch(), g_cam.x, g_craft.clock, f, u);
        at = {static_cast<float>(f[0]), static_cast<float>(f[2]), static_cast<float>(f[1])};
        up = {static_cast<float>(u[0]), static_cast<float>(u[2]), static_cast<float>(u[1])};
    }
}

// What the tablet shows: the floor round the player, its streets' names as their signs have them, the stations, the
// strips' parks and grounds, and whoever else is about. `look` is in render space.
static void fill_tablet_map(const bx::Vec3& look)
{
    using Way = game::SignSystem::Way;
    render::TabletMap& m = g_tablet_map;
    m.names.clear();
    m.dots.clear();
    m.to.clear();
    // In the hubs, beside the axis, no place on the floor is nearer than another: the whole habitat, north to the right.
    const bool end = (g_cam.y > g_map_h || g_cam.y < 0) && g_cam.alt > g_cylinder_radius - 200.0;
    m.whole   = end;
    m.heading = std::atan2(look.x, look.z);
    m.ahead   = !g_map_north && !end;
    m.turn    = end ? -bx::kPiHalf : m.ahead ? m.heading : 0.0f;
    m.about   = !end && (g_map_view.dx != 0 || g_map_view.dy != 0);
    m.me_x    = g_cam.x, m.me_y = g_cam.y;
    m.x       = end ? 0.5 * world::kMapW : world::wrap_x(g_cam.x + g_map_view.dx);
    m.y       = end ? 0.5 * g_map_h : g_cam.y + g_map_view.dy;
    m.across  = end ? 53000.0f : static_cast<float>(g_map_across_now);

    const auto name = [&](double x, double y, float heading, float size, const std::string& text, std::array<float, 3> plate,
                          std::array<float, 3> ink, bool upright) {
        render::TabletMap::Name n;
        n.x = x, n.y = y, n.heading = heading, n.size = size, n.text = text, n.upright = upright;
        std::copy(plate.begin(), plate.end(), n.plate);
        std::copy(ink.begin(), ink.end(), n.ink);
        m.names.push_back(std::move(n));
    };
    constexpr std::array<float, 3> k_dark{0.06f, 0.07f, 0.09f}, k_white{1, 1, 1};
    const auto dot = [&](double x, double y, std::array<float, 3> rgb, float size, bool square) {
        m.dots.push_back({x, y, {rgb[0], rgb[1], rgb[2]}, size, square});
    };

    // The stations, and the way to the nearest.
    const double reach = 0.75 * m.across;
    const auto   near  = [&](double x, double y) { return end || (std::fabs(world::wrap_dx(x - m.x)) < reach && std::fabs(y - m.y) < reach); };
    double nearest = 1e18;
    const auto lead = [&](const std::string& what, double x, double y, double d) {
        char far[32];
        if (d < 995.0) std::snprintf(far, sizeof far, "  %.0f m", 10.0 * std::round(d / 10.0));
        else           std::snprintf(far, sizeof far, "  %.1f km", d / 1000.0);
        m.to   = what + far;
        m.to_x = x, m.to_y = y;
    };
    if (g_map_view.marked) {        // the place marked comes before the nearest station
        const game::MapView& v = g_map_view;
        dot(v.mark_x, v.mark_y, {0.95f, 0.15f, 0.45f}, end ? 0.0016f : 0.0030f, false);
        if (!end) nearest = 0, lead("Mark", v.mark_x, v.mark_y, std::hypot(world::wrap_dx(v.mark_x - g_cam.x), v.mark_y - g_cam.y));
    }
    for (const auto& s : g_signs.stops()) {
        const double d = std::hypot(world::wrap_dx(s.x - g_cam.x), s.y - g_cam.y);
        if (d < nearest && !end) nearest = d, lead(s.name, s.x, s.y, d);
        if (!near(s.x, s.y)) continue;
        dot(s.x, s.y, s.rgb, end ? 0.0012f : 0.0026f, true);
        // Its name under it, whichever way is up.
        if (!end && m.across < 16000.0f) {
            const double down = 0.0080 * m.across / 0.23;
            name(s.x - std::sin(m.turn) * down, s.y - std::cos(m.turn) * down, 0, 0.0038f, s.name, k_dark, s.rgb, true);
        }
    }
    if (end) {
        dot(m.x, std::clamp(g_cam.y, -3900.0, g_map_h + 3900.0), {0.10f, 0.45f, 0.95f}, 0.0028f, false);
        name(m.x - 1900.0, g_map_h + 1200.0, 0, 0.0040f, "NORTH HUB", k_dark, k_white, true);        // over the dot
        name(m.x - 1900.0, -1200.0, 0, 0.0040f, "HEAT WORKS", k_dark, k_white, true);
    }
    if (end || m.across > 5000.0f)
        for (const world::StreetGrid& g : g_signs.grids()) {
            if (g.avenues.empty()) continue;
            const double x = g.avenues[g.avenues.size() / 2].x;
            for (double y = end ? 0.5 * g_map_h : 7200.0; y < 27000.0; y += end ? g_map_h : 4400.0)      // between the stations
                if (near(x, y)) name(end ? x - 1900.0 : x, y, bx::kPiHalf, 0.0046f, g_signs.strip_at(x, y), k_dark, k_white, false);     // over its stations
        }
    // The trains, as they are now, and the craft. An express has its strip's stations' colour, more or less: gold.
    if (end || m.across < 16000.0f) {
        const float size = end ? 0.0009f : 0.0016f;
        for (size_t k = 0; k < g_trains.count(); ++k) {
            const game::TrainState s = g_trains.state(static_cast<int>(k), g_trains.clock);
            if (near(s.x, s.y))
                dot(s.x, s.y, s.service == game::Service::Express ? std::array{1.0f, 0.72f, 0.10f} : s.service == game::Service::Local ? std::array{0.20f, 0.65f, 1.0f}
                                                                                                                                 : std::array{0.35f, 0.90f, 0.75f}, size, false);
        }
        for (size_t k = 0; k < g_craft.count(); ++k) {
            double x, y, alt;
            g_craft.rider_to_map({static_cast<int>(k)}, g_craft.clock, x, y, alt);
            if (y > 0 && y < g_map_h && near(x, y)) dot(x, y, {1.0f, 0.35f, 0.20f}, size, false);
        }
    }
    if (!end && m.across < 12000.0f)
        for (const game::MapView::Place& p : g_map_view.places)
            if (near(p.x, p.y)) name(p.x, p.y, 0, 0.0034f, p.name, {0.24f, 0.12f, 0.32f}, {0.96f, 0.90f, 1.0f}, true);
    if (!end && m.across < 12000.0f)
        for (const world::Manifest::Site& s : g_sites) {
            const double x = 0.5 * (s.x0 + s.x1), y = 0.5 * (s.y0 + s.y1);
            std::string  kind = s.kind;
            for (char& c : kind) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            if (near(x, y)) name(x, y, 0, 0.0036f, kind, {0.05f, 0.24f, 0.10f}, {0.80f, 1.0f, 0.80f}, true);
        }

    // The streets: the broad ways from further off. One of a name shows at a time over some distance, so all are given; the
    // nearer first by rings, and in a ring in an order of their own that doesn't change as one walks.
    if (!end && m.across < 7000.0f) {
        const auto& all = g_signs.map_names();
        struct Want { int order; uint32_t hash; const game::SignSystem::MapName* n; };
        std::vector<Want> want;
        auto n = std::lower_bound(all.begin(), all.end(), m.y - reach, [](const auto& p, double y) { return p.y < y; });
        for (; n != all.end() && n->y < m.y + reach; ++n) {
            const bool broad = n->way == Way::Avenue || n->way == Way::Boulevard;
            if ((!broad && m.across > 1800.0f) || !near(n->x, n->y)) continue;
            const double   d = std::hypot(world::wrap_dx(n->x - m.x), n->y - m.y);
            const uint32_t h = (static_cast<uint32_t>(n->x * 8.0) * 2654435761u) ^ (static_cast<uint32_t>(n->y * 8.0) * 2246822519u);
            want.push_back({(broad ? 0 : 10) + static_cast<int>(4.0 * d / m.across), h, &*n});
        }
        std::sort(want.begin(), want.end(), [](const Want& a, const Want& b) { return a.order != b.order ? a.order < b.order : a.hash < b.hash; });
        for (const Want& w : want) {
            // As the signs' blades are: tools/forma_signs.py's PALETTE.
            static constexpr std::array<float, 3> k_plate[] = {{0.05f, 0.17f, 0.50f}, {0.03f, 0.32f, 0.15f}, {0.46f, 0.07f, 0.10f}, {0.93f, 0.76f, 0.34f}};
            const bool broad = w.n->way == Way::Avenue || w.n->way == Way::Boulevard;
            name(w.n->x, w.n->y, w.n->heading, broad ? 0.0040f : 0.0034f, g_signs.name(w.n->name), k_plate[static_cast<size_t>(w.n->way)],
                 w.n->way == Way::Road ? k_dark : k_white, false);
        }
    }
    for (const render::Avatar& a : g_avatar_list)
        if (near(a.x, a.y)) dot(a.x, a.y, {a.rgb[0], a.rgb[1], a.rgb[2]}, 0.0022f, false);

    // Where one is, in words.
    if (end) {
        m.title  = g_cam.y > 0 ? "North Hub" : "Heat Works";
        m.corner = "";
    } else {
        const std::string at = g_signs.address(m.x, m.y);       // or where one looks
        m.title  = at.empty() ? "Open country" : at;
        m.corner = g_signs.strip_at(m.x, m.y);
        if (g_cam.alt > 60.0 && !m.about) {
            char up[32];
            std::snprintf(up, sizeof up, "%.0f m UP", 10.0 * std::round(g_cam.alt / 10.0));
            m.corner = up;
        }
    }
}

static core::Spans g_spans;    // --bench
static bool        g_shade_settled = false;    // --shot: the shade maps are done, or not wanted

// The lamps of the cellar the camera is in, as the spotlights every world shader takes for the craft's landing lights.
static void cellar_lamps(render::TreeShadowBinding& out)
{
    const int c = g_cellars.in(g_cam.x, g_cam.y, g_cam.alt);
    for (int k = 0; k < render::k_craft_spots; ++k) {
        const auto lamp = g_cellars.place(c, "lamp_" + std::to_string(k + 1));
        if (lamp.y == 0) continue;
        render::CraftSpot& s = out.spots[static_cast<size_t>(k)];
        s          = {};
        s.at[0]    = static_cast<float>(world::wrap_dx(lamp.x - g_cam.x));
        s.at[1]    = static_cast<float>(lamp.alt - g_cam.alt);
        s.at[2]    = static_cast<float>(lamp.y - g_cam.y);
        s.reach    = 16.0f;
        s.aim[1]   = -1.0f;
        s.strength = 0.95f;
    }
}

// What of the habitat shows from where the camera is, to cull it with: the camera's view outdoors, nothing if there is
// no way to see out. What is in the hub with one is culled with the camera's.
static render::Sight look_out(const float view_proj[16])
{
    if (g_cellars.in(g_cam.x, g_cam.y, g_cam.alt) >= 0) return {};
    auto in = g_world.culling ? g_hub_walk.find(g_cam.x, g_cam.y, g_cam.alt) : std::nullopt;
    if (!in && g_world.culling && g_craft.ferry() >= 0) {
        // In the bay behind the steel wall, or the lock: by the ferry's doorway, through the drum, or not at all.
        const world::HubPoint at = g_craft.frame().from_map(g_cam.x, g_cam.y, g_cam.alt);
        const auto&           r  = g_craft.rails();
        if (at.z < -1.0) return {};                     // out in the lock, or beyond it
        if (at.z < r.gate[3] + 0.6 && std::hypot(at.x, at.y) < r.rest + 0.5) {
            if (g_craft.lobby_gate(g_craft.clock) <= 0) return {};
            in = game::DrumPlace{g_craft.hub(), g_craft.lobby_x(), g_craft.frame().inward * (r.gate[3] + 1.0), 1.0};
        }
    }
    if (!in) return view_proj;
    uint32_t open = 0;
    for (int bay = 0; bay < g_craft.bays(); ++bay)
        if (g_craft.bay(bay, g_craft.clock).leaves > 0) open |= 1u << bay;
    static game::HubSystem::WaysOut ways;
    g_hub_walk.ways_out(*in, open, ways);
    const world::HubBasis b = world::hub_basis(g_hub_walk.habitat_frame(in->hub), g_cam.x, g_cam.y, g_cam.alt);
    using Corners = render::Openings::Corners;
    const auto rendered = [&](const std::vector<std::vector<world::HubPoint>>& from) {
        std::vector<Corners> to(from.size());
        for (size_t k = 0; k < from.size(); ++k)
            for (const world::HubPoint& p : from[k]) {
                std::array<double, 3> c;
                for (int i = 0; i < 3; ++i) c[i] = b.origin[i] + p.x * b.x[i] + p.y * b.y[i] + p.z * b.z[i];
                to[k].push_back(c);
            }
        return to;
    };
    const std::vector<Corners> first = rendered(ways.first), last = rendered(ways.last);
    render::Openings seen(view_proj);
    for (const Corners& l : last) {
        if (first.empty()) seen.add({&l});
        for (const Corners& f : first) seen.add({&f, &l});
    }
    return seen.sight();
}

// Where the eye is in a craft's cabin, craft-local m.
static std::array<double, 3> eye_in_cabin(int craft)
{
    const game::CraftPose  p = g_craft.pose(craft, g_craft.clock);
    const world::HubPoint  e = g_craft.frame().from_map(g_cam.x, g_cam.y, g_cam.alt);
    const double           d[3] = {e.x - p.o[0], e.y - p.o[1], e.z - p.o[2]};
    std::array<double, 3>  c{};
    for (int k = 0; k < 3; ++k) c[0] += d[k] * p.right[k], c[1] += d[k] * p.fwd[k], c[2] += d[k] * p.up[k];
    return c;
}

// The two cylinders and the sky, from the ferry that comes in from Earth. False if the camera isn't in one that is outside.
static bool submit_outside(bool reversed_z)
{
    const double t = g_craft.clock;
    const int    f = g_craft.ferry();
    if (f < 0 || g_noclip || riding_craft() != f || !(g_craft.approaching(t) || g_craft.outer_door(t) > 0)) return false;
    render::OutsideView at;
    // It is drawn round a place in the lock while it is far out; its axes are its own.
    const world::HubPoint e = g_craft.frame().from_map(g_cam.x, g_cam.y, g_cam.alt);
    const game::CraftPose here = g_craft.pose(f, t), there = g_craft.approaching(t) ? g_craft.approach(t) : here;
    at.eye      = {e.x - here.o[0] + there.o[0], e.y - here.o[1] + there.o[1], e.z - here.o[2] + there.o[2]};
    at.axes     = world::hub_basis(g_craft.frame(), g_cam.x, g_cam.y, g_cam.alt);
    at.inertial = g_craft.inertial(t);
    at.twin_y   = game::k_twin_y;
    at.clock    = t;
    at.pixel    = bx::toRad(g_fov) / static_cast<float>(g_height);
    g_outside.submit(k_view_world, at, reversed_z);
    return true;
}

static void render_scene()
{
    // The eye is always the render-space origin; the world is built around it.
    // "Up" is the local direction toward the axis (+Y), so the floor stays down.
    float view[16];
    float proj[16];

    const bx::Vec3 eye{0.0f, 0.0f, 0.0f};
    bx::Vec3 at{0.0f, 0.0f, 1.0f}, up{0.0f, 1.0f, 0.0f};
    view_axes(at, up);
    bx::mtxLookAt(view, eye, at, up);

    // The eye can be a capsule radius (0.3 m) from a wall, so the near plane must be
    // well inside that. Reversed-Z float depth doesn't mind; plain GL depth does,
    // and accepts distant z-fighting as the price.
    constexpr float k_near    = 0.05f;
    constexpr float k_near_gl = 0.1f;

    // Reversed-Z with an infinite far plane where depth is [0, 1]: terrain layers
    // sit 5 cm apart and are visible 8 km away, far past what standard depth
    // resolves. OpenGL's [-1, 1] range defeats the trick, so it gets a plain
    // projection with a pushed-out near plane instead.
    const bool  reversed_z = !bgfx::getCaps()->homogeneousDepth;
    const float aspect = static_cast<float>(g_width) / static_cast<float>(g_height);
    // Under water everything sways a little, as it always has in games.
    const float under = g_water.under(g_cam);
    const float fov   = under > 0 ? g_fov * (0.97f + 0.012f * static_cast<float>(std::sin(g_scene_time * 1.7))) : g_fov;
    if (under > 0) {
        const float a = 0.012f * static_cast<float>(std::sin(g_scene_time * 1.1));
        up = bx::add(bx::mul(up, std::cos(a)), bx::mul(bx::cross(at, up), std::sin(a)));
        bx::mtxLookAt(view, eye, at, up);
    }
    const render::FogParams   air   = g_world.fog;       // put back at the end
    const render::LightParams light = g_world.light;
    const bool down = g_cellars.in(g_cam.x, g_cam.y, g_cam.alt) >= 0;     // which is lower than the river, but dry
    if (under > 0) g_water.immerse(g_world.fog, g_world.light, under);
    else if (g_water.ready() && g_cam.alt < 500.0 && !down) g_world.fog.water = g_water.level();
    if (reversed_z)
        bx::mtxProjInf(proj, fov, aspect, k_near, false, bx::Handedness::Left, bx::NearFar::Reverse);
    else
        bx::mtxProj(proj, fov, aspect, k_near_gl, 40000.0f, true);

    bgfx::setViewClear(k_view_world, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH,
                       render::haze_rgba(g_world.fog, g_world.light), reversed_z ? 0.0f : 1.0f, 0);
    // setViewTransform is per-view and persists for all draws to the view this frame.
    bgfx::setViewTransform(k_view_world, view, proj);
    for (const bgfx::ViewId over : {k_view_water, k_view_glow, k_view_clouds}) {
        bgfx::setViewClear(over, BGFX_CLEAR_NONE);
        bgfx::setViewRect(over, 0, 0, static_cast<uint16_t>(g_width), static_cast<uint16_t>(g_height));
        bgfx::setViewTransform(over, view, proj);
    }
    g_world.cloud_shadow.texture  = g_clouds.enabled ? g_clouds.shadow_texture()
                                                     : bgfx::TextureHandle BGFX_INVALID_HANDLE;
    g_world.cloud_shadow.offset_x = g_clouds.offset_x();
    g_world.cloud_shadow.offset_y = g_clouds.offset_y();
    float view_proj[16];
    bx::mtxMul(view_proj, view, proj);
    const render::Sight cull = look_out(view_proj);
    const bool          out  = !cull.none();
    if (down) {
        // Its lamps are the same day and night; what falls from above is there only to give things a top and a side.
        g_world.light = {};
        for (float& c : g_world.light.rgb) c = 0.62f;
        g_world.cloud_shadow.texture = BGFX_INVALID_HANDLE;
    }
    g_spans.lap(core::Spans::Rest);
    if (out) g_trees.update_shadow(k_view_tree_shadow, g_cam);
    g_shade_settled = !out || g_trees.shadow_settled();
    g_spans.lap(core::Spans::Shade);
    // The maps carry the lamps' pools as well as the crowns' shade, so with the trees off they stay.
    g_world.tree_shadow = g_trees.shadow();
    if (!g_trees.enabled) g_world.tree_shadow.strength = 0;
    g_world.tree_shadow.lamps = g_world.light.lamps;
    if (down) {
        g_world.tree_shadow.strength = 0;
        cellar_lamps(g_world.tree_shadow);
    } else {
        g_world.tree_shadow.spots = g_craft_lights.spots(g_cam, g_world.light, g_craft);
        g_head_lights.bind(g_world.tree_shadow);
    }
    g_world.time = g_scene_time;
    if (out) {
        g_world.update_plate(k_view_plate);
        g_spans.lap(core::Spans::World);
        move_boats();
        g_spans.lap(core::Spans::Boats);
        g_water.begin(g_world, g_cam, cull);
        g_spans.lap(core::Spans::Water);
        if (under <= 0 && g_water.begin_mirror(k_view_mirror, g_world, view, proj, static_cast<uint16_t>(g_width),
                                               static_cast<uint16_t>(g_height), reversed_z)) {
            const render::Mirrored& m = g_water.mirrored();
            g_world.submit_mirror(k_view_mirror, g_cam, cull, reversed_z, m.level, m.reach);
            const render::Mirrored trees{m.level, 0.5f * m.reach};     // a wood farther off is a dark line in the water
            g_trees.submit(k_view_mirror, g_cam, cull, reversed_z, g_world.fog, g_world.light, g_world.cloud_shadow, &trees);
            for (render::BridgeRenderer* r : {&g_bridges, &g_maglev, &g_stations, &g_landmarks, &g_features, &g_cathedrals,
                                              &g_riverwalk, &g_marina})
                r->submit(k_view_mirror, g_cam, cull, reversed_z, g_world.fog, g_world.light, g_world.cloud_shadow,
                          g_world.tree_shadow, g_world.walls(), &m);
        }
        g_spans.lap(core::Spans::Mirror);
        g_world.submit(k_view_world, g_cam, cull, reversed_z);
        g_spans.lap(core::Spans::World);
        g_water.submit_bed(k_view_world, g_world, g_cam, reversed_z);
        g_water.submit(k_view_water, g_world, g_cam, reversed_z);
        g_spans.lap(core::Spans::Water);
        g_trees.submit(k_view_world, g_cam, cull, reversed_z, g_world.fog, g_world.light, g_world.cloud_shadow);
        g_spans.lap(core::Spans::Trees);
        g_bridges.submit(k_view_world, g_cam, cull, reversed_z, g_world.fog, g_world.light, g_world.cloud_shadow,
                         g_world.tree_shadow, g_world.walls());
        move_table_decks();
        move_rides();
        for (render::BridgeRenderer* r : {&g_maglev, &g_stations, &g_props, &g_lamps, &g_landmarks, &g_features, &g_diners,
                                          &g_shops, &g_eateries, &g_lobbies, &g_fronts, &g_cathedrals, &g_street_signs, &g_riverwalk, &g_marina}) {
            r->time = g_trains.clock;
            r->submit(k_view_world, g_cam, cull, reversed_z, g_world.fog, g_world.light, g_world.cloud_shadow,
                      g_world.tree_shadow, g_world.walls());
        }
        g_spans.lap(core::Spans::Modules);
        g_train_models.submit(k_view_world, g_cam, cull, reversed_z, g_world.fog, g_world.light,
                              g_world.cloud_shadow, g_world.tree_shadow, g_trains);
    }
    if (down) {
        g_cellar_models.time = g_trains.clock;
        // In the first work order's the supply thermometer reads 4 until the player sets it; everywhere else 2 below.
        if (g_first_needle) {
            constexpr float k_degree = 13.5f * bx::kPi / 180.0f;        // cellar_shapes.DEGREE
            const bool      wrong    = g_story.has("work_order_1") && !g_story.has("set_gauge");
            g_cellar_models.instances(1)[*g_first_needle].slope = (wrong ? -4.0f : 2.0f) * k_degree;
        }
        g_cellar_models.submit(k_view_world, g_cam, view_proj, reversed_z, g_world.fog, g_world.light, g_world.cloud_shadow,
                               g_world.tree_shadow, g_world.walls());
    }
    // In a ferry that is outside: what its windows show, in place of the hub it isn't at yet (CraftSystem::far_out).
    const bool space = submit_outside(reversed_z), lone = space && g_craft.far_out(g_craft.clock);
    g_craft_models.submit(k_view_world, g_cam, view_proj, reversed_z, g_world.fog, g_world.light,
                          g_world.cloud_shadow, g_world.tree_shadow, g_craft, lone ? g_craft.ferry() : -1);
    if (!lone) g_hubs.submit(k_view_world, g_cam, view_proj, reversed_z, g_world.fog, g_world.light, g_trains.clock, &g_craft);
    g_spans.lap(core::Spans::Vehicles);
    g_sign_list.clear();
    if (!lone) g_signs.gather(g_cam.x, g_cam.y, g_cam.alt, g_trains.clock, g_sign_list);
    g_sign_faces.submit(k_view_world, g_cam, reversed_z, g_world.fog, g_world.light, g_world.tree_shadow,
                        world::kMapW / (2.0 * std::numbers::pi), g_map_h, g_crt, g_sign_list);
    g_spans.lap(core::Spans::Signs);
    g_sky.submit(k_view_world, g_cam, reversed_z, g_trains.clock);
    if (!space) g_pipes.submit(k_view_world, g_cam, view_proj, reversed_z, g_world.fog, g_world.light);
    // The player's own parachute, over their head.
    if (const game::PlayerView pv = game::player_view(g_registry, g_player, g_cylinder_radius); !g_noclip && pv.canopy > 0) {
        std::vector<render::Avatar> list = g_avatar_list;
        render::Avatar a;
        a.x = pv.x, a.y = pv.y, a.alt = pv.alt;
        a.rgb[0] = 0.85f, a.rgb[1] = 0.33f, a.rgb[2] = 0.10f;
        a.only_canopy = true;
        under_canopy(a, pv.heading, pv.v, pv.bank, pv.canopy);
        list.push_back(a);
        g_avatars.submit(k_view_world, g_cam, reversed_z, g_world.fog, g_world.light, list);
    } else {
        g_avatars.submit(k_view_world, g_cam, reversed_z, g_world.fog, g_world.light, g_avatar_list);
    }
    submit_balls(reversed_z);
    g_spans.lap(core::Spans::Rest);
    gather_figures(view_proj);
    g_head_lights.draw(k_view_headlights, g_cam, g_world.light.lamps, g_beams);
    g_figures.submit(k_view_world, g_cam, view_proj, reversed_z, g_world.fog, g_world.light, g_world.tree_shadow, world::kMapW,
                     g_map_h, g_figure_list);
    g_spans.lap(core::Spans::Life);
    // Blended, so bgfx sorts it after the opaque world within the view.
    if (out) g_markings.submit(k_view_world, g_cam, cull, reversed_z, g_world.fog, g_world.light, g_world.cloud_shadow,
                      g_world.tree_shadow);
    if (out) g_beacons.submit(k_view_glow, g_cam, reversed_z, g_world.fog, g_world.light);
    if (!space) g_craft_lights.submit(k_view_glow, g_cam, reversed_z, g_world.fog, g_world.light, g_craft);
    if (out) g_boat_lights.submit(k_view_glow, g_cam, reversed_z, g_world.fog, g_world.light, g_life, g_trains.clock);
    if (out) g_lamp_lights.submit(k_view_glow, g_cam, reversed_z, g_world.fog, g_world.light);
    g_spans.lap(core::Spans::Lights);
    if (out) g_clouds.submit(k_view_clouds, g_cam, reversed_z, g_world.fog, g_world.light);
    g_spans.lap(core::Spans::Clouds);
    // The light comes from the axis: render space's +Y, in eye space.
    const bx::Vec3 up_eye = bx::mulXyz0({0.0f, 1.0f, 0.0f}, view);
    const float    up3[3] = {up_eye.x, up_eye.y, up_eye.z};
    if (g_tablet_raise > 0.0f && !g_notebook_page) fill_tablet_map(at);
    if (g_tablet_raise > 0.0f && g_notebook_page) fill_notebook();
    g_tablet.submit(k_view_held, static_cast<uint16_t>(g_width), static_cast<uint16_t>(g_height),
                    !reversed_z, g_tablet_raise, up3, g_world.light, g_tablet_map, g_crt, g_shot_path || g_film_path,
                    g_notebook_page ? &g_tablet_page : nullptr, g_notebook_near);
    g_world.fog   = air;
    g_world.light = light;
    g_spans.lap(core::Spans::Rest);
}

// -----------------------------------------------------------------------
// Sound
// -----------------------------------------------------------------------

// Tells the soundscape where the ears are and what the player is doing. `active`: the world is on
// screen (not the title or the menu), so it is heard.
static void update_sound(double dt, bool active)
{
    audio::Scene s;
    s.active = active;
    if (g_scene_loaded) {
        bx::Vec3 at{0.0f, 0.0f, 1.0f}, up{0.0f, 1.0f, 0.0f};
        view_axes(at, up);
        s.forward  = {at.x, at.y, at.z};
        s.up       = {up.x, up.y, up.z};
        s.clock    = g_trains.clock;
        s.cam_x    = g_cam.x;
        s.cam_y    = g_cam.y;
        s.cam_alt  = g_cam.alt;
        s.daylight = std::max({g_world.light.rgb[0], g_world.light.rgb[1], g_world.light.rgb[2]});
        s.under    = g_water.under(g_cam) > 0;
        s.cellar   = g_cellars.in(g_cam.x, g_cam.y, g_cam.alt) >= 0;
        if (!g_noclip && g_player != entt::null) {
            const game::PlayerView pv = game::player_view(g_registry, g_player, g_cylinder_radius);
            s.walking  = true;
            s.feet_x   = pv.x;
            s.feet_y   = pv.y;
            s.feet_alt = pv.alt;
            std::copy(pv.v, pv.v + 3, s.v);
            s.grounded = pv.grounded;
            s.hub      = game::player_hub(g_registry, g_player).hub;
            s.craft    = riding_craft();
            s.train    = game::player_ride(g_registry, g_player).train;
            s.airspeed = std::hypot(pv.v[0], pv.v[1], pv.v[2]);
            s.suit     = pv.suit;
            s.wet      = pv.wet;
            s.swimming = pv.swimming;
        }
        s.trains    = g_trains.count() ? &g_trains : nullptr;
        s.crafts    = g_craft.enabled() ? &g_craft : nullptr;
        s.hubs      = g_hub_walk.enabled() ? &g_hub_walk : nullptr;
        s.collision = g_collision.empty() ? nullptr : &g_collision;
        s.signs     = &g_signs;
        s.life      = &g_life;
    }
    g_sound.update(s, dt);
    if (g_shot_path && g_mixer.ready()) {
        static std::vector<float> sink;
        sink.resize(2 * static_cast<size_t>(std::min(dt, 0.25) * g_mixer.sample_rate() + 1));
        g_mixer.read(sink.data(), sink.size() / 2);
    }
}

// -----------------------------------------------------------------------
// Multiplayer
// -----------------------------------------------------------------------

// What this client reports: the feet when walking, the camera less eye height in
// noclip, so the others see the capsule where this player's eyes are.
static net::PlayerState local_net_state()
{
    net::PlayerState s;
    s.yaw   = g_cam_yaw;
    s.pitch = g_cam_pitch;
    if (g_noclip) {
        s.x     = g_cam.x;
        s.y     = g_cam.y;
        s.alt   = g_cam.alt - game::k_eye_height;
        s.flags = net::k_flag_noclip;
    } else {
        const game::PlayerView pv = game::player_view(g_registry, g_player, g_cylinder_radius);
        s.x   = pv.x;
        s.y   = pv.y;
        s.alt = pv.alt;
        for (int k = 0; k < 3; ++k) s.vel[k] = pv.v[k];
        s.flags = pv.grounded ? net::k_flag_grounded : 0;
        if (pv.floating) s.flags |= net::k_flag_floating, s.roll = g_view_roll;
        if (pv.suit) s.flags |= pv.canopy > 0 ? net::k_flag_canopy : net::k_flag_suit, s.roll = pv.bank;
        if (game::player_seat(g_registry, g_player) >= 0) s.flags |= net::k_flag_seated;
        if (const game::Ride ride = game::player_ride(g_registry, g_player); ride.train >= 0) {
            s.train = static_cast<int16_t>(ride.train);
            s.x     = ride.s;
            s.y     = ride.t;
            s.alt   = ride.z;
        }
        if (const game::DrumPlace at = game::player_hub(g_registry, g_player); at.hub >= 0) {
            s.hub = static_cast<int8_t>(at.hub);
            s.x   = at.x;
            s.y   = at.y;
            s.alt = at.alt;
        }
        if (const game::CraftPlace at = game::player_craft(g_registry, g_player); at.craft >= 0) {
            s.craft = static_cast<int8_t>(at.craft);
            s.x     = at.x;
            s.y     = at.y;
            s.alt   = at.z;
        }
    }
    return s;
}

// Someone under a parachute: upright but for its bank, facing the way it flies.
static void under_canopy(render::Avatar& a, float yaw, const float v[3], float bank, float open)
{
    if (std::hypot(v[0], v[1]) > 1.0f) yaw = std::atan2(v[0], v[1]);
    a.fwd[0] = std::sin(yaw), a.fwd[1] = std::cos(yaw), a.fwd[2] = 0;
    a.up[0]  = std::cos(yaw) * std::sin(bank), a.up[1] = -std::sin(yaw) * std::sin(bank), a.up[2] = std::cos(bank);
    a.canopy = open;
}

static void update_net(bool world_ready)
{
    g_net_time = SDL_GetTicksNS() * 1e-9;
    if (world_ready && g_player != entt::null) {
        const net::PlayerState s = local_net_state();
        g_net.update(g_net_time, &s);
    } else {
        g_net.update(g_net_time, nullptr);
    }

    g_net.drum_wrap = g_hub_walk.count() ? g_hub_walk.wrap(0) : 0.0;
    g_avatar_list.clear();
    g_others.clear();
    for (int c = 0; c < net::k_max_players; ++c) {
        const auto color = static_cast<net::PlayerColor>(c);
        if (auto st = g_net.remote(color, g_net_time)) {
            if (st->train >= static_cast<int>(g_trains.count())) continue;   // no such train here
            if (st->hub >= static_cast<int>(g_hub_walk.count())) continue;
            if (st->craft >= static_cast<int>(g_craft.count())) continue;
            if (!(st->flags & net::k_flag_noclip)) {
                // Where they are to the thrown things, in their own frame.
                game::OtherPlayer o;
                o.color = static_cast<int8_t>(c);
                o.yaw   = st->yaw;
                if (st->train >= 0)      o.feet.pax    = {st->train, st->x, st->y, st->alt};
                else if (st->hub >= 0)   o.feet.hub    = {st->hub, st->x, st->y, st->alt};
                else if (st->craft >= 0) o.feet.aboard = {st->craft, st->x, st->y, st->alt};
                else o.feet.pos = {g_cylinder_radius - st->alt, world::wrap_x(st->x) / g_cylinder_radius, st->y};
                g_others.push_back(o);
            }
            render::Avatar a;
            a.fwd[0] = std::sin(st->yaw);
            a.fwd[1] = std::cos(st->yaw);
            if (st->flags & net::k_flag_seated) st->alt -= 0.45;      // no knees to bend, so into the seat
            if (st->craft >= 0) {
                // As the cabin leans, facing where they look.
                g_craft.rider_to_map({st->craft, st->x, st->y, st->alt}, g_craft.clock, st->x, st->y, st->alt);
                double f[3], u[3];
                g_craft.view_axes(st->craft, st->yaw, 0.0f, st->x, g_craft.clock, f, u);
                for (int k = 0; k < 3; ++k) a.fwd[k] = static_cast<float>(f[k]), a.up[k] = static_cast<float>(u[k]);
            } else if (st->flags & net::k_flag_canopy) {
                under_canopy(a, st->yaw, st->vel, st->roll, 1.0f);
            } else if (st->flags & (net::k_flag_floating | net::k_flag_suit)) {
                // The whole body turned: as they look, floating; in the suit, lying along the flight. Banked about that.
                float yaw = st->yaw, pitch = st->pitch;
                const bool  suit  = st->flags & net::k_flag_suit;
                const float speed = std::hypot(st->vel[0], st->vel[1], st->vel[2]);
                if (suit && speed > 1.0f) yaw = std::atan2(st->vel[0], st->vel[1]), pitch = std::asin(st->vel[2] / speed);
                const float sy = std::sin(yaw), cy = std::cos(yaw), sp = std::sin(pitch), cp = std::cos(pitch);
                const float cr = std::cos(st->roll), sr = std::sin(st->roll);
                const float f[3] = {sy * cp, cy * cp, sp};
                const float u[3] = {-sp * sy * cr + cy * sr, -sp * cy * cr - sy * sr, cp * cr};
                for (int k = 0; k < 3; ++k) a.fwd[k] = suit ? -u[k] : f[k], a.up[k] = suit ? f[k] : u[k];
                // About the eyes, floating, and about the middle, in the suit.
                const double about = suit ? 0.9 : game::k_eye_height;
                st->x   -= about * a.up[0];
                st->y   -= about * a.up[1];
                st->alt += about * (1.0 - a.up[2]);
            }
            if (st->train < 0 && st->hub < 0 && st->craft < 0 && !(st->flags & (net::k_flag_floating | net::k_flag_suit | net::k_flag_canopy))) {
                // In deep water, stretched out along the way they swim; upright, treading it, at rest. About the eyes.
                const physics::Water here = g_collision.water(st->x, st->y).value_or(physics::Water{});
                if (here.depth > 1.2 && here.level - st->alt > 1.2) {
                    const float speed = std::hypot(st->vel[0], st->vel[1], st->vel[2]);
                    const float lean  = 1.4f * bx::clamp((speed - 0.3f) / 1.2f, 0.0f, 1.0f), c = std::cos(lean), s = std::sin(lean);
                    float along[3] = {a.fwd[0], a.fwd[1], 0};
                    if (speed > 0.3f)
                        for (int k = 0; k < 3; ++k) along[k] = st->vel[k] / speed;
                    float up[3] = {s * along[0], s * along[1], s * along[2] + c}, f[3] = {c * along[0], c * along[1], c * along[2] - s};
                    const float n = std::max(std::hypot(up[0], up[1], up[2]), 1e-3f);
                    for (float& u : up) u /= n;
                    const float d = f[0] * up[0] + f[1] * up[1] + f[2] * up[2];
                    for (int k = 0; k < 3; ++k) f[k] -= d * up[k];
                    if (const float m = std::hypot(f[0], f[1], f[2]); m > 0.05f) {
                        for (int k = 0; k < 3; ++k) a.fwd[k] = f[k] / m, a.up[k] = up[k];
                        st->x   -= game::k_eye_height * a.up[0];
                        st->y   -= game::k_eye_height * a.up[1];
                        st->alt += game::k_eye_height * (1.0 - a.up[2]);
                    }
                }
            }
            if (st->train >= 0) g_trains.rider_to_map(st->train, {st->x, st->y, st->alt}, st->x, st->y, st->alt);
            if (st->hub >= 0) g_hub_walk.to_map({st->hub, st->x, st->y, st->alt}, st->x, st->y, st->alt);
            a.x   = st->x;
            a.y   = st->y;
            a.alt = st->alt;
            const auto rgb = net::color_rgb(color);
            for (int k = 0; k < 3; ++k) a.rgb[k] = rgb[k];
            g_avatar_list.push_back(a);
        }
    }
}

// -----------------------------------------------------------------------
// E: what the eyes are on
// -----------------------------------------------------------------------

static std::string use_key() { return "[" + g_input.label(input::Action::Use) + "]"; }

// What the points of a cellar are called (tools/cellar_shapes.py).
static const std::map<std::string, std::string> k_point_names{
    {"gauge", "the supply thermometer"}, {"pipe", "the supply pipe"}, {"valve", "the regulator"}, {"crate", "the box"},
    {"card", "the service card"}, {"exchanger", "the exchanger"}, {"log", "the log book"}, {"tube", "the screen"},
    {"locker", "the locker"}, {"cistern", "the cistern"}};

// The lift between a lobby and its cellar: the doors shut, the picture goes dark, and they open on the other floor.
static void update_lift(double dt)
{
    constexpr double k_shut = 0.5, k_there = 2.4;
    if (g_lift.cellar < 0) {
        g_lift_dark = std::max(0.0f, g_lift_dark - static_cast<float>(dt / 0.7));
        return;
    }
    if (g_lift.t == 0) g_sound.lift(g_trains.clock);
    g_lift.t += dt;
    g_lift_dark = static_cast<float>(std::min(1.0, g_lift.t / k_shut));
    if (g_lift.t < k_there) return;
    const auto to = g_lift.down ? g_cellars.car(g_lift.cellar) : g_cellars.lobby(g_lift.cellar);
    game::place_player(g_registry, g_player, g_cylinder_radius, to.x, to.y, to.alt + 0.02, &g_trains, &g_hub_walk);
    g_cam_yaw   = to.yaw;
    g_cam_pitch = 0.0f;
    g_cam       = g_cam_written = game::player_eye(g_registry, g_player, g_cylinder_radius, &g_craft);
    g_lift      = {};
}

// Aboard the ferry: a pouch in the pocket in front of one, or anything loose in the air that one can reach.
static bool find_pouch()
{
    const int f = g_craft.ferry();
    if (f < 0 || riding_craft() != f) return false;
    if (const entt::entity held = game::held_thrown(g_registry); held != entt::null) {
        if (static_cast<int>(g_registry.get<game::Thrown>(held).kind) < game::k_thrown_to_hand) return false;
        g_target = Target{"[" + g_input.label(input::Action::Throw) + "] let go of it: the longer you hold, the harder", {}};
        return true;
    }
    constexpr double k_reach = 1.2;
    const auto   eye = eye_in_cabin(f);
    const double cp = std::cos(g_cam_pitch), look[3] = {std::sin(g_cam_yaw) * cp, std::cos(g_cam_yaw) * cp, std::sin(g_cam_pitch)};
    if (const entt::entity e = game::thrown_in_view(g_registry, f, eye.data(), look, k_reach); e != entt::null) {
        const char* name = game::thrown_spec(g_registry.get<game::Thrown>(e).kind).name;
        g_target = Target{use_key() + " take hold of the " + name, [e] { if (g_registry.valid(e)) game::take_hold(g_registry, e); }};
        return true;
    }
    const auto& pouches = g_craft.shape(f).pouches;
    int    best = -1;
    double off  = 0.14;
    for (size_t k = 0; k < pouches.size(); ++k) {
        if (g_pouches_taken.count(static_cast<int>(k))) continue;
        double d[3], along = 0, miss = 0;
        for (int i = 0; i < 3; ++i) d[i] = pouches[k].at[static_cast<size_t>(i)] - eye[static_cast<size_t>(i)], along += d[i] * look[i];
        if (along <= 0 || along > k_reach) continue;
        for (int i = 0; i < 3; ++i) miss += (d[i] - along * look[i]) * (d[i] - along * look[i]);
        if (std::sqrt(miss) < off) off = std::sqrt(miss), best = static_cast<int>(k);
    }
    if (best < 0) return false;
    const bool food = pouches[static_cast<size_t>(best)].food;
    g_target = Target{use_key() + (food ? " take something to eat" : " take something to drink"), [best, food] {
                          g_pouches_taken.insert(best);
                          game::take_new(g_registry, food ? game::ThrownKind::food : game::ThrownKind::drink);
                      }};
    return true;
}

// The thing the eyes are on within reach, if any.
static void find_target()
{
    g_target.reset();
    if (g_noclip || g_player == entt::null || g_talk.active() || g_lift.cellar >= 0 || (g_tablet_up && g_notebook_page)) return;
    if (find_pouch()) return;
    if (game::player_seat(g_registry, g_player) >= 0) {
        // The guide says so, for as long as there is one.
        if (game::player_held(g_registry, g_player) && riding_craft() == g_craft.ferry() && guide_aboard()) return;
        if (game::player_held(g_registry, g_player))
            g_target = Target{"Seated until the craft is in", {}};
        else
            g_target = Target{use_key() + " stand up", [] { game::stand(g_registry, g_player, &g_trains, &g_craft, g_cylinder_radius); }};
        return;
    }
    if (const game::PlayerView pv = game::player_view(g_registry, g_player, g_cylinder_radius); pv.suit && pv.canopy <= 0) {
        g_target = Target{"[" + g_input.label(input::Action::Jump) + "] parachute", {}};
        return;
    }
    // The look, along the map's axes (or, in a craft, the cabin's).
    const double cp = std::cos(g_cam_pitch);
    const double d[3] = {std::sin(g_cam_yaw) * cp, std::cos(g_cam_yaw) * cp, std::sin(g_cam_pitch)};
    auto offer = [](int seat) {
        g_target = Target{use_key() + " sit down", [seat] {
                              const float yaw = game::sit(g_registry, g_player, &g_trains, &g_craft, seat);
                              if (!std::isnan(yaw)) {
                                  g_cam_yaw   = yaw;
                                  g_cam_pitch = 0.0f;
                              }
                          }};
    };
    if (game::player_floating(g_registry, g_player)) {
        // In a craft at the gallery, a seat first.
        if (const auto in = game::floating_in(g_registry, g_player, g_hub_walk, g_craft)) {
            float yaw, pitch;
            g_craft.look_in_cabin(in->craft, d, g_cam.x, g_craft.clock, yaw, pitch);
            const double eye[3] = {in->x, in->y, in->z}, c = std::cos(pitch);
            const double look[3] = {std::sin(yaw) * c, std::cos(yaw) * c, std::sin(pitch)};
            const int seat = game::seat_in_view(g_craft.shape(in->craft).seats, game::craft_key(in->craft), game::k_craft_riders, eye, look, 2.5, seats_in_pairs());
            if (seat >= 0) {
                g_target = Target{use_key() + " sit down", [seat] {
                                      const auto at = game::floating_in(g_registry, g_player, g_hub_walk, g_craft);
                                      if (!at) return;
                                      const float to = game::sit_in_berth(g_registry, g_player, g_craft, *at, seat);
                                      if (!std::isnan(to)) g_cam_yaw = to, g_cam_pitch = 0.0f;
                                  }};
                return;
            }
        }
        if (game::can_push_off(g_registry, g_player, g_hub_walk, &g_craft))
            g_target = Target{use_key() + " push off", [] { game::push_off(g_registry, g_player, g_hub_walk, &g_craft); }};
        return;
    }
    if (const game::Ride ride = game::player_ride(g_registry, g_player); ride.train >= 0) {
        const game::TrainState s = g_trains.state(ride.train, g_trains.clock);
        const game::TrainSystem::Local p = game::TrainSystem::to_local(s, g_cam.x, g_cam.y, g_cam.alt);
        const double eye[3] = {p.s, p.t, p.z};
        const double dir[3] = {s.axial ? d[1] : d[0], s.axial ? -d[0] : d[1], d[2]};
        const int k = game::seat_in_view(g_trains.seats(ride.train), game::train_key(ride.train),
                                         game::k_train_riders, eye, dir);
        if (k >= 0) offer(k);
        return;
    }
    if (const int c = riding_craft(); c >= 0) {
        const game::CraftPlace at = game::player_craft(g_registry, g_player);
        const double eye[3] = {at.x, at.y, at.z + game::k_eye_height};
        const int k = game::seat_in_view(g_craft.shape(c).seats, game::craft_key(c), game::k_craft_riders, eye, d, 2.5, seats_in_pairs());
        if (k >= 0) offer(k);
        return;
    }
    if (game::DrumPlace at = game::player_hub(g_registry, g_player); at.hub >= 0) {
        at.alt += game::k_eye_height;
        if (const int k = g_hub_walk.person_in_view(at, d); k >= 0) {
            const std::string& name = g_hub_walk.people()[static_cast<size_t>(k)].name;
            if (scene_of(name)) g_target = Target{use_key() + " talk to " + known_as(name), [name] { talk_to(name); }};
        }
        return;
    }
    if (const int c = g_cellars.in(g_cam.x, g_cam.y, g_cam.alt); c >= 0) {
        if (g_cellars.in_car(c, g_cam.x, g_cam.y, g_cam.alt)) {
            g_target = Target{use_key() + " up to the lobby", [c] { g_lift = {c, false, 0}; }};
            return;
        }
        // What is in the others is nobody's business yet.
        if (c != g_first_cellar || !g_story.has("work_order_1")) return;
        if (const std::string point = g_cellars.point_in_view(c, g_cam.x, g_cam.y, g_cam.alt, d); !point.empty())
            g_target = Target{use_key() + " " + k_point_names.at(point), [point] { look_at(point); }};
        return;
    }
    if (const int c = g_cellars.lift_in_view(g_cam.x, g_cam.y, g_cam.alt, d); c >= 0) {
        g_target = Target{use_key() + " down to the cellar", [c] { g_lift = {c, true, 0}; }};
        return;
    }
    if (const auto seat = g_ground_seats.in_view(g_cam.x, g_cam.y, g_cam.alt, d, &g_life)) {
        g_target = Target{use_key() + " sit down", [seat = *seat] {
                              g_cam_yaw   = game::sit_on_ground(g_registry, g_player, g_cylinder_radius, seat);
                              g_cam_pitch = 0.0f;
                          }};
    }
}

static void interact()
{
    if (g_target && g_target->act) g_target->act();
}

// What pressing E would do, under the middle of the screen.
static void draw_prompt()
{
    // Low on the screen, but over the tablet's top edge while that is up.
    // And over the guide's words, during which one's hands are free.
    const bool     over = !g_talk.active() && g_guide.active() && !g_guide.line().empty();
    const uint16_t row  = g_tablet_raise > 0.5f ? g_rows / 2 + 2 : over ? g_rows * 5 / 8 : g_rows * 3 / 4;
    if (g_throw_held >= 0 || g_throw_notice > 0) {
        // What is in hand, and how hard it would go.
        const entt::entity held = g_noclip ? entt::entity{entt::null} : game::held_thrown(g_registry);
        const uint16_t at = g_tablet_raise > 0.5f ? row - 4 : row + 2;
        if (held == entt::null && g_in_hand < game::k_hand_throw) {
            const game::ToolSpec& tool = game::spec(game::k_handheld[static_cast<size_t>(g_in_hand)]);
            const std::string     says = std::string(" ") + tool.name + (tool.built ? " " : " (not built yet) ");
            bgfx::dbgTextPrintf(cx(static_cast<uint16_t>(says.size())), at, 0x8F, "%s", says.c_str());
        } else {
            const auto  kind = held != entt::null ? g_registry.get<game::Thrown>(held).kind : static_cast<game::ThrownKind>(g_in_hand - game::k_hand_throw);
            const char* name = game::thrown_spec(kind).name;
            const int   bars = static_cast<int>(10.0 * std::clamp(g_throw_held / k_throw_windup, 0.0, 1.0) + 0.5);
            bgfx::dbgTextPrintf(cx(static_cast<uint16_t>(26)), at, 0x8F, " %-10s [%.*s%.*s] ", name, bars, "==========", 10 - bars, "          ");
        }
    }
    if (!g_target) return;
    // On a backing: what it acts on is under the cross.
    bgfx::dbgTextPrintf(g_cols / 2, g_rows / 2, 0x0F, "+");
    bgfx::dbgTextPrintf(cx(static_cast<uint16_t>(g_target->prompt.size() + 2)), row, 0x8F, " %s ",
                        g_target->prompt.c_str());
}

// What a passenger might read off the car's display, and what they weigh.
static void draw_ride(uint16_t row)
{
    const game::Ride ride = game::player_ride(g_registry, g_player);
    if (ride.train < 0) return;
    const game::TrainState s = g_trains.state(ride.train, g_trains.clock);
    const char* to = s.axial ? (s.heading > 0 ? "up the axis" : "down the axis")
                             : (s.heading * g_frame.spin > 0 ? "spinward" : "anti-spinward");
    static const char* const k_what[] = {"TRAIN", "LOCAL", "EXPRESS"};
    const char*  what   = k_what[static_cast<size_t>(s.service)];
    const double r      = g_cylinder_radius - s.alt;
    const double rim    = g_frame.omega * r + (s.axial ? 0.0 : g_frame.spin * s.v);
    const double weight = rim * rim / r / (g_frame.omega * g_frame.omega * g_cylinder_radius);
    if (s.stopped)
        bgfx::dbgTextPrintf(1, row, 0x0E, "%s %d  %s, %.2f g, leaves in %.0f s", what, ride.train, to, weight, std::ceil(s.left));
    else
        bgfx::dbgTextPrintf(1, row, 0x0E, "%s %d  %s at %3.0f km/h, %.2f g, next stop in %.0f s", what, ride.train, to,
                            3.6 * std::fabs(s.v), weight, std::ceil(s.left));
}

// Where the craft the player rides is in its day, and what they weigh in it.
static void draw_craft(uint16_t row)
{
    const int c = riding_craft();
    if (c < 0) return;
    const game::CraftPlace r = game::player_craft(g_registry, g_player);
    double left = 0;
    const game::CraftPhase ph = g_craft.phase(c, g_craft.clock, &left);
    const double at[3] = {r.x, r.y, r.z};
    const physics::Carrier k = g_craft.carrier(c, at, g_craft.clock);
    const double weight = std::sqrt(double{k.a[0]} * k.a[0] + double{k.a[1]} * k.a[1] + double{k.a[2]} * k.a[2]) / 9.81;
    const int pad = g_craft.pad(c);
    const bool gallery = g_craft.service(c) != game::CraftService::Pads;
    char what[96];
    switch (ph) {
    case game::CraftPhase::Bay:  snprintf(what, sizeof what, "in bay %d, leaves in %.0f s", g_craft.bay_of(c), std::ceil(left)); break;
    case game::CraftPhase::Drop: snprintf(what, sizeof what, "dropping out of the hangar"); break;
    case game::CraftPhase::Berth: snprintf(what, sizeof what, "at the gallery, leaves in %.0f s", std::ceil(left)); break;
    case game::CraftPhase::Out:
        if (pad < 0) snprintf(what, sizeof what, "flying to the Heat Works' gallery, %.0f s", std::ceil(left));
        else snprintf(what, sizeof what, "flying to pad %d, lands in %.0f s", pad, std::ceil(left));
        break;
    case game::CraftPhase::Pad:  snprintf(what, sizeof what, "on pad %d, leaves in %.0f s", pad, std::ceil(left)); break;
    case game::CraftPhase::Back: snprintf(what, sizeof what, "flying %s, %.0f s", !gallery ? "up to the hub" : pad < 0 ? "back to the hub" : "up to the gallery", std::ceil(left)); break;
    case game::CraftPhase::Axis: snprintf(what, sizeof what, "coming in along the axis, %.0f s", std::ceil(left)); break;
    case game::CraftPhase::Dock: snprintf(what, sizeof what, "docking in bay %d, %.0f s", g_craft.bay_of(c), std::ceil(left)); break;
    case game::CraftPhase::Arrive: snprintf(what, sizeof what, "the ferry, at the lounge in %.0f s", std::ceil(left)); break;
    case game::CraftPhase::Lounge: snprintf(what, sizeof what, "the ferry, leaves in %.0f s", std::ceil(left)); break;
    case game::CraftPhase::Depart: snprintf(what, sizeof what, "the ferry, outside in %.0f s", std::ceil(left)); break;
    case game::CraftPhase::Away: snprintf(what, sizeof what, "the ferry, comes in in %.0f s", std::ceil(left)); break;
    }
    bgfx::dbgTextPrintf(1, row, 0x0E, "CRAFT %d  %s, %.2f g", c, what, weight);
}

// What one who floats weighs there, at rest.
static void draw_afloat(uint16_t row)
{
    if (!game::player_floating(g_registry, g_player)) return;
    bgfx::dbgTextPrintf(1, row, 0x0E, "%.0f m from the axis, %.3f g", g_cylinder_radius - g_cam.alt,
                        (g_cylinder_radius - g_cam.alt) / g_cylinder_radius);
}

// -----------------------------------------------------------------------
// Scene teardown
// -----------------------------------------------------------------------

// As it was before the first world was loaded: renderers keep lists that a load adds to.
template <typename T> static void anew(T& x)
{
    std::destroy_at(&x);
    std::construct_at(&x);
}

static void free_scene()
{
    g_avatars.destroy();
    g_balls.destroy();
    g_figures.destroy();
    g_beacons.destroy();
    g_clouds.destroy();
    g_bridges.destroy();
    g_maglev.destroy();
    g_stations.destroy();
    g_props.destroy();
    g_diners.destroy();
    g_shops.destroy();
    g_eateries.destroy();
    g_fronts.destroy();
    g_cathedrals.destroy();
    g_riverwalk.destroy();
    g_marina.destroy();
    g_lobbies.destroy();
    g_cellar_models.destroy();
    g_lamps.destroy();
    g_street_signs.destroy();
    g_lamp_lights.destroy();
    g_water.destroy();
    g_markings.destroy();
    g_landmarks.destroy();
    g_features.destroy();
    g_train_models.destroy();
    g_hubs.destroy();
    g_sky.destroy();
    g_outside.destroy();
    g_pipes.destroy();
    g_hub_walk = {};
    g_craft_models.destroy();
    g_craft_lights.destroy();
    g_boat_lights.destroy();
    g_head_lights.destroy();
    g_craft = {};
    g_tablet.destroy();
    g_tint.shutdown();
    g_trees.destroy();
    g_world.destroy();
    g_scene_loaded = false;
}

// -----------------------------------------------------------------------
// From one cylinder to the other (docs/decisions/0053-crossing-to-the-other-cylinder.md)
// -----------------------------------------------------------------------

// Only one world fits: the one is unloaded, and then the other loaded, behind a card that says so. The ferry's riders go
// across so, in the lock with its hatch shut; and a saved game of the other cylinder is gone back to in the same way.
struct Crossing
{
    std::string    from, leaving, going;    // the folder to come back to if the other can't be loaded; what the two are called
    game::SaveGame ride;                    // the rider as they left
    bool           riding = false;
    enum class Stage { Leaving, Freed, Loading } stage = Stage::Leaving;
    int            frames = 0;              // the card has been up
    uint64_t       since  = 0;              // ns
};
static std::optional<Crossing> g_crossing;
static float                   g_cross_dark = 0.0f;
static constexpr double        k_cross_lead = 7.0;      // s aboard on the other side before the ferry sets out from the lock
static constexpr double        k_cross_card = 1.0;      // s that the unloading is on the screen at least

static void start_load()
{
    g_load_percent = 0;
    g_load         = Load::Running;
    g_loader       = std::thread([] { g_load = load_scene() ? Load::Done : Load::Failed; });
}

static void leave_world(std::string to, std::string going)
{
    Crossing c;
    c.from    = g_world_dir;
    c.leaving = g_title;
    c.going   = std::move(going);
    c.since   = SDL_GetTicksNS();
    g_world_dir     = std::move(to);
    g_cam_from_args = g_view_from_args = false;
    g_crossing      = std::move(c);
    g_load          = Load::Running;    // from here on the scene is nobody's
    g_load_percent  = 0;
    g_scene_loaded  = false;
}

// Goes back to a saved game of another cylinder, if that is there. Why not, or nothing: then it is under way.
static std::string cross_to(const game::SaveGame& s)
{
    const std::string dir = s.cylinder == g_cylinder && s.seed == g_seed ? g_world_dir : find_world(s.cylinder, s.seed);
    if (dir.empty()) return "That is in another cylinder, which isn't installed";
    leave_world(dir, s.cylinder == g_cylinder ? g_title : dir == g_twin_dir ? g_twin_title : "");
    g_home        = home_of(s);
    g_load_wanted = s;
    return {};
}

// The ferry with the player aboard, out of sight in the lock: the picture goes dark, and they are off.
static void update_crossing(double dt)
{
    const int f = g_craft.ferry();
    set_ferry_doors();
    double     left = 0;
    const bool off  = f >= 0 && !g_noclip && !g_twin_dir.empty() && g_net.status() == net::Client::Status::Idle && !g_talk.active()
                   && !g_craft.lounge_shut && riding_craft() == f && g_craft.phase(f, g_craft.clock, &left) == game::CraftPhase::Away && left > 5.0 * k_cross_lead
                   && g_craft.hatch(g_craft.clock) <= 0;
    g_cross_dark = std::clamp(g_cross_dark + static_cast<float>(off ? dt : -dt) / 1.2f, 0.0f, 1.0f);
    if (g_cross_dark < 1.0f) return;
    game::SaveGame ride = game_now();
    leave_world(g_twin_dir, g_twin_title);
    g_crossing->ride   = std::move(ride);
    g_crossing->riding = true;
}

// Each frame while one is under way: lets go of the one world, a frame or two after it was last drawn, and starts on the other.
static void step_crossing()
{
    Crossing& c = *g_crossing;
    ++c.frames;
    if (c.stage == Crossing::Stage::Leaving && c.frames > 2) {
        free_scene();
        for (render::BridgeRenderer* r : {&g_bridges, &g_maglev, &g_stations, &g_props, &g_shops, &g_eateries, &g_lobbies, &g_cellar_models, &g_fronts,
                                          &g_cathedrals, &g_riverwalk, &g_marina, &g_diners, &g_street_signs, &g_lamps, &g_landmarks, &g_features})
            anew(*r);
        anew(g_world), anew(g_trees), anew(g_water), anew(g_lamp_lights), anew(g_markings), anew(g_train_models), anew(g_clouds), anew(g_beacons);
        anew(g_figures), anew(g_figure_models), anew(g_craft_models), anew(g_craft_lights), anew(g_head_lights), anew(g_boat_lights), anew(g_hubs);
        anew(g_sky), anew(g_outside), anew(g_pipes), anew(g_tablet), anew(g_avatars), anew(g_balls), anew(g_tint);
        anew(g_collision), anew(g_life), anew(g_signs), anew(g_cellars), anew(g_ground_seats), anew(g_trains);
        g_figure_list.clear(), g_sign_list.clear(), g_beams.clear(), g_avatar_list.clear(), g_others.clear();
        g_target.reset();
        game::clear_thrown(g_registry);
        g_registry.clear();
        g_player = entt::null;
#ifdef __GLIBC__
        malloc_trim(0);     // it keeps over a gigabyte of what was let go of, in pieces, and each crossing would add some
#endif
        c.stage  = Crossing::Stage::Freed;
        c.frames = 0;
    } else if (c.stage == Crossing::Stage::Freed && c.frames > 2 && (SDL_GetTicksNS() - c.since) * 1e-9 > k_cross_card) {
        // What was destroyed is only free again some frames on.
        c.stage = Crossing::Stage::Loading;
        start_load();
    }
}

// The other world is there, or isn't: true if there is one to go on in.
static bool end_crossing()
{
    if (g_load == Load::Failed) {
        if (g_world_dir == g_crossing->from) return false;
        fprintf(stderr, "crossing: %s can't be loaded; back to %s\n", g_world_dir.c_str(), g_crossing->from.c_str());
        g_world_dir       = g_crossing->from;
        g_crossing->going = g_crossing->leaving;
        g_crossing->stage = Crossing::Stage::Leaving;       // what there is of it is let go of
        g_crossing->frames = 0;
        g_load            = Load::Running;
        g_load_wanted.reset();
    }
    return true;
}

// In the same seat, in the lock of the other hub, before its hatch opens; the clock is the two cylinders' one.
static void arrive_across()
{
    game::SaveGame s = std::move(g_crossing->ride);
    const int f = g_craft.ferry();
    if (f >= 0) {
        const double day = g_craft.cycle(f), in = g_craft.release(f) - k_cross_lead;
        s.clock = in + day * std::ceil((s.clock - in) / day);
    }
    s.body.craft.craft = f;
    s.cylinder = g_cylinder;
    s.seed     = g_seed;
    s.marked   = false;
    if (const std::string why = load_game(s); !why.empty()) fprintf(stderr, "crossing: %s\n", why.c_str());
    if (g_crossing->leaving == g_title) g_twin_dir.clear();     // back again: it isn't tried twice
    g_saved_clock = -1;
    printf("crossing: from %s to %s\n", g_crossing->leaving.c_str(), g_title.c_str());
}

// -----------------------------------------------------------------------
// --bench: what frames cost on the move
// -----------------------------------------------------------------------

// Flies a fixed route, each leg for as many seconds in real time, and says how long the frames took: the middle one, the
// hundredth worst and the worst, which a mean over a still view hides. A leg starts with a jump, whose frames
// (half a second) aren't counted.
struct BenchLeg
{
    const char* name;
    double      x, y, alt, vx, vy;      // map metres, m/s
    float       yaw, pitch;             // degrees
    float       lamps;                  // night (1) or day (0)
    bool        hub = false;            // where one starts, standing in the drum; yaw from the way one faces then
};
static constexpr BenchLeg k_bench_legs[] = {
    {"forest, 6 m up",        3000,    800,   6,  60,   0,  90,  2, 0},
    {"strip, on foot",        7096,   9000, 1.7,   0,   6,   0,  4, 0},
    {"strip at night, 40 m",  7110,  12000,  40,   0,  60,   0, -4, 1},
    {"old city, 30 m",        3000,  16000,  30,  80,  40,  60, -5, 0},
    {"high, 300 m",          15000,  14000, 300,   0, 250,   0, -8, 0},
    {"river, 1 m over it",    7392,  13330,  -2,  -8,   0, 200, -4, 0},
    {"river at night",        7392,  13330,   3,  -8,   0, 200, -8, 1},
    {"hub, as one starts",       0,      0,   0,   0,   0,   0,  0, 0, true},
    {"hub, looking away",        0,      0,   0,   0,   0, 180,  0, 0, true},
};
static constexpr double k_bench_secs = 6.0, k_bench_skip = 0.5;

static void report(const char* name, std::vector<std::array<double, 2>>& frames, std::array<double, core::Spans::count>& parts)
{
    if (frames.empty()) return;
    std::array<std::vector<double>, 2> v;
    for (const auto& f : frames)
        for (int k = 0; k < 2; ++k) v[k].push_back(f[k]);
    for (auto& list : v) std::sort(list.begin(), list.end());
    const auto at = [](const std::vector<double>& l, double q) { return l[std::min(l.size() - 1, static_cast<size_t>(q * l.size()))]; };
    printf("bench: %-22s %5zu frames  work %5.2f / %5.2f / %5.2f ms  gpu %5.2f / %5.2f / %5.2f ms (middle, 99%%, worst)\n      ",
           name, frames.size(), at(v[0], 0.5), at(v[0], 0.99), v[0].back(), at(v[1], 0.5), at(v[1], 0.99), v[1].back());
    for (size_t k = 0; k < parts.size(); ++k) printf(" %s %.2f", core::Spans::k_names[k], parts[k] / frames.size());
    printf("\n");
    fflush(stdout);
    frames.clear();
    parts.fill(0.0);
}

// Places the camera for the moment, and after the last leg returns false.
static bool bench_step(double dt)
{
    static double at = -1.0;
    static size_t leg = 0;
    static std::vector<std::array<double, 2>>      frames;
    static std::array<double, core::Spans::count>  parts{};
    constexpr size_t n = std::size(k_bench_legs);
    if (at >= k_bench_skip) {
        // What the last frame's work took this thread, and the GPU (a frame or two late, it doesn't matter).
        const bgfx::Stats* st = bgfx::getStats();
        double work = 0;
        for (size_t k = 0; k < parts.size(); ++k) work += g_spans.ms[k], parts[k] += g_spans.ms[k];
        frames.push_back({work, st->gpuTimerFreq ? 1000.0 * double(st->gpuTimeEnd - st->gpuTimeBegin) / double(st->gpuTimerFreq) : 0.0});
    }
    at = at < 0 ? 0.0 : at + dt;
    if (at > k_bench_secs) {
        report(k_bench_legs[leg].name, frames, parts);
        at = 0.0;
        if (++leg == n) return false;
    }
    const BenchLeg& l = k_bench_legs[leg];
    if (!g_noclip) set_noclip(true);
    g_cam.x     = world::wrap_x(l.x + l.vx * at);
    g_cam.y     = l.y + l.vy * at;
    g_cam.alt   = l.alt;
    g_cam_yaw   = bx::toRad(l.yaw);
    g_cam_pitch = bx::toRad(l.pitch);
    if (const auto start = l.hub ? g_hub_walk.spawn() : std::nullopt) {
        game::DrumPlace p = start->at;
        p.alt += 1.65;
        g_hub_walk.to_map(p, g_cam.x, g_cam.y, g_cam.alt);
        g_cam_yaw += static_cast<float>(start->yaw);
    }
    g_light.set(g_world.light, l.lamps > 0 ? render::LightMode::Night : render::LightMode::Day, 0.0f);
    return true;
}

// -----------------------------------------------------------------------
// Command line
// -----------------------------------------------------------------------

//   --shot <file.png>         render the world once, save a screenshot, exit
//   --pos <x> <y> <alt>       start position in map metres
//   --view <yaw> <pitch>      start orientation in degrees
//   --noclip                  start free-flying instead of walking
//   --mute                    no sound at all (--shot mixes it, but with no device)
//   --console <ruby>          open the console and run a line (repeatable)
//   --exec <ruby>             run a line without opening the console (repeatable)
//   --bench                   fly a fixed route and say what its frames cost, then exit
//   --server [--port <n>]     run headless as a multiplayer server; prints the invite code
//   --connect <host[:port]> <invite>   join a server once the world has loaded
//   --script <file.rb>        run a file of the console's Ruby once the world has loaded
//   --film <out.mkv>          record a video, in as long as it takes: --film-size 1920x1080, --film-fps 60,
//                             --film-secs 10, --film-blur 4 (pictures averaged into a frame); the script's
//                             Film.path { |t| ... } places the camera at every moment. Needs ffmpeg
//   --world <dir>             world data (manifest.json, prototypes, chunks)
//   --assets <dir>            art assets (models/buildings/: the LOD0 building models)
//   --shaders <dir>           compiled shaders (<dir>/<backend>/*.bin)
static bool parse_args(int argc, char* argv[])
{
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        if (!strcmp(a, "--shot") && i + 1 < argc) {
            g_shot_path = argv[++i];
        } else if (!strcmp(a, "--bench")) {
            g_bench = true;
        } else if (!strcmp(a, "--film") && i + 1 < argc) {
            g_film_path = argv[++i];
        } else if (!strcmp(a, "--film-size") && i + 1 < argc) {
            unsigned w = 0, h = 0;
            if (std::sscanf(argv[++i], "%ux%u", &w, &h) != 2 || w < 320 || h < 180 || w > 7680 || h > 4320) {
                fprintf(stderr, "--film-size: expected WIDTHxHEIGHT, got %s\n", argv[i]);
                return false;
            }
            g_width  = w;
            g_height = h;
            g_cols   = static_cast<uint16_t>(w / 8);
            g_rows   = static_cast<uint16_t>(h / 16);
        } else if (!strcmp(a, "--film-fps") && i + 1 < argc) {
            g_film_fps = std::clamp(atoi(argv[++i]), 1, 240);
        } else if (!strcmp(a, "--film-blur") && i + 1 < argc) {
            g_film_blur = std::clamp(atoi(argv[++i]), 1, 64);
        } else if (!strcmp(a, "--film-secs") && i + 1 < argc) {
            g_film_secs = std::max(0.1, atof(argv[++i]));
        } else if (!strcmp(a, "--script") && i + 1 < argc) {
            g_script_path = argv[++i];
        } else if (!strcmp(a, "--pos") && i + 3 < argc) {
            g_cam.x   = atof(argv[++i]);
            g_cam.y   = atof(argv[++i]);
            g_cam.alt = atof(argv[++i]);
            g_cam_from_args = true;
        } else if (!strcmp(a, "--view") && i + 2 < argc) {
            g_view_from_args = true;
            g_cam_yaw   = bx::toRad(static_cast<float>(atof(argv[++i])));
            g_cam_pitch = bx::clamp(bx::toRad(static_cast<float>(atof(argv[++i]))),
                                    -k_pitch_max, k_pitch_max);
        } else if (!strcmp(a, "--noclip")) {
            g_noclip = true;
        } else if (!strcmp(a, "--mute")) {
            g_mute_arg = true;
        } else if (!strcmp(a, "--console") && i + 1 < argc) {
            g_console_lines.push_back({argv[++i], true});
        } else if (!strcmp(a, "--exec") && i + 1 < argc) {
            g_console_lines.push_back({argv[++i], false});
        } else if (!strcmp(a, "--world") && i + 1 < argc) {
            g_world_dir = argv[++i];
        } else if (!strcmp(a, "--assets") && i + 1 < argc) {
            g_assets_dir = argv[++i];
        } else if (!strcmp(a, "--shaders") && i + 1 < argc) {
            g_shader_dir_arg = argv[++i];
        } else if (!strcmp(a, "--server")) {
            g_server_mode = true;
        } else if (!strcmp(a, "--port") && i + 1 < argc) {
            if (!net::parse_port(argv[++i], g_port)) {
                fprintf(stderr, "--port: not a port number: %s\n", argv[i]);
                return false;
            }
        } else if (!strcmp(a, "--connect") && i + 2 < argc) {
            if (!net::parse_endpoint(argv[++i], g_connect_host, g_connect_port)) {
                fprintf(stderr, "--connect: expected host or host:port, got %s\n", argv[i]);
                return false;
            }
            const auto code = net::parse_invite(argv[++i]);
            if (!code) {
                fprintf(stderr, "--connect: the invite code is %zu hex digits\n", 2 * net::k_invite_bytes);
                return false;
            }
            g_connect_invite = *code;
        } else {
            fprintf(stderr, "usage: %s [--shot file.png] [--pos x y alt] [--view yaw pitch] "
                            "[--noclip] [--mute] [--console ruby]... [--exec ruby]...\n"
                            "       [--connect host[:port] invite] [--world dir] [--assets dir] [--shaders dir]\n"
                            "       [--script file.rb] [--film out.mkv] [--film-size WxH] [--film-fps n] [--film-secs s] [--film-blur n]\n"
                            "       %s --server [--port n]\n",
                    argv[0], argv[0]);
            return false;
        }
    }
    return true;
}

// Data directories, in order: --world / --assets / --shaders; world/, assets/ and
// shaders/ beside the executable (a packaged game, see the dist target); the
// source and build trees the binary was compiled from (WORLD_DIR, ASSETS_DIR,
// SHADER_DIR), so running from build/ works.
static void resolve_data_dirs()
{
    std::error_code ec;
    // SDL returns UTF-8; a plain char* path would be read in the Windows ANSI code page.
    const char* sdl_base = SDL_GetBasePath();
    const std::filesystem::path base(reinterpret_cast<const char8_t*>(sdl_base ? sdl_base : ""));
    if (g_world_dir.empty()) {
        const auto beside = base / "world";
        g_world_dir = std::filesystem::is_regular_file(beside / "manifest.json", ec) ? beside.string() : WORLD_DIR;
    }
    if (g_assets_dir.empty()) {
        const auto beside = base / "assets";
        g_assets_dir = std::filesystem::is_directory(beside, ec) ? beside.string() : ASSETS_DIR;
    }
    if (!g_shader_dir_arg.empty()) {
        render::set_shader_dir(g_shader_dir_arg);
    } else if (const auto beside = base / "shaders"; std::filesystem::is_directory(beside, ec)) {
        render::set_shader_dir(beside.string());
    }
    printf("world:   %s\nassets:  %s\nshaders: %s\n", g_world_dir.c_str(), g_assets_dir.c_str(),
           render::shader_dir().c_str());
}

// -----------------------------------------------------------------------
// Entry point
// -----------------------------------------------------------------------

int main(int argc, char* argv[])
{
    if (!parse_args(argc, argv))
        return 1;
    if (g_server_mode)
        return net::run_dedicated_server(g_port);
    resolve_data_dirs();

    // ---------------------------------------------------------------
    // SDL3: window
    // ---------------------------------------------------------------
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    // A scripted run is the same whatever the player has set, and sets nothing.
    if (!g_shot_path && !g_film_path && !g_bench) {
        g_settings_path = core::Settings::default_path();
        g_settings.load(g_settings_path);
    }
    // The saves are beside the settings.
    if (const std::string path = core::Settings::default_path(); !path.empty()) g_saves.open((std::filesystem::path(path).parent_path() / "saves").string());
    const core::Settings settings_were = g_settings;
    g_input.bind(g_settings.bindings);
    SDL_Window* window = SDL_CreateWindow(
        "Eschaton",
        static_cast<int>(g_width), static_cast<int>(g_height),
        SDL_WINDOW_RESIZABLE
    );
    if (!window) {
        fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    // ---------------------------------------------------------------
    // bgfx: native handle + init
    // ---------------------------------------------------------------
    bgfx::Init init;
    init.type              = bgfx::RendererType::Count; // auto-select
    init.swapChain.width  = g_width;
    init.swapChain.height = g_height;
    init.reset             = (g_film_path || g_bench ? 0u : BGFX_RESET_VSYNC) | BGFX_RESET_MSAA_X4 | BGFX_RESET_MAXANISOTROPY;
    // 32-bit float depth for reversed-Z (see render_scene).
    init.swapChain.formatDepthStencil = bgfx::TextureFormat::D32F;
    init.callback          = &g_bgfx_callback;
    // Instance data comes from the transient vertex pool: the near ring of buildings
    // and every tree drawn each frame (up to ~200k of them, 32 bytes each). The pool
    // grows on demand; start it large enough not to.
    init.limits.minTransientVbSize = 32 << 20;

    SDL_PropertiesID props = SDL_GetWindowProperties(window);

#if defined(SDL_PLATFORM_LINUX)
    if (SDL_strcmp(SDL_GetCurrentVideoDriver(), "wayland") == 0) {
        // Must set the handle type explicitly; bgfx defaults to Xlib otherwise.
        init.platformData.type = bgfx::NativeWindowHandleType::Wayland;
        init.swapChain.ndt =
            SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr);
        init.swapChain.nwh =
            SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr);
    } else {
        init.swapChain.ndt =
            SDL_GetPointerProperty(props, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
        init.swapChain.nwh = reinterpret_cast<void*>(
            SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0));
    }
#elif defined(SDL_PLATFORM_WINDOWS)
    init.swapChain.nwh =
        SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
#elif defined(SDL_PLATFORM_MACOS)
    init.swapChain.nwh =
        SDL_GetPointerProperty(props, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
#endif

    if (!bgfx::init(init)) {
        fprintf(stderr, "bgfx::init failed\n");
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    // Enable the debug-text overlay (used for Title and Menu screens).
    bgfx::setDebug(BGFX_DEBUG_TEXT);

    bool running = true;
    g_sign_faces.create();
    g_crt.create(g_assets_dir + "/fonts/AdwaitaMono-Bold.ttf");   // without it, plain debug text

    if (g_console.create()) {
        g_debug_host = {&g_cam, &g_cam_yaw, &g_cam_pitch, k_pitch_max, &g_fly_speed,
                        g_cylinder_radius, g_map_h, &g_world, &running,
                        &g_registry, &g_player, &g_noclip, &g_collision, &g_frame, &g_clouds,
                        &g_net, &g_net_time, &g_trees, &g_light, &g_figures, &g_beacons, &g_trains, &g_train_models, &g_cam_written,
                        &g_telemetry, &g_tablet_up, &g_map_across, &g_map_north, &g_map_view, &g_fov};
        g_debug_host.held = &g_held_keys;
        g_debug_host.toolbox     = &g_toolbox;
        g_debug_host.switch_tool = switch_tool;
        g_debug_host.start_story = start_story;
        g_debug_host.use   = [] { if (!g_noclip && !talk_input(input::Action::Use)) interact(); };
        g_debug_host.talk  = &g_talk;
        g_debug_host.talk_choice = &g_talk_choice;
        g_debug_host.story = &g_story;
        g_debug_host.give_order = [] {
            g_notebook.load(g_assets_dir + "/story/notebook.pairs");
            give_first_order("order_1");
            return g_story.has("work_order_1");
        };
        g_debug_host.look_at       = look_at;
        g_debug_host.talk_to       = [](const std::string& name) { return g_story.has("arrived") && talk_to(name); };
        g_debug_host.save_game     = [](std::string& name) {
            if (name.empty()) name = g_saves.free_name(g_story.date());
            return save_game(name);
        };
        g_debug_host.load_game     = [](const std::string& name) {
            const game::Saves::Entry* e = g_saves.find(name);
            if (!e) return "no save called " + name;
            const game::SaveGame game = e->game;
            return load_game(game);
        };
        g_debug_host.saves         = &g_saves;
        g_debug_host.notebook      = &g_notebook;
        g_debug_host.notebook_page = &g_notebook_page;
        g_debug_host.cellars       = &g_cellars;
        g_debug_host.water = &g_water.enabled;
        g_debug_host.mirrors = &g_water.mirrors;
        debug::install_bindings(g_console, g_debug_host);
    }

    // Sound, from the title on (the music; the world's sounds once it has loaded). Without an output the
    // game runs silent. A --shot run mixes with no device (update_sound pulls the mix and drops it), so
    // that screenshots exercise the sounds too, unheard.
    if (!g_mute_arg && g_mixer.init(!g_shot_path && !g_film_path) && g_sound.open(g_mixer, g_assets_dir + "/audio")) {
        g_debug_host.sound = &g_sound;
        g_sound.settings   = {g_settings.volume, g_settings.music, g_settings.mute};
        g_debug_host.mixer = &g_mixer;
    }

    // ---------------------------------------------------------------
    // UI state
    // ---------------------------------------------------------------
    Screen   screen      = g_shot_path || g_film_path || g_bench ? Screen::Game : Screen::Title;
    uint64_t title_start = SDL_GetTicks();
    int      menu_sel    = 0;
    // What the menu offers: once playing, to go on; joining a server, only that.
    struct Item { const char* text; enum { Play, NewStory, Save, Load, Credits, Quit } does; };
    const auto menu_items = [&]() -> std::vector<Item> {
        const bool playing = g_scene_loaded || g_crossing || g_load_failed || g_story_wanted || g_load_wanted;
        std::vector<Item> items;
        if (!playing && g_connect_host.empty()) items.push_back({"NEW STORY", Item::NewStory});
        else items.push_back({playing ? "RESUME" : "PLAY", Item::Play});
        // A session's clock is the server's: it isn't saved, nor left for a saved game.
        if (g_connect_host.empty() && g_net.status() == net::Client::Status::Idle) {
            if (g_scene_loaded) items.push_back({"SAVE", Item::Save});
            if (!g_saves.list().empty() && (g_scene_loaded || !playing)) items.push_back({"LOAD", Item::Load});
        }
        if (!playing && g_connect_host.empty()) items.push_back({"EXPLORE", Item::Play});
        items.push_back({"CREDITS", Item::Credits});
        items.push_back({"QUIT", Item::Quit});
        return items;
    };
    // What the menu has to say beneath its items, or the list of saves beneath it, until the next key.
    std::string menu_note;
    // The name a save is being given; as it was suggested, the first letter typed takes its place.
    std::string save_name;
    bool        save_name_fresh = false;
    size_t      load_sel = 0;
    enum class Ask { Nothing, Load, Delete, Quit } asked = Ask::Nothing;    // pressed once, and the same again does it
    const auto unsaved = [] { return g_scene_loaded && !g_story.marks.empty() && g_trains.clock != g_saved_clock; };
    constexpr int k_name_long = 18, k_save_long = 32;       // letters
    // Typing into a name: the letters `fits` lets in, up to `most`, and Backspace.
    const auto type_name = [](const SDL_Event& ev, std::string& name, int most, const auto& fits) {
        const auto letters = [&] { return std::count_if(name.begin(), name.end(), [](char b) { return (b & 0xC0) != 0x80; }); };
        if (ev.type == SDL_EVENT_TEXT_INPUT)
            for (std::string_view in = ev.text.text; !in.empty();) {
                const std::string_view was = in;
                const char32_t         c   = render::CrtText::next(in);
                if (letters() < most && fits(c, letters() == 0) && (!g_crt.ready() || g_crt.glyph(c))) name += was.substr(0, was.size() - in.size());
            }
        if (ev.type == SDL_EVENT_KEY_DOWN && ev.key.scancode == SDL_SCANCODE_BACKSPACE && !name.empty()) {
            while ((name.back() & 0xC0) == 0x80 && name.size() > 1) name.pop_back();
            name.pop_back();
        }
    };
    // Enter and Escape, and a gamepad's.
    const auto is_done = [](const SDL_Event& ev) {
        return (ev.type == SDL_EVENT_KEY_DOWN && (ev.key.scancode == SDL_SCANCODE_RETURN || ev.key.scancode == SDL_SCANCODE_KP_ENTER) && !ev.key.repeat)
               || (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && ev.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH);
    };
    const auto is_back = [](const SDL_Event& ev) {
        return (ev.type == SDL_EVENT_KEY_DOWN && ev.key.scancode == SDL_SCANCODE_ESCAPE && !ev.key.repeat)
               || (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && ev.gbutton.button == SDL_GAMEPAD_BUTTON_EAST);
    };
    const auto step_of = [](const SDL_Event& ev) {
        if (ev.type == SDL_EVENT_KEY_DOWN) return ev.key.scancode == SDL_SCANCODE_UP ? -1 : ev.key.scancode == SDL_SCANCODE_DOWN ? 1 : 0;
        if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
            return ev.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP ? -1 : ev.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN ? 1 : 0;
        return 0;
    };
    // Text sizes in pixels (the font's full height; capitals are about 0.6 of it), at 720 lines.
    static constexpr float k_title_px = 210.0f;
    static constexpr float k_menu_px  = 46.0f;
    static constexpr float k_credit_px = 30.0f;

    // ---------------------------------------------------------------
    // Game loop
    // ---------------------------------------------------------------
    start_load();
    uint64_t last_ticks = SDL_GetTicksNS();
    int      shot_frame = 0;   // world frames rendered in --shot mode
    // --film: the moment being drawn, 0 at the first frame, and how many pictures were asked for.
    double         film_time  = -k_film_lead;
    uint32_t       film_asked = 0, film_heard = 0;
    const uint32_t film_total = static_cast<uint32_t>(std::lround(g_film_secs * g_film_fps)) * static_cast<uint32_t>(g_film_blur);
    while (running) {
        const uint64_t now_ticks = SDL_GetTicksNS();
        // A film's time goes by the picture, not by how long it takes to draw.
        const double   dt = g_film_path ? 1.0 / (g_film_fps * g_film_blur) : (now_ticks - last_ticks) * 1e-9;
        last_ticks = now_ticks;
        if (g_bench) {      // --bench: what the load costs the frames it goes on behind, and the first ones after it
            static double behind = 0, after = 0;
            static int    frames = 0;
            if (!g_scene_loaded) behind = std::max(behind, dt);
            else if (++frames <= 240) after = std::max(after, dt);
            if (frames == 240) printf("bench: the longest frame while loading %.0f ms, of the 240 after %.0f ms\n", 1000 * behind, 1000 * after), ++frames;
        }

        // -- Input --------------------------------------------------
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) {
                running = false;
            }
            // The console sees input first: its toggle works on every screen, and
            // while it is open nothing reaches the game.
            // Nor has it a world to work on before there is one.
            if (g_scene_loaded && g_console.handle_event(ev, window))
                continue;
            const bool scripted = g_shot_path || g_film_path || g_bench;
            if (screen == Screen::Title && (ev.type == SDL_EVENT_KEY_DOWN || ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)) {
                screen = Screen::Menu;      // anything skips the timed title card
                g_input.event(ev);
                continue;
            }
            if (screen == Screen::Credits) {
                if (ev.type == SDL_EVENT_KEY_DOWN || ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) screen = Screen::Menu;
                g_input.event(ev);
                continue;
            }
            if (screen == Screen::Name) {
                std::string& name = g_story.first_name;
                type_name(ev, name, k_name_long, [](char32_t c, bool first) {
                    return c >= 128 || std::isalpha(static_cast<int>(c)) || (!first && (c == ' ' || c == '-' || c == '\''));
                });
                const bool done = is_done(ev), back = is_back(ev);
                if (done) {
                    while (!name.empty() && name.back() == ' ') name.pop_back();
                    g_story_wanted = true;
                    menu_sel       = 0;
                    SDL_SetWindowRelativeMouseMode(window, true);
                }
                if (done || back) {
                    screen = done ? Screen::Game : Screen::Menu;
                    SDL_StopTextInput(window);
                }
                g_input.event(ev);
                continue;
            }
            if (screen == Screen::SaveName) {
                const std::string was = save_name;
                if (save_name_fresh && (ev.type == SDL_EVENT_TEXT_INPUT || (ev.type == SDL_EVENT_KEY_DOWN && ev.key.scancode == SDL_SCANCODE_BACKSPACE))) save_name.clear();
                type_name(ev, save_name, k_save_long, [](char32_t c, bool first) { return c >= 32 && (!first || c != ' '); });
                save_name_fresh = save_name_fresh && save_name == was;
                if (is_done(ev) || is_back(ev)) {
                    while (!save_name.empty() && save_name.back() == ' ') save_name.pop_back();
                    if (is_done(ev)) {
                        // Nothing typed is the date.
                        const std::string name = save_name.empty() ? g_saves.free_name(g_story.date()) : save_name;
                        const std::string why  = save_game(name);
                        menu_note = why.empty() ? "Saved as " + name : why;
                        menu_sel  = 0;
                    }
                    screen = Screen::Menu;
                    SDL_StopTextInput(window);
                }
                g_input.event(ev);
                continue;
            }
            if (screen == Screen::Load) {
                const size_t count = g_saves.list().size();
                const bool   again = asked != Ask::Nothing;
                const Ask    what  = asked;
                const bool   del   = (ev.type == SDL_EVENT_KEY_DOWN && ev.key.scancode == SDL_SCANCODE_DELETE && !ev.key.repeat)
                                 || (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && ev.gbutton.button == SDL_GAMEPAD_BUTTON_WEST);
                if (ev.type == SDL_EVENT_KEY_DOWN || ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) asked = Ask::Nothing, menu_note.clear();
                if (const int step = step_of(ev); step != 0 && count > 0) load_sel = (load_sel + (step > 0 ? 1 : count - 1)) % count;
                if (is_back(ev)) {
                    screen = Screen::Menu;
                } else if (del && load_sel < count) {
                    if (again && what == Ask::Delete) {
                        if (!g_saves.remove(load_sel)) menu_note = "It couldn't be deleted";
                        load_sel = std::min(load_sel, g_saves.list().empty() ? 0 : g_saves.list().size() - 1);
                        if (g_saves.list().empty()) screen = Screen::Menu, menu_sel = 0;
                    } else {
                        asked     = Ask::Delete;
                        menu_note = "The same again deletes it for good";
                    }
                } else if (is_done(ev) && load_sel < count) {
                    const game::SaveGame& game = g_saves.list()[load_sel].game;
                    if (unsaved() && !(again && what == Ask::Load)) {
                        asked     = Ask::Load;
                        menu_note = "What you haven't saved will be lost. The same again loads it";
                    } else if (!g_scene_loaded) {
                        g_load_wanted = game;       // once the world is there
                        screen        = Screen::Game;
                    } else {
                        menu_note = elsewhere(game) ? cross_to(game) : load_game(game);
                        if (menu_note.empty()) screen = Screen::Game;
                    }
                    if (screen == Screen::Game) {
                        menu_sel = 0;
                        SDL_SetWindowRelativeMouseMode(window, true);
                    }
                }
                g_input.event(ev);
                continue;
            }
            if (screen == Screen::Menu) {
                // The menu's own keys, whatever the actions' are.
                const int  step = step_of(ev);
                const bool take = is_done(ev);
                const Ask  was  = asked;
                if (ev.type == SDL_EVENT_KEY_DOWN || ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) asked = Ask::Nothing, menu_note.clear();
                const auto items = menu_items();
                const int  count = static_cast<int>(items.size());
                menu_sel         = (std::min(menu_sel, count - 1) + step + count) % count;
                const auto does  = items[static_cast<size_t>(menu_sel)].does;
                if (take && does == Item::NewStory) {
                    screen = Screen::Name;
                    SDL_StartTextInput(window);
                } else if (take && does == Item::Play) {
                    screen   = Screen::Game;
                    menu_sel = 0;
                    // Relative mode, not just a grab: a grab only confines
                    // the pointer, and once it pins against the window edge
                    // (always, on Wayland) the deltas stop and yaw stalls.
                    SDL_SetWindowRelativeMouseMode(window, true);
                } else if (take && does == Item::Save) {
                    menu_note = cannot_save();
                    if (menu_note.empty()) {
                        save_name       = g_saves.free_name(g_story.date());
                        save_name_fresh = true;
                        screen          = Screen::SaveName;
                        SDL_StartTextInput(window);
                    }
                } else if (take && does == Item::Load) {
                    load_sel = 0;
                    screen   = Screen::Load;
                } else if (take && does == Item::Credits) {
                    screen = Screen::Credits;
                } else if (take && unsaved() && was != Ask::Quit) {
                    asked     = Ask::Quit;
                    menu_note = "What you haven't saved will be lost. The same again quits";
                } else if (take) {
                    running = false;         // QUIT
                }
                g_input.event(ev);
                if (take) continue;
            }
            for (const input::Input::Press& press : g_input.event(ev)) {
                using input::Action;
                if (screen != Screen::Game || !g_scene_loaded) break;
                if (!press.down) {
                    if (press.action == Action::Throw && g_throw_held >= 0) {
                        // A click only lets go of a pouch, which stays about where it is while nothing has any weight.
                        const entt::entity held = game::held_thrown(g_registry);
                        const double       least = held != entt::null && static_cast<int>(g_registry.get<game::Thrown>(held).kind) >= game::k_thrown_to_hand ? 0.02 : 0.15;
                        throw_in_hand(static_cast<float>(least + (1.0 - least) * std::min(1.0, g_throw_held / k_throw_windup)));
                        g_throw_held = -1.0;
                    }
                    continue;
                }
                // Only the map's zoom goes on while a key repeats.
                if (press.repeat && press.action != Action::MapIn && press.action != Action::MapOut) continue;
                const bool walking = !g_noclip && g_player != entt::null;
                if (talk_input(press.action)) continue;
                if (g_lift.cellar >= 0 && press.action != Action::Menu) continue;
                if (notebook_input(press.action)) continue;
                switch (press.action) {
                    case Action::Menu:      // to the menu, without resetting game state
                        screen       = Screen::Menu;
                        menu_note.clear();
                        g_throw_held = -1.0;
                        SDL_SetWindowRelativeMouseMode(window, false);
                        break;
                    case Action::Noclip:    set_noclip(!g_noclip); break;
                    case Action::Jump:      if (walking) game::queue_jump(g_registry, g_player); break;
                    case Action::Telemetry: g_telemetry = !g_telemetry; break;
                    case Action::Tablet:    show_tablet(false); break;
                    case Action::Notebook:  show_tablet(true); break;
                    case Action::MapIn:     if (g_tablet_up) zoom_map(1.0); break;
                    case Action::MapOut:    if (g_tablet_up) zoom_map(-1.0); break;
                    case Action::MapNorth:  if (g_tablet_up) g_map_north = !g_map_north; break;
                    case Action::MapMark:   if (g_tablet_up) mark_map(); break;
                    case Action::Use:       if (!g_noclip) interact(); break;
                    case Action::Suit:      if (walking) use_suit(); break;
                    // Throwing: the button winds up, and lets go when it does.
                    case Action::Throw:     if (!scripted) g_throw_held = 0.0; break;
                    case Action::Pick1: case Action::Pick2: case Action::Pick3:
                    case Action::Pick4: case Action::Pick5: case Action::Pick6:
                    case Action::Pick7: case Action::Pick8: case Action::Pick9:
                        take_in_hand(static_cast<int>(press.action) - static_cast<int>(Action::Pick1));
                        break;
                    default: break;
                }
            }
            // The wheel zooms the tablet's map, and without the tablet goes through what one can hold, downward the way the
            // number keys run. A touchpad turns it by bits of a notch.
            if (ev.type == SDL_EVENT_MOUSE_WHEEL && screen == Screen::Game && g_scene_loaded && !g_shot_path && !g_film_path) {
                if (g_tablet_up) {
                    g_notebook_page ? g_notebook.select(ev.wheel.y > 0 ? -1 : 1, g_story) : zoom_map(ev.wheel.y);
                } else if (!g_talk.active() && g_lift.cellar < 0) {
                    g_wheel -= ev.wheel.y;
                    const int notches = static_cast<int>(g_wheel);
                    g_wheel -= notches;
                    if (notches != 0) take_in_hand(g_toolbox.next(g_story, g_in_hand, notches));
                }
            }
            // Mouselook: accumulate relative mouse motion while in-game.
            // --shot frames are scripted; a live mouse must not swing the camera.
            if (ev.type == SDL_EVENT_MOUSE_MOTION && screen == Screen::Game && g_scene_loaded && !scripted) {
                const float k = k_mouse_sens * g_settings.mouse;
                turn_head(ev.motion.xrel * k, -ev.motion.yrel * k);
            }
        }
        if (screen == Screen::Game && !g_console.is_open() && g_scene_loaded) {
            float right, up;
            g_input.look(right, up);
            const float k = k_stick_turn * g_settings.stick * static_cast<float>(std::min(dt, 0.1));
            if (right != 0 || up != 0) turn_head(right * k, up * k);
        }

        // Auto-advance title card after 3 seconds.
        if (screen == Screen::Title && SDL_GetTicks() - title_start >= 3000)
            screen = Screen::Menu;

        // The world is there, and wanted: from here on it is this thread's. Until PLAY the menu stays on black, and a
        // server isn't joined.
        if (g_crossing && g_crossing->stage != Crossing::Stage::Loading) step_crossing();
        if (screen == Screen::Game && !g_scene_loaded && !g_load_failed && g_load != Load::Running) {
            g_loader.join();
            g_load_failed = g_load == Load::Failed && !(g_crossing && end_crossing());
            if (!g_load_failed && g_load != Load::Running) {
                start_scene();
                g_scene_loaded = true;
                if (g_story_wanted && !start_story()) fprintf(stderr, "story: can't start in this world\n");
                if (g_crossing && g_crossing->riding) arrive_across();
                if (g_load_wanted && !g_crossing && elsewhere(*g_load_wanted)) {
                    const game::SaveGame wanted = *g_load_wanted;
                    menu_note = cross_to(wanted);
                    if (!menu_note.empty()) g_load_wanted.reset();
                } else if (g_load_wanted) {
                    // If it can't be, the menu says why, over the start of an ordinary game.
                    menu_note = load_game(*g_load_wanted);
                    g_load_wanted.reset();
                }
                if (g_scene_loaded) {
                    g_crossing.reset();
                    if (!menu_note.empty()) {
                        screen = Screen::Menu;
                        SDL_SetWindowRelativeMouseMode(window, false);
                    }
                }
            }
            g_startup_at = SDL_GetTicksNS();
            last_ticks   = SDL_GetTicksNS();
        }

        // -- Render -------------------------------------------------
        // Black behind the title, the menu and the loading card; the world sets its own clear.
        bgfx::setViewClear(k_view_world,
            BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH,
            0x000000ff,
            1.0f, 0);
        bgfx::setViewRect(k_view_world, 0, 0,
            static_cast<uint16_t>(g_width),
            static_cast<uint16_t>(g_height));
        bgfx::touch(k_view_world);
        bgfx::dbgTextClear();
        float menu_dim = 0.0f;   // how far the pause screen darkens the world behind it

        switch (screen) {

            case Screen::Title:
                if (g_crt.ready())
                    g_crt.print("ESCHATON", 0.5f * g_width, 0.5f * g_height, k_title_px);
                else
                    bgfx::dbgTextPrintf(cx(8), g_rows / 2, 0x0F, "ESCHATON");
                break;

            case Screen::Menu: {
                // Paused from the game, the menu lies over the player's view, held where it was and
                // darkened by half; before the game starts, over black.
                if (g_scene_loaded) {
                    render_scene();
                    menu_dim = 0.5f;
                }
                const auto items = menu_items();
                const int  count = static_cast<int>(items.size());
                for (int i = 0; i < count; ++i) {
                    const char* text = items[static_cast<size_t>(i)].text;
                    const bool  sel  = i == menu_sel;
                    if (g_crt.ready()) {
                        const std::string item = sel ? std::string("> ") + text + " <" : text;
                        g_crt.print(item, 0.5f * g_width, 0.5f * g_height + (i - 0.5f * (count - 1)) * 1.8f * k_menu_px, k_menu_px,
                                    sel ? 1.0f : 0.5f);
                    } else {
                        bgfx::dbgTextPrintf(cx(static_cast<uint16_t>(strlen(text))), g_rows / 2 - 1 + i * 2,
                                            sel ? 0x0F : 0x07, "%s", text);
                    }
                }
                if (!menu_note.empty()) {
                    if (g_crt.ready())
                        g_crt.print(menu_note, 0.5f * g_width, 0.5f * g_height + (0.5f * (count - 1) + 1.3f) * 1.8f * k_menu_px, k_credit_px, 0.7f);
                    else
                        bgfx::dbgTextPrintf(cx(static_cast<uint16_t>(menu_note.size())), static_cast<uint16_t>(g_rows / 2 + 2 * count + 1), 0x07, "%s", menu_note.c_str());
                }
                break;
            }

            case Screen::SaveName: {
                if (g_scene_loaded) {
                    render_scene();
                    menu_dim = 0.6f;
                }
                const bool        on   = SDL_GetTicks() / 500 % 2 == 0;
                const std::string name = save_name + (on && !save_name_fresh ? "_" : " ");
                if (g_crt.ready()) {
                    g_crt.print("SAVE AS", 0.5f * g_width, 0.5f * g_height - 1.8f * k_menu_px, k_credit_px, 0.6f);
                    g_crt.print(name, 0.5f * g_width, 0.5f * g_height, k_menu_px);
                    g_crt.print("Type a name, or ENTER to keep this one", 0.5f * g_width, 0.5f * g_height + 1.8f * k_menu_px, k_credit_px, 0.6f);
                } else {
                    bgfx::dbgTextPrintf(cx(40), g_rows / 2, 0x0F, "SAVE AS: %s", name.c_str());
                }
                break;
            }

            case Screen::Load: {
                if (g_scene_loaded) {
                    render_scene();
                    menu_dim = 0.7f;
                }
                // As many as fit, the one picked among them, and what is known of it beneath.
                const auto&      list  = g_saves.list();
                constexpr size_t k_fit = 9;
                const size_t     top   = std::min(load_sel > k_fit / 2 ? load_sel - k_fit / 2 : 0, list.size() > k_fit ? list.size() - k_fit : 0);
                const float      line  = 1.5f * k_credit_px, room = std::min(860.0f, g_width - 60.0f), x = 0.5f * (g_width - room);
                const float      y0    = 0.5f * g_height - 0.5f * (k_fit - 1) * line;
                if (!g_crt.ready()) {
                    for (size_t k = top; k < std::min(list.size(), top + k_fit); ++k)
                        bgfx::dbgTextPrintf(4, static_cast<uint16_t>(4 + k - top), k == load_sel ? 0x0F : 0x07, "%s", list[k].game.name.c_str());
                    break;
                }
                g_crt.print("LOAD", 0.5f * g_width, y0 - 1.7f * line, k_menu_px, 0.6f);
                for (size_t k = top; k < std::min(list.size(), top + k_fit); ++k) {
                    const game::SaveGame& s     = list[k].game;
                    const float           y     = y0 + (k - top) * line, level = k == load_sel ? 1.0f : 0.5f;
                    char                  when[32] = "";
                    const std::time_t     t     = static_cast<std::time_t>(s.saved_at);
                    if (const std::tm* l = std::localtime(&t)) std::strftime(when, sizeof when, "%Y-%m-%d %H:%M", l);
                    if (k == load_sel) g_crt.print_from(">", x - 26.0f, y, k_credit_px);
                    g_crt.print_from(s.name, x, y, k_credit_px, level);
                    g_crt.print_from(when, x + room - g_crt.width(when, k_credit_px), y, k_credit_px, 0.8f * level);
                }
                const float foot = y0 + (k_fit + 0.3f) * line;
                if (load_sel < list.size()) {
                    const game::SaveGame& s   = list[load_sel].game;
                    std::string           who = s.story.marks.empty() && !s.opening ? "Exploring" : s.story.first_name.empty() ? "Byrne" : s.story.first_name + " Byrne";
                    g_crt.print(who + ", " + s.story.date() + ". " + s.where, 0.5f * g_width, foot, 0.85f * k_credit_px, 0.8f);
                }
                g_crt.print(menu_note.empty() ? "ENTER loads    DEL deletes    ESC back" : menu_note, 0.5f * g_width, foot + 1.1f * line, 0.85f * k_credit_px, menu_note.empty() ? 0.5f : 1.0f);
                break;
            }

            case Screen::Name: {
                // The cursor blinks where the name goes on; the rest of it is settled.
                const bool        on   = SDL_GetTicks() / 500 % 2 == 0;
                const std::string name = g_story.first_name + (on ? "_" : " ") + " Byrne";
                if (g_crt.ready()) {
                    g_crt.print("YOUR FIRST NAME", 0.5f * g_width, 0.5f * g_height - 1.8f * k_menu_px, k_credit_px, 0.6f);
                    g_crt.print(name, 0.5f * g_width, 0.5f * g_height, k_menu_px);
                    g_crt.print("ENTER when it is right", 0.5f * g_width, 0.5f * g_height + 1.8f * k_menu_px, k_credit_px, 0.6f);
                } else {
                    bgfx::dbgTextPrintf(cx(40), g_rows / 2, 0x0F, "YOUR FIRST NAME: %s", name.c_str());
                }
                break;
            }

            case Screen::Credits: {
                if (g_scene_loaded) {
                    render_scene();
                    menu_dim = 0.7f;
                }
                // The music's licence asks for these words on such a screen (assets/audio/README.md).
                static const char* k_credits[] = {
                    "ESCHATON", "", "Music by Eric Matyas", "www.soundimage.org", "",
                    "Sounds by Kenney, Maximilian Feix, Team Forbidden and others, CC0", "Ground and wall textures from Poly Haven, CC0",
                    "Moon, Milky Way and stars from NASA and ESA data", "",
                    "bgfx   SDL3   EnTT   miniaudio   mruby   cgltf   ENet"};
                const int n = static_cast<int>(std::size(k_credits));
                for (int i = 0; i < n; ++i) {
                    if (g_crt.ready())
                        g_crt.print(k_credits[i], 0.5f * g_width, 0.5f * g_height + (i - 0.5f * (n - 1)) * 1.5f * k_credit_px, k_credit_px,
                                    i == 0 || i == 2 || i == 3 ? 1.0f : 0.7f);
                    else
                        bgfx::dbgTextPrintf(cx(static_cast<uint16_t>(strlen(k_credits[i]))), static_cast<uint16_t>(g_rows / 2 - n / 2 + i), 0x0F, "%s", k_credits[i]);
                }
                break;
            }

            case Screen::Game:
                if (!g_scene_loaded && !g_load_failed) {
                    char txt[32];
                    const bool leaving = g_crossing && g_crossing->stage != Crossing::Stage::Loading;
                    const int  percent = g_load_percent.load();
                    if (leaving) std::snprintf(txt, sizeof txt, "UNLOADING");
                    else std::snprintf(txt, sizeof txt, g_crossing ? "LOADING %3d%%" : "LOADING WORLD %3d%%", percent);
                    if (g_crt.ready() && g_crossing) {
                        // Which of the two, and how far it is: a row of marks that empties, and fills again.
                        const std::string name = leaving ? g_crossing->leaving : g_crossing->going.empty() ? "" : g_crossing->going;
                        constexpr int     k_marks = 24;
                        const double      up   = (SDL_GetTicksNS() - g_crossing->since) * 1e-9 / k_cross_card;
                        const int         full = leaving ? std::max(0, static_cast<int>(k_marks * (1.0 - up))) : k_marks * percent / 100;
                        g_crt.print(name, 0.5f * g_width, 0.5f * g_height - 0.6f * k_menu_px, 1.6f * k_menu_px);
                        g_crt.print(txt, 0.5f * g_width, 0.5f * g_height + 1.1f * k_menu_px, k_credit_px, 0.7f);
                        g_crt.print("[" + std::string(static_cast<size_t>(full), '=') + std::string(static_cast<size_t>(k_marks - full), ' ') + "]", 0.5f * g_width,
                                    0.5f * g_height + 2.0f * k_menu_px, k_credit_px, 0.5f);
                    } else if (g_crt.ready())
                        g_crt.print(txt, 0.5f * g_width, 0.5f * g_height, k_menu_px);
                    else
                        bgfx::dbgTextPrintf(cx(static_cast<uint16_t>(strlen(txt))), g_rows / 2, 0x0F, "%s", txt);
                } else if (g_load_failed) {
                    const char* txt = "WORLD FAILED TO LOAD (see console)";
                    bgfx::dbgTextPrintf(cx(static_cast<uint16_t>(strlen(txt))), g_rows / 2, 0x0C, txt);
                    if (g_shot_path || g_film_path || g_bench) running = false;     // nobody is there to read it
                }

                if (g_scene_loaded) {
                    // Startup lines run after the load, so commands see the manifest's
                    // map bounds; when joining a server, also after the other players
                    // have shown up (or 5 s), so commands and --shot frames see them.
                    if (!g_startup_done) {
                        const bool joining = g_net.status() == net::Client::Status::Connecting
                                          || g_net.status() == net::Client::Status::Handshake
                                          || (g_net.in_session() && g_net.snapshots() < 10);
                        if (!joining || SDL_GetTicksNS() - g_startup_at > 5'000'000'000ull) {
                            for (const StartupLine& line : g_console_lines)
                                g_console.run_line(line.code, window, line.show);
                            if (g_script_path && !g_console.run_file(g_script_path)) running = false;
                            g_startup_done = true;
                        }
                    }
                    if (g_film_path && g_startup_done && !g_console.call("Film", "__frame", film_time)) running = false;
                    if (g_bench && g_startup_done && !bench_step(dt)) running = false;
                    g_spans.on = g_bench;
                    g_spans.begin();
                    g_clouds.update(dt);
                    g_beacons.update(dt);
                    // Before the player, who may be aboard one.
                    if (update_crossing(dt); !g_scene_loaded) break;     // off across: this frame is black
                    g_trains.advance(story_holds_clock() ? 0.0 : dt, g_net.server_time(SDL_GetTicksNS() * 1e-9));
                    // The day runs on the trains' clock, the server's in a session.
                    g_light.update(dt, g_world.light, g_trains.clock);
                    g_hub_walk.clock = g_trains.clock;    // the drums turn by it
                    g_craft.clock    = g_trains.clock;    // and the craft fly
                    g_tablet_raise = bx::clamp(g_tablet_raise + (g_tablet_up ? 1.0f : -1.0f) * float(dt) / k_tablet_time, 0.0f, 1.0f);
                    if (g_shot_path) g_tablet_raise = g_tablet_up ? 1.0f : 0.0f;
                    // The zoom follows what is asked for by the same factor each moment, so it is even at any height.
                    g_map_across_now *= std::pow(g_map_across / g_map_across_now, g_shot_path ? 1.0 : 1.0 - std::exp(-12.0 * dt));
                    // The player keeps simulating (and falling) while the console is
                    // open; it just doesn't hear the keyboard.
                    const bool take_input = !g_shot_path && !g_film_path && !g_bench && !g_console.is_open();
                    update_story(dt);
                    update_lift(dt);
                    g_notebook_near = bx::clamp(g_notebook_near + (g_notebook_page && g_tablet_up ? 1.0f : -1.0f) * float(dt) / 0.3f, 0.0f, 1.0f);
                    if (g_shot_path) g_notebook_near = g_notebook_page ? 1.0f : 0.0f;
                    g_note_time += dt;
                    if (take_input && g_talk.answers().empty() && !g_notebook_page) move_map(dt);
                    if (g_noclip) {
                        if (take_input) update_camera(dt);
                    } else {
                        update_player(dt, take_input && !g_talk.active() && g_lift.cellar < 0);
                    }
                    update_net(true);
                    update_thrown(dt);
                    g_spans.lap(core::Spans::Moving);
                    update_water(dt);
                    g_spans.lap(core::Spans::Water);
                    find_target();
                    g_spans.lap(core::Spans::Moving);
                    render_scene();
                    g_hurt_time += dt;
                    g_tint.submit(k_view_hurt, 0.6f, 0.0f, 0.02f,
                                  game::hurt_pulse(static_cast<game::Hurt>(g_hurt_level), g_hurt_time,
                                                   g_registry.get<ecs::Injury>(g_player).speed),
                                  static_cast<uint16_t>(g_width), static_cast<uint16_t>(g_height));

                    if (g_player != entt::null) {
                        const auto& inj = g_registry.get<ecs::Injury>(g_player);
                        if (inj.down >= 0) menu_dim = std::clamp(static_cast<float>((inj.down - 1.0) / 2.0), 0.0f, 1.0f);
                        if (inj.health < 99.5f && !g_noclip) {
                            const int bars = static_cast<int>(std::ceil(inj.health / 10.0f));
                            bgfx::dbgTextPrintf(2, g_rows - 3, inj.health > 50 ? 0x8F : inj.health > 25 ? 0x8E : 0x8C, " HEALTH [%.*s%.*s] ",
                                                bars, "==========", 10 - bars, "          ");
                        }
                        const game::PlayerView pv = game::player_view(g_registry, g_player, g_cylinder_radius);
                        if (pv.breath < 0.995f && !g_noclip) {
                            const int bars = static_cast<int>(std::ceil(pv.breath * 10.0f));
                            bgfx::dbgTextPrintf(2, g_rows - 4, pv.breath > 0.35f ? 0x8B : pv.breath > 0 ? 0x8E : 0x8C, " BREATH [%.*s%.*s] ",
                                                bars, "oooooooooo", 10 - bars, "          ");
                        }
                    }
                    draw_prompt();
                    draw_talk();
                    draw_task();
                    draw_tool_notice();
                    menu_dim = std::max({menu_dim, g_story_dark, g_lift_dark, g_cross_dark});
                    if (g_telemetry) {
                        const bgfx::Stats* st = bgfx::getStats();
                        const double cpu_ms = st->cpuTimerFreq
                            ? 1000.0 * double(st->cpuTimeFrame) / double(st->cpuTimerFreq) : 0.0;
                        const double gpu_ms = st->gpuTimerFreq
                            ? 1000.0 * double(st->gpuTimeEnd - st->gpuTimeBegin) / double(st->gpuTimerFreq) : 0.0;
                        bgfx::dbgTextPrintf(1, 1, 0x0F,
                            "x %7.1f  y %7.1f  alt %6.1f m   yaw %4.0f  pitch %3.0f   "
                            "frame %5.2f ms  gpu %5.2f ms  %u draws",
                            g_cam.x, g_cam.y, g_cam.alt, bx::toDeg(g_cam_yaw), bx::toDeg(g_cam_pitch),
                            cpu_ms, gpu_ms, st->numDraw);
                        if (g_trees.ready() && g_trees.enabled) {
                            const render::TreeStats& ts = g_trees.stats();
                            bgfx::dbgTextPrintf(1, 4, 0x07, "trees %u / %u / %u / %u  %.2fM tris%s",
                                                ts.drawn[0], ts.drawn[1], ts.drawn[2], ts.drawn[3], ts.triangles / 1e6,
                                                ts.dropped ? "  (some dropped: transient pool full)" : "");
                        }
                        if (g_net.status() != net::Client::Status::Idle)
                            bgfx::dbgTextPrintf(1, 3, g_net.in_session() ? 0x0B : 0x0C, "NET  %s",
                                                g_net.describe().c_str());
                        if (g_noclip) {
                            bgfx::dbgTextPrintf(1, 2, 0x07, "NOCLIP  WASD fly, Space/C up/down, Shift fast, F walk, F3 hide, Esc menu");
                        } else {
                            const game::PlayerView pv = game::player_view(g_registry, g_player, g_cylinder_radius);
                            if (pv.suit) {
                                const float fwd = std::hypot(pv.v[0], pv.v[1]), sink = -pv.v[2];
                                bgfx::dbgTextPrintf(1, 2, 0x0E, "SUIT %5.1f m/s  forward %5.1f  sink %5.1f  glide %4.1f  "
                                                    "aoa %5.1f  bank %4.0f  W dive, S pull up, A/D bank, Space parachute, Q off",
                                                    std::hypot(fwd, sink), fwd, sink, sink > 0.5f ? fwd / sink : 99.0f,
                                                    bx::toDeg(pv.alpha), bx::toDeg(pv.bank));
                            } else if (pv.swimming) {
                                bgfx::dbgTextPrintf(1, 2, 0x0B, "SWIM %4.1f m/s  WASD swim the way you look, Space up, C or Down dive, Shift faster, "
                                                    "1-6 and left button throw, Tab tablet, F noclip, F3 hide, Esc menu",
                                                    std::hypot(pv.v[0], pv.v[1], pv.v[2]));
                            } else if (pv.floating) {
                                bgfx::dbgTextPrintf(1, 2, 0x07, "FLOAT %4.1f m/s  mouse turns, hold R to roll, E or Space push off what is in reach, "
                                                    "WASD paddle, 1-6 and left button throw, Tab tablet, F noclip, F3 hide, Esc menu",
                                                    std::hypot(pv.v[0], pv.v[1], pv.v[2]));
                            } else {
                                bgfx::dbgTextPrintf(1, 2, 0x07, "WALK %s %4.1f m/s  WASD move, Space jump, Shift sprint, "
                                                    "E use, 1-9 or wheel what to hold, left button throw, Q suit (in the air), Tab tablet (wheel zooms, N north up), F noclip, F3 hide, Esc menu",
                                                    pv.grounded ? "grounded" : "airborne ",
                                                    std::hypot(pv.v[0], pv.v[1]));
                            }
                            if (g_hurt_seen > 0) {
                                const auto& inj = g_registry.get<ecs::Injury>(g_player);
                                bgfx::dbgTextPrintf(1, 8, 0x0F, "last hurt: %s, %.1f m/s, %.0f s ago",
                                                    game::hurt_name(static_cast<game::Hurt>(inj.level)), inj.speed,
                                                    inj.since);
                            }
                            draw_ride(5);
                            draw_craft(5);
                            draw_afloat(5);
                        }
                    }

                    // --film: once the shade maps have settled, the lead-in, then every picture.
                    if (g_film_path && g_startup_done && (film_time > -k_film_lead || g_trees.shadow_settled())) {
                        if (film_time >= -1e-9 && film_asked < film_total) {
                            if (!g_film.is_open() && !g_film.open(g_film_path, g_width, g_height, g_film_fps, g_film_blur))
                                running = false;
                            bgfx::requestScreenShot(bgfx::FrameBufferHandle BGFX_INVALID_HANDLE, "film");
                            if (++film_asked % static_cast<uint32_t>(g_film_fps * g_film_blur) == 0)
                                fprintf(stderr, "film: %u s\n", film_asked / static_cast<uint32_t>(g_film_fps * g_film_blur));
                        }
                        film_time += dt;
                        if (film_asked >= film_total
                            && (g_bgfx_callback.film_pictures >= film_total || film_time > g_film_secs + 1.0))
                            running = false;
                    }

                    // --shot: let a few frames settle, capture, wait for the
                    // render thread to hand the image back, then exit.
                    if (g_shot_path && g_startup_done && g_shade_settled) {
                        ++shot_frame;
                        // ESCHATON_SHOT_FRAMES=n: draw n frames before the capture and print their mean
                        // cost (from the frame after the shadows settle), a benchmark of the view.
                        static const int  settle = [] {
                            const char* e = std::getenv("ESCHATON_SHOT_FRAMES");
                            return e ? std::max(4, std::atoi(e)) : 4;
                        }();
                        static double cpu_sum = 0, gpu_sum = 0;
                        if (settle > 4 && shot_frame > 2 && shot_frame < settle) {
                            const bgfx::Stats* st = bgfx::getStats();
                            cpu_sum += st->cpuTimerFreq ? 1000.0 * double(st->cpuTimeFrame) / double(st->cpuTimerFreq) : 0.0;
                            gpu_sum += st->gpuTimerFreq
                                ? 1000.0 * double(st->gpuTimeEnd - st->gpuTimeBegin) / double(st->gpuTimerFreq) : 0.0;
                            if (shot_frame == settle - 1)
                                printf("frames: %d, cpu %.2f ms, gpu %.2f ms a frame\n", settle - 3,
                                       cpu_sum / (settle - 3), gpu_sum / (settle - 3));
                        }
                        if (shot_frame == settle) {
                            bgfx::requestScreenShot(bgfx::FrameBufferHandle BGFX_INVALID_HANDLE, g_shot_path);
                            // Time runs while the shadows settle: what the clock reads in the picture.
                            printf("screenshot at clock %.2f s\n", g_trains.clock);
                        }
                        if (g_bgfx_callback.shot_done || shot_frame > settle + 56)
                            running = false;
                    }
                }
                break;
        }

        g_crt.submit(k_view_ui, static_cast<uint16_t>(g_width), static_cast<uint16_t>(g_height), menu_dim);
        update_sound(dt, screen == Screen::Game && g_scene_loaded);
        if (g_film_path && g_mixer.ready() && g_startup_done) {
            // As much of the mix as this picture lasts, whole samples: none is lost to rounding.
            static std::vector<float> mix;
            static uint64_t           pulled = 0, step = 0;
            const uint64_t upto = ++step * g_mixer.sample_rate() / static_cast<uint64_t>(g_film_fps * g_film_blur);
            mix.resize(2 * (upto - pulled));
            pulled = upto;
            const size_t got = g_mixer.read(mix.data(), mix.size() / 2);
            if (g_film.is_open() && film_heard < film_asked) {
                g_film.sound(mix.data(), got);
                ++film_heard;
            }
        }

        // Drawn after the scene, so the console backdrop covers it.
        g_console.draw(k_view_console, static_cast<uint16_t>(g_width), static_cast<uint16_t>(g_height), g_cols, g_rows);

        bgfx::frame();
        // bgfx::frame() waits for the screen with the lock held that the loader needs for every buffer it makes: left to
        // run, the load would get one in a refresh and take twice as long. So the wait is out here, until the picture is
        // up. The menu and the loading card do with 30 pictures a second.
        if (g_load == Load::Running) SDL_Delay(30);
    }

    // ---------------------------------------------------------------
    // Shutdown
    // ---------------------------------------------------------------
    if (g_loader.joinable()) g_loader.join();       // left while it was loading: it is let finish
    const uint32_t sample_rate = g_mixer.ready() ? g_mixer.sample_rate() : 48000;
    if (g_debug_host.sound) {
        g_settings.volume = g_sound.settings.master;
        g_settings.music  = g_sound.settings.music;
        g_settings.mute   = g_sound.settings.mute;
    }
    // The first run writes the file too, with every binding in it, to edit.
    if (!g_settings_path.empty() && g_settings != settings_were) g_settings.save(g_settings_path);
    g_input.close();
    g_net.disconnect();
    g_sound.close();
    g_mixer.shutdown();
    free_scene();
    g_console.destroy();
    g_sign_faces.destroy();
    g_crt.destroy();
    bgfx::shutdown();
    // After bgfx, whose thread hands over the last pictures.
    const bool filmed = !g_film_path || g_film.close(sample_rate);
    SDL_DestroyWindow(window);
    SDL_Quit();
    if (g_bench && g_bgfx_callback.asserts) {
        fprintf(stderr, "bench: %u bgfx asserts\n", g_bgfx_callback.asserts.load());
        return 1;
    }
    return filmed && !g_load_failed ? 0 : 1;
}
