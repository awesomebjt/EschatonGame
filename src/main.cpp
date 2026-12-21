#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <bgfx/bgfx.h>
#include <bimg/bimg.h>
#include <bx/file.h>
#include <bx/math.h>
#include <SDL3/SDL.h>
#include <entt/entt.hpp>

#include "debug/bindings.h"
#include "debug/console.h"
#include "ecs/components/physics.h"
#include "game/player.h"
#include "game/trains.h"
#include "net/client.h"
#include "net/dedicated.h"
#include "physics/collision_world.h"
#include "physics/rotating_frame.h"
#include "render/avatar_renderer.h"
#include "render/cloud_renderer.h"
#include "render/light_modes.h"
#include "render/monument_lights.h"
#include "render/shader.h"
#include "render/bridge_renderer.h"
#include "render/train_renderer.h"
#include "render/tree_renderer.h"
#include "render/world_renderer.h"
#include "world/bridge_models.h"
#include "world/building_models.h"
#include "world/facades.h"
#include "world/hull.h"
#include "world/train_models.h"
#include "world/train_shape.h"
#include "world/tree_models.h"
#include "world/world_loader.h"
#include "world/wrap.h"

static constexpr uint32_t k_width  = 1280;
static constexpr uint32_t k_height =  720;

// bgfx's embedded debug font is 8 px wide × 16 px tall.
static constexpr uint16_t k_cols = k_width  / 8;   // 160
static constexpr uint16_t k_rows = k_height / 16;  // 45

// Return the column that left-aligns a string of `len` chars at the centre.
static uint16_t cx(uint16_t len) { return (k_cols - len) / 2; }

enum class Screen { Title, Menu, Game };

// Scene state — created once on first Game entry, destroyed on shutdown.
static render::WorldRenderer g_world;
static render::CloudRenderer g_clouds;
static render::LightControl  g_light;    // the column's mode and fades; drives g_world.light
static render::MonumentLights g_beacons; // the monuments' lights at night
static render::TreeRenderer  g_trees;
static render::BridgeRenderer g_bridges;   // their stonework; the roadways are terrain
static render::BridgeRenderer g_maglev;    // the lines' guideway and pillars
static render::TrainRenderer g_train_models;
// Views render in id order. The clouds have a view of their own after the world's
// because bgfx sorts a view's blended draws by program, not by submission, and they
// must cover the monuments' lights (blended too, in the world's view).
static constexpr bgfx::ViewId k_view_world       = 0;
static constexpr bgfx::ViewId k_view_clouds      = 1;   // same camera and target, no clear
static constexpr bgfx::ViewId k_view_tree_shadow = 2;   // the trees' shade window (render target)
static constexpr bgfx::ViewId k_view_console     = 3;
static constexpr bgfx::ViewId k_view_plate       = 4;   // the plan the river reflects (render target, drawn once)
static bool                  g_scene_loaded = false;
static bool                  g_load_failed  = false;
static int                   g_load_wait    = 0;   // frames the LOADING card has been up

// Camera position in map space. Walking, it sits at the player's eyes; in noclip
// it flies free. --pos sets it (the player then falls from there).
static render::CameraPos g_cam;
static bool              g_cam_from_args = false;

// The player: a capsule colliding with the static world in the rotating frame.
static entt::registry          g_registry;
static entt::entity            g_player = entt::null;
static physics::CollisionWorld g_collision;
static physics::RotatingFrame  g_frame;
static game::TrainSystem       g_trains;
static bool                    g_noclip = false;     // F toggles free-fly
static render::CameraPos       g_cam_written;        // camera as the player last set it

// Camera orientation controlled by mouselook, relative to the local "up" (toward
// the axis). Yaw 0 looks along the axis (+Y in map space); yaw wraps freely.
// Pitch tilts up/down, clamped to straight down / straight up.
static float g_cam_yaw              = 0.0f;
static float g_cam_pitch            = 0.0f;
static constexpr float k_mouse_sens = 0.002f;          // radians per pixel
static constexpr float k_pitch_max  = bx::kPiHalf;

