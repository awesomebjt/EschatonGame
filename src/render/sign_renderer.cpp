#include "render/sign_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

#include "render/crt_text.h"
#include "render/shader.h"
#include "render/world_renderer.h"

namespace render {

bool SignRenderer::create()
{
    m_layout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Int16, true)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .add(bgfx::Attrib::Normal, 4, bgfx::AttribType::Uint8, true)
        .end();
    m_prog      = load_program("vs_sign.sc", "fs_sign.sc");
    s_glyphs    = bgfx::createUniform("s_glyphs", bgfx::UniformType::Sampler);
    u_cylinder  = bgfx::createUniform("u_cylinder", bgfx::UniformType::Vec4);
    u_fog       = bgfx::createUniform("u_fog", bgfx::UniformType::Vec4, 2);
    u_fog_color = bgfx::createUniform("u_fogColor", bgfx::UniformType::Vec4);
    u_shadow_uv = bgfx::createUniform("u_shadowUv", bgfx::UniformType::Vec4);
    u_light     = bgfx::createUniform("u_lightColor", bgfx::UniformType::Vec4);
    m_shade.create();
    return bgfx::isValid(m_prog);
}

void SignRenderer::destroy()
{
    if (bgfx::isValid(m_prog)) {
        bgfx::destroy(m_prog);
        m_shade.destroy();
    }
    for (bgfx::UniformHandle* u : {&s_glyphs, &u_cylinder, &u_fog, &u_fog_color, &u_shadow_uv, &u_light}) {
        if (bgfx::isValid(*u)) bgfx::destroy(*u);
        *u = BGFX_INVALID_HANDLE;
    }
    m_prog = BGFX_INVALID_HANDLE;
}

