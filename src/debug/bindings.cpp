#include "debug/bindings.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>

#include <bgfx/bgfx.h>
#include <bx/math.h>

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/string.h>

#include <entt/entt.hpp>

#include "audio/mixer.h"
#include "audio/soundscape.h"
#include "debug/console.h"
#include "ecs/components/physics.h"
#include "game/map_view.h"
#include "game/cellars.h"
#include "game/craft.h"
#include "game/talk.h"
#include "game/hubs.h"
#include "game/notebook.h"
#include "game/save.h"
#include "game/player.h"
#include "game/signs.h"
#include "game/thrown.h"
#include "game/trains.h"
#include "net/client.h"
#include "physics/character.h"
#include "physics/collision_world.h"
#include "physics/rotating_frame.h"
#include "render/cloud_renderer.h"
#include "render/light_modes.h"
#include "render/figure_renderer.h"
#include "render/monument_lights.h"
#include "render/train_renderer.h"
#include "render/tree_renderer.h"
#include "render/world_renderer.h"
#include "world/formats.h"
#include "world/hub.h"
#include "world/hull.h"
#include "world/wrap.h"

namespace debug {

namespace {

// mruby C functions get no closure; the host is process-wide anyway.
DebugHost* g_host = nullptr;

// Nothing here may own a C++ object with a destructor across mrb_get_args or
// mrb_raise: mruby unwinds with longjmp.

mrb_float arg_float(mrb_state* mrb)
{
    mrb_float v;
    mrb_get_args(mrb, "f", &v);
    return v;
}

// -- Camera ------------------------------------------------------------------

mrb_value cam_x(mrb_state* mrb, mrb_value)   { return mrb_float_value(mrb, g_host->cam->x); }
mrb_value cam_y(mrb_state* mrb, mrb_value)   { return mrb_float_value(mrb, g_host->cam->y); }
mrb_value cam_alt(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, g_host->cam->alt); }
mrb_value cam_yaw(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, bx::toDeg(*g_host->yaw)); }
mrb_value cam_pitch(mrb_state* mrb, mrb_value)
{
    return mrb_float_value(mrb, bx::toDeg(*g_host->pitch));
}
mrb_value cam_speed(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, *g_host->fly_speed); }

mrb_value cam_set_x(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    g_host->cam->x = world::wrap_x(v);
    return mrb_float_value(mrb, g_host->cam->x);
}

mrb_value cam_set_y(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    // Out to the caps' poles: the ends are closed by hemispheres of the cylinder's radius.
    const double r = g_host->radius;
    if (g_host->map_h > 0 && (v < -r || v > g_host->map_h + r))
        mrb_raisef(mrb, E_RANGE_ERROR, "y must be within %f..%f", -r, g_host->map_h + r);
    g_host->cam->y = v;
    world::clamp_to_hull(g_host->cam->y, g_host->cam->alt, r, g_host->map_h, 5.0);
    return mrb_float_value(mrb, g_host->cam->y);
}

mrb_value cam_set_alt(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    // Same bounds as free-fly: eye height off the floor, short of the light column.
    const double top = g_host->radius > 0
                     ? world::flight_ceiling(g_host->cam->y, g_host->radius, g_host->map_h, g_host->column_gap)
                     : 1e9;
    const double low = g_host->collision ? physics::flight_floor(*g_host->collision, g_host->cam->x, g_host->cam->y) : 1.5;
    if (v < low || v > top) mrb_raisef(mrb, E_RANGE_ERROR, "alt must be within %f..%f", low, top);
    g_host->cam->alt = v;
    return mrb_float_value(mrb, v);
}

mrb_value cam_fov(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, *g_host->fov); }

mrb_value cam_set_fov(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    if (!(v >= 1 && v <= 120)) mrb_raise(mrb, E_ARGUMENT_ERROR, "fov must be within 1..120 degrees (top to bottom; 70 is the game's)");
    *g_host->fov = static_cast<float>(v);
    return mrb_float_value(mrb, v);
}

// Camera.look_at(x, y, alt): turns to a map point, as the curved world shows it.
mrb_value cam_look_at(mrb_state* mrb, mrb_value)
{
    mrb_float x, y, alt;
    mrb_get_args(mrb, "fff", &x, &y, &alt);
    const double R = g_host->radius, th = world::wrap_dx(x - g_host->cam->x) / R, r = R - alt, sh = std::sin(0.5 * th);
    const double p[3] = {r * std::sin(th), alt - g_host->cam->alt + 2.0 * r * sh * sh, y - g_host->cam->y};
    *g_host->yaw   = static_cast<float>(std::atan2(p[0], p[2]));
    *g_host->pitch = bx::clamp(static_cast<float>(std::atan2(p[1], std::hypot(p[0], p[2]))), -g_host->pitch_max, g_host->pitch_max);
    return mrb_nil_value();
}

mrb_value cam_set_yaw(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    *g_host->yaw = std::remainder(bx::toRad(float(v)), bx::kPi2);
    return mrb_float_value(mrb, bx::toDeg(*g_host->yaw));
}

mrb_value cam_set_pitch(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    *g_host->pitch = bx::clamp(bx::toRad(float(v)), -g_host->pitch_max, g_host->pitch_max);
    return mrb_float_value(mrb, bx::toDeg(*g_host->pitch));
}

mrb_value cam_set_speed(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    if (v <= 0) mrb_raise(mrb, E_ARGUMENT_ERROR, "speed must be positive");
    *g_host->fly_speed = v;
    return mrb_float_value(mrb, v);
}

// -- Player ------------------------------------------------------------------

bool player_ready()
{
    return g_host->registry && g_host->player && g_host->registry->valid(*g_host->player);
}

void require_player(mrb_state* mrb)
{
    if (!player_ready()) mrb_raise(mrb, E_RUNTIME_ERROR, "no player yet (world not loaded)");
}

// After moving the player: the camera goes along. Told that it did, the walk loop doesn't put the
// player back there next frame, by when a train they are in has moved on.
void follow_player()
{
    *g_host->cam = *g_host->cam_written =
        game::player_eye(*g_host->registry, *g_host->player, g_host->radius, g_host->craft);
    if (!game::player_floating(*g_host->registry, *g_host->player)) return;
    const game::Look l = game::float_look(*g_host->registry, *g_host->player, g_host->radius);
    *g_host->yaw   = l.yaw;
    *g_host->pitch = l.pitch;
}

// A look the console has given the camera, to the body of one who floats, before it is turned or pushes off.
void take_look()
{
    if (!game::player_floating(*g_host->registry, *g_host->player)) return;
    const game::Look l = game::float_look(*g_host->registry, *g_host->player, g_host->radius);
    if (*g_host->yaw != l.yaw || *g_host->pitch != l.pitch)
        game::set_float_look(*g_host->registry, *g_host->player, g_host->radius, *g_host->yaw, *g_host->pitch);
}

mrb_value vec3_value(mrb_state* mrb, double a, double b, double c)
{
    const mrb_value v[3] = {mrb_float_value(mrb, a), mrb_float_value(mrb, b), mrb_float_value(mrb, c)};
    return mrb_ary_new_from_values(mrb, 3, v);
}

mrb_value player_pos(mrb_state* mrb, mrb_value)
{
    require_player(mrb);
    const game::PlayerView v = game::player_view(*g_host->registry, *g_host->player, g_host->radius);
    return vec3_value(mrb, v.x, v.y, v.alt);
}

mrb_value player_vel(mrb_state* mrb, mrb_value)
{
    require_player(mrb);
    const game::PlayerView v = game::player_view(*g_host->registry, *g_host->player, g_host->radius);
    return vec3_value(mrb, v.v[0], v.v[1], v.v[2]);
}

mrb_value player_grounded(mrb_state* mrb, mrb_value)
{
    require_player(mrb);
    return mrb_bool_value(game::player_view(*g_host->registry, *g_host->player, g_host->radius).grounded);
}

// Player.floating?: next to weightless beside the axis. Player.push: E there, pushing off what is in reach; whether
// anything was. Player.roll(degrees): R and the mouse, clockwise in place.
mrb_value player_floating(mrb_state* mrb, mrb_value)
{
    require_player(mrb);
    return mrb_bool_value(!*g_host->noclip && game::player_floating(*g_host->registry, *g_host->player));
}

mrb_value player_push(mrb_state* mrb, mrb_value)
{
    require_player(mrb);
    take_look();
    return mrb_bool_value(!*g_host->noclip && g_host->hub_walk && game::push_off(*g_host->registry, *g_host->player, *g_host->hub_walk, g_host->craft));
}

mrb_value player_roll(mrb_state* mrb, mrb_value)
{
    mrb_float degrees;
    mrb_get_args(mrb, "f", &degrees);
    require_player(mrb);
    if (!game::player_floating(*g_host->registry, *g_host->player)) mrb_raise(mrb, E_RUNTIME_ERROR, "only floating beside the axis");
    take_look();
    game::float_turn(*g_host->registry, *g_host->player, 0.0, 0.0, degrees * 3.14159265358979 / 180.0);
    follow_player();
    return mrb_nil_value();
}

mrb_value player_noclip(mrb_state*, mrb_value) { return mrb_bool_value(g_host->noclip && *g_host->noclip); }

mrb_value player_set_noclip(mrb_state* mrb, mrb_value)
{
    mrb_bool on;
    mrb_get_args(mrb, "b", &on);
    require_player(mrb);
    // Same as the F key: leaving noclip drops the player in at the camera.
    if (*g_host->noclip && !on) {
        const render::CameraPos& c = *g_host->cam;
        game::place_player(*g_host->registry, *g_host->player, g_host->radius, c.x, c.y,
                           c.alt - game::k_eye_height, g_host->trains, g_host->hub_walk);
    }
    *g_host->noclip = on;
    return mrb_bool_value(on);
}

// Player.drop(x, y): nearest street-level spot, at rest.
mrb_value player_drop(mrb_state* mrb, mrb_value)
{
    mrb_float x, y;
    mrb_get_args(mrb, "ff", &x, &y);
    require_player(mrb);
    double px = x, py = y, alt = 0;
    if (!game::find_spawn(*g_host->collision, px, py, alt))
        mrb_raise(mrb, E_RUNTIME_ERROR, "no street-level ground within 400 m");
    game::place_player(*g_host->registry, *g_host->player, g_host->radius, px, py, alt);
    *g_host->noclip = false;
    follow_player();
    return vec3_value(mrb, px, py, alt);
}

// __street_go(text): stand at the street sign of the crossing `text` means, on the pavement, reading it.
// → [the crossing, note]
mrb_value street_go(mrb_state* mrb, mrb_value)
{
    const char* text;
    mrb_get_args(mrb, "z", &text);
    require_player(mrb);
    if (!g_host->signs) mrb_raise(mrb, E_RUNTIME_ERROR, "this world's streets have no names");
    // No C++ object with a destructor may be alive when mruby raises.
    static std::string note;
    const game::SignSystem::Corner* c = g_host->signs->find_corner(text, note);
    if (!c) mrb_raise(mrb, E_ARGUMENT_ERROR, note.c_str());
    const double x = world::wrap_x(c->x + c->stand_x), y = c->y + c->stand_y;
    *g_host->yaw   = std::atan2(-c->stand_x, -c->stand_y);
    *g_host->pitch = 0.40f;
    if (*g_host->noclip) {
        *g_host->cam = {x, y, c->z + game::k_eye_height};
    } else {
        game::place_player(*g_host->registry, *g_host->player, g_host->radius, x, y, c->z + 0.01);
        follow_player();
    }
    static std::string crossing;
    crossing = game::SignSystem::plain(g_host->signs->crossing(*c));     // the console's font has no accents
    const mrb_value v[2] = {mrb_str_new_cstr(mrb, crossing.c_str()), mrb_str_new_cstr(mrb, note.c_str())};
    return mrb_ary_new_from_values(mrb, 2, v);
}

// Streets.here: the crossing nearest the camera, "" outside the strips.
mrb_value streets_here(mrb_state* mrb, mrb_value)
{
    static std::string at;
    at = g_host->signs ? game::SignSystem::plain(g_host->signs->address(g_host->cam->x, g_host->cam->y)) : std::string();
    return mrb_str_new_cstr(mrb, at.c_str());
}

// Streets.__strips → [[theme, last street, avenue, ...], ...]
mrb_value streets_strips(mrb_state* mrb, mrb_value)
{
    const mrb_value out = mrb_ary_new(mrb);
    if (!g_host->signs) return out;
    for (const world::StreetGrid& g : g_host->signs->grids()) {
        const mrb_value row = mrb_ary_new(mrb);
        mrb_ary_push(mrb, out, row);
        mrb_ary_push(mrb, row, mrb_str_new_cstr(mrb, (g.name + ", " + g.theme).c_str()));
        mrb_ary_push(mrb, row, mrb_int_value(mrb, g.streets));
        for (const auto& a : g.avenues) mrb_ary_push(mrb, row, mrb_str_new_cstr(mrb, a.name.c_str()));
    }
    return out;
}

// Tools.__list → [[key, has it?, switched?, built?], ...]
mrb_value tools_list(mrb_state* mrb, mrb_value)
{
    const mrb_value out = mrb_ary_new(mrb);
    for (size_t k = 0; k < game::k_tools; ++k) {
        const auto      t    = static_cast<game::Tool>(k);
        const mrb_value v[4] = {mrb_str_new_cstr(mrb, game::spec(t).key), mrb_bool_value(g_host->toolbox->has(*g_host->story, t)),
                                mrb_bool_value(g_host->toolbox->switched(t)), mrb_bool_value(game::spec(t).built)};
        mrb_ary_push(mrb, out, mrb_ary_new_from_values(mrb, 4, v));
    }
    return out;
}

// Tools.__switch(i, on)
mrb_value tools_switch(mrb_state* mrb, mrb_value)
{
    mrb_int  k;
    mrb_bool on;
    mrb_get_args(mrb, "ib", &k, &on);
    if (k < 0 || k >= static_cast<mrb_int>(game::k_tools)) mrb_raise(mrb, E_ARGUMENT_ERROR, "no such tool");
    g_host->switch_tool(static_cast<game::Tool>(k), on);
    return mrb_bool_value(on);
}

// Tools.story: back to those the story gave.
mrb_value tools_story(mrb_state*, mrb_value)
{
    g_host->toolbox->reset();
    return mrb_nil_value();
}

