#pragma once

#include <cstdint>

#include <bgfx/bgfx.h>

namespace render {

struct LightParams;

// The tablet the player holds in their left hand (TAB), drawn in eye space in a view of its own
// after the world, with the depth cleared, so nothing in the world can cut into it. For now its
// screen is blank: later it shows the map (world/minimap/).
class TabletRenderer
{
public:
    bool create();
    void destroy();

    // `raise` 0..1: how far it has come up into view (0 draws nothing). `up_view` is the direction
    // toward the axis in eye space (x right, y up, z ahead), where the light comes from.
    void submit(bgfx::ViewId view, uint16_t width, uint16_t height, bool homogeneous_depth, float raise,
                const float up_view[3], const LightParams& light);

private:
    bgfx::VertexBufferHandle m_vb   = BGFX_INVALID_HANDLE;
    bgfx::IndexBufferHandle  m_ib   = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle      m_prog = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_held = BGFX_INVALID_HANDLE;           // xyz the light's direction
    bgfx::UniformHandle      u_light_color = BGFX_INVALID_HANDLE;
};

} // namespace render