void SignRenderer::submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, const FogParams& fog,
                          const LightParams& light, const TreeShadowBinding& shade, double radius, double map_h, const CrtText& font,
                          const std::vector<game::SignFace>& faces)
{
    m_count = 0;
    if (faces.empty() || !font.ready() || !bgfx::isValid(m_prog)) return;
    m_quads.clear();
    float day[4];
    light.color(day);
    const float cap_px = font.cap();
    for (const game::SignFace& f : faces) {
        // It faces the reader: up × right, in render space's left-handed axes.
        uint8_t n[4] = {128, 128, 128, 0};
        if (f.painted) {
            for (int k = 0; k < 3; ++k)
                n[k] = static_cast<uint8_t>(std::lround(127.5f + 127.0f * (f.up[(k + 1) % 3] * f.right[(k + 2) % 3] - f.up[(k + 2) % 3] * f.right[(k + 1) % 3])));
            n[3] = 255;
        }
        // Nothing on a board shines. A lamp under its hood lights it, from above, and out of doors the day does too,
        // under a roof. A blade's light is worked out in the shader.
        const auto lamp = [&](float y, int k) {
            if (f.painted || f.height <= 0) return 1.0f;
            constexpr float k_bulb[3] = {1.0f, 0.90f, 0.74f};
            const float     down = std::clamp(0.5f - y / f.height, 0.0f, 1.0f);
            const float     bulb = (f.outdoors ? 0.62f : 0.78f) * k_bulb[k] * (1.12f - 0.42f * down);
            return bulb + (f.outdoors ? 0.45f * std::min(day[k], 1.0f) : 0.12f);
        };
        const float dist = std::hypot(f.at[0], f.at[1], f.at[2]);
        // About how many pixels a metre of the face is: what would be finer than one is left out.
        const float fine = 900.0f / std::max(dist, 0.1f);
        const auto color = [&](const game::SignColor& c, float y, float alpha) {
            uint32_t abgr = static_cast<uint32_t>(std::clamp(f.fade * alpha, 0.0f, 1.0f) * 255.0f + 0.5f) << 24;
            for (int k = 0; k < 3; ++k)
                abgr |= static_cast<uint32_t>(std::clamp(c[static_cast<size_t>(k)] * lamp(y, k), 0.0f, 1.0f) * 255.0f + 0.5f) << (8 * k);
            return abgr;
        };
        // From y0, where its colour and alpha are the first, to y1.
        const auto quad = [&](float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t c0, uint32_t c1) {
            const auto at = [&](float x, float y, float u, float v, uint32_t abgr) {
                const auto unit = [](float q) { return static_cast<int16_t>(std::lround(std::clamp(q, -1.0f, 1.0f) * 32767.0f)); };
                return Vertex{f.at[0] + x * f.right[0] + y * f.up[0], f.at[1] + x * f.right[1] + y * f.up[1],
                              f.at[2] + x * f.right[2] + y * f.up[2], unit(u), unit(v), abgr, {n[0], n[1], n[2], n[3]}};
            };
            const Vertex a = at(x0, y0, u0, v0, c0), b = at(x1, y0, u1, v0, c0), c = at(x1, y1, u1, v1, c1), d = at(x0, y1, u0, v1, c1);
            m_quads.insert(m_quads.end(), {a, b, c, a, c, d});
        };
        const auto bar = [&](float x0, float y0, float x1, float y1, const game::SignColor& c, float a0 = 1, float a1 = 1) {
            quad(x0, y0, x1, y1, -1, 0, -1, 0, color(c, y0, a0), color(c, y1, a1));
        };
        const auto length = [&](const std::string& text) {
            float sum = 0;
            for (std::string_view rest = text; !rest.empty();)
                if (const CrtText::Glyph* g = font.glyph(CrtText::next(rest))) sum += g->advance;
            return sum;
        };
        // A run of text from `pen` on, k its size across and down; only what is between y `lo` and `hi`, which is then
        // squashed toward y `hinge` by `squash`, as a leaf seen edge on is.
        struct Cut { float lo = -1e9f, hi = 1e9f, hinge = 0, squash = 1; };
        const auto write = [&](const std::string& text, float pen, float base, float kx, float ky, const game::SignColor& c, float dim, const Cut& cut) {
            const game::SignColor ink{c[0] * dim, c[1] * dim, c[2] * dim};
            for (std::string_view rest = text; !rest.empty();) {
                const CrtText::Glyph* g = font.glyph(CrtText::next(rest));
                if (!g) continue;
                if (g->x1 > g->x0) {    // the atlas's y runs down
                    const float y0 = base - g->y0 * ky, y1 = base - g->y1 * ky;     // its top, its foot
                    const float a = std::min(y0, cut.hi), b = std::max(y1, cut.lo);
                    if (a > b) {
                        const float dv = (g->v1 - g->v0) / (y0 - y1);
                        const auto  fold = [&](float y) { return cut.hinge + (y - cut.hinge) * cut.squash; };
                        const float ya = fold(a), yb = fold(b);
                        quad(pen + g->x0 * kx, ya, pen + g->x1 * kx, yb, g->u0, g->v0 + (y0 - a) * dv, g->u1, g->v0 + (y0 - b) * dv,
                             color(ink, ya, 1), color(ink, yb, 1));
                    }
                }
                pen += g->advance * kx;
            }
            return pen;
        };
        for (const game::SignBar& b : f.bars) bar(b.x0, b.y0, b.x1, b.y1, b.rgb);
        for (const game::SignCard& c : f.cards) {
            const float mid = 0.5f * (c.y0 + c.y1), high = c.y1 - c.y0, s = c.cap / cap_px, base = mid - 0.5f * c.cap;
            const auto face = [&](bool old, const Cut& cut, float dim) {
                const std::string&     text = old ? c.old : c.text;
                const game::SignColor& g    = old ? c.old_ground : c.ground;
                const auto fold = [&](float y) { return cut.hinge + (y - cut.hinge) * cut.squash; };
                bar(c.x0, fold(std::max(cut.lo, c.y0)), c.x1, fold(std::min(cut.hi, c.y1)), {g[0] * dim, g[1] * dim, g[2] * dim});
                if (text.empty()) return;
                const float edge = 0.12f * high, room = c.x1 - c.x0 - 2 * edge * (text.size() > 1 ? 1.0f : 0.2f), wide = length(text) * s;
                const float squeeze = wide > room ? room / wide : 1.0f;
                const float pen = c.align == game::SignText::Left ? c.x0 + edge : 0.5f * (c.x0 + c.x1 - wide * squeeze);
                write(text, pen, base, s * squeeze, s, old ? c.old_ink : c.ink, dim, cut);
            };
            if (c.turn >= 1) face(false, {}, 1);
            else {
                // Behind the leaf the new card's upper half and the old one's lower; on the leaf, first the old card's
                // upper half, then the new one's lower.
                const float a = std::numbers::pi_v<float> * std::max(c.turn, 0.0f), k = std::cos(a);
                face(false, {mid, 1e9f, mid, 1}, 0.55f + 0.45f * c.turn);
                face(true, {-1e9f, mid, mid, 1}, 1.0f - 0.35f * c.turn);
                if (std::fabs(k) > 0.02f) face(k > 0, k > 0 ? Cut{mid, 1e9f, mid, k} : Cut{-1e9f, mid, mid, -k}, k > 0 ? 0.65f + 0.35f * k : 0.80f - 0.20f * k);
            }
            // The gap between the halves, and the pins it turns on.
            const float gap = 0.018f * high, seen = std::min(1.0f, 2.0f * gap * fine);
            if (seen > 0.15f) {
                bar(c.x0, mid - gap, c.x1, mid + gap, {0.004f, 0.004f, 0.004f}, seen, seen);
                const float pin = 0.075f * high, wide = 0.035f * high;
                if (wide * fine > 1.0f)
                    for (const float x : {c.x0, c.x1 - wide}) bar(x, mid - pin, x + wide, mid + pin, {0.30f, 0.29f, 0.26f});
            }
        }
        for (const game::SignWheel& w : f.wheels) {
            constexpr game::SignColor k_drum{0.085f, 0.082f, 0.075f}, k_shade{0.004f, 0.004f, 0.004f};
            const float high = w.y1 - w.y0, mid = 0.5f * (w.y0 + w.y1), s = w.cap / cap_px;
            bar(w.x0, w.y0, w.x1, w.y1, k_drum);
            const int first = static_cast<int>(std::floor(w.at + 1e-4f));
            for (int k = first; k <= first + 1; ++k) {
                const float off = (static_cast<float>(k) - w.at) * high;     // the next figure comes from above
                if (std::fabs(off) > 0.97f * high) continue;
                const int   figure = ((k % w.figures) + w.figures) % w.figures;
                if (w.blank && !figure) continue;
                const std::string text(1, static_cast<char>('0' + figure));
                write(text, 0.5f * (w.x0 + w.x1 - length(text) * s), mid + off - 0.5f * w.cap, s, s, w.ink, 1, {w.y0, w.y1, 0, 1});
            }
            // It curves away from the lamp at the top and bottom of its window.
            if (high * fine > 6.0f) {
                bar(w.x0, w.y1 - 0.30f * high, w.x1, w.y1, k_shade, 0, 0.80f);
                bar(w.x0, w.y0, w.x1, w.y0 + 0.30f * high, k_shade, 0.88f, 0);
            }
        }
        for (const game::SignText& t : f.texts) {
            const float s = t.cap / cap_px;
            // Between the two, most of a small letter.
            const float gap   = t.small.empty() ? 0.0f : 0.8f * game::k_small * length("n") * s;
            const float width = (length(t.text) + game::k_small * length(t.small)) * s + gap;
            const float squeeze = t.fit > 0 && width > t.fit ? t.fit / width : 1.0f, sx = s * squeeze;
            const float pen  = t.x - width * squeeze * (t.align == game::SignText::Left ? 0.0f : t.align == game::SignText::Middle ? 0.5f : 1.0f);
            const float base = t.y - 0.5f * t.cap;
            const float end  = write(t.text, pen, base, sx, s, t.rgb, 1, {});
            write(t.small, end + gap * squeeze, base, sx * game::k_small, s * game::k_small, t.rgb, 1, {});
        }
    }
    if (m_quads.empty()) return;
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
    bgfx::setUniform(u_light, day);
    const double map_w = 2.0 * std::numbers::pi * radius, u = cam.x / map_w, v = cam.y / map_h;
    const float  shadow_uv[4] = {static_cast<float>(u - std::floor(u)), static_cast<float>(v - std::floor(v)), static_cast<float>(1.0 / map_w),
                                 static_cast<float>(1.0 / map_h)};
    bgfx::setUniform(u_shadow_uv, shadow_uv);
    m_shade.bind(shade, cam, shadow_uv, map_w, map_h);
    bgfx::setVertexBuffer(0, &tvb);
    bgfx::setTexture(0, s_glyphs, font.atlas());
    // Seen from in front only (SignSystem leaves out the rest), so without a cull; bars before text, in order.
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_MSAA
                   | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS)
                   | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA));
    bgfx::submit(view, m_prog);
}

} // namespace render