// Player.suit: the wingsuit is on. Setting it true is Q, but whether one has it or not: only in the air.
mrb_value player_suit(mrb_state* mrb, mrb_value)
{
    require_player(mrb);
    return mrb_bool_value(game::player_view(*g_host->registry, *g_host->player, g_host->radius).suit);
}

mrb_value player_set_suit(mrb_state* mrb, mrb_value)
{
    mrb_bool on;
    mrb_get_args(mrb, "b", &on);
    require_player(mrb);
    const bool now = game::player_view(*g_host->registry, *g_host->player, g_host->radius).suit;
    if (bool(on) != now) game::toggle_suit(*g_host->registry, *g_host->player, *g_host->yaw);
    return mrb_bool_value(game::player_view(*g_host->registry, *g_host->player, g_host->radius).suit);
}

// Player.fly(height = 300, speed = 40): in the wingsuit, `height` m over where the player is, flying the way
// they look.
mrb_value player_fly(mrb_state* mrb, mrb_value)
{
    mrb_float height = 300, speed = 40;
    mrb_get_args(mrb, "|ff", &height, &speed);
    require_player(mrb);
    if (height < 3 || height > 3000) mrb_raise(mrb, E_ARGUMENT_ERROR, "height must be within 3..3000 m");
    const game::PlayerView v = game::player_view(*g_host->registry, *g_host->player, g_host->radius);
    // Where the camera is when it leads: in noclip, or moved by a teleport that the next frame will take the player along with.
    const render::CameraPos &c = *g_host->cam, &w = *g_host->cam_written;
    const bool   leads = *g_host->noclip || c.x != w.x || c.y != w.y || c.alt != w.alt;
    const double alt = (leads ? c.alt - game::k_eye_height : v.alt) + height;
    const double x = leads ? c.x : v.x, y = leads ? c.y : v.y;
    game::launch_suit(*g_host->registry, *g_host->player, g_host->radius, x, y, alt, *g_host->yaw,
                      static_cast<float>(speed));
    *g_host->noclip = false;
    follow_player();
    return mrb_nil_value();
}

// -- Throw: thrown and floating things (game/thrown.h) ----------------------------------

game::ThrownKind throw_kind(mrb_state* mrb, mrb_int k)
{
    if (k < 0 || k >= static_cast<mrb_int>(game::ThrownKind::count)) mrb_raise(mrb, E_ARGUMENT_ERROR, "no such thing to throw");
    return static_cast<game::ThrownKind>(k);
}

mrb_value throw_kinds(mrb_state* mrb, mrb_value)
{
    const mrb_value out = mrb_ary_new(mrb);
    for (int k = 0; k < static_cast<int>(game::ThrownKind::count); ++k)
        mrb_ary_push(mrb, out, mrb_str_new_cstr(mrb, game::thrown_spec(static_cast<game::ThrownKind>(k)).name));
    return out;
}

// Throw.__at(kind, power): the way the view looks, from the player, or in noclip from the camera.
mrb_value throw_at(mrb_state* mrb, mrb_value)
{
    mrb_int kind;
    mrb_float power;
    mrb_get_args(mrb, "if", &kind, &power);
    require_player(mrb);
    const game::ThrownKind k = throw_kind(mrb, kind);
    const float p = static_cast<float>(power), yaw = *g_host->yaw, pitch = *g_host->pitch;
    if (!*g_host->noclip) {
        game::throw_one(*g_host->registry, *g_host->player, g_host->radius, k, yaw, pitch, p, g_host->craft);
        return mrb_nil_value();
    }
    const float speed = game::thrown_spec(k).speed * p, c = std::cos(pitch);
    const float v[3]  = {speed * std::sin(yaw) * c, speed * std::cos(yaw) * c, speed * std::sin(pitch)};
    game::spawn_thrown(*g_host->registry, g_host->radius, k, g_host->cam->x, g_host->cam->y, g_host->cam->alt - 0.1, v);
    return mrb_nil_value();
}

// Throw.__put(kind, x, y, alt, vx, vy, vz): in the habitat, map metres and local m/s.
mrb_value throw_put(mrb_state* mrb, mrb_value)
{
    mrb_int   kind;
    mrb_float x, y, alt, vx, vy, vz;
    mrb_get_args(mrb, "iffffff", &kind, &x, &y, &alt, &vx, &vy, &vz);
    require_player(mrb);
    if (alt < -10 || alt > g_host->radius - 1) mrb_raise(mrb, E_ARGUMENT_ERROR, "that is outside the habitat");
    const float v[3] = {static_cast<float>(vx), static_cast<float>(vy), static_cast<float>(vz)};
    game::spawn_thrown(*g_host->registry, g_host->radius, throw_kind(mrb, kind), x, y, alt, v);
    return mrb_nil_value();
}

// Throw.held(power = 0.02): what is held already, a pouch or a thing caught.
mrb_value throw_held(mrb_state* mrb, mrb_value)
{
    mrb_float p = 0.02;
    mrb_get_args(mrb, "|f", &p);
    require_player(mrb);
    game::throw_held(*g_host->registry, *g_host->player, g_host->radius, *g_host->yaw, *g_host->pitch, static_cast<float>(p), g_host->craft);
    return mrb_nil_value();
}

mrb_value throw_clear(mrb_state* mrb, mrb_value)
{
    require_player(mrb);
    return mrb_int_value(mrb, static_cast<mrb_int>(game::clear_thrown(*g_host->registry)));
}

// Throw.list: [name, x, y, alt, vx, vy, vz] of each, its velocity in the frame it is in.
mrb_value throw_list(mrb_state* mrb, mrb_value)
{
    require_player(mrb);
    std::vector<game::ThrownView> views;
    game::thrown_views(*g_host->registry, g_host->radius, views);
    const mrb_value out = mrb_ary_new(mrb);
    for (const game::ThrownView& t : views) {
        const mrb_value one = mrb_ary_new(mrb);
        mrb_ary_push(mrb, one, mrb_str_new_cstr(mrb, game::thrown_spec(t.kind).name));
        for (const double q : {t.x, t.y, t.alt, double{t.v[0]}, double{t.v[1]}, double{t.v[2]}}) mrb_ary_push(mrb, one, mrb_float_value(mrb, q));
        mrb_ary_push(mrb, out, one);
    }
    return out;
}

// Player.__simulate(seconds, forward, right, sprint, jump): advance the player's
// physics right now, with the current yaw. Headless testing of movement.
mrb_value player_simulate(mrb_state* mrb, mrb_value)
{
    mrb_float secs, fwd, right;
    mrb_bool  sprint, jump;
    mrb_get_args(mrb, "fffbb", &secs, &fwd, &right, &sprint, &jump);
    require_player(mrb);
    if (secs < 0 || secs > 600) mrb_raise(mrb, E_ARGUMENT_ERROR, "seconds must be within 0..600");
    game::PlayerInput in;
    in.forward = static_cast<float>(fwd);
    in.right   = static_cast<float>(right);
    in.yaw     = *g_host->yaw;
    in.gaze    = *g_host->pitch;
    in.sprint  = sprint;
    in.pitch   = -in.forward;    // in the wingsuit, as the keys: S pulls up, D banks right
    in.bank    = in.right;
    if (jump) game::queue_jump(*g_host->registry, *g_host->player);
    // The camera moved by the console takes the player along, as main.cpp does at the next frame.
    const render::CameraPos &c = *g_host->cam, &w = *g_host->cam_written;
    if (!*g_host->noclip && (c.x != w.x || c.y != w.y || c.alt != w.alt))
        game::place_player(*g_host->registry, *g_host->player, g_host->radius, c.x, c.y, c.alt - game::k_eye_height,
                           g_host->trains, g_host->hub_walk);
    // update_player caps a single call's catch-up, so feed it slices.
    for (double left = secs; left > 0; left -= 0.1) {
        g_host->trains->clock += std::min(left, 0.1);
        for (double* clock : {g_host->hub_clock, g_host->craft_clock})
            if (clock) *clock = g_host->trains->clock;
        game::update_player(*g_host->registry, *g_host->player, in, *g_host->collision, *g_host->frame,
                            g_host->map_h, std::min(left, 0.1), g_host->trains, g_host->hub_walk, g_host->craft,
                            g_host->column_gap);
    }
    if (!*g_host->noclip) follow_player();
    return mrb_nil_value();
}

// Player.__hold(forward, right, rise, sprint): as if the keys were held from now on.
mrb_value player_hold(mrb_state* mrb, mrb_value)
{
    mrb_float fwd, right, rise;
    mrb_bool  sprint;
    mrb_get_args(mrb, "fffb", &fwd, &right, &rise, &sprint);
    if (!g_host->held) return mrb_nil_value();
    *g_host->held = {};
    g_host->held->forward = std::clamp(static_cast<float>(fwd), -1.0f, 1.0f);
    g_host->held->right   = std::clamp(static_cast<float>(right), -1.0f, 1.0f);
    g_host->held->rise    = std::clamp(static_cast<float>(rise), -1.0f, 1.0f);
    g_host->held->sprint  = sprint;
    return mrb_nil_value();
}

// -- Fog ---------------------------------------------------------------------

mrb_value fog_pressure(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, g_host->world->fog.pressure); }
mrb_value fog_aerosol(mrb_state* mrb, mrb_value)  { return mrb_float_value(mrb, g_host->world->fog.aerosol); }

// Meteorological visibility in km: where green light keeps 2% contrast at the floor.
mrb_value fog_visibility(mrb_state* mrb, mrb_value)
{
    const render::FogParams& f = g_host->world->fog;
    const double beta = f.pressure * render::FogParams::k_rayleigh[1] + f.aerosol;
    return beta > 0 ? mrb_float_value(mrb, 3.912 / beta / 1000.0) : mrb_float_value(mrb, INFINITY);
}

mrb_value fog_set_pressure(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    if (v < 0) mrb_raise(mrb, E_ARGUMENT_ERROR, "pressure can't be negative");
    g_host->world->fog.pressure = float(v);
    return mrb_float_value(mrb, v);
}

mrb_value fog_set_aerosol(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    if (v < 0) mrb_raise(mrb, E_ARGUMENT_ERROR, "aerosol can't be negative");
    g_host->world->fog.aerosol = float(v);
    return mrb_float_value(mrb, v);
}

mrb_value fog_color(mrb_state* mrb, mrb_value)
{
    char hex[8];
    std::snprintf(hex, sizeof hex, "#%06x", unsigned(g_host->world->fog.rgba >> 8));
    return mrb_str_new_cstr(mrb, hex);
}

// Parses "#rgb", "#rrggbb" (the # optional) or an Integer 0xRRGGBB into 0xRRGGBB;
// raises on anything else.
uint32_t arg_hex_color(mrb_state* mrb, mrb_value v)
{
    uint32_t rgb = 0;
    if (mrb_integer_p(v)) {
        const mrb_int n = mrb_integer(v);
        if (n < 0 || n > 0xffffff) mrb_raise(mrb, E_ARGUMENT_ERROR, "colour must be within 0..0xFFFFFF");
        rgb = uint32_t(n);
    } else if (mrb_string_p(v)) {
        const char* p   = RSTRING_PTR(v);
        mrb_int     len = RSTRING_LEN(v);
        if (len > 0 && p[0] == '#') ++p, --len;
        if (len != 3 && len != 6) mrb_raise(mrb, E_ARGUMENT_ERROR, "expected \"#rgb\" or \"#rrggbb\"");
        for (mrb_int i = 0; i < len; ++i) {
            const char c = p[i];
            const int  d = c >= '0' && c <= '9' ? c - '0'
                         : c >= 'a' && c <= 'f' ? c - 'a' + 10
                         : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) mrb_raise(mrb, E_ARGUMENT_ERROR, "not a hex colour");
            rgb = len == 3 ? (rgb << 8) | uint32_t(d * 17) : (rgb << 4) | uint32_t(d);
        }
    } else {
        mrb_raise(mrb, E_TYPE_ERROR, "expected a hex String or an Integer");
    }
    return rgb;
}

mrb_value fog_set_color(mrb_state* mrb, mrb_value)
{
    mrb_value v;
    mrb_get_args(mrb, "o", &v);
    g_host->world->fog.rgba = (arg_hex_color(mrb, v) << 8) | 0xff;
    return v;
}

mrb_value fog_reset(mrb_state*, mrb_value)
{
    g_host->world->fog = render::FogParams{};
    return mrb_nil_value();
}

// -- Light (the column's colour) -------------------------------------------------
mrb_value light_color(mrb_state* mrb, mrb_value)
{
    const float* c = g_host->world->light.rgb;
    auto byte = [](float f) { return unsigned(std::lround(std::clamp(f, 0.0f, 1.0f) * 255.0f)); };
    char hex[8];
    std::snprintf(hex, sizeof hex, "#%02x%02x%02x", byte(c[0]), byte(c[1]), byte(c[2]));
    return mrb_str_new_cstr(mrb, hex);
}

mrb_value light_set_color(mrb_state* mrb, mrb_value)
{
    mrb_value v;
    mrb_get_args(mrb, "o", &v);
    const uint32_t rgb = arg_hex_color(mrb, v);
    render::LightParams& live = g_host->world->light;
    render::LightParams  to   = live;
    to.rgb[0] = float((rgb >> 16) & 0xff) / 255.0f;
    to.rgb[1] = float((rgb >> 8) & 0xff) / 255.0f;
    to.rgb[2] = float(rgb & 0xff) / 255.0f;
    g_host->light->set(live, to, 0.0f, "custom");
    return v;
}

mrb_value light_reset(mrb_state*, mrb_value)
{
    g_host->light->set(g_host->world->light, render::LightMode::Day, 0.0f);
    return mrb_nil_value();
}

// A mode given as a Symbol or a String.
render::LightMode arg_light_mode(mrb_state* mrb, mrb_value v)
{
    std::string_view name;
    if (mrb_symbol_p(v)) {
        mrb_int len = 0;
        const char* s = mrb_sym_name_len(mrb, mrb_symbol(v), &len);
        name = {s, size_t(len)};
    } else if (mrb_string_p(v)) {
        name = {RSTRING_PTR(v), size_t(RSTRING_LEN(v))};
    } else {
        mrb_raise(mrb, E_TYPE_ERROR, "expected a mode as a Symbol or String (:dawn, :day, :dusk, :night)");
    }
    if (const auto mode = render::light_mode_named(name)) return *mode;
    const std::string copy(name);
    mrb_raisef(mrb, E_ARGUMENT_ERROR, "no light mode '%s' (dawn, day, dusk, night)", copy.c_str());
    return render::LightMode::Day;
}

