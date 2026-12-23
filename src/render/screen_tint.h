#pragma once

#include <cstdint>

#include <bgfx/bgfx.h>

namespace render {

// A colour laid over the whole view, stronger at the edges (`vs_tint`/`fs_tint`): the red pulse when the
// player is hurt (game/injury.h).
class ScreenTint
{
public:
    bool init();
    void shutdown();
    // Draws over what `view` holds; nothing when `alpha` is 0.
    void submit(bgfx::ViewId view, float r, float g, float b, float alpha, uint16_t width, uint16_t height);

private:
    bgfx::ProgramHandle  m_prog = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle  u_tint = BGFX_INVALID_HANDLE;
    bgfx::VertexLayout   m_layout;
};

} // namespace render