static constexpr double k_start_altitude = 200.0;      // noclip fallback if no street is found
static double           g_fly_speed       = 40.0;      // m/s; Shift ×10, console-settable
static double           g_cylinder_radius = 0.0;       // from the manifest
static double           g_map_h           = 0.0;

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

// -----------------------------------------------------------------------
// bgfx callback: forwards traces and writes screenshots as PNG
// -----------------------------------------------------------------------

struct BgfxCallback final : public bgfx::CallbackI
{
    bool shot_done = false;

    void fatal(const char* file, uint16_t line, bgfx::Fatal::Enum code, const char* str) override
    {
        fprintf(stderr, "bgfx fatal %s:%u: %s\n", file, line, str);
        if (code != bgfx::Fatal::DebugCheck) abort();
    }
    void traceVargs(const char* /*file*/, uint16_t /*line*/, const char* format, va_list args) override
    {
        vfprintf(stderr, format, args);
    }
    void profilerBegin(const char*, uint32_t, const char*, uint16_t) override {}
    void profilerBeginLiteral(const char*, uint32_t, const char*, uint16_t) override {}
    void profilerEnd() override {}
    uint32_t cacheReadSize(uint64_t) override { return 0; }
    bool cacheRead(uint64_t, void*, uint32_t) override { return false; }
    void cacheWrite(uint64_t, const void*, uint32_t) override {}
    void screenShot(const char* path, uint32_t width, uint32_t height, uint32_t pitch,
                    bgfx::TextureFormat::Enum format, const void* data, uint32_t /*size*/,
                    bool yflip) override
    {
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
static bool load_scene()
{
    const uint64_t t0 = SDL_GetTicksNS();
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
    const uint64_t t1 = SDL_GetTicksNS();

    if (!g_world.create(*world)) {
        fprintf(stderr, "load_scene: failed to create world GPU resources\n");
        return false;
    }

    const world::Manifest& m = world->manifest;
    g_cylinder_radius = m.radius;
    g_map_h           = m.map_h;
    g_debug_host.radius = m.radius;
    g_debug_host.map_h  = m.map_h;

    const uint64_t t2 = SDL_GetTicksNS();
    if (!g_collision.build(*world)) {
        fprintf(stderr, "load_scene: failed to build collision\n");
        return false;
    }
    g_frame = physics::RotatingFrame::for_radius(m.radius);
    const uint64_t t3 = SDL_GetTicksNS();

    // Trees: drawn if their models are there (they collide either way). The renderer
    // takes the tree list, the largest part of the world in memory.
    if (!world->trees.empty()) {
        const size_t count = world->trees.instances.size();
        if (auto tm = world::load_tree_models(g_assets_dir + "/models/trees", world->trees.species)) {
            if (g_trees.create(m, std::move(world->trees), *tm))
                printf("trees: %zu in %zu species\n", count, tm->species.size());
        }
    }

    // Bridges: roadways and collision either way; the stone needs its models.
    if (m.bridges) {
        if (auto bm = world::load_bridge_models(g_assets_dir + "/models/bridges", m.bridges->types, "bridges")) {
            size_t count = 0;
            for (const auto& list : world->bridges) count += list.size();
            // The arches' crown is 1 m below the roadway (CROWN in tools/bridge_shapes.py).
            render::BridgeRenderer::shade_covers(m, world->bridges, *bm, 1.0f, g_trees.covers);
            if (g_bridges.create(m, std::move(world->bridges), *bm))
                printf("bridges: %zu modules of %zu types\n", count, bm->types.size());
        }
    }
    if (m.maglev) {
        if (auto mm = world::load_bridge_models(g_assets_dir + "/models/maglev", m.maglev->types, "maglev")) {
            size_t count = 0;
            for (const auto& list : world->maglev) count += list.size();
            // DECK_BOTTOM in tools/maglev_shapes.py.
            render::BridgeRenderer::shade_covers(m, world->maglev, *mm, 1.35f, g_trees.covers);
            if (g_maglev.create(m, std::move(world->maglev), *mm))
                printf("maglev: %zu modules of %zu types\n", count, mm->types.size());
        }
        const std::string dir = g_assets_dir + "/models/trains";
        if (auto shape = world::load_train_shape(dir); shape && g_trains.create(m, *shape)) {
            printf("trains: %zu of %.0f m\n", g_trains.count(), shape->length);
            auto tm = world::load_train_models(dir, *shape);
            if (!tm || !g_train_models.create(m, *shape, *tm))
                fprintf(stderr, "load_scene: no train models or shaders; trains run unseen\n");
        }
    }

    // Clouds are decoration: without them the world still runs.
    if (!g_clouds.create(m.radius, m.map_w, m.map_h))
        fprintf(stderr, "load_scene: cloud shaders missing; no clouds\n");
    if (!g_beacons.create(*world))
        fprintf(stderr, "load_scene: beacon shaders missing; no monument lights\n");
    const uint64_t t4 = SDL_GetTicksNS();
    const ecs::CapsuleCollider capsule;   // other players are drawn as the same capsule
    if (!g_avatars.create(m.radius, capsule.radius, capsule.height))
        fprintf(stderr, "load_scene: avatar shaders missing; other players are invisible\n");

    // Start on a street near the middle of the map, or wherever --pos says.
    double px = 0.5 * m.map_w, py = 0.5 * m.map_h, palt = 0;
    if (g_cam_from_args) {
        px   = g_cam.x;
        py   = g_cam.y;
        palt = g_cam.alt - game::k_eye_height;
    } else if (!game::find_spawn(g_collision, px, py, palt)) {
        fprintf(stderr, "load_scene: no street near the map centre; starting in noclip\n");
        g_noclip  = true;
        g_cam     = {px, py, k_start_altitude};
    }
    g_player = game::spawn_player(g_registry, m.radius, px, py, palt);
    if (!g_noclip) g_cam = g_cam_written = game::player_eye(g_registry, g_player, m.radius);

    const render::WorldStats& st = g_world.stats();
    printf("world: %zu chunks, %llu terrain tris in %u draws, %llu buildings in %u draws, "
           "%zu monuments; loaded in %.2f s, uploaded in %.2f s, collision in %.2f s\n"
           "clouds: %zu clouds, %zu puffs, generated in %.2f s\n",
           m.chunks.size(), static_cast<unsigned long long>(st.terrain_triangles), st.terrain_draws,
           static_cast<unsigned long long>(st.building_instances), st.building_draws,
           world->monument_count, (t1 - t0) * 1e-9, (t2 - t1) * 1e-9, (t3 - t2) * 1e-9,
           g_clouds.cloud_count(), g_clouds.puff_count(), (t4 - t3) * 1e-9);

    // Join after the load, not before: the load blocks for seconds, long enough
    // for the server to start counting a silent client as gone.
    if (!g_connect_host.empty()) {
        if (g_net.connect(g_connect_host, g_connect_port, g_connect_invite))
            printf("net: connecting to %s\n", g_net.endpoint().c_str());
        else
            fprintf(stderr, "net: cannot resolve %s\n", g_connect_host.c_str());
    }
    return true;
}

// -----------------------------------------------------------------------
// Camera
// -----------------------------------------------------------------------

// Render space is camera-relative with +Y toward the axis, +Z along the axis
// (map +Y) and +X around the circumference (map +X); see shaders/cylinder.sh.
static bx::Vec3 cam_forward()
{
    const float cp = bx::cos(g_cam_pitch);
    return {cp * bx::sin(g_cam_yaw), bx::sin(g_cam_pitch), cp * bx::cos(g_cam_yaw)};
}

// Free-fly movement. A render-space step converts back to map space at the
// camera's own radius: circumferential metres there are R / (R − alt) map metres.
static void update_camera(double dt)
{
    const bool* keys = SDL_GetKeyboardState(nullptr);
    const bx::Vec3 f = cam_forward();
    const bx::Vec3 right{bx::cos(g_cam_yaw), 0.0f, -bx::sin(g_cam_yaw)};

    float mx = 0, my = 0, mz = 0;
    auto add = [&](const bx::Vec3& v, float s) { mx += v.x * s; my += v.y * s; mz += v.z * s; };
    if (keys[SDL_SCANCODE_W]) add(f, 1.0f);
    if (keys[SDL_SCANCODE_S]) add(f, -1.0f);
    if (keys[SDL_SCANCODE_D]) add(right, 1.0f);
    if (keys[SDL_SCANCODE_A]) add(right, -1.0f);
    if (keys[SDL_SCANCODE_SPACE]) my += 1.0f;
    if (keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_C]) my -= 1.0f;

    const double len = std::sqrt(double(mx) * mx + double(my) * my + double(mz) * mz);
    if (len < 1e-6) return;
    const double speed = g_fly_speed * (keys[SDL_SCANCODE_LSHIFT] ? 10.0 : 1.0) * dt / len;

    const double R = g_cylinder_radius;
    g_cam.x   = world::wrap_x(g_cam.x + mx * speed * R / (R - g_cam.alt));
    g_cam.alt = bx::clamp(g_cam.alt + my * speed, 1.5, R - 100.0);
    g_cam.y   = bx::clamp(g_cam.y + mz * speed, -R, g_map_h + R);
    // Free-fly may go out over the mountains into the caps' bowls, not through them.
    world::clamp_to_hull(g_cam.y, g_cam.alt, R, g_map_h, 5.0);
}

// Walking: feed WASD to the player's controller and put the camera at its eyes.
static void update_player(double dt, bool take_input)
{
    // The console moves the camera (teleport, Camera.x = ...); carry the player along.
    if (g_cam.x != g_cam_written.x || g_cam.y != g_cam_written.y || g_cam.alt != g_cam_written.alt)
        game::place_player(g_registry, g_player, g_cylinder_radius, g_cam.x, g_cam.y,
                           g_cam.alt - game::k_eye_height, &g_trains);

    game::PlayerInput in;
    in.yaw = g_cam_yaw;
    if (take_input) {
        const bool* keys = SDL_GetKeyboardState(nullptr);
        in.forward = float(keys[SDL_SCANCODE_W]) - float(keys[SDL_SCANCODE_S]);
        in.right   = float(keys[SDL_SCANCODE_D]) - float(keys[SDL_SCANCODE_A]);
        in.sprint  = keys[SDL_SCANCODE_LSHIFT];
    }
    game::update_player(g_registry, g_player, in, g_collision, g_frame, g_map_h, dt, &g_trains);
    g_cam = g_cam_written = game::player_eye(g_registry, g_player, g_cylinder_radius);
}

static void set_noclip(bool on)
{
    if (g_noclip == on || g_player == entt::null) return;
    // Leaving noclip drops the player in where the camera is.
    if (!on)
        game::place_player(g_registry, g_player, g_cylinder_radius, g_cam.x, g_cam.y,
                           g_cam.alt - game::k_eye_height, &g_trains);
    g_noclip = on;
}

// -----------------------------------------------------------------------
// Scene rendering (called each Game frame)
// -----------------------------------------------------------------------

static void render_scene()
{
    // The eye is always the render-space origin; the world is built around it.
    // "Up" is the local direction toward the axis (+Y), so the floor stays down.
    float view[16];
    float proj[16];

    const bx::Vec3 eye{0.0f, 0.0f, 0.0f};
    const bx::Vec3 at = cam_forward();
    const float sp = bx::sin(g_cam_pitch);
    const float cp = bx::cos(g_cam_pitch);
    const float sy = bx::sin(g_cam_yaw);
    const float cy = bx::cos(g_cam_yaw);
    // Up is world +Y tilted by pitch, so it stays perpendicular to the look
    // direction and mtxLookAt doesn't degenerate at straight up/down.
    const bx::Vec3 up {-sp * sy, cp, -sp * cy};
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
    const float aspect = static_cast<float>(k_width) / static_cast<float>(k_height);
    if (reversed_z)
        bx::mtxProjInf(proj, 70.0f, aspect, k_near, false, bx::Handedness::Left, bx::NearFar::Reverse);
    else
        bx::mtxProj(proj, 70.0f, aspect, k_near_gl, 40000.0f, true);

    bgfx::setViewClear(k_view_world, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH,
                       render::haze_rgba(g_world.fog, g_world.light), reversed_z ? 0.0f : 1.0f, 0);
    // setViewTransform is per-view and persists for all draws to the view this frame.
    bgfx::setViewTransform(k_view_world, view, proj);
    bgfx::setViewClear(k_view_clouds, BGFX_CLEAR_NONE);
    bgfx::setViewRect(k_view_clouds, 0, 0, static_cast<uint16_t>(k_width), static_cast<uint16_t>(k_height));
    bgfx::setViewTransform(k_view_clouds, view, proj);
    g_world.cloud_shadow.texture  = g_clouds.enabled ? g_clouds.shadow_texture()
                                                     : bgfx::TextureHandle BGFX_INVALID_HANDLE;
    g_world.cloud_shadow.offset_x = g_clouds.offset_x();
    g_world.cloud_shadow.offset_y = g_clouds.offset_y();
    if (g_trees.enabled) g_trees.update_shadow(k_view_tree_shadow, g_cam);
    g_world.tree_shadow = g_trees.enabled ? g_trees.shadow() : render::TreeShadowBinding{};
    g_world.time = SDL_GetTicksNS() * 1e-9;
    g_world.update_plate(k_view_plate);
    g_world.submit(k_view_world, g_cam, reversed_z);
    float view_proj[16];
    bx::mtxMul(view_proj, view, proj);
    g_trees.submit(k_view_world, g_cam, view_proj, reversed_z, g_world.fog, g_world.light, g_world.cloud_shadow);
    g_bridges.submit(k_view_world, g_cam, view_proj, reversed_z, g_world.fog, g_world.light, g_world.cloud_shadow,
                     g_world.tree_shadow);
    g_maglev.submit(k_view_world, g_cam, view_proj, reversed_z, g_world.fog, g_world.light, g_world.cloud_shadow,
                    g_world.tree_shadow);
    g_train_models.submit(k_view_world, g_cam, view_proj, reversed_z, g_world.fog, g_world.light,
                          g_world.cloud_shadow, g_world.tree_shadow, g_trains);
    g_avatars.submit(k_view_world, g_cam, reversed_z, g_world.fog, g_world.light, g_avatar_list);
    // Blended, so bgfx sorts it after the opaque world within the view.
    g_beacons.submit(k_view_world, g_cam, reversed_z, g_world.fog, g_world.light);
    g_clouds.submit(k_view_clouds, g_cam, reversed_z, g_world.fog, g_world.light);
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
        if (const game::Ride ride = game::player_ride(g_registry, g_player); ride.train >= 0) {
            s.train = static_cast<int16_t>(ride.train);
            s.x     = ride.x;
            s.y     = ride.y;
        }
    }
    return s;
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