mrb_value light_mode(mrb_state* mrb, mrb_value) { return mrb_str_new_cstr(mrb, g_host->light->mode()); }

mrb_value light_modes(mrb_state* mrb, mrb_value)
{
    mrb_value out = mrb_ary_new(mrb);
    for (const render::LightPreset& p : render::light_presets()) mrb_ary_push(mrb, out, mrb_str_new_cstr(mrb, p.name));
    return out;
}

// Light.fade_to(mode, seconds = 0): the mode at once, or fading to it.
mrb_value light_fade_to(mrb_state* mrb, mrb_value)
{
    mrb_value v;
    mrb_float seconds = 0;
    mrb_get_args(mrb, "o|f", &v, &seconds);
    if (seconds < 0) mrb_raise(mrb, E_ARGUMENT_ERROR, "seconds can't be negative");
    const render::LightMode mode = arg_light_mode(mrb, v);
    g_host->light->set(g_host->world->light, mode, float(seconds));
    return mrb_str_new_cstr(mrb, g_host->light->mode());
}

// Light.kelvin(k, intensity = 1, seconds = 0): a custom colour temperature, keeping
// the rest (saturation, mist, air, beacons).
mrb_value light_kelvin(mrb_state* mrb, mrb_value)
{
    mrb_float k = 0, intensity = 1, seconds = 0;
    mrb_get_args(mrb, "f|ff", &k, &intensity, &seconds);
    if (k < 1000 || k > 40000) mrb_raise(mrb, E_RANGE_ERROR, "kelvin must be within 1000..40000");
    if (intensity < 0 || seconds < 0) mrb_raise(mrb, E_ARGUMENT_ERROR, "intensity and seconds can't be negative");
    render::LightParams& live = g_host->world->light;
    const render::LightParams to = render::light_params(float(k), float(intensity), live);
    g_host->light->set(live, to, float(seconds), "custom");
    return mrb_float_value(mrb, k);
}

// One of the light's scalar settings, set at once; the light becomes "custom".
mrb_value light_set_field(mrb_state* mrb, float render::LightParams::*field, const char* name, mrb_float hi)
{
    const mrb_float v = arg_float(mrb);
    if (v < 0 || v > hi) mrb_raisef(mrb, E_ARGUMENT_ERROR, "%s must be within 0..%f", name, hi);
    render::LightParams& live = g_host->world->light;
    render::LightParams  to   = live;
    to.*field = float(v);
    g_host->light->set(live, to, 0.0f, "custom");
    return mrb_float_value(mrb, v);
}

mrb_value light_saturation(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, g_host->world->light.saturation); }
mrb_value light_set_saturation(mrb_state* mrb, mrb_value)
{
    return light_set_field(mrb, &render::LightParams::saturation, "saturation", 4.0);
}
mrb_value light_mist(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, g_host->world->light.mist); }
mrb_value light_set_mist(mrb_state* mrb, mrb_value)
{
    return light_set_field(mrb, &render::LightParams::mist, "mist", 0.1);
}
mrb_value light_air(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, g_host->world->light.air); }
mrb_value light_set_air(mrb_state* mrb, mrb_value)
{
    return light_set_field(mrb, &render::LightParams::air, "air", 4.0);
}
mrb_value light_beacons(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, g_host->world->light.beacons); }
mrb_value light_set_beacons(mrb_state* mrb, mrb_value)
{
    return light_set_field(mrb, &render::LightParams::beacons, "beacons", 4.0);
}

mrb_value light_lamps(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, g_host->world->light.lamps); }
mrb_value light_set_lamps(mrb_state* mrb, mrb_value)
{
    return light_set_field(mrb, &render::LightParams::lamps, "lamps", 4.0);
}

mrb_value light_fade_left(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, g_host->light->fade_left()); }

// Light.cycle: the day's length in seconds on the world clock, 0 if it is stopped (a mode or a fade
// stops it). Light.cycle = 1200 runs it again; noon falls on the clock's every multiple of it.
mrb_value light_cycle(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, g_host->light->cycle_period()); }
mrb_value light_set_cycle(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    if (v < 0 || (v > 0 && v < 4)) mrb_raise(mrb, E_ARGUMENT_ERROR, "cycle must be 0 (stopped) or at least 4 s");
    g_host->light->cycle(v);
    return mrb_float_value(mrb, v);
}

// -- Figures -------------------------------------------------------------------

mrb_value figures_enabled(mrb_state*, mrb_value) { return mrb_bool_value(g_host->figures->enabled); }

mrb_value figures_set_enabled(mrb_state* mrb, mrb_value)
{
    mrb_bool on;
    mrb_get_args(mrb, "b", &on);
    g_host->figures->enabled = on;
    return mrb_bool_value(on);
}

// Figures.drawn → [how many last frame, their triangles]
mrb_value figures_drawn(mrb_state* mrb, mrb_value)
{
    const mrb_value v[2] = {mrb_int_value(mrb, static_cast<mrb_int>(g_host->figures->drawn())),
                            mrb_int_value(mrb, static_cast<mrb_int>(g_host->figures->triangles()))};
    return mrb_ary_new_from_values(mrb, 2, v);
}

// -- Beacons -------------------------------------------------------------------

mrb_value beacons_enabled(mrb_state*, mrb_value) { return mrb_bool_value(g_host->beacons->enabled); }

mrb_value beacons_set_enabled(mrb_state* mrb, mrb_value)
{
    mrb_bool on;
    mrb_get_args(mrb, "b", &on);
    g_host->beacons->enabled = on;
    return mrb_bool_value(on);
}

mrb_value beacons_scale(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, g_host->beacons->scale); }

mrb_value beacons_set_scale(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    if (v < 0 || v > 16) mrb_raise(mrb, E_ARGUMENT_ERROR, "scale must be within 0..16");
    g_host->beacons->scale = static_cast<float>(v);
    return mrb_float_value(mrb, v);
}

mrb_value beacons_drawn(mrb_state* mrb, mrb_value)
{
    return mrb_int_value(mrb, static_cast<mrb_int>(g_host->beacons->drawn()));
}

// -- Clouds --------------------------------------------------------------------
// Shape parameters regenerate the field (~0.7 s); wind and shadow apply live.

#define CLOUD_PARAM(name, field, check, msg)                                         \
    mrb_value clouds_##name(mrb_state* mrb, mrb_value)                               \
    {                                                                                \
        return mrb_float_value(mrb, g_host->clouds->params().field);                 \
    }                                                                                \
    mrb_value clouds_set_##name(mrb_state* mrb, mrb_value)                           \
    {                                                                                \
        const mrb_float v = arg_float(mrb);                                          \
        if (!(check)) mrb_raise(mrb, E_ARGUMENT_ERROR, msg);                         \
        world::CloudParams p = g_host->clouds->params();                             \
        p.field = static_cast<float>(v);                                             \
        g_host->clouds->set_params(p);                                               \
        return mrb_float_value(mrb, v);                                              \
    }

CLOUD_PARAM(coverage, coverage, v >= 0 && v <= 0.6, "coverage must be within 0..0.6")
CLOUD_PARAM(alt, base_alt, v >= 200 && v <= 3000, "alt must be within 200..3000")
CLOUD_PARAM(lean, lean, v >= -1 && v <= 1, "lean must be within -1..1")
#undef CLOUD_PARAM

mrb_value clouds_seed(mrb_state* mrb, mrb_value)
{
    return mrb_int_value(mrb, static_cast<mrb_int>(g_host->clouds->params().seed));
}

mrb_value clouds_set_seed(mrb_state* mrb, mrb_value)
{
    mrb_int v;
    mrb_get_args(mrb, "i", &v);
    world::CloudParams p = g_host->clouds->params();
    p.seed = static_cast<uint32_t>(v);
    g_host->clouds->set_params(p);
    return mrb_int_value(mrb, v);
}

mrb_value clouds_wind(mrb_state* mrb, mrb_value)
{
    const world::CloudParams& p = g_host->clouds->params();
    const mrb_value v[2] = {mrb_float_value(mrb, p.wind_x), mrb_float_value(mrb, p.wind_y)};
    return mrb_ary_new_from_values(mrb, 2, v);
}

// Clouds.set_wind(spinward, axial), m/s. Doesn't regenerate.
mrb_value clouds_set_wind(mrb_state* mrb, mrb_value)
{
    mrb_float wx, wy;
    mrb_get_args(mrb, "ff", &wx, &wy);
    g_host->clouds->set_wind(static_cast<float>(wx), static_cast<float>(wy));
    return clouds_wind(mrb, mrb_nil_value());
}

mrb_value clouds_shadow(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, g_host->world->cloud_shadow.strength); }

mrb_value clouds_set_shadow(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    if (v < 0 || v > 4) mrb_raise(mrb, E_ARGUMENT_ERROR, "shadow must be within 0..4");
    g_host->world->cloud_shadow.strength = static_cast<float>(v);
    return mrb_float_value(mrb, v);
}

mrb_value clouds_enabled(mrb_state*, mrb_value) { return mrb_bool_value(g_host->clouds->enabled); }

mrb_value clouds_set_enabled(mrb_state* mrb, mrb_value)
{
    mrb_bool on;
    mrb_get_args(mrb, "b", &on);
    g_host->clouds->enabled = on;
    return mrb_bool_value(on);
}

mrb_value clouds_count(mrb_state* mrb, mrb_value)
{
    const mrb_value v[3] = {mrb_int_value(mrb, static_cast<mrb_int>(g_host->clouds->cloud_count())),
                            mrb_int_value(mrb, static_cast<mrb_int>(g_host->clouds->puff_count())),
                            mrb_int_value(mrb, static_cast<mrb_int>(g_host->clouds->drawn_puffs()))};
    return mrb_ary_new_from_values(mrb, 3, v);
}

// -- World ---------------------------------------------------------------------
// The terrain and buildings: what the frustum leaves of them.

mrb_value world_culling(mrb_state*, mrb_value) { return mrb_bool_value(g_host->world->culling); }

mrb_value world_set_culling(mrb_state* mrb, mrb_value)
{
    mrb_bool on;
    mrb_get_args(mrb, "b", &on);
    g_host->world->culling = on;
    return mrb_bool_value(on);
}

mrb_value world_counts(mrb_state* mrb, mrb_value)
{
    const render::WorldStats& s = g_host->world->stats();
    const mrb_value v[8] = {
        mrb_int_value(mrb, static_cast<mrb_int>(s.terrain_triangles)), mrb_int_value(mrb, static_cast<mrb_int>(s.terrain_drawn)),
        mrb_int_value(mrb, s.terrain_draws), mrb_int_value(mrb, static_cast<mrb_int>(s.building_instances)),
        mrb_int_value(mrb, s.far_instances), mrb_int_value(mrb, s.near_instances),
        mrb_int_value(mrb, static_cast<mrb_int>(s.building_triangles)), mrb_int_value(mrb, s.building_draws)};
    return mrb_ary_new_from_values(mrb, 8, v);
}

// -- Trees ---------------------------------------------------------------------
// All live: what is drawn and how distant forests are thinned, and the shade.

mrb_value trees_enabled(mrb_state*, mrb_value) { return mrb_bool_value(g_host->trees->enabled); }

mrb_value trees_set_enabled(mrb_state* mrb, mrb_value)
{
    mrb_bool on;
    mrb_get_args(mrb, "b", &on);
    g_host->trees->enabled = on;
    return mrb_bool_value(on);
}

mrb_value trees_thin(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, g_host->trees->thin_distance); }

mrb_value trees_set_thin(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    if (v < 100 || v > 10000) mrb_raise(mrb, E_ARGUMENT_ERROR, "thin must be within 100..10000 m");
    g_host->trees->thin_distance = static_cast<float>(v);
    return mrb_float_value(mrb, v);
}

mrb_value trees_spread(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, g_host->trees->max_spread); }

mrb_value trees_set_spread(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    if (v < 1 || v > 6) mrb_raise(mrb, E_ARGUMENT_ERROR, "spread must be within 1..6");
    g_host->trees->max_spread = static_cast<float>(v);
    return mrb_float_value(mrb, v);
}

mrb_value trees_shadow(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, g_host->trees->shadow_strength); }

mrb_value trees_set_shadow(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    if (v < 0 || v > 1) mrb_raise(mrb, E_ARGUMENT_ERROR, "shadow must be within 0..1");
    g_host->trees->shadow_strength = static_cast<float>(v);
    return mrb_float_value(mrb, v);
}

// [in the world, drawn at LOD0, LOD1, LOD2, LOD3, triangles], last frame.
mrb_value trees_counts(mrb_state* mrb, mrb_value)
{
    const render::TreeStats& st = g_host->trees->stats();
    const mrb_value v[6] = {mrb_int_value(mrb, static_cast<mrb_int>(st.trees)),
                            mrb_int_value(mrb, st.drawn[0]), mrb_int_value(mrb, st.drawn[1]),
                            mrb_int_value(mrb, st.drawn[2]), mrb_int_value(mrb, st.drawn[3]),
                            mrb_int_value(mrb, static_cast<mrb_int>(st.triangles))};
    return mrb_ary_new_from_values(mrb, 6, v);
}

// -- Hubs ----------------------------------------------------------------------

// The hub at end i, as world/hub.h has its frame; raises if there is none.
world::HubFrame hub_frame(mrb_state* mrb, mrb_int i)
{
    const world::HubManifest* hubs = g_host->hubs;
    if (!hubs || hubs->ends.empty()) mrb_raise(mrb, E_RUNTIME_ERROR, "this world has no hubs");
    if (i < 0 || i >= static_cast<mrb_int>(hubs->ends.size())) mrb_raise(mrb, E_ARGUMENT_ERROR, "no such hub");
    const world::HubEnd& e = hubs->ends[static_cast<size_t>(i)];
    return {g_host->radius, e.apex_y, e.inward};
}

// Hub.__ends → [[name, inward, the Heat Works?], ...]
mrb_value hub_ends(mrb_state* mrb, mrb_value)
{
    mrb_value out = mrb_ary_new(mrb);
    if (g_host->hubs)
        for (const world::HubEnd& e : g_host->hubs->ends) {
            const mrb_value v[3] = {mrb_str_new_cstr(mrb, e.name.c_str()), mrb_int_value(mrb, e.inward),
                                    mrb_bool_value(e.works)};
            mrb_ary_push(mrb, out, mrb_ary_new_from_values(mrb, 3, v));
        }
    return out;
}

