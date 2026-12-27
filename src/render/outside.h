#pragma once

#include <vector>

#include <bgfx/bgfx.h>

#include "render/world_renderer.h"
#include "world/hub.h"

namespace render {

// Where the eye is outside, and how what is there has turned (docs/decisions/0055-in-from-earth.md).
struct OutsideView
{
    world::HubBasis axes{};             // the north hub's, in render space
    world::HubPoint eye{};              // in the hub's frame
    double          inertial = 0;       // how far the frame that doesn't turn has about the hub's z, seen from the hub
    double          twin_y = 0;         // the other cylinder's axis, along that frame's y
    double          clock = 0;
    float           pixel = 0.001f;     // rad
};

// The two cylinders from outside, and all round them the Sun, the Earth, the Moon and the stars: what the ferry's windows show
// on the way in from Earth. The hulls, their radiators and what holds the two together are built here from the habitat's own
// measures; the far sky is SkyWindow's (tools/sky.py) and its other half.
class Outside
{
public:
    bool create(const world::Manifest& m, const std::string& assets_dir);
    void destroy();
    bool ready() const { return bgfx::isValid(m_hull) && bgfx::isValid(m_dome) && bgfx::isValid(m_star); }

    void submit(bgfx::ViewId view, const OutsideView& at, bool reversed_z);

private:
    struct Part { uint32_t first = 0, count = 0; };
    Part  m_cylinder, m_frame;          // a cylinder and what turns with it; what stands still between them
    float m_radius = 0, m_length = 0;
    float m_moon = 0, m_earth = 0;      // the sines of their angular radii
    uint32_t m_star_count = 0;

    bgfx::VertexBufferHandle m_vb     = BGFX_INVALID_HANDLE;
    bgfx::IndexBufferHandle  m_ib     = BGFX_INVALID_HANDLE;
    bgfx::VertexBufferHandle m_ball   = BGFX_INVALID_HANDLE;
    bgfx::VertexBufferHandle m_quad   = BGFX_INVALID_HANDLE;
    bgfx::VertexBufferHandle m_stars  = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_moon_tex    = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_milky_tex   = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_back_tex    = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_hull        = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_dome        = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_star        = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_moon        = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_milky       = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_back        = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_sun         = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_hull        = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_accent      = BGFX_INVALID_HANDLE;
};

} // namespace render
