#pragma once

#include <cstdint>
#include <vector>

#include <bgfx/bgfx.h>

#include "game/signs.h"
#include "render/tree_shadow.h"
#include "render/world_renderer.h"

namespace render {

class CrtText;

// What is on the boards (game::SignSystem), split cards that fall and number wheels that roll, and painted on the street signs: coloured bars
// and text from the menus' glyph atlas (CrtText), whose distance field keeps it sharp up close. All of it is one blended
// draw a frame from a transient buffer, just in front of the boards' cases, which are models like any other.
// A falling leaf and a turning wheel are flat: squashed toward the hinge, and darkened at the window's edges.
class SignRenderer
{
public:
    bool create();
    void destroy();
    void submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, const FogParams& fog, const LightParams& light,
                const TreeShadowBinding& shade, double radius, double map_h, const CrtText& font, const std::vector<game::SignFace>& faces);
    uint32_t vertices() const { return m_count; }       // in the last frame

private:
    struct Vertex
    {
        float    x, y, z;
        int16_t  u, v;          // u < 0: a bar
        uint32_t abgr;
        uint8_t  n[4];          // the way a street sign's blade faces, about 128, and 255; 0 last for a board
    };
    std::vector<Vertex> m_quads;
    uint32_t            m_count = 0;
    bgfx::VertexLayout  m_layout;
    bgfx::ProgramHandle m_prog      = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_glyphs    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_cylinder  = BGFX_INVALID_HANDLE;
    TreeShadowUniforms  m_shade;                    // for the street lamps' light
    bgfx::UniformHandle u_shadow_uv = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_light     = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fog       = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fog_color = BGFX_INVALID_HANDLE;
};

} // namespace render