// Hub.__to_map(i, x, y, z) → [map x, y, alt]: a point in hub i's frame.
mrb_value hub_to_map(mrb_state* mrb, mrb_value)
{
    mrb_int   i;
    mrb_float x, y, z;
    mrb_get_args(mrb, "ifff", &i, &x, &y, &z);
    double mx, my, alt;
    hub_frame(mrb, i).to_map({x, y, z}, mx, my, alt);
    const mrb_value v[3] = {mrb_float_value(mrb, mx), mrb_float_value(mrb, my), mrb_float_value(mrb, alt)};
    return mrb_ary_new_from_values(mrb, 3, v);
}

// Hub.__place(i, x, y, z): the camera to a point in hub i's frame, all at once, since the camera's
// setters check each value against the others' old ones. Noclip is the caller's to set.
mrb_value hub_place(mrb_state* mrb, mrb_value self)
{
    mrb_value p = hub_to_map(mrb, self);
    g_host->cam->x   = world::wrap_x(mrb_float(mrb_ary_ref(mrb, p, 0)));
    g_host->cam->y   = mrb_float(mrb_ary_ref(mrb, p, 1));
    g_host->cam->alt = mrb_float(mrb_ary_ref(mrb, p, 2));
    return p;
}

// Hub.__to_start(i[, x, depth]) → yaw in degrees: the camera to the eyes of one standing where a
// walker starts in hub i's drum (its reception; the middle of its floor if it has none), looking the
// way they would; or at (x round its floor, depth in from the apex), looking deeper in.
mrb_value hub_to_start(mrb_state* mrb, mrb_value)
{
    mrb_int   i;
    mrb_float sx = 0, sd = 0;
    const mrb_int n = mrb_get_args(mrb, "i|ff", &i, &sx, &sd);
    hub_frame(mrb, i);   // raises for no such hub
    const game::HubSystem* hubs = g_host->hub_walk;
    if (!hubs || !hubs->enabled()) mrb_raise(mrb, E_RUNTIME_ERROR, "the hubs' interiors didn't load; nowhere to stand");
    if (i >= static_cast<mrb_int>(hubs->count())) mrb_raise(mrb, E_ARGUMENT_ERROR, "no drum there: the Heat Works");
    game::DrumPlace at{static_cast<int>(i), 0.0, 0.0, 0.0};
    double yaw = 0;
    const auto start = hubs->spawn();
    const int  inward = hubs->map(at.hub).inward;
    if (n == 3) {
        at.x = sx;
        at.y = inward * sd;
        yaw  = inward > 0 ? 0.0 : std::numbers::pi;
    } else if (start && start->at.hub == at.hub) {
        at  = start->at;
        yaw = start->yaw;
    } else {
        at.x = 0.25 * hubs->wrap(at.hub);      // between two doorways
        at.y = inward * 120.0;
        yaw  = inward > 0 ? 0.0 : std::numbers::pi;
    }
    at.alt = 0.02;
    double x, y, alt;
    hubs->to_map(at, x, y, alt);
    g_host->cam->x   = world::wrap_x(x);
    g_host->cam->y   = y;
    g_host->cam->alt = alt + game::k_eye_height;
    return mrb_float_value(mrb, yaw * 180.0 / std::numbers::pi);
}

// Hub.__look_dir(i, x, y, z) → [yaw, pitch] in degrees: the look from the camera at (x, y, z) in hub i's frame.
mrb_value hub_look_dir(mrb_state* mrb, mrb_value)
{
    mrb_int   i;
    mrb_float x, y, z;
    mrb_get_args(mrb, "ifff", &i, &x, &y, &z);
    const world::HubFrame f = hub_frame(mrb, i);
    const render::CameraPos& c = *g_host->cam;
    const world::HubPoint at = f.from_map(c.x, c.y, c.alt);
    double l[3];
    f.dir_to_local({x - at.x, y - at.y, z - at.z}, c.x, l);
    const double n = std::sqrt(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]);
    if (n < 1e-9) mrb_raise(mrb, E_ARGUMENT_ERROR, "that is where the camera is");
    const mrb_value v[2] = {mrb_float_value(mrb, std::atan2(l[0], l[1]) * 180.0 / std::numbers::pi),
                            mrb_float_value(mrb, std::asin(l[2] / n) * 180.0 / std::numbers::pi)};
    return mrb_ary_new_from_values(mrb, 2, v);
}

// Hub.__in_drum → whether one standing where the camera is would be in a drum's walkable space.
mrb_value hub_in_drum(mrb_state* mrb, mrb_value)
{
    const game::HubSystem* hubs = g_host->hub_walk;
    const render::CameraPos& c  = *g_host->cam;
    return mrb_bool_value(hubs && hubs->find(c.x, c.y, c.alt - game::k_eye_height).has_value());
}

// Hub.__from_map(i, x, y, alt) → [x, y, z] in hub i's frame.
mrb_value hub_from_map(mrb_state* mrb, mrb_value)
{
    mrb_int   i;
    mrb_float x, y, alt;
    mrb_get_args(mrb, "ifff", &i, &x, &y, &alt);
    const world::HubPoint p = hub_frame(mrb, i).from_map(x, y, alt);
    const mrb_value v[3] = {mrb_float_value(mrb, p.x), mrb_float_value(mrb, p.y), mrb_float_value(mrb, p.z)};
    return mrb_ary_new_from_values(mrb, 3, v);
}

// -- Trains --------------------------------------------------------------------

mrb_value trains_enabled(mrb_state*, mrb_value) { return mrb_bool_value(g_host->trains->enabled); }

mrb_value trains_set_enabled(mrb_state* mrb, mrb_value)
{
    mrb_bool on;
    mrb_get_args(mrb, "b", &on);
    g_host->trains->enabled = on;
    return mrb_bool_value(on);
}

mrb_value trains_rate(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, g_host->trains->rate); }

mrb_value trains_set_rate(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    if (!(v >= 0 && v <= 100)) mrb_raise(mrb, E_ARGUMENT_ERROR, "rate must be within 0..100 (0 holds the clock)");
    g_host->trains->rate = v;
    return mrb_float_value(mrb, v);
}

mrb_value trains_count(mrb_state* mrb, mrb_value)
{
    return mrb_int_value(mrb, static_cast<mrb_int>(g_host->trains->count()));
}

mrb_value trains_clock(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, g_host->trains->clock); }

mrb_value trains_set_clock(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    if (!(std::fabs(v) < 1e9)) mrb_raise(mrb, E_ARGUMENT_ERROR, "clock must be a number of seconds");
    if (g_host->net->in_session()) mrb_raise(mrb, E_RUNTIME_ERROR, "the server sets the trains' clock in a session");
    g_host->trains->clock = v;
    if (g_host->hub_clock) *g_host->hub_clock = v;
    if (g_host->craft_clock) *g_host->craft_clock = v;
    return mrb_float_value(mrb, v);
}

int arg_train(mrb_state* mrb)
{
    mrb_int k;
    mrb_get_args(mrb, "i", &k);
    if (k < 0 || k >= static_cast<mrb_int>(g_host->trains->count())) mrb_raise(mrb, E_ARGUMENT_ERROR, "no such train");
    return static_cast<int>(k);
}

// Trains.__spin → 1 where spinward is toward map +x, -1 where it is toward -x
mrb_value trains_spin(mrb_state* mrb, mrb_value) { return mrb_int_value(mrb, g_host->frame->spin < 0 ? -1 : 1); }

// Trains.__state(i) → [x, y, alt, along the axis?, m/s, heading, stopped?, seconds left, stop, Service]
mrb_value trains_state(mrb_state* mrb, mrb_value)
{
    const game::TrainState s = g_host->trains->state(arg_train(mrb), g_host->trains->clock);
    const mrb_value v[10] = {mrb_float_value(mrb, s.x), mrb_float_value(mrb, s.y), mrb_float_value(mrb, s.alt),
                            mrb_bool_value(s.axial), mrb_float_value(mrb, s.v), mrb_int_value(mrb, s.heading),
                            mrb_bool_value(s.stopped), mrb_float_value(mrb, s.left), mrb_int_value(mrb, s.stop),
                            mrb_int_value(mrb, static_cast<mrb_int>(s.service))};
    return mrb_ary_new_from_values(mrb, 10, v);
}

// Trains.nearest: to the camera, or nil if there are none.
mrb_value trains_nearest(mrb_state* mrb, mrb_value)
{
    int    best   = -1;
    double best_d = 1e300;
    for (int k = 0; k < static_cast<int>(g_host->trains->count()); ++k) {
        const game::TrainState s = g_host->trains->state(k, g_host->trains->clock);
        const double d = std::hypot(world::wrap_dx(s.x - g_host->cam->x), s.y - g_host->cam->y, s.alt - g_host->cam->alt);
        if (d < best_d) best = k, best_d = d;
    }
    return best < 0 ? mrb_nil_value() : mrb_int_value(mrb, best);
}

// Trains.__board(i): into its aisle, walking.
mrb_value trains_board(mrb_state* mrb, mrb_value)
{
    const int k = arg_train(mrb);
    require_player(mrb);
    if (!g_host->trains->enabled) mrb_raise(mrb, E_RUNTIME_ERROR, "the trains are off (Trains.enabled = true)");
    game::board_train(*g_host->registry, *g_host->player, g_host->radius, *g_host->trains, k);
    *g_host->noclip = false;
    follow_player();
    return mrb_int_value(mrb, k);
}

// -- Audio --------------------------------------------------------------------

audio::Settings* sound_settings() { return g_host->sound ? &g_host->sound->settings : nullptr; }

mrb_value audio_volume(mrb_state* mrb, mrb_value)
{
    const audio::Settings* s = sound_settings();
    return s ? mrb_float_value(mrb, s->master) : mrb_nil_value();
}

mrb_value audio_set_volume(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    if (audio::Settings* s = sound_settings()) s->master = std::clamp(static_cast<float>(v), 0.0f, 4.0f);
    return mrb_float_value(mrb, v);
}

mrb_value audio_music(mrb_state* mrb, mrb_value)
{
    const audio::Settings* s = sound_settings();
    return s ? mrb_float_value(mrb, s->music) : mrb_nil_value();
}

mrb_value audio_set_music(mrb_state* mrb, mrb_value)
{
    const mrb_float v = arg_float(mrb);
    if (audio::Settings* s = sound_settings()) s->music = std::clamp(static_cast<float>(v), 0.0f, 4.0f);
    return mrb_float_value(mrb, v);
}

mrb_value audio_mute(mrb_state*, mrb_value)
{
    const audio::Settings* s = sound_settings();
    return s ? mrb_bool_value(s->mute) : mrb_nil_value();
}

mrb_value audio_set_mute(mrb_state* mrb, mrb_value)
{
    mrb_bool on;
    mrb_get_args(mrb, "b", &on);
    if (audio::Settings* s = sound_settings()) s->mute = on;
    return mrb_bool_value(on);
}

mrb_value audio_status(mrb_state* mrb, mrb_value)
{
    if (!g_host->sound || !g_host->mixer) return mrb_str_new_cstr(mrb, "no audio output");
    const audio::Soundscape::Levels l = g_host->sound->levels();
    char device[160];
    std::snprintf(device, sizeof device, "%s", g_host->mixer->device_name().c_str());
    char buf[320];
    std::snprintf(buf, sizeof buf, "%s; beds: city %.2f, forest %.2f, terminal %.2f; wind %.2f; %d trains humming, "
                  "%d craft whining; people talking: a room %.2f, a street %.2f; %zu voices", device, l.city, l.forest, l.terminal, l.wind,
                  l.trains, l.crafts, l.room, l.street, l.voices);
    return mrb_str_new_cstr(mrb, buf);
}

// -- Hud ----------------------------------------------------------------------

// Water.near, Water.mirrors: the water near by drawn as such, and reflecting its banks; both true, false to compare.
mrb_value water_near(mrb_state*, mrb_value) { return mrb_bool_value(*g_host->water); }
mrb_value water_mirrors(mrb_state*, mrb_value) { return mrb_bool_value(*g_host->mirrors); }
mrb_value water_set_near(mrb_state* mrb, mrb_value)
{
    mrb_bool on;
    mrb_get_args(mrb, "b", &on);
    *g_host->water = on;
    return mrb_bool_value(on);
}
mrb_value water_set_mirrors(mrb_state* mrb, mrb_value)
{
    mrb_bool on;
    mrb_get_args(mrb, "b", &on);
    *g_host->mirrors = on;
    return mrb_bool_value(on);
}

mrb_value hud_telemetry(mrb_state*, mrb_value) { return mrb_bool_value(*g_host->telemetry); }

mrb_value hud_set_telemetry(mrb_state* mrb, mrb_value)
{
    mrb_bool on;
    mrb_get_args(mrb, "b", &on);
    *g_host->telemetry = on;
    return mrb_bool_value(on);
}

mrb_value hud_tablet(mrb_state*, mrb_value) { return mrb_bool_value(*g_host->tablet); }

mrb_value hud_set_tablet(mrb_state* mrb, mrb_value)
{
    mrb_bool on;
    mrb_get_args(mrb, "b", &on);
    *g_host->tablet = on;
    return mrb_bool_value(on);
}

mrb_value hud_map_across(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, *g_host->map_across); }

mrb_value hud_set_map_across(mrb_state* mrb, mrb_value)
{
    mrb_float metres;
    mrb_get_args(mrb, "f", &metres);
    if (!(metres >= 100.0 && metres <= 25000.0)) mrb_raise(mrb, E_ARGUMENT_ERROR, "metres across the map: 100 to 25000");
    *g_host->map_across = metres;
    return mrb_float_value(mrb, metres);
}

mrb_value hud_map_north(mrb_state*, mrb_value) { return mrb_bool_value(*g_host->map_north); }

mrb_value hud_set_map_north(mrb_state* mrb, mrb_value)
{
    mrb_bool on;
    mrb_get_args(mrb, "b", &on);
    *g_host->map_north = on;
    return mrb_bool_value(on);
}

// Hud.mark(x, y): a place on the tablet's map to be shown the way to; Hud.mark: no more.
mrb_value hud_mark(mrb_state* mrb, mrb_value self)
{
    mrb_float x = 0, y = 0;
    game::MapView& v = *g_host->map_view;
    v.marked = mrb_get_args(mrb, "|ff", &x, &y) == 2;
    if (v.marked) v.mark_x = x, v.mark_y = y;
    return self;
}

