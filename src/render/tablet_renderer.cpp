#include "render/tablet_renderer.h"

#include <cmath>
#include <cstdio>
#include <vector>

#include <bx/math.h>

#include "render/shader.h"
#include "render/world_renderer.h"

namespace render {

namespace {

struct Vertex
{
    float    x, y, z;
    float    nx, ny, nz;
    uint32_t abgr;          // alpha 128 marks the screen's glass
};

uint32_t rgba(float r, float g, float b, uint8_t a = 255)
{
    auto c = [](float v) { return static_cast<uint32_t>(std::lround(std::fmin(std::fmax(v, 0.0f), 1.0f) * 255.0f)); };
    return c(r) | c(g) << 8 | c(b) << 16 | static_cast<uint32_t>(a) << 24;
}

// Tablet-local metres: x along its width (right), y up its height, z into it from the screen; the
// screen faces -z, toward the eye.
class Builder
{
public:
    std::vector<Vertex>   v;
    std::vector<uint16_t> i;

    // A box with its middle at c, its half sizes h along the axes a, b and a x b.
    void box(bx::Vec3 c, bx::Vec3 h, bx::Vec3 a, bx::Vec3 b, uint32_t color)
    {
        const bx::Vec3 n = bx::cross(a, b);
        const bx::Vec3 ax[3] = {a, b, n};
        for (int k = 0; k < 3; ++k) {
            for (float sg : {-1.0f, 1.0f}) {
                const bx::Vec3 f = bx::mul(ax[k], sg);
                const bx::Vec3 u = ax[(k + 1) % 3], w = ax[(k + 2) % 3];
                const float    hf = (&h.x)[k], hu = (&h.x)[(k + 1) % 3], hw = (&h.x)[(k + 2) % 3];
                const bx::Vec3 mid = bx::add(c, bx::mul(f, hf));
                const uint16_t base = static_cast<uint16_t>(v.size());
                for (auto [su, sw] : {std::pair{-1.0f, -1.0f}, {1.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, 1.0f}}) {
                    const bx::Vec3 p = bx::add(mid, bx::add(bx::mul(u, su * hu), bx::mul(w, sw * hw)));
                    v.push_back({p.x, p.y, p.z, f.x, f.y, f.z, color});
                }
                // Wound to face outward whichever way f points.
                if (sg > 0) i.insert(i.end(), {base, uint16_t(base + 1), uint16_t(base + 2), base, uint16_t(base + 2), uint16_t(base + 3)});
                else        i.insert(i.end(), {base, uint16_t(base + 2), uint16_t(base + 1), base, uint16_t(base + 3), uint16_t(base + 2)});
            }
        }
    }
    void box(bx::Vec3 lo, bx::Vec3 hi, uint32_t color)
    {
        box(bx::mul(bx::add(lo, hi), 0.5f), bx::mul(bx::sub(hi, lo), 0.5f), {1, 0, 0}, {0, 1, 0}, color);
    }
    // A bar of square section `r` from p to q, its sides square to `side`.
    void bar(bx::Vec3 p, bx::Vec3 q, float r0, float r1, bx::Vec3 side, uint32_t color)
    {
        const bx::Vec3 d = bx::sub(q, p);
        const float    len = bx::length(d);
        const bx::Vec3 a = bx::mul(d, 1.0f / len);
        const bx::Vec3 b = bx::normalize(bx::cross(side, a));
        box(bx::mul(bx::add(p, q), 0.5f), {0.5f * len, r0, r1}, a, b, color);
    }
};

constexpr float k_w = 0.25f, k_h = 0.17f, k_t = 0.009f;   // a 10-inch tablet

} // namespace

bool TabletRenderer::create()
{
    m_prog = load_program("vs_held.sc", "fs_held.sc");
    if (!bgfx::isValid(m_prog)) return false;

    Builder b;
    const uint32_t body = rgba(0.10f, 0.105f, 0.11f), edge = rgba(0.30f, 0.31f, 0.33f);
    const uint32_t glass = rgba(0.012f, 0.014f, 0.018f, 128), skin = rgba(0.78f, 0.58f, 0.46f);
    const uint32_t sleeve = rgba(0.16f, 0.20f, 0.27f), cuff = rgba(0.11f, 0.14f, 0.19f);
    const float W = 0.5f * k_w, H = 0.5f * k_h;
    // The body, its rim a little lighter, and the glass over the front.
    b.box({-W, -H, 0.0015f}, {W, H, k_t}, body);
    b.box({-W - 0.0015f, -H - 0.0015f, 0.002f}, {W + 0.0015f, H + 0.0015f, k_t - 0.0015f}, edge);
    b.box({-W + 0.010f, -H + 0.010f, 0.0005f}, {W - 0.010f, H - 0.010f, 0.0015f}, glass);
    b.box({-W, -H, 0.0f}, {W, H, 0.0015f}, rgba(0.055f, 0.057f, 0.062f));        // the bezel
    // The hand, gripping the left edge: palm and fingers behind, the thumb on the bezel.
    const bx::Vec3 z{0, 0, 1};
    b.box({-W - 0.012f, -0.075f, k_t}, {-W + 0.055f, 0.025f, k_t + 0.026f}, skin);                   // palm
    b.box({-W - 0.024f, -0.075f, -0.008f}, {-W + 0.002f, -0.030f, k_t + 0.022f}, skin);               // round the edge
    for (int k = 0; k < 4; ++k) {
        const float fy = -0.058f + 0.022f * k;
        b.bar({-W + 0.05f, fy, k_t + 0.012f}, {-W + 0.105f - 0.006f * std::abs(k - 1.5f), fy + 0.004f, k_t + 0.006f},
              0.0085f, 0.0075f, z, skin);
    }
    b.bar({-W - 0.012f, -0.044f, -0.004f}, {-W + 0.014f, -0.020f, -0.0075f}, 0.0095f, 0.0065f, z, skin);  // thumb, lower joint
    b.bar({-W + 0.011f, -0.023f, -0.0075f}, {-W + 0.031f, -0.008f, -0.0065f}, 0.0085f, 0.006f, z, skin);  // ... and its tip
    b.bar({-W - 0.008f, -0.070f, 0.012f}, {-W - 0.03f, -0.13f, 0.03f}, 0.026f, 0.020f, z, skin);         // wrist
    b.bar({-W - 0.03f, -0.125f, 0.03f}, {-W - 0.06f, -0.20f, 0.05f}, 0.034f, 0.030f, z, cuff);           // cuff
    b.bar({-W - 0.055f, -0.19f, 0.048f}, {-W - 0.20f, -0.52f, 0.17f}, 0.040f, 0.036f, z, sleeve);       // forearm

    bgfx::VertexLayout layout;
    layout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .end();
    m_vb = bgfx::createVertexBuffer(bgfx::copy(b.v.data(), uint32_t(b.v.size() * sizeof(Vertex))), layout);
    m_ib = bgfx::createIndexBuffer(bgfx::copy(b.i.data(), uint32_t(b.i.size() * sizeof(uint16_t))));
    u_held        = bgfx::createUniform("u_held", bgfx::UniformType::Vec4);
    u_light_color = bgfx::createUniform("u_lightColor", bgfx::UniformType::Vec4);
    return true;
}

void TabletRenderer::destroy()
{
    for (bgfx::UniformHandle* u : {&u_held, &u_light_color})
        if (bgfx::isValid(*u)) bgfx::destroy(*u);
    if (bgfx::isValid(m_vb)) bgfx::destroy(m_vb);
    if (bgfx::isValid(m_ib)) bgfx::destroy(m_ib);
    if (bgfx::isValid(m_prog)) bgfx::destroy(m_prog);
    m_vb   = BGFX_INVALID_HANDLE;
    m_ib   = BGFX_INVALID_HANDLE;
    m_prog = BGFX_INVALID_HANDLE;
    u_held = u_light_color = BGFX_INVALID_HANDLE;
}

void TabletRenderer::submit(bgfx::ViewId view, uint16_t width, uint16_t height, bool homogeneous_depth, float raise,
                            const float up_view[3], const LightParams& light)
{
    if (!bgfx::isValid(m_prog) || raise <= 0.0f) return;
    float eye[16], proj[16];
    bx::mtxIdentity(eye);
    // Its own depth range: it is within half a metre, and the world's depth is cleared before it.
    bx::mtxProj(proj, 70.0f, float(width) / float(height), 0.02f, 4.0f, homogeneous_depth);
    bgfx::setViewRect(view, 0, 0, width, height);
    bgfx::setViewClear(view, BGFX_CLEAR_DEPTH, 0, 1.0f, 0);
    bgfx::setViewTransform(view, eye, proj);

    // Held low and a little left, tipped back toward the eyes; it comes up from below.
    const float e = raise * raise * (3.0f - 2.0f * raise);
    float model[16];
    bx::mtxRotateXYZ(model, bx::toRad(-16.0f - 60.0f * (1.0f - e)), bx::toRad(-8.0f), bx::toRad(4.0f));
    model[12] = -0.050f;
    model[13] = -0.140f - 0.32f * (1.0f - e);
    model[14] = 0.40f;
    bgfx::setTransform(model);

    const float l[4] = {up_view[0], up_view[1], up_view[2], 0.0f};
    float color[4];
    light.color(color);
    bgfx::setUniform(u_held, l);
    bgfx::setUniform(u_light_color, color);
    bgfx::setVertexBuffer(0, m_vb);
    bgfx::setIndexBuffer(m_ib);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LESS
                   | BGFX_STATE_MSAA);
    bgfx::submit(view, m_prog);
}

} // namespace render
