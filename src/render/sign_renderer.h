#pragma once

#include <cstdint>
#include <vector>

#include <bgfx/bgfx.h>

#include "game/signs.h"

namespace render {

struct CameraPos;
struct FogParams;
struct LightParams;
class CrtText;

// What is written on the boards (game::SignSystem), a lit screen on each: coloured bars and lines of text from
// the menus' glyph atlas (CrtText), whose distance field keeps them sharp up close. All of it is one blended
// draw a frame from a transient buffer, just in front of the boards, which are models like any other.
class SignRenderer
{
public:
    bool create();
    void destroy();
    void submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, const FogParams& fog, const LightParams& light,
                double radius, const CrtText& font, const std::vector<game::SignFace>& faces);
    uint32_t vertices() const { return m_count; }       // in the last frame

private:
    struct Vertex
    {
        float    x, y, z;
        float    u, v;          // u < 0: a bar
        uint32_t abgr;
    };
    std::vector<Vertex> m_quads;
    uint32_t            m_count = 0;
    bgfx::VertexLayout  m_layout;
    bgfx::ProgramHandle m_prog      = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_glyphs    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_cylinder  = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fog       = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fog_color = BGFX_INVALID_HANDLE;
};

} // namespace render