// Hud.map_look(dx, dy): the map moved so far off the player; Hud.map_look: back over them.
mrb_value hud_map_look(mrb_state* mrb, mrb_value self)
{
    mrb_float x = 0, y = 0;
    mrb_get_args(mrb, "|ff", &x, &y);
    g_host->map_view->dx = x, g_host->map_view->dy = y;
    return self;
}

// Trains.ride: the train the player is on, or nil.
mrb_value trains_ride(mrb_state* mrb, mrb_value)
{
    require_player(mrb);
    const game::Ride r = game::player_ride(*g_host->registry, *g_host->player);
    return r.train < 0 ? mrb_nil_value() : mrb_int_value(mrb, r.train);
}

// Player.seat → the seat they sit in, or nil. Craft.place → [x, y, z] in the cabin of the craft they ride, or nil.
mrb_value player_seat(mrb_state* mrb, mrb_value)
{
    require_player(mrb);
    const int k = game::player_seat(*g_host->registry, *g_host->player);
    return k < 0 ? mrb_nil_value() : mrb_int_value(mrb, k);
}

mrb_value craft_place(mrb_state* mrb, mrb_value)
{
    require_player(mrb);
    const game::CraftPlace p = game::player_craft(*g_host->registry, *g_host->player);
    if (p.craft < 0) return mrb_nil_value();
    const mrb_value v[3] = {mrb_float_value(mrb, p.x), mrb_float_value(mrb, p.y), mrb_float_value(mrb, p.z)};
    return mrb_ary_new_from_values(mrb, 3, v);
}

// Player.use: what E would do, if anything.
mrb_value player_use(mrb_state*, mrb_value)
{
    if (g_host->use) g_host->use();
    return mrb_nil_value();
}

// -- Story ---------------------------------------------------------------------

mrb_value story_start(mrb_state* mrb, mrb_value)
{
    require_player(mrb);
    if (!g_host->start_story || !g_host->start_story()) mrb_raise(mrb, E_RUNTIME_ERROR, "no story here: see stderr; and none in a session, nor in the other cylinder");
    follow_player();
    return mrb_true_value();
}

// Story.state → [node, who, line, [answer, ...]]; nil with nobody talking.
mrb_value story_state(mrb_state* mrb, mrb_value)
{
    const game::Talk* t = g_host->talk;
    if (!t || !t->active()) return mrb_nil_value();
    const mrb_value answers = mrb_ary_new(mrb);
    for (const game::TalkScene::Answer* a : t->answers()) mrb_ary_push(mrb, answers, mrb_str_new_cstr(mrb, a->text.c_str()));
    const mrb_value v[4] = {mrb_str_new_cstr(mrb, t->node().c_str()), mrb_str_new_cstr(mrb, t->speaker().c_str()),
                            mrb_str_new_cstr(mrb, t->line().c_str()), answers};
    return mrb_ary_new_from_values(mrb, 4, v);
}

mrb_value story_pick(mrb_state* mrb, mrb_value)
{
    mrb_int k;
    mrb_get_args(mrb, "i", &k);
    if (!g_host->talk || k < 1 || k > static_cast<mrb_int>(g_host->talk->answers().size())) mrb_raise(mrb, E_ARGUMENT_ERROR, "no such answer now");
    g_host->talk->pick(static_cast<size_t>(k - 1));
    return mrb_int_value(mrb, k);
}

// Story.point(n): puts the arrows on answer n.
mrb_value story_point(mrb_state* mrb, mrb_value)
{
    mrb_int k;
    mrb_get_args(mrb, "i", &k);
    if (g_host->talk_choice && k >= 1) *g_host->talk_choice = static_cast<int>(k - 1);
    return mrb_int_value(mrb, k);
}

mrb_value story_next(mrb_state*, mrb_value)
{
    if (g_host->talk) g_host->talk->go_on();
    return mrb_nil_value();
}

mrb_value story_marks(mrb_state* mrb, mrb_value)
{
    const mrb_value out = mrb_ary_new(mrb);
    if (g_host->story)
        for (const std::string& m : g_host->story->marks) mrb_ary_push(mrb, out, mrb_str_new_cstr(mrb, m.c_str()));
    return out;
}

// Story.mark(:has_heat_camera): as if a conversation had left it.
mrb_value story_mark(mrb_state* mrb, mrb_value)
{
    mrb_sym s;
    mrb_get_args(mrb, "n", &s);
    if (g_host->story) g_host->story->marks.insert(mrb_sym_name(mrb, s));
    return story_marks(mrb, mrb_nil_value());
}

mrb_value story_claims(mrb_state* mrb, mrb_value)
{
    const mrb_value out = mrb_ary_new(mrb);
    if (g_host->story)
        for (const game::Claim& c : g_host->story->claims) {
            const std::string who = c.kind == game::Claim::Kind::Said ? g_host->story->teller(c) : c.kind == game::Claim::Kind::Seen ? "Seen" : "?";
            mrb_ary_push(mrb, out, mrb_str_new_cstr(mrb, (who + ": " + c.text + (c.id.empty() ? "" : " (" + c.id + ")")).c_str()));
        }
    return out;
}

mrb_value cellar_to(mrb_state* mrb, bool down);

// Story.order: the first work order, without the flight down to it: before the lift, at its address.
mrb_value story_order(mrb_state* mrb, mrb_value)
{
    require_player(mrb);
    if (!g_host->give_order || !g_host->give_order()) mrb_raise(mrb, E_RUNTIME_ERROR, "no first work order in this world");
    *g_host->cam = {g_host->map_view->mark_x, g_host->map_view->mark_y, 1.5};
    return cellar_to(mrb, false);
}

// Story.look(:gauge): looks at something in the first cellar, wherever one is.
mrb_value story_look(mrb_state* mrb, mrb_value)
{
    mrb_sym what;
    mrb_get_args(mrb, "n", &what);
    if (!g_host->look_at || !g_host->look_at(mrb_sym2name(mrb, what))) mrb_raise(mrb, E_ARGUMENT_ERROR, "nothing of that name there");
    return mrb_true_value();
}

// Story.talk(:hanne): to somebody who waits in the hub, wherever one is.
mrb_value story_talk(mrb_state* mrb, mrb_value)
{
    mrb_sym who;
    mrb_get_args(mrb, "n", &who);
    if (!g_host->talk_to || !g_host->talk_to(mrb_sym2name(mrb, who))) mrb_raise(mrb, E_ARGUMENT_ERROR, "nobody of that name to talk to");
    return mrb_true_value();
}

// Story.compare(:frost, :order) → what the two make one ask, or nil.
mrb_value story_compare(mrb_state* mrb, mrb_value)
{
    mrb_sym a, b;
    mrb_get_args(mrb, "nn", &a, &b);
    std::string text;
    const std::string one = mrb_sym2name(mrb, a), other = mrb_sym2name(mrb, b);
    if (!g_host->notebook || !g_host->story || !g_host->notebook->compare(*g_host->story, one, other, g_host->trains ? g_host->trains->clock : 0, &text))
        return mrb_nil_value();
    return mrb_str_new_cstr(mrb, text.c_str());
}

// -- Saved games ------------------------------------------------------------------

// Save.write, Save.write("a name") → the name it is saved under.
mrb_value save_write(mrb_state* mrb, mrb_value)
{
    const char* text = "";
    mrb_get_args(mrb, "|z", &text);
    require_player(mrb);
    std::string name = text, why = g_host->save_game ? g_host->save_game(name) : "no saves here";
    if (!why.empty()) mrb_raise(mrb, E_RUNTIME_ERROR, why.c_str());
    return mrb_str_new_cstr(mrb, name.c_str());
}

// Save.load("a name"): the newest of that name.
mrb_value save_load(mrb_state* mrb, mrb_value)
{
    const char* text;
    mrb_get_args(mrb, "z", &text);
    require_player(mrb);
    const std::string why = g_host->load_game ? g_host->load_game(text) : "no saves here";
    if (!why.empty()) mrb_raise(mrb, E_RUNTIME_ERROR, why.c_str());
    return mrb_true_value();
}

// Save.list → [name, where], the newest first.
mrb_value save_list(mrb_state* mrb, mrb_value)
{
    const mrb_value out = mrb_ary_new(mrb);
    if (g_host->saves)
        for (const game::Saves::Entry& e : g_host->saves->list()) {
            const mrb_value v[2] = {mrb_str_new_cstr(mrb, e.game.name.c_str()), mrb_str_new_cstr(mrb, e.game.where.c_str())};
            mrb_ary_push(mrb, out, mrb_ary_new_from_values(mrb, 2, v));
        }
    return out;
}

mrb_value hud_notebook(mrb_state*, mrb_value) { return mrb_bool_value(g_host->notebook_page && *g_host->notebook_page); }

mrb_value hud_set_notebook(mrb_state* mrb, mrb_value)
{
    mrb_bool on;
    mrb_get_args(mrb, "b", &on);
    if (g_host->notebook_page) *g_host->notebook_page = on;
    return mrb_bool_value(on);
}

// Hud.note(n): the notebook's nth entry selected.
mrb_value hud_note(mrb_state* mrb, mrb_value)
{
    mrb_int k;
    mrb_get_args(mrb, "i", &k);
    if (g_host->notebook && k >= 1) g_host->notebook->selected = static_cast<size_t>(k - 1);
    return mrb_int_value(mrb, k);
}

// -- Cellars ------------------------------------------------------------------------

// Cellar.go: down to the nearest skyscraper's, in its lift; Cellar.go(right, ahead, turn): so many metres from there, as one
// faces coming out of it, and turned so many degrees. Cellar.up: before that lift, in the lobby.
mrb_value cellar_to(mrb_state* mrb, bool down)
{
    require_player(mrb);
    mrb_float right = 0, ahead = 0, turn = 0;
    if (down) mrb_get_args(mrb, "|fff", &right, &ahead, &turn);
    const render::CameraPos& c = *g_host->cam;
    const int                k = g_host->cellars ? g_host->cellars->nearest(c.x, c.y) : -1;
    if (k < 0) mrb_raise(mrb, E_RUNTIME_ERROR, "no cellars in this world");
    const auto   to = down ? g_host->cellars->car(k) : g_host->cellars->lobby(k);
    const double sn = std::sin(to.yaw), cs = std::cos(to.yaw);
    game::place_player(*g_host->registry, *g_host->player, g_host->radius, to.x + cs * right + sn * ahead, to.y - sn * right + cs * ahead, to.alt + 0.02);
    *g_host->yaw    = static_cast<float>(std::remainder(to.yaw + turn * 3.14159265358979 / 180.0, 2 * 3.14159265358979));
    *g_host->pitch  = 0.0f;
    *g_host->noclip = false;
    follow_player();
    return mrb_int_value(mrb, k);
}
mrb_value cellar_go(mrb_state* mrb, mrb_value) { return cellar_to(mrb, true); }
mrb_value cellar_up(mrb_state* mrb, mrb_value) { return cellar_to(mrb, false); }

// Cellar.in: the one the camera is in, or nil.
mrb_value cellar_in(mrb_state* mrb, mrb_value)
{
    const int k = g_host->cellars ? g_host->cellars->in(g_host->cam->x, g_host->cam->y, g_host->cam->alt) : -1;
    return k < 0 ? mrb_nil_value() : mrb_int_value(mrb, k);
}

// -- Craft --------------------------------------------------------------------

bool craft_ready() { return g_host->craft && g_host->craft->enabled(); }

mrb_value craft_count(mrb_state* mrb, mrb_value)
{
    return mrb_int_value(mrb, craft_ready() ? static_cast<mrb_int>(g_host->craft->count()) : 0);
}

mrb_value craft_cycle(mrb_state* mrb, mrb_value)
{
    return mrb_float_value(mrb, craft_ready() ? g_host->craft->cycle() : 0.0);
}

int arg_craft(mrb_state* mrb)
{
    mrb_int k;
    mrb_get_args(mrb, "i", &k);
    if (!craft_ready()) mrb_raise(mrb, E_RUNTIME_ERROR, "no craft in this world (assets/models/craft, the manifest's hubs.flights)");
    if (k < 0 || k >= static_cast<mrb_int>(g_host->craft->count())) mrb_raise(mrb, E_ARGUMENT_ERROR, "no such craft");
    return static_cast<int>(k);
}

// Craft.__state(i) → [phase (game::CraftPhase), seconds left in it, pad (-1: none), map x, y, alt of its feet,
// what it does (game::CraftService)]
mrb_value craft_state(mrb_state* mrb, mrb_value)
{
    const int k = arg_craft(mrb);
    const game::CraftSystem& c = *g_host->craft;
    double left = 0;
    const game::CraftPhase ph = c.phase(k, c.clock, &left);
    const game::CraftPose  p  = c.pose(k, c.clock);
    double x, y, alt;
    c.frame().to_map({p.o[0], p.o[1], p.o[2]}, x, y, alt);
    const mrb_value v[7] = {mrb_int_value(mrb, static_cast<mrb_int>(ph)), mrb_float_value(mrb, left),
                            mrb_int_value(mrb, c.pad(k)), mrb_float_value(mrb, x), mrb_float_value(mrb, y),
                            mrb_float_value(mrb, alt), mrb_int_value(mrb, static_cast<mrb_int>(c.service(k)))};
    return mrb_ary_new_from_values(mrb, 7, v);
}

// Craft.__times(i) → [its release, then each phase of its day from there and its length, s, by turns].
mrb_value craft_times(mrb_state* mrb, mrb_value)
{
    const int k = arg_craft(mrb);
    const game::CraftSystem& c = *g_host->craft;
    const mrb_value out = mrb_ary_new(mrb);
    mrb_ary_push(mrb, out, mrb_float_value(mrb, c.release(k)));
    for (const game::CraftSystem::Leg& l : c.day(k)) {
        mrb_ary_push(mrb, out, mrb_int_value(mrb, static_cast<mrb_int>(l.phase)));
        mrb_ary_push(mrb, out, mrb_float_value(mrb, l.time));
    }
    return out;
}

// Craft.__hub(i) → [x, y, z]: its middle in the north hub's frame, now.
mrb_value craft_hub(mrb_state* mrb, mrb_value)
{
    const int k = arg_craft(mrb);
    const game::CraftSystem& c = *g_host->craft;
    const game::CraftPose p = c.pose(k, c.clock);
    const double mid[3] = {0.0, 0.0, c.shape(k).middle};
    const world::HubPoint q = game::CraftSystem::to_hub(p, mid);
    return vec3_value(mrb, q.x, q.y, q.z);
}

