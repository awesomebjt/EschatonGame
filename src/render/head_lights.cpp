#include "render/head_lights.h"

#include <cmath>
#include <cstring>

#include "render/shader.h"
#include "render/tree_shadow.h"
#include "render/world_renderer.h"
#include "world/wrap.h"

namespace render {

namespace {

constexpr uint16_t k_res    = 2048;
constexpr double   k_extent = 1600.0;                       // m: 0.78 a texel
constexpr double   k_texel  = k_extent / k_res;
constexpr float    k_reach  = 32.0f, k_half = 11.0f;        // m ahead of a car and to either side

} // namespace

void HeadLights::create()
{
    destroy();
    m_prog   = load_program("vs_head_beam.sc", "fs_head_beam.sc");
    u_window = bgfx::createUniform("u_headWindow", bgfx::UniformType::Vec4);
    m_fb     = bgfx::createFrameBuffer(k_res, k_res, bgfx::TextureFormat::RGBA8, BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP);
}

void HeadLights::destroy()
{
    if (bgfx::isValid(m_fb))     bgfx::destroy(m_fb);
    if (bgfx::isValid(m_prog))   bgfx::destroy(m_prog);
    if (bgfx::isValid(u_window)) bgfx::destroy(u_window);
    m_fb     = BGFX_INVALID_HANDLE;
    m_prog   = BGFX_INVALID_HANDLE;
    u_window = BGFX_INVALID_HANDLE;
    m_drawn  = false;
}

void HeadLights::bind(TreeShadowBinding& out) const
{
    out.head_texture = BGFX_INVALID_HANDLE;
    if (!m_drawn) return;
    out.head_texture = bgfx::getTexture(m_fb);
    out.head_x = m_x;
    out.head_y = m_y;
    out.head_extent = static_cast<float>(k_extent);
}

void HeadLights::draw(bgfx::ViewId view, const CameraPos& cam, float lamps, const std::vector<HeadBeam>& beams)
{
    if (!bgfx::isValid(m_prog) || !bgfx::isValid(m_fb)) return;
    if (!enabled || lamps <= 0) {
        m_drawn = false;
        return;
    }
    // On whole texels, so that a beam's edge doesn't crawl as the camera moves.
    m_x = world::wrap_x(std::round(world::wrap_x(cam.x) / k_texel) * k_texel);
    m_y = std::round(cam.y / k_texel) * k_texel;
    m_drawn = true;
    bgfx::setViewFrameBuffer(view, m_fb);
    bgfx::setViewRect(view, 0, 0, k_res, k_res);
    bgfx::setViewClear(view, BGFX_CLEAR_COLOR, 0x00000000, 1.0f, 0);
    bgfx::touch(view);

    struct BeamVertex { float x, y, alt, u, v; };
    static_assert(sizeof(BeamVertex) == 20);
    bgfx::VertexLayout layout;
    layout.begin()
        .add(bgfx::Attrib::Position,  3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .end();
    static std::vector<BeamVertex> v;
    v.clear();
    const double half = 0.5 * k_extent + k_reach;
    for (const HeadBeam& b : beams) {
        const double dx = world::wrap_dx(b.x - m_x), dy = b.y - m_y;
        if (std::fabs(dx) > half || std::fabs(dy) > half) continue;
        const float f[2] = {std::sin(b.yaw), std::cos(b.yaw)}, r[2] = {f[1], -f[0]};
        const auto at = [&](float side, float ahead) {
            return BeamVertex{static_cast<float>(dx) + r[0] * side + f[0] * ahead, static_cast<float>(dy) + r[1] * side + f[1] * ahead,
                              static_cast<float>(b.alt), side, ahead};
        };
        const BeamVertex q[4] = {at(-k_half, 0), at(k_half, 0), at(k_half, k_reach), at(-k_half, k_reach)};
        for (int k : {0, 1, 2, 0, 2, 3}) v.push_back(q[k]);
    }
    const uint32_t n = static_cast<uint32_t>(v.size());
    if (n == 0 || bgfx::getAvailTransientVertexBuffer(n, layout) < n) return;
    bgfx::TransientVertexBuffer tvb;
    bgfx::allocTransientVertexBuffer(&tvb, n, layout);
    std::memcpy(tvb.data, v.data(), v.size() * sizeof(BeamVertex));
    const float window[4] = {static_cast<float>(2.0 / k_extent), bgfx::getCaps()->originBottomLeft ? 1.0f : -1.0f, 0, 0};
    bgfx::setUniform(u_window, window);
    bgfx::setVertexBuffer(0, &tvb);
    // The light of two beams adds up; of their roads, the higher counts.
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                   | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_ONE)
                   | BGFX_STATE_BLEND_EQUATION_SEPARATE(BGFX_STATE_BLEND_EQUATION_ADD, BGFX_STATE_BLEND_EQUATION_MAX));
    bgfx::submit(view, m_prog);
}

} // namespace render
