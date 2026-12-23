#include "render/screen_tint.h"

#include <cstdio>

#include "render/shader.h"

namespace render {

bool ScreenTint::init()
{
    m_prog = load_program("vs_tint.sc", "fs_tint.sc");
    u_tint = bgfx::createUniform("u_tint", bgfx::UniformType::Vec4);
    m_layout.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();
    if (!bgfx::isValid(m_prog)) {
        fprintf(stderr, "screen tint: shaders missing; no red pulse\n");
        return false;
    }
    return true;
}

void ScreenTint::shutdown()
{
    if (bgfx::isValid(m_prog)) bgfx::destroy(m_prog);
    if (bgfx::isValid(u_tint)) bgfx::destroy(u_tint);
    m_prog = BGFX_INVALID_HANDLE;
    u_tint = BGFX_INVALID_HANDLE;
}

void ScreenTint::submit(bgfx::ViewId view, float r, float g, float b, float alpha, uint16_t width, uint16_t height)
{
    if (!bgfx::isValid(m_prog) || alpha <= 0.001f || bgfx::getAvailTransientVertexBuffer(6, m_layout) < 6) return;
    bgfx::setViewRect(view, 0, 0, width, height);
    bgfx::setViewTransform(view, nullptr, nullptr);
    bgfx::touch(view);
    bgfx::TransientVertexBuffer tvb;
    bgfx::allocTransientVertexBuffer(&tvb, 6, m_layout);
    float* v = reinterpret_cast<float*>(tvb.data);
    const float quad[6][3] = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, -1, 0}, {1, 1, 0}, {-1, 1, 0}};
    for (int i = 0; i < 6; ++i)
        for (int k = 0; k < 3; ++k) *v++ = quad[i][k];
    bgfx::setVertexBuffer(0, &tvb);
    const float tint[4] = {r, g, b, alpha};
    bgfx::setUniform(u_tint, tint);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_BLEND_ALPHA);
    bgfx::submit(view, m_prog);
}

} // namespace render
