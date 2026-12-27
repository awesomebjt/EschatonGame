#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <bgfx/bgfx.h>

#include "render/world_renderer.h"
#include "world/hub.h"

namespace render {

// The stars of one half of the sky (tools/sky.py's stars.bin, or stars_back.bin with `back`), added to `out` as vs_star's
// instances, eight numbers each, in order of their sines from its middle; `disc` the sine of the radius of what is there. False,
// and why on stderr, if they can't be read.
bool load_stars(const std::string& path, bool back, std::vector<float>& out, float& disc);

// What is outside the Heat Works' window (docs/decisions/0034-the-window.md): the Moon dead ahead, the Milky Way and
// the stars, from assets/textures/sky (tools/sky.py). Nothing stands out there. The window's disc is drawn with what
// each ray from the eye through it would meet infinitely far off, and each star as a point where its own ray crosses
// the disc. The window turns with the habitat, so all of it wheels round the Moon, once in the habitat's period.
class SkyWindow
{
public:
    bool create(const world::Manifest& m, const std::string& assets_dir);
    void destroy();
    bool ready() const { return bgfx::isValid(m_sky) && bgfx::isValid(m_star); }

    // `clock`: seconds, the server's in a session, as the drums'.
    void submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, double clock);

    uint32_t stars_drawn() const { return m_drawn; }

private:
    world::HubFrame m_frame;
    double m_omega = 0;
    float  m_window_r = 0, m_window_z = 0;
    float  m_moon = 0;                  // the sine of its angular radius
    std::vector<float> m_sines;         // of each star's angle from the axis, growing
    uint32_t m_drawn = 0;

    bgfx::VertexBufferHandle m_disc  = BGFX_INVALID_HANDLE;
    bgfx::VertexBufferHandle m_quad  = BGFX_INVALID_HANDLE;
    bgfx::VertexBufferHandle m_stars = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_moon_tex   = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_milky_tex  = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_sky        = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_star       = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_moon       = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_milky      = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_eye        = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_turn       = BGFX_INVALID_HANDLE;
};

} // namespace render