// Craft.__pose(i) → [o, right, fwd, up], each [x, y, z] in the north hub's frame, now.
mrb_value craft_pose(mrb_state* mrb, mrb_value)
{
    const int k = arg_craft(mrb);
    const game::CraftPose p = g_host->craft->pose(k, g_host->craft->clock);
    const mrb_value v[4] = {vec3_value(mrb, p.o[0], p.o[1], p.o[2]), vec3_value(mrb, p.right[0], p.right[1], p.right[2]),
                            vec3_value(mrb, p.fwd[0], p.fwd[1], p.fwd[2]), vec3_value(mrb, p.up[0], p.up[1], p.up[2])};
    return mrb_ary_new_from_values(mrb, 4, v);
}

// Craft.__board(i): standing in its aisle, facing its nose.
mrb_value craft_board(mrb_state* mrb, mrb_value)
{
    const int k = arg_craft(mrb);
    require_player(mrb);
    const world::CraftShape& s = g_host->craft->shape(k);
    game::board_craft(*g_host->registry, *g_host->player, g_host->radius, *g_host->craft,
                      {k, s.aisle[0], s.aisle[1], s.aisle[2]});
    *g_host->noclip = false;
    *g_host->yaw    = 0.0f;
    *g_host->pitch  = 0.0f;
    follow_player();
    return mrb_int_value(mrb, k);
}

mrb_value craft_ride(mrb_state* mrb, mrb_value)
{
    require_player(mrb);
    const game::CraftPlace r = game::player_craft(*g_host->registry, *g_host->player);
    return r.craft < 0 ? mrb_nil_value() : mrb_int_value(mrb, r.craft);
}

// Trains.drawn → cars last frame at LOD0, LOD1, LOD2, LOD3, and triangles.
mrb_value trains_drawn(mrb_state* mrb, mrb_value)
{
    const render::TrainStats& st = g_host->train_models->stats();
    const mrb_value v[5] = {mrb_int_value(mrb, st.drawn[0]), mrb_int_value(mrb, st.drawn[1]),
                            mrb_int_value(mrb, st.drawn[2]), mrb_int_value(mrb, st.drawn[3]),
                            mrb_int_value(mrb, static_cast<mrb_int>(st.triangles))};
    return mrb_ary_new_from_values(mrb, 5, v);
}

// -- Multiplayer ---------------------------------------------------------------
// Players are referred to by colour index (net::PlayerColor order); the Ruby side
// wraps them in PlayerRef objects.

mrb_value net_status(mrb_state* mrb, mrb_value) { return mrb_str_new_cstr(mrb, g_host->net->describe().c_str()); }

mrb_value net_me_color(mrb_state* mrb, mrb_value)
{
    if (!g_host->net->in_session()) return mrb_nil_value();
    return mrb_int_value(mrb, static_cast<mrb_int>(*g_host->net->color()));
}

net::PlayerColor arg_color(mrb_state* mrb)
{
    mrb_int c;
    mrb_get_args(mrb, "i", &c);
    if (c < 0 || c >= net::k_max_players) mrb_raise(mrb, E_ARGUMENT_ERROR, "no such player colour");
    return static_cast<net::PlayerColor>(c);
}

// That player's state in map metres, also when they ride a train.
std::optional<net::PlayerState> remote_on_map(net::PlayerColor c)
{
    auto st = g_host->net->remote(c, *g_host->net_time);
    if (st && st->train >= static_cast<int>(g_host->trains->count())) return std::nullopt;
    if (st && st->train >= 0) g_host->trains->rider_to_map(st->train, {st->x, st->y, st->alt}, st->x, st->y, st->alt);
    return st;
}

// __net_state(color) → [x, y, alt, yaw, pitch, vx, vy, vz, grounded, noclip] or nil
// (degrees for the angles), as this client currently draws that player.
mrb_value net_state(mrb_state* mrb, mrb_value)
{
    const net::PlayerColor c = arg_color(mrb);
    const auto st = remote_on_map(c);
    if (!st) return mrb_nil_value();
    const mrb_value v[10] = {mrb_float_value(mrb, st->x), mrb_float_value(mrb, st->y),
                             mrb_float_value(mrb, st->alt), mrb_float_value(mrb, bx::toDeg(st->yaw)),
                             mrb_float_value(mrb, bx::toDeg(st->pitch)), mrb_float_value(mrb, st->vel[0]),
                             mrb_float_value(mrb, st->vel[1]), mrb_float_value(mrb, st->vel[2]),
                             mrb_bool_value(st->flags & net::k_flag_grounded),
                             mrb_bool_value(st->flags & net::k_flag_noclip)};
    return mrb_ary_new_from_values(mrb, 10, v);
}

// __teleport_near(color): put this player next to another one, facing them.
// Tries a step behind them, then to either side, then in front, keeping only
// spots on the same floor with room for the capsule; failing all of those,
// their own spot (players don't collide with each other). A player flying in
// noclip is joined in noclip.
mrb_value net_teleport_near(mrb_state* mrb, mrb_value)
{
    const net::PlayerColor c = arg_color(mrb);
    require_player(mrb);
    const auto found = remote_on_map(c);
    if (!found) mrb_raise(mrb, E_RUNTIME_ERROR, "that player is not in the game");
    const net::PlayerState t = *found;
    const double R = g_host->radius;

    if (t.flags & net::k_flag_noclip) {
        *g_host->noclip = true;
        *g_host->cam    = {world::wrap_x(t.x - 2.0 * std::sin(t.yaw)), t.y - 2.0 * std::cos(t.yaw),
                           t.alt + game::k_eye_height};
        *g_host->yaw    = t.yaw;
        return vec3_value(mrb, g_host->cam->x, g_host->cam->y, g_host->cam->alt - game::k_eye_height);
    }

    // No mrb_raise past this point: the scratch vector has a destructor.
    constexpr double k_gap = 1.5;   // m between capsule centres
    const double fx = std::sin(t.yaw), fy = std::cos(t.yaw);
    const double offsets[4][2] = {{-fx, -fy}, {fy, -fx}, {-fy, fx}, {fx, fy}};   // behind, right, left, front
    const ecs::CapsuleCollider cap;
    const physics::CapsuleShape shape{cap.radius, cap.height};
    std::vector<physics::Tri> tris;

    double px = t.x, py = t.y, palt = t.alt;
    for (const auto& o : offsets) {
        const double cx = world::wrap_x(t.x + k_gap * o[0]);
        const double cy = t.y + k_gap * o[1];
        double alt = t.alt;
        tris.clear();
        if (t.train >= 0) {        // aboard: the same floor, if that is still in the train
            const game::TrainState s = g_host->trains->state(t.train, g_host->trains->clock);
            if (!g_host->trains->holds(t.train, game::TrainSystem::to_local(s, cx, cy, t.alt), -double{cap.radius})) continue;
            g_host->trains->gather(t.train, s, cx, cy, alt, 1.5f, tris);
        } else {
            const auto hit = g_host->collision->raycast_down(cx, cy, t.alt + 1.0);
            if (!hit || std::fabs(hit->alt - t.alt) > 0.6) continue;   // a wall, a drop or a ledge
            alt = hit->alt;
        }
        alt += 0.02;
        g_host->collision->gather(cx, cy, alt, 1.5f, tris);
        if (physics::capsule_penetration(tris, shape) > 1e-3f) continue;
        px = cx, py = cy, palt = alt;
        break;
    }
    game::place_player(*g_host->registry, *g_host->player, R, px, py, palt, g_host->trains);
    *g_host->noclip = false;
    follow_player();
    // Face them; when standing on their spot, look where they look.
    const double dx = world::wrap_dx(t.x - px), dy = t.y - py;
    *g_host->yaw = dx * dx + dy * dy > 0.01 ? static_cast<float>(std::atan2(dx, dy)) : t.yaw;
    return vec3_value(mrb, px, py, palt);
}

// -- Misc --------------------------------------------------------------------

mrb_value screenshot(mrb_state* mrb, mrb_value)
{
    const char* path;
    mrb_get_args(mrb, "z", &path);
    // bgfx copies the path; the PNG is written by the callback a frame or two later.
    bgfx::requestScreenShot(BGFX_INVALID_HANDLE, path);
    return mrb_str_new_cstr(mrb, path);
}

mrb_value quit(mrb_state*, mrb_value)
{
    *g_host->running = false;
    return mrb_nil_value();
}

mrb_value clear(mrb_state* mrb, mrb_value)
{
    static_cast<Console*>(mrb->ud)->clear();
    return mrb_nil_value();
}

void define_accessor(mrb_state* mrb, RClass* mod, const char* name, mrb_func_t get, mrb_func_t set)
{
    char setter[32];
    snprintf(setter, sizeof(setter), "%s=", name);
    mrb_define_module_function(mrb, mod, name, get, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, mod, setter, set, MRB_ARGS_REQ(1));
}

// Helpers that are easier to write in Ruby than against the C API.
constexpr const char* k_ruby_helpers = R"RUBY(
module Camera
  def self.pos
    [x, y, alt]
  end

  def self.inspect
    format("#<Camera x=%.1f y=%.1f alt=%.1f yaw=%.1f pitch=%.1f speed=%.1f>",
           x, y, alt, yaw, pitch, speed)
  end
end

module Player
  # Holds the movement keys for one until the next call: Player.hold(forward: 1, sprint: true); Player.hold lets go.
  # rise: 1 up, -1 down, swimming.
  def self.hold(forward: 0, right: 0, rise: 0, sprint: false)
    __hold(forward, right, rise, sprint)
    self
  end
  def self.simulate(seconds, forward: 0, right: 0, sprint: false, jump: false)
    __simulate(seconds, forward, right, sprint, jump)
    self
  end

  def self.inspect
    x, y, alt = pos
    vx, vy, vz = vel
    format("#<Player x=%.2f y=%.2f alt=%.2f v=(%.2f, %.2f, %.2f) %s%s>",
           x, y, alt, vx, vy, vz, grounded? ? "grounded" : "airborne", noclip ? " noclip" : "")
  end
end

module Clouds
  def self.inspect
    clouds, puffs, drawn = counts
    wx, wy = wind
    format("#<Clouds %d clouds, %d puffs (%d drawn) coverage=%.2f alt=%.0f lean=%.2f " \
           "wind=(%.1f, %.1f) shadow=%.2f seed=%d%s>",
           clouds, puffs, drawn, coverage, alt, lean, wx, wy, shadow, seed, enabled ? "" : " off")
  end
end

module World
  def self.inspect
    tris, drawn, tdraws, n, far, near, near_tris, bdraws = counts
    format("#<World terrain %.2fM of %.2fM tris in %d draws, buildings %d far + %d near (%.2fM tris) of %d in %d draws%s>",
           drawn / 1.0e6, tris / 1.0e6, tdraws, far, near, near_tris / 1.0e6, n, bdraws, culling ? "" : ", not culled")
  end
end

module Trees
  def self.inspect
    n, l0, l1, l2, l3, tris = counts
    format("#<Trees %d, drawn %d / %d / %d / %d (%.2fM tris) thin=%.0f spread=%.1f shadow=%.2f%s>",
           n, l0, l1, l2, l3, tris / 1.0e6, thin, spread, shadow, enabled ? "" : " off")
  end
end

module Trains
  KINDS = [:loop, :local, :express]

  def self.board(i = nearest)
    __board(i)
    state(i)
  end

  # Those of one of the KINDS.
  def self.all(kind) = (0...count).select { |i| KINDS[__state(i)[9]] == kind }

  def self.state(i = ride || nearest)
    x, y, alt, axial, v, heading, stopped, left, stop, service = __state(i)
    way = if axial then heading > 0 ? "up the axis" : "down the axis"
          else heading * __spin > 0 ? "spinward" : "anti-spinward" end
    doing = if stopped then format("at stop %d, leaves in %.0f s", stop, left)
            else format("%.0f km/h, at stop %d in %.0f s", v.abs * 3.6, stop, left) end
    format("%s %d: x=%.1f y=%.1f alt=%.1f %s, %s", KINDS[service], i, x, y, alt, way, doing)
  end

  def self.inspect
    l0, l1, l2, l3, tris = drawn
    format("#<Trains %d, clock=%.1f, cars drawn %d / %d / %d / %d (%.0fk tris)%s%s>", count, clock, l0, l1, l2, l3,
           tris / 1000.0, ride ? format(", riding %d", ride) : "", enabled ? "" : " off")
  end
end

module Craft
  PHASES   = [:bay, :drop, :out, :pad, :back, :axis, :dock, :berth, :arrive, :lounge, :depart, :away]
  SERVICES = [:pads, :direct, :shuttle, :ferry]     # hub to a north pad; hub to the gallery; a south pad to the gallery; between the cylinders

  # Its day from its release: [[phase, seconds], ...].
  def self.day(i)
    t = __times(i)
    (0...t.size / 2).map { |k| [PHASES[t[2 * k + 1]], t[2 * k + 2]] }
  end

  # The clock at which craft i is `secs` into `phase` of its day; Craft.show(i, :pad, 10) sets it
  # (offline, through Trains.clock: everything runs by it).
  def self.time(i, phase, secs = 0)
    t = __times(i)[0]
    day(i).each do |ph, long|
      return t + secs if ph == phase
      t += long
    end
    raise ArgumentError, "craft #{i}'s phases are #{day(i).map { |ph, _| ph }.inspect}"
  end

  # The one between the cylinders: Craft.show(Craft.ferry, :lounge, 10). Nil in a world without it.
  def self.ferry = on(:ferry)[0]

  # The craft that do that: Craft.on(:direct), Craft.on(:shuttle).
  def self.on(service) = (0...count).select { |i| SERVICES[__state(i)[6]] == service }

  def self.show(i, phase, secs = 0)
    Trains.clock = time(i, phase, secs)
    state(i)
  end

  # Its middle in the north hub's frame, for Hub.look_at(:north, *Craft.where(i)).
  def self.where(i = ride || 0) = __hub(i)

  def self.board(i = 0)
    __board(i)
    state(i)
  end

  def self.state(i = ride || 0)
    phase, left, pad, x, y, alt, service = __state(i)
    format("craft %d (%s)%s: %s for %.0f s more; x=%.1f y=%.1f alt=%.1f", i, SERVICES[service],
           pad < 0 ? "" : ", pad #{pad}", PHASES[phase], left, x, y, alt)
  end

  def self.inspect
    return "#<Craft none in this world>" if count.zero?
    format("#<Craft %d, a cycle of %.0f s: %s>", count, cycle, (0...count).map { |i| PHASES[__state(i)[0]] }.join(" "))
  end