    g_avatar_list.clear();
    for (int c = 0; c < net::k_max_players; ++c) {
        const auto color = static_cast<net::PlayerColor>(c);
        if (auto st = g_net.remote(color, g_net_time)) {
            if (st->train >= static_cast<int>(g_trains.count())) continue;   // no such train here
            if (st->train >= 0) g_trains.rider_to_map(st->train, st->x, st->y);
            render::Avatar a;
            a.x   = st->x;
            a.y   = st->y;
            a.alt = st->alt;
            a.yaw = st->yaw;
            const auto rgb = net::color_rgb(color);
            for (int k = 0; k < 3; ++k) a.rgb[k] = rgb[k];
            g_avatar_list.push_back(a);
        }
    }
}

// What a passenger might read off the car's display, and what they weigh.
static void draw_ride(uint16_t row)
{
    const game::Ride ride = game::player_ride(g_registry, g_player);
    if (ride.train < 0) return;
    const game::TrainState s = g_trains.state(ride.train, g_trains.clock);
    const char* to = s.axial ? (s.heading > 0 ? "up the axis" : "down the axis")
                             : (s.heading > 0 ? "spinward" : "anti-spinward");
    const double r      = g_cylinder_radius - s.alt;
    const double rim    = g_frame.omega * r + (s.axial ? 0.0 : s.v);
    const double weight = rim * rim / r / (g_frame.omega * g_frame.omega * g_cylinder_radius);
    if (s.stopped)
        bgfx::dbgTextPrintf(1, row, 0x0E, "TRAIN %d  %s, leaves in %.0f s", ride.train, to, std::ceil(s.left));
    else
        bgfx::dbgTextPrintf(1, row, 0x0E, "TRAIN %d  %s at %3.0f km/h, %.2f g, next stop in %.0f s", ride.train, to,
                            3.6 * std::fabs(s.v), weight, std::ceil(s.left));
}

