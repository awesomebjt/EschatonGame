#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <bgfx/bgfx.h>
#include <bx/math.h>

#include "render/map_tiles.h"

namespace render {

class CrtText;
struct LightParams;

// What the tablet shows: a plan of the floor round a place, with names on it (docs/decisions/0038-tablet-map.md).
// main.cpp fills it each frame. Places are in map metres; text is UTF-8.
struct TabletMap
{
    double x = 0, y = 0;            // the middle of the view: the player, unless `whole` or they look about
    double me_x = 0, me_y = 0;      // the player
    bool   about = false;           // the view is moved off them: cross-hairs in its middle
    float  heading = 0;             // the way they look, clockwise from north (+y)
    float  turn    = 0;             // the way that is up on the screen, likewise
    bool   ahead   = false;         // that is the player's own: they stand lower on it, to see more of what is ahead
    float  across  = 800;           // metres, over the screen's width
    bool   whole   = false;         // the whole habitat, once round, for where a place on the floor means nothing
    std::string title, corner;      // along the top, left and right
    std::string to;                 // along the bottom: the marked place or the nearest stop, and how far
    double to_x = 0, to_y = 0;      // where that is, for its arrow; with `to`

    struct Name                     // on a plate, as a street sign's blade
    {
        double      x = 0, y = 0;
        float       heading = 0;    // the way it is written, from +x toward +y
        float       size    = 0;    // its capitals' height, metres of the tablet
        std::string text;
        float       plate[3] = {0, 0, 0}, ink[3] = {1, 1, 1};
        bool        upright = false;    // level on the screen whatever is up
    };
    struct Dot
    {
        double x = 0, y = 0;
        float  rgb[3] = {1, 1, 1};
        float  size = 0;            // its radius, metres of the tablet
        bool   square = false;
    };
    std::vector<Name> names;        // the most wanted first: one that would lie over another is left out
    std::vector<Dot>  dots;
};

// Or a page to read, amber on black: a list of entries, each with whose it is, scrolled to the selected one.
struct TabletPage
{
    struct Row { std::string who, text; bool own = false, held = false; };      // own: in the reader's words
    std::string      title, corner, foot;
    std::vector<Row> rows;
    int              selected = 0;
};

// The tablet the player holds in their left hand (TAB), drawn in eye space in a view of its own
// after the world, with the depth cleared, so nothing in the world can cut into it. Its screen shows a TabletMap.
class TabletRenderer
{
public:
    bool create(const std::string& map_dir);        // the world's minimap/; without it the screen has no picture
    void destroy();

    // `raise` 0..1: how far it has come up into view (0 draws nothing). `up_view` is the direction
    // toward the axis in eye space (x right, y up, z ahead), where the light comes from. `wait`: for a picture or a
    // film, until the whole map is there. `font` may not be ready: then there is no text. With a `page` it shows that instead,
    // `near` 0..1 how far it is lifted toward the eyes to be read.
    void submit(bgfx::ViewId view, uint16_t width, uint16_t height, bool homogeneous_depth, float raise,
                const float up_view[3], const LightParams& light, const TabletMap& map, const CrtText& font, bool wait,
                const TabletPage* page = nullptr, float near = 0);

private:
    struct Point { float x, y; };
    struct Corner
    {
        float    x, y, z;
        float    u, v;
        uint32_t abgr;
    };
    void screen(bgfx::ViewId view, const float* model, float pixels, float brightness, const TabletMap& map, const CrtText& font, bool wait,
                const TabletPage* page);
    void draw(bgfx::ViewId view, const float* model, const std::vector<Corner>& tris, float mode, float brightness,
              const float clip[4], bgfx::TextureHandle texture) const;

    MapTiles                 m_tiles;
    bgfx::VertexLayout       m_layout;
    bgfx::VertexBufferHandle m_vb   = BGFX_INVALID_HANDLE;
    bgfx::IndexBufferHandle  m_ib   = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle      m_prog = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle      m_screen_prog = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_held = BGFX_INVALID_HANDLE;           // xyz the light's direction
    bgfx::UniformHandle      u_light_color = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_tablet = BGFX_INVALID_HANDLE, u_clip = BGFX_INVALID_HANDLE, s_tablet = BGFX_INVALID_HANDLE;
};

} // namespace render