end

# A film (--film): its script gives Film.path a block, called with the moment, in seconds from the first
# frame (from -1: the lead-in), before every picture, to set the clock and place the camera.
module Film
  def self.path(&block) @path = block end

  def self.__frame(t) @path.call(t) if @path end

  # Smoothly from 0 to 1 as t goes from a to b.
  def self.ease(t, a, b)
    u = (t - a) / (b - a).to_f
    u = 0.0 if u < 0
    u = 1.0 if u > 1
    u * u * (3 - 2 * u)
  end

  # A smooth curve through keys, [[t, a, b, ...], ...]: the values at t, still before the first and after the last.
  def self.curve(keys, t)
    return keys[0][1..-1] if t <= keys[0][0]
    return keys[-1][1..-1] if t >= keys[-1][0]
    k = 0
    k += 1 while t > keys[k + 1][0]
    a, b = keys[k], keys[k + 1]
    h = (b[0] - a[0]).to_f
    u = (t - a[0]) / h
    slope = lambda do |i, c|
      next 0.0 if i == 0 || i == keys.size - 1
      (keys[i + 1][c] - keys[i - 1][c]) / (keys[i + 1][0] - keys[i - 1][0]).to_f
    end
    (1...a.size).map do |c|
      p, q, m, n = a[c], b[c], slope.call(k, c) * h, slope.call(k + 1, c) * h
      p + u * (m + u * (3 * (q - p) - 2 * m - n + u * (2 * (p - q) + m + n)))
    end
  end
end

# The tools the player has. Tools.telescope = true switches one on, whatever the story says; Tools.all = true all of them;
# Tools.story leaves it to the story again.
module Tools
  def self.names() __list.map { |t| t[0].to_sym } end

  def self.all=(on)
    names.each_index { |i| __switch(i, on ? true : false) }
  end

  class << self
    Tools.__list.each_with_index do |t, i|
      define_method(t[0].to_sym) { Tools.__list[i][1] }
      define_method((t[0] + "=").to_sym) { |on| Tools.__switch(i, on ? true : false) }
    end
  end

  def self.inspect
    "#<Tools " + __list.map { |key, has, switched, built|
      "#{key}: #{has ? "on" : "off"}#{" (switched)" if switched}#{" (not built yet)" unless built}" }.join(", ") + ">"
  end
end

module Throw
  def self.kinds() __kinds.map { |k| k.tr(" ", "_").to_sym } end

  def self.index(kind)
    kinds.index(kind.to_sym) or raise ArgumentError, "can't throw #{kind.inspect}; there are #{kinds.inspect}"
  end

  # The way one looks, at `power` (0..1) of the hardest one can throw it.
  def self.it(kind = :ball, power = 1.0) __at(index(kind), power.to_f) end

  # Lets one go at map (x, y, alt), by default 2 m ahead at eye height, moving at (vx, vy, vz).
  def self.drop(kind = :ball, x = nil, y = nil, alt = nil, vx = 0, vy = 0, vz = 0)
    cx, cy, calt = Camera.pos
    a = Camera.yaw * Math::PI / 180
    __put(index(kind), (x || cx + 2 * Math.sin(a)).to_f, (y || cy + 2 * Math.cos(a)).to_f, (alt || calt).to_f, vx.to_f, vy.to_f, vz.to_f)
  end

  def self.inspect
    all = list
    return "#<Throw nothing in the air or on the ground; Throw.it(#{kinds.map(&:inspect).join(" | ")}, power)>" if all.empty?
    (["#<Throw #{all.size}>"] + all.last(8).map { |n, x, y, alt, vx, vy, vz|
      format("%-10s x=%.1f y=%.1f alt=%.2f  v=(%.1f, %.1f, %.1f)", n, x, y, alt, vx, vy, vz) }).join("\n  ")
  end
end

module Hub
  def self.names() __ends.map { |name, _| name.to_sym } end

  def self.index(where)
    i = names.index(where.to_sym)
    raise ArgumentError, "no hub #{where.inspect}; there are #{names.inspect}" unless i
    i
  end

  # To a hub's drum: walking, one stands in its reception, looking at the hangar's doorway. At the south
  # end, where there is none, into the Heat Works' gallery, next to weightless, looking at the city. With z,
  # the camera to (x, y, z) in the hub's frame instead,
  # z metres in from the apex along the axis and x and y across it, looking along the axis into the
  # habitat; in noclip unless one would stand in the drum there, since only the drums are walkable.
  def self.go(where = :north, z = nil, x = 0.0, y = -46.35)
    i = index(where)
    if z.nil? && __ends[i][2]
      __place(i, 0.0, -45.85, 121.0)       # its eyes 1.65 m over the gallery's floor
      Player.noclip = false
      look(__ends[i][1] > 0 ? 0 : 180, 0)
    elsif z
      __place(i, x.to_f, y.to_f, z.to_f)
      Player.noclip = true unless __in_drum
      look(__ends[i][1] > 0 ? 0 : 180, 0)
    else
      look(__to_start(i), 0)
    end
    where
  end

  # Standing in a hub's drum at x metres round its floor (spinward, from the first doorway's middle
  # line) and `depth` metres in from the apex, looking deeper in.
  def self.stand(where, x, depth)
    look(__to_start(index(where), x.to_f, depth.to_f), 0)
    where
  end

  # Looks from the camera at (x, y, z) in a hub's frame.
  def self.look_at(where, x, y, z)
    look(*__look_dir(index(where), x.to_f, y.to_f, z.to_f))
    where
  end

  # The camera in the nearer hub's frame: [name, x, y, z].
  def self.where
    x, y, alt = Camera.pos
    best = names.each_index.map { |i| [names[i], *__from_map(i, x, y, alt)] }.min_by { |_, hx, hy, hz| hz.abs }
    best
  end

  def self.inspect
    return "#<Hub none in this world>" if names.empty?
    name, x, y, z = where
    format("#<Hub %s; the camera %.1f m from the %s hub's axis, %.1f m in from its apex>", names.join(", "),
           Math.sqrt(x * x + y * y), name, z)
  end
end

module Beacons
  def self.inspect
    format("#<Beacons %d drawn, scale=%.2f (strength %.2f from the light)%s>",
           drawn, scale, Light.beacons, enabled ? "" : " off")
  end
end

module Fog
  def self.inspect
    format("#<Fog pressure=%g atm aerosol=%g/m visibility=%.0f km color=%s>", pressure, aerosol, visibility, color)
  end
end

module Light
  def self.inspect
    fading = fade_left > 0 ? format(", fading (%.1f s left)", fade_left) : ""
    format("#<Light %s color=%s saturation=%.2f mist=%g air=%.2f beacons=%.2f%s>",
           mode, color, saturation, mist, air, beacons, fading)
  end

  def self.mode=(m)
    fade_to(m, 0)
  end

  # Light.night, or Light.night(30) to fade there over 30 s.
  def self.dawn(seconds = 0);  fade_to(:dawn, seconds);  end
  def self.day(seconds = 0);   fade_to(:day, seconds);   end
  def self.dusk(seconds = 0);  fade_to(:dusk, seconds);  end
  def self.night(seconds = 0); fade_to(:night, seconds); end
end

# A player in a multiplayer session, by colour, or this player (me). Reading a
# position raises if that player isn't in the game.
class PlayerRef
  COLORS = %w[BLUE GREEN RED YELLOW]   # net::PlayerColor order

  attr_reader :index   # colour index, nil for me

  def initialize(index) @index = index end
  def self.me() @me ||= new(nil) end

  def me?() @index.nil? || @index == __net_me_color end
  def color
    i = @index || __net_me_color
    i && COLORS[i]
  end
  def online?() @index.nil? || me? || !__net_state(@index).nil? end

  def state
    s = __net_state(@index)
    raise "#{color} is not in the game" unless s
    s
  end
  def pos() me? ? Player.pos : state[0, 3] end
  def vel() me? ? Player.vel : state[5, 3] end
  def yaw() me? ? Camera.yaw : state[3] end

  def inspect
    return format("#<me %s>", color || "(offline)") + " " + Player.inspect if me?
    s = __net_state(@index)
    return "#<#{color} not in the game>" unless s
    format("#<%s x=%.2f y=%.2f alt=%.2f yaw=%.0f v=(%.2f, %.2f, %.2f) %s%s>",
           color, s[0], s[1], s[2], s[3], s[5], s[6], s[7], s[8] ? "grounded" : "airborne", s[9] ? " noclip" : "")
  end
  def to_s() color || "me" end
end

# `teleport me Players.RED` parses as teleport(me(Players.RED)): me with a
# target names the move.
class Teleport
  attr_reader :who, :target
  def initialize(who, target) @who, @target = who, target end
end

def me(target = nil)
  target ? Teleport.new(PlayerRef.me, target) : PlayerRef.me
end

module Players
  def self.BLUE()   PlayerRef.new(0) end
  def self.GREEN()  PlayerRef.new(1) end
  def self.RED()    PlayerRef.new(2) end
  def self.YELLOW() PlayerRef.new(3) end
  def self.all() (0...4).map { |i| PlayerRef.new(i) }.select(&:online?) end
  def self.each(&b) all.each(&b) end
  def self.status() __net_status end
  def self.inspect
    (["#<Players #{status}>"] + all.map(&:inspect)).join("\n  ")
  end
end

module Streets
  def self.avenues() __strips.map { |s| s[2..-1] } end
  def self.ordinal(n)
    "#{n}#{(11..13).include?(n % 100) ? "th" : {1 => "st", 2 => "nd", 3 => "rd"}[n % 10] || "th"}"
  end
  def self.inspect
    __strips.map { |s| "#{s[0]}: #{s[2..-1].join(", ")}; to #{ordinal(s[1])} Street" }.join("\n")
  end
end

def teleport(*args)
  args = [args[0].who, args[0].target] if args.size == 1 && args[0].is_a?(Teleport)
  if args.any? { |a| a.is_a?(PlayerRef) }
    who, target = args.size == 1 ? [me, args[0]] : args
    unless args.size <= 2 && who.is_a?(PlayerRef) && target.is_a?(PlayerRef)
      raise ArgumentError, "usage: teleport(Players.RED) or teleport(me, Players.RED)"
    end
    raise ArgumentError, "you can only teleport yourself (me)" unless who.me?
    raise ArgumentError, "that's you" if target.me?
    raise ArgumentError, "#{target.color} is not in the game" unless target.online?
    __teleport_near(target.index)
    return me
  end
  # A crossing: teleport(:Asimov, 45), teleport "Hadfield Road & Armstrong Boulevard". (:45th isn't Ruby: a symbol can't start with a digit.)
  if args.any? { |a| a.is_a?(String) || a.is_a?(Symbol) }
    crossing, note = __street_go(args.join(args.size == 2 ? " & " : " "))
    puts note unless note.empty?
    return crossing
  end
  raise ArgumentError, "usage: teleport(x, y, alt = Camera.alt)" unless args.size == 2 || args.size == 3
  x, y, alt = args
  Camera.x = x
  Camera.y = y
  Camera.alt = alt || Camera.alt
  Camera
end

def look(yaw, pitch = Camera.pitch)
  Camera.yaw = yaw
  Camera.pitch = pitch
  Camera
end

