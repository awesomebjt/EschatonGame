#include "render/sign_renderer.h"

#include <algorithm>
#include <cstring>

#include "render/crt_text.h"
#include "render/shader.h"
#include "render/world_renderer.h"

namespace render {

bool SignRenderer::create()
{
    m_layout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .end();
    m_prog      = load_program("vs_sign.sc", "fs_sign.sc");
    s_glyphs    = bgfx::createUniform("s_glyphs", bgfx::UniformType::Sampler);
    u_cylinder  = bgfx::createUniform("u_cylinder", bgfx::UniformType::Vec4);
    u_fog       = bgfx::createUniform("u_fog", bgfx::UniformType::Vec4, 2);
    u_fog_color = bgfx::createUniform("u_fogColor", bgfx::UniformType::Vec4);
    return bgfx::isValid(m_prog);
}

void SignRenderer::destroy()
{
    if (bgfx::isValid(m_prog)) bgfx::destroy(m_prog);
    for (bgfx::UniformHandle* u : {&s_glyphs, &u_cylinder, &u_fog, &u_fog_color}) {
        if (bgfx::isValid(*u)) bgfx::destroy(*u);
        *u = BGFX_INVALID_HANDLE;
    }
    m_prog = BGFX_INVALID_HANDLE;
}

void SignRenderer::submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, const FogParams& fog,
                          const LightParams& light, double radius, const CrtText& font,
                          const std::vector<game::SignFace>& faces)
{
    m_count = 0;
    if (faces.empty() || !font.ready() || !bgfx::isValid(m_prog)) return;
    m_quads.clear();
    for (const game::SignFace& f : faces) {
        const auto quad = [&](float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t abgr) {
            const auto at = [&](float x, float y, float u, float v) {
                return Vertex{f.at[0] + x * f.right[0] + y * f.up[0], f.at[1] + x * f.right[1] + y * f.up[1],
                              f.at[2] + x * f.right[2] + y * f.up[2], u, v, abgr};
            };
            const Vertex a = at(x0, y0, u0, v0), b = at(x1, y0, u1, v0), c = at(x1, y1, u1, v1), d = at(x0, y1, u0, v1);
            m_quads.insert(m_quads.end(), {a, b, c, a, c, d});
        };
        const auto color = [&](const game::SignColor& c) {
            uint32_t abgr = static_cast<uint32_t>(std::clamp(f.fade, 0.0f, 1.0f) * 255.0f + 0.5f) << 24;
            for (int k = 0; k < 3; ++k)
                abgr |= static_cast<uint32_t>(std::clamp(c[static_cast<size_t>(k)], 0.0f, 1.0f) * 255.0f + 0.5f) << (8 * k);
            return abgr;
        };
        for (const game::SignBar& b : f.bars) quad(b.x0, b.y0, b.x1, b.y1, -1, 0, -1, 0, color(b.rgb));
        for (const game::SignText& t : f.texts) {
            const float s = t.cap / font.cap();
            float width = 0;
            for (const char c : t.text)
                if (const CrtText::Glyph* g = font.glyph(c)) width += g->advance * s;
            const float squeeze = t.fit > 0 && width > t.fit ? t.fit / width : 1.0f, sx = s * squeeze;
            float pen = t.x - width * squeeze * (t.align == game::SignText::Left ? 0.0f : t.align == game::SignText::Middle ? 0.5f : 1.0f);
            const float    base = t.y - 0.5f * t.cap;
            const uint32_t abgr = color(t.rgb);
            for (const char c : t.text) {
                const CrtText::Glyph* g = font.glyph(c);
                if (!g) continue;
                if (g->x1 > g->x0)      // the atlas's y runs down
                    quad(pen + g->x0 * sx, base - g->y0 * s, pen + g->x1 * sx, base - g->y1 * s, g->u0, g->v0, g->u1, g->v1, abgr);
                pen += g->advance * sx;
            }
        }
    }
    const uint32_t n = static_cast<uint32_t>(m_quads.size());
    if (bgfx::getAvailTransientVertexBuffer(n, m_layout) != n) return;
    m_count = n;
    bgfx::TransientVertexBuffer tvb;
    bgfx::allocTransientVertexBuffer(&tvb, n, m_layout);
    std::memcpy(tvb.data, m_quads.data(), n * sizeof(Vertex));

    const float cylinder[4] = {static_cast<float>(radius), static_cast<float>(cam.alt), 0, 0};
    float haze[8], air[4];
    haze_uniform(fog, light, radius, haze);
    haze_color(fog, light, air);
    bgfx::setUniform(u_cylinder, cylinder);
    bgfx::setUniform(u_fog, haze, 2);
    bgfx::setUniform(u_fog_color, air);
    bgfx::setVertexBuffer(0, &tvb);
    bgfx::setTexture(0, s_glyphs, font.atlas());
    // Seen from in front only (SignSystem leaves out the rest), so without a cull; bars before text, in order.
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_MSAA
                   | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS)
                   | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA));
    bgfx::submit(view, m_prog);
}

} // namespace render