// -----------------------------------------------------------------------
// Scene teardown
// -----------------------------------------------------------------------

static void free_scene()
{
    g_avatars.destroy();
    g_beacons.destroy();
    g_clouds.destroy();
    g_bridges.destroy();
    g_maglev.destroy();
    g_train_models.destroy();
    g_trees.destroy();
    g_world.destroy();
    g_scene_loaded = false;
}

// -----------------------------------------------------------------------
// Command line
// -----------------------------------------------------------------------

//   --shot <file.png>         render the world once, save a screenshot, exit
//   --pos <x> <y> <alt>       start position in map metres
//   --view <yaw> <pitch>      start orientation in degrees
//   --noclip                  start free-flying instead of walking
//   --console <ruby>          open the console and run a line (repeatable)
//   --exec <ruby>             run a line without opening the console (repeatable)
//   --server [--port <n>]     run headless as a multiplayer server; prints the invite code
//   --connect <host[:port]> <invite>   join a server once the world has loaded
//   --world <dir>             world data (manifest.json, prototypes, chunks)
//   --assets <dir>            art assets (models/buildings/: the LOD0 building models)
//   --shaders <dir>           compiled shaders (<dir>/<backend>/*.bin)
static bool parse_args(int argc, char* argv[])
{
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        if (!strcmp(a, "--shot") && i + 1 < argc) {
            g_shot_path = argv[++i];
        } else if (!strcmp(a, "--pos") && i + 3 < argc) {
            g_cam.x   = atof(argv[++i]);
            g_cam.y   = atof(argv[++i]);
            g_cam.alt = atof(argv[++i]);
            g_cam_from_args = true;
        } else if (!strcmp(a, "--view") && i + 2 < argc) {
            g_cam_yaw   = bx::toRad(static_cast<float>(atof(argv[++i])));
            g_cam_pitch = bx::clamp(bx::toRad(static_cast<float>(atof(argv[++i]))),
                                    -k_pitch_max, k_pitch_max);
        } else if (!strcmp(a, "--noclip")) {
            g_noclip = true;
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
                            "[--noclip] [--console ruby]... [--exec ruby]...\n"
                            "       [--connect host[:port] invite] [--world dir] [--assets dir] [--shaders dir]\n"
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
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window* window = SDL_CreateWindow(
        "Eschaton",
        static_cast<int>(k_width), static_cast<int>(k_height),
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
    init.swapChain.width  = k_width;
    init.swapChain.height = k_height;
    init.reset             = BGFX_RESET_VSYNC | BGFX_RESET_MSAA_X4 | BGFX_RESET_MAXANISOTROPY;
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
    if (g_console.create()) {
        g_debug_host = {&g_cam, &g_cam_yaw, &g_cam_pitch, k_pitch_max, &g_fly_speed,
                        g_cylinder_radius, g_map_h, &g_world, &running,
                        &g_registry, &g_player, &g_noclip, &g_collision, &g_frame, &g_clouds,
                        &g_net, &g_net_time, &g_trees, &g_light, &g_beacons, &g_trains, &g_train_models, &g_cam_written};
        debug::install_bindings(g_console, g_debug_host);
    }

    // ---------------------------------------------------------------
    // UI state
    // ---------------------------------------------------------------
    Screen   screen      = g_shot_path ? Screen::Game : Screen::Title;
    uint64_t title_start = SDL_GetTicks();
    int      menu_sel    = 0;   // 0 = PLAY, 1 = QUIT

    static const char* k_menu_items[] = { "PLAY", "QUIT" };
    static constexpr int k_menu_count = 2;

    // ---------------------------------------------------------------
    // Game loop
    // ---------------------------------------------------------------
    uint64_t last_ticks = SDL_GetTicksNS();
    int      shot_frame = 0;   // world frames rendered in --shot mode
    while (running) {
        const uint64_t now_ticks = SDL_GetTicksNS();
        const double   dt = (now_ticks - last_ticks) * 1e-9;
        last_ticks = now_ticks;

        // -- Input --------------------------------------------------
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) {
                running = false;
            }
            // The console sees input first: its toggle works on every screen, and
            // while it is open nothing reaches the game.
            if (g_console.handle_event(ev, window))
                continue;
            if (ev.type == SDL_EVENT_KEY_DOWN) {
                const SDL_Scancode sc = ev.key.scancode;
                switch (screen) {

                    case Screen::Title:
                        // Any key skips the timed title card.
                        screen = Screen::Menu;
                        break;

                    case Screen::Menu:
                        if (sc == SDL_SCANCODE_UP)
                            menu_sel = (menu_sel - 1 + k_menu_count) % k_menu_count;
                        else if (sc == SDL_SCANCODE_DOWN)
                            menu_sel = (menu_sel + 1) % k_menu_count;
                        else if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER) {
                            if (menu_sel == 0) {
                                screen = Screen::Game;
                                // Relative mode, not just a grab: a grab only confines
                                // the pointer, and once it pins against the window edge
                                // (always, on Wayland) the deltas stop and yaw stalls.
                                SDL_SetWindowRelativeMouseMode(window, true);
                            } else {
                                running = false;         // QUIT
                            }
                        }
                        break;

                    case Screen::Game:
                        // ESC suspends to menu without resetting game state.
                        if (sc == SDL_SCANCODE_ESCAPE) {
                            screen = Screen::Menu;
                            SDL_SetWindowRelativeMouseMode(window, false);
                        } else if (sc == SDL_SCANCODE_F && !ev.key.repeat) {
                            set_noclip(!g_noclip);
                        } else if (sc == SDL_SCANCODE_SPACE && !ev.key.repeat && !g_noclip
                                   && g_player != entt::null) {
                            game::queue_jump(g_registry, g_player);
                        }
                        break;
                }
            }
            // Mouselook: accumulate relative mouse motion while in-game.
            // --shot frames are scripted; a live mouse must not swing the camera.
            if (ev.type == SDL_EVENT_MOUSE_MOTION && screen == Screen::Game && !g_shot_path) {
                g_cam_yaw   += ev.motion.xrel * k_mouse_sens;
                g_cam_pitch -= ev.motion.yrel * k_mouse_sens;
                g_cam_yaw    = std::remainder(g_cam_yaw, bx::kPi2);   // keep in [-π, π]
                if (g_cam_pitch >  k_pitch_max) g_cam_pitch =  k_pitch_max;
                if (g_cam_pitch < -k_pitch_max) g_cam_pitch = -k_pitch_max;
            }
        }

        // Auto-advance title card after 3 seconds.
        if (screen == Screen::Title && SDL_GetTicks() - title_start >= 3000)
            screen = Screen::Menu;

        // -- Render -------------------------------------------------
        bgfx::setViewClear(0,
            BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH,
            0x87CEEBff,  // sky-blue, matches fog color
            1.0f, 0);
        bgfx::setViewRect(0, 0, 0,
            static_cast<uint16_t>(k_width),
            static_cast<uint16_t>(k_height));
        bgfx::touch(0);
        bgfx::dbgTextClear();

        switch (screen) {

            case Screen::Title: {
                const char* txt = "ESCHATON";
                bgfx::dbgTextPrintf(
                    cx(static_cast<uint16_t>(strlen(txt))),
                    k_rows / 2,
                    0x0F,   // bright white on black
                    txt);
                break;
            }

            case Screen::Menu: {
                for (int i = 0; i < k_menu_count; ++i) {
                    bgfx::dbgTextPrintf(
                        cx(static_cast<uint16_t>(strlen(k_menu_items[i]))),
                        k_rows / 2 - 1 + i * 2,
                        (i == menu_sel) ? 0x0F : 0x07, // selected=white, normal=gray
                        k_menu_items[i]);
                }
                break;
            }

            case Screen::Game:
                // Show the loading card for a couple of frames so it actually
                // reaches the screen, then load (blocking) on the next one.
                if (!g_scene_loaded && !g_load_failed) {
                    const char* txt = "LOADING WORLD...";
                    bgfx::dbgTextPrintf(cx(static_cast<uint16_t>(strlen(txt))), k_rows / 2, 0x0F, txt);
                    if (++g_load_wait > 2) {
                        g_scene_loaded = load_scene();
                        g_load_failed  = !g_scene_loaded;
                        g_startup_at   = SDL_GetTicksNS();
                        last_ticks     = SDL_GetTicksNS();   // don't fly off on the long frame
                    }
                } else if (g_load_failed) {
                    const char* txt = "WORLD FAILED TO LOAD (see console)";
                    bgfx::dbgTextPrintf(cx(static_cast<uint16_t>(strlen(txt))), k_rows / 2, 0x0C, txt);
                    if (g_shot_path) running = false;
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
                            g_startup_done = true;
                        }
                    }
                    g_clouds.update(dt);
                    g_light.update(dt, g_world.light);
                    g_beacons.update(dt);
                    // Before the player, who may be aboard one.
                    g_trains.advance(dt, g_net.server_time(SDL_GetTicksNS() * 1e-9));
                    // The player keeps simulating (and falling) while the console is
                    // open; it just doesn't hear the keyboard.
                    const bool take_input = !g_shot_path && !g_console.is_open();
                    if (g_noclip) {
                        if (take_input) update_camera(dt);
                    } else {
                        update_player(dt, take_input);
                    }
                    update_net(true);
                    render_scene();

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
                        bgfx::dbgTextPrintf(1, 2, 0x07, "NOCLIP  WASD fly, Space/C up/down, Shift fast, F walk, Esc menu");
                    } else {
                        const game::PlayerView pv = game::player_view(g_registry, g_player, g_cylinder_radius);
                        bgfx::dbgTextPrintf(1, 2, 0x07, "WALK %s %4.1f m/s  WASD move, Space jump, Shift sprint, "
                                            "F noclip, Esc menu",
                                            pv.grounded ? "grounded" : "airborne ",
                                            std::hypot(pv.v[0], pv.v[1]));
                        draw_ride(5);
                    }

                    // --shot: let a few frames settle, capture, wait for the
                    // render thread to hand the image back, then exit.
                    if (g_shot_path && g_startup_done && g_trees.shadow_settled()) {
                        ++shot_frame;
                        if (shot_frame == 4)
                            bgfx::requestScreenShot(bgfx::FrameBufferHandle BGFX_INVALID_HANDLE, g_shot_path);
                        if (g_bgfx_callback.shot_done || shot_frame > 60)
                            running = false;
                    }
                }
                break;
        }

        // Drawn after the scene, so the console backdrop covers it.
        g_console.draw(k_view_console, static_cast<uint16_t>(k_width), static_cast<uint16_t>(k_height), k_cols, k_rows);

        bgfx::frame();
    }

    // ---------------------------------------------------------------
    // Shutdown
    // ---------------------------------------------------------------
    g_net.disconnect();
    free_scene();
    g_console.destroy();
    bgfx::shutdown();
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