def help
  puts <<~TEXT
    Camera                      position/orientation; Camera.x .y .alt .yaw .pitch .speed (all settable)
    Camera.pos                  [x, y, alt] in map metres (x wraps at the circumference)
    teleport(x, y, alt = cur)   move the camera (the player too, falling from there, unless noclip)
    teleport(:Asimov, 45)       stand at a street corner, under its sign (also: teleport "Hadfield & Armstrong")
    Streets                     the strips' avenues by name; Streets.here is the nearest crossing, anywhere
    teleport me, Players.RED    snap next to another player (also: teleport Players.RED)
    Players                     the session: Players.BLUE .GREEN .RED .YELLOW, .all, .status
    me                          you: me.color .pos .vel .yaw; Players.RED.pos etc. for others
    look(yaw, pitch = cur)      orient the camera, degrees (yaw 0 = along +Y)
    Player                      Player.pos .vel (map metres, feet), .grounded?, .noclip (settable; F key)
    Player.drop(x, y)           put the player on the nearest street near (x, y)
    Player.floating?            beside the axis; Player.push (E there, off what is in reach), Player.roll(degrees) (R)
    Tools                       what the player has; Tools.wingsuit = true  .heat_camera .telescope .antenna  Tools.all = true switch them,
                                whatever the story says; Tools.story leaves it to the story again
    Player.suit = true          the wingsuit on (Q; only in the air) / off
    Camera.fov = 40             the lens, degrees top to bottom (70); Camera.look_at(x, y, alt) turns to a place
    Throw.it(kind, power)       throws one the way one looks (Throw.kinds; power 0..1); Throw.drop(kind) lets
                                one go ahead; Throw.list, Throw.clear
    Player.fly(height, speed)   in the wingsuit, height m (300) over here at speed m/s (40), the way one looks
    Player.simulate(secs, forward: 1, right: 0, sprint: false, jump: false)   run physics now
    Fog                         haze; Fog.pressure (atm) .aerosol (per m) .color (settable), .visibility, Fog.reset
    Fog.pressure = 0            clear the air (and Fog.aerosol = 0); 3 for a thick blue haze
    Fog.color = "#c8a0ff"       colour of thick haze as hex ("#rgb", "#rrggbb" or 0xRRGGBB); also the sky
    Light                       the column: Light.mode (settable: :dawn :day :dusk :night), .modes, .reset (day)
    Light.night  Light.dusk(30) a mode at once, or fading over 30 s; also Light.fade_to(:dawn, 30)
    Light.kelvin(2700, 0.6)     a custom colour temperature and strength (6600 K at 1 is day's white)
    Light.color = "#ffb070"     the column's colour directly (tints everything); Light.saturation (night 0.5)
    Light.mist  .air  .beacons  night mist (per m), air glow (night 0.1), monument lights (night 1)
    Light.lamps                 street lamps and lit windows (night 1, dusk 0.5, dawn 0.25, day 0)
    Light.cycle = 1200          the day on the world clock, s (noon at 0, 300 s fades); 0 or any mode stops it
    Beacons                     the monuments' and tallest towers' lights: .enabled, .scale (on top of Light.beacons), .drawn
    Clouds                      .coverage .alt .lean .seed (regenerate), .shadow .enabled, .set_wind(x, y)
    World                       .culling (true: draw only the terrain and buildings in view), .counts
    Trees                       .enabled, .thin (m; distant forests thinned past it), .spread, .shadow
    Trains                      .count .enabled .nearest .ride .state(i) .drawn .clock (s; settable offline)
    Trains.board(i = nearest)   stand in a train's aisle; Trains.all(:express) lists the expresses
                                (also :loop, :local)
    Hub.go(:north)              into the hub's reception (:south, the Heat Works); Hub.go(:north, z) z m in, noclip; Hub.where
    Hub.stand(:north, x, depth) stand in a hub's drum, x m round its floor and depth m in from the apex
    Craft                       the passenger craft: .count .cycle (s) .ride .state(i)
    Craft.board(i = 0)          stand in a craft's aisle, wherever it is
    Craft.show(i, :pad, 10)     the clock to 10 s into craft i's stay on its pad (:drop :out :pad :back :axis :dock :bay)
    Player.use  Player.seat     as if E were pressed; the seat they are in
    Story.start                 the story from its beginning, in the hub's lounge (docs/story/); Story.talk(:hanne) to somebody there
    Story.state .point(n) .pick(n) .next  its conversation: what is on show, an answer, enough of this line; .marks .mark(:has_heat_camera) .claims
    Story.order  Story.look(:gauge)  the first work order without the flight; something in its cellar looked at
    Save.write("name")  Save.load("name")  Save.list    saved games; without a name, the story's date
    Story.compare(:frost, :order)    two entries of the notebook set against each other; Hud.notebook = true, Hud.note(n)
    Cellar.go(right, ahead, turn)    down to the nearest skyscraper's cellar, so far from its lift; Cellar.up before it in the lobby; Cellar.in
    Hub.look_at(:north, x, y, z)  look at a point of a hub's frame; Hub.look_at(:north, *Craft.where(i))
    Water.near  Water.mirrors   the water near by drawn as such, and reflecting its banks; false to compare
    Hud.telemetry  Hud.tablet   the numbers along the top (F3), the tablet in hand (TAB); both settable
    Hud.map_across  Hud.map_north    metres across its map (the wheel), north up (N); likewise
    Hud.mark(x, y)  Hud.map_look(dx, dy)   a place marked on it (M), the map moved off one (the arrows); neither with no numbers
    Audio.volume  Audio.music   everything's loudness (1) and the music's (0.3); Audio.mute = true; Audio.status
    screenshot("file.png")      save the next frame (console included)
    clear                       clear this console      quit    exit the game
    Keys: Enter run, Up/Down history, PgUp/PgDn or wheel scroll, Ctrl+C cancel block,
          Ctrl+L clear, Ctrl+V paste, Esc or Shift+` close
  TEXT
end
)RUBY";

} // namespace

void install_bindings(Console& console, DebugHost& host)
{
    g_host = &host;
    mrb_state* mrb = console.vm();

    RClass* cam = mrb_define_module(mrb, "Camera");
    define_accessor(mrb, cam, "x", cam_x, cam_set_x);
    define_accessor(mrb, cam, "y", cam_y, cam_set_y);
    define_accessor(mrb, cam, "alt", cam_alt, cam_set_alt);
    define_accessor(mrb, cam, "yaw", cam_yaw, cam_set_yaw);
    define_accessor(mrb, cam, "pitch", cam_pitch, cam_set_pitch);
    define_accessor(mrb, cam, "speed", cam_speed, cam_set_speed);
    define_accessor(mrb, cam, "fov", cam_fov, cam_set_fov);
    mrb_define_module_function(mrb, cam, "look_at", cam_look_at, MRB_ARGS_REQ(3));

    RClass* fog = mrb_define_module(mrb, "Fog");
    define_accessor(mrb, fog, "pressure", fog_pressure, fog_set_pressure);
    define_accessor(mrb, fog, "aerosol", fog_aerosol, fog_set_aerosol);
    mrb_define_module_function(mrb, fog, "visibility", fog_visibility, MRB_ARGS_NONE());
    define_accessor(mrb, fog, "color", fog_color, fog_set_color);
    mrb_define_module_function(mrb, fog, "reset", fog_reset, MRB_ARGS_NONE());

    RClass* light = mrb_define_module(mrb, "Light");
    define_accessor(mrb, light, "color", light_color, light_set_color);
    define_accessor(mrb, light, "saturation", light_saturation, light_set_saturation);
    define_accessor(mrb, light, "mist", light_mist, light_set_mist);
    define_accessor(mrb, light, "air", light_air, light_set_air);
    define_accessor(mrb, light, "beacons", light_beacons, light_set_beacons);
    define_accessor(mrb, light, "lamps", light_lamps, light_set_lamps);
    mrb_define_module_function(mrb, light, "reset", light_reset, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, light, "mode", light_mode, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, light, "modes", light_modes, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, light, "fade_to", light_fade_to, MRB_ARGS_ARG(1, 1));
    mrb_define_module_function(mrb, light, "kelvin", light_kelvin, MRB_ARGS_ARG(1, 2));
    mrb_define_module_function(mrb, light, "fade_left", light_fade_left, MRB_ARGS_NONE());
    define_accessor(mrb, light, "cycle", light_cycle, light_set_cycle);

    mrb_define_method(mrb, mrb->kernel_module, "screenshot", screenshot, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, mrb->kernel_module, "quit", quit, MRB_ARGS_NONE());
    mrb_define_method(mrb, mrb->kernel_module, "clear", clear, MRB_ARGS_NONE());

    RClass* player = mrb_define_module(mrb, "Player");
    mrb_define_module_function(mrb, player, "pos", player_pos, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, player, "vel", player_vel, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, player, "floating?", player_floating, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, player, "__hold", player_hold, MRB_ARGS_REQ(4));
    mrb_define_module_function(mrb, player, "push", player_push, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, player, "roll", player_roll, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, player, "grounded?", player_grounded, MRB_ARGS_NONE());
    define_accessor(mrb, player, "noclip", player_noclip, player_set_noclip);
    mrb_define_module_function(mrb, player, "drop", player_drop, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, player, "__simulate", player_simulate, MRB_ARGS_REQ(5));
    define_accessor(mrb, player, "suit", player_suit, player_set_suit);
    mrb_define_module_function(mrb, player, "fly", player_fly, MRB_ARGS_OPT(2));

    RClass* thrown = mrb_define_module(mrb, "Throw");
    mrb_define_module_function(mrb, thrown, "__kinds", throw_kinds, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, thrown, "__at", throw_at, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, thrown, "__put", throw_put, MRB_ARGS_REQ(7));
    mrb_define_module_function(mrb, thrown, "held",  throw_held, MRB_ARGS_OPT(1));
    mrb_define_module_function(mrb, thrown, "clear", throw_clear, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, thrown, "list", throw_list, MRB_ARGS_NONE());

    RClass* clouds = mrb_define_module(mrb, "Clouds");
    define_accessor(mrb, clouds, "coverage", clouds_coverage, clouds_set_coverage);
    define_accessor(mrb, clouds, "alt", clouds_alt, clouds_set_alt);
    define_accessor(mrb, clouds, "lean", clouds_lean, clouds_set_lean);
    define_accessor(mrb, clouds, "seed", clouds_seed, clouds_set_seed);
    define_accessor(mrb, clouds, "shadow", clouds_shadow, clouds_set_shadow);
    define_accessor(mrb, clouds, "enabled", clouds_enabled, clouds_set_enabled);
    mrb_define_module_function(mrb, clouds, "wind", clouds_wind, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, clouds, "set_wind", clouds_set_wind, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, clouds, "counts", clouds_count, MRB_ARGS_NONE());

    RClass* beacons = mrb_define_module(mrb, "Beacons");
    define_accessor(mrb, beacons, "enabled", beacons_enabled, beacons_set_enabled);
    define_accessor(mrb, beacons, "scale", beacons_scale, beacons_set_scale);
    mrb_define_module_function(mrb, beacons, "drawn", beacons_drawn, MRB_ARGS_NONE());

    RClass* figures = mrb_define_module(mrb, "Figures");
    define_accessor(mrb, figures, "enabled", figures_enabled, figures_set_enabled);
    mrb_define_module_function(mrb, figures, "drawn", figures_drawn, MRB_ARGS_NONE());

    RClass* world = mrb_define_module(mrb, "World");
    define_accessor(mrb, world, "culling", world_culling, world_set_culling);
    mrb_define_module_function(mrb, world, "counts", world_counts, MRB_ARGS_NONE());

    RClass* trees = mrb_define_module(mrb, "Trees");
    define_accessor(mrb, trees, "enabled", trees_enabled, trees_set_enabled);
    define_accessor(mrb, trees, "thin", trees_thin, trees_set_thin);
    define_accessor(mrb, trees, "spread", trees_spread, trees_set_spread);
    define_accessor(mrb, trees, "shadow", trees_shadow, trees_set_shadow);
    mrb_define_module_function(mrb, trees, "counts", trees_counts, MRB_ARGS_NONE());

    RClass* hub = mrb_define_module(mrb, "Hub");
    mrb_define_module_function(mrb, hub, "__ends", hub_ends, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, hub, "__to_map", hub_to_map, MRB_ARGS_REQ(4));
    mrb_define_module_function(mrb, hub, "__from_map", hub_from_map, MRB_ARGS_REQ(4));
    mrb_define_module_function(mrb, hub, "__place", hub_place, MRB_ARGS_REQ(4));
    mrb_define_module_function(mrb, hub, "__to_start", hub_to_start, MRB_ARGS_ARG(1, 2));
    mrb_define_module_function(mrb, hub, "__in_drum", hub_in_drum, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, hub, "__look_dir", hub_look_dir, MRB_ARGS_REQ(4));

    RClass* trains = mrb_define_module(mrb, "Trains");
    define_accessor(mrb, trains, "enabled", trains_enabled, trains_set_enabled);
    define_accessor(mrb, trains, "clock", trains_clock, trains_set_clock);
    define_accessor(mrb, trains, "rate", trains_rate, trains_set_rate);
    mrb_define_module_function(mrb, trains, "count", trains_count, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, trains, "nearest", trains_nearest, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, trains, "ride", trains_ride, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, trains, "drawn", trains_drawn, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, trains, "__state", trains_state, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, trains, "__spin", trains_spin, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, trains, "__board", trains_board, MRB_ARGS_REQ(1));

    mrb_define_module_function(mrb, mrb_module_get(mrb, "Player"), "use", player_use, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, mrb_module_get(mrb, "Player"), "seat", player_seat, MRB_ARGS_NONE());
    RClass* save = mrb_define_module(mrb, "Save");
    mrb_define_module_function(mrb, save, "write", save_write, MRB_ARGS_OPT(1));
    mrb_define_module_function(mrb, save, "load", save_load, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, save, "list", save_list, MRB_ARGS_NONE());
    RClass* tools = mrb_define_module(mrb, "Tools");
    mrb_define_module_function(mrb, tools, "__list", tools_list, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, tools, "__switch", tools_switch, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, tools, "story", tools_story, MRB_ARGS_NONE());

    RClass* story = mrb_define_module(mrb, "Story");
    mrb_define_module_function(mrb, story, "start", story_start, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, story, "state", story_state, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, story, "pick", story_pick, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, story, "point", story_point, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, story, "next", story_next, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, story, "marks", story_marks, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, story, "mark", story_mark, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, story, "claims", story_claims, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, story, "order", story_order, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, story, "look", story_look, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, story, "talk", story_talk, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, story, "compare", story_compare, MRB_ARGS_REQ(2));

    RClass* cellar = mrb_define_module(mrb, "Cellar");
    mrb_define_module_function(mrb, cellar, "go", cellar_go, MRB_ARGS_OPT(3));
    mrb_define_module_function(mrb, cellar, "up", cellar_up, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, cellar, "in", cellar_in, MRB_ARGS_NONE());

    RClass* craft = mrb_define_module(mrb, "Craft");
    mrb_define_module_function(mrb, craft, "count", craft_count, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, craft, "cycle", craft_cycle, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, craft, "ride", craft_ride, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, craft, "place", craft_place, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, craft, "__state", craft_state, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, craft, "__board", craft_board, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, craft, "__times", craft_times, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, craft, "__hub", craft_hub, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, craft, "__pose", craft_pose, MRB_ARGS_REQ(1));

    RClass* sound = mrb_define_module(mrb, "Audio");
    define_accessor(mrb, sound, "volume", audio_volume, audio_set_volume);
    define_accessor(mrb, sound, "music", audio_music, audio_set_music);
    define_accessor(mrb, sound, "mute", audio_mute, audio_set_mute);
    mrb_define_module_function(mrb, sound, "status", audio_status, MRB_ARGS_NONE());

    RClass* hud = mrb_define_module(mrb, "Hud");
    define_accessor(mrb, hud, "telemetry", hud_telemetry, hud_set_telemetry);
    RClass* water = mrb_define_module(mrb, "Water");
    define_accessor(mrb, water, "near", water_near, water_set_near);
    define_accessor(mrb, water, "mirrors", water_mirrors, water_set_mirrors);
    define_accessor(mrb, hud, "tablet", hud_tablet, hud_set_tablet);
    define_accessor(mrb, hud, "map_across", hud_map_across, hud_set_map_across);
    define_accessor(mrb, hud, "map_north", hud_map_north, hud_set_map_north);
    mrb_define_module_function(mrb, hud, "notebook", hud_notebook, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, hud, "notebook=", hud_set_notebook, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, hud, "note", hud_note, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, hud, "mark", hud_mark, MRB_ARGS_OPT(2));
    mrb_define_module_function(mrb, hud, "map_look", hud_map_look, MRB_ARGS_OPT(2));

    RClass* streets = mrb_define_module(mrb, "Streets");
    mrb_define_module_function(mrb, streets, "here", streets_here, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, streets, "__strips", streets_strips, MRB_ARGS_NONE());
    mrb_define_method(mrb, mrb->kernel_module, "__street_go", street_go, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, mrb->kernel_module, "__net_status", net_status, MRB_ARGS_NONE());
    mrb_define_method(mrb, mrb->kernel_module, "__net_me_color", net_me_color, MRB_ARGS_NONE());
    mrb_define_method(mrb, mrb->kernel_module, "__net_state", net_state, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, mrb->kernel_module, "__teleport_near", net_teleport_near, MRB_ARGS_REQ(1));

    console.eval_startup(k_ruby_helpers);
}

} // namespace debug
