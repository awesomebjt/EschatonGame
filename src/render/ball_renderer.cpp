#include "render/ball_renderer.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "render/shader.h"
#include "render/world_renderer.h"
#include "world/wrap.h"

namespace render {

bool BallRenderer::create(double radius)
{
    destroy();
    m_radius = radius;
    m_prog   = load_program("vs_ball.sc", "fs_ball.sc");
    if (!bgfx::isValid(m_prog)) return false;

    constexpr int rings = 12, segments = 20;
    std::vector<float>    vertices;
    std::vector<uint16_t> indices;
    for (int r = 0; r <= rings; ++r) {
        const float lat = std::numbers::pi_v<float> * (static_cast<float>(r) / rings - 0.5f);
        for (int s = 0; s <= segments; ++s) {
            const float a = 2.0f * std::numbers::pi_v<float> * static_cast<float>(s) / segments;
            vertices.insert(vertices.end(), {std::cos(lat) * std::cos(a), std::cos(lat) * std::sin(a), std::sin(lat)});
        }
    }
    constexpr int stride = segments + 1;
    for (int r = 0; r < rings; ++r)
        for (int s = 0; s < segments; ++s) {
            const int a = r * stride + s, b = a + stride;
            // Counter-clockwise from outside, as the avatars'.
            for (const int k : {a, a + 1, b, a + 1, b + 1, b}) indices.push_back(static_cast<uint16_t>(k));
        }
    bgfx::VertexLayout layout;
    layout.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();
    m_vb = bgfx::createVertexBuffer(bgfx::copy(vertices.data(), static_cast<uint32_t>(vertices.size() * sizeof(float))), layout);
    m_ib = bgfx::createIndexBuffer(bgfx::copy(indices.data(), static_cast<uint32_t>(indices.size() * sizeof(uint16_t))));

    u_cylinder    = bgfx::createUniform("u_cylinder",   bgfx::UniformType::Vec4);
    u_shadow_uv   = bgfx::createUniform("u_shadowUv",   bgfx::UniformType::Vec4);
    u_fog         = bgfx::createUniform("u_fog",        bgfx::UniformType::Vec4, 2);
    u_fog_color   = bgfx::createUniform("u_fogColor",   bgfx::UniformType::Vec4);
    u_light_color = bgfx::createUniform("u_lightColor", bgfx::UniformType::Vec4);
    m_shade.create();
    return true;
}

void BallRenderer::destroy()
{
    if (bgfx::isValid(m_prog)) m_shade.destroy();
    if (bgfx::isValid(m_vb)) bgfx::destroy(m_vb);
    if (bgfx::isValid(m_ib)) bgfx::destroy(m_ib);
    if (bgfx::isValid(m_prog)) bgfx::destroy(m_prog);
    for (bgfx::UniformHandle* u : {&u_cylinder, &u_shadow_uv, &u_fog, &u_fog_color, &u_light_color}) {
        if (bgfx::isValid(*u)) bgfx::destroy(*u);
        *u = BGFX_INVALID_HANDLE;
    }
    m_vb   = BGFX_INVALID_HANDLE;
    m_ib   = BGFX_INVALID_HANDLE;
    m_prog = BGFX_INVALID_HANDLE;
}

void BallRenderer::submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, const FogParams& fog,
                          const LightParams& light, const TreeShadowBinding& shade, double map_w, double map_h,
                          const std::vector<Ball>& balls)
{
    if (!bgfx::isValid(m_prog) || balls.empty()) return;
    const uint32_t     n      = static_cast<uint32_t>(balls.size());
    constexpr uint16_t stride = 64;
    if (bgfx::getAvailInstanceDataBuffer(n, stride) < n) return;
    bgfx::InstanceDataBuffer idb;
    bgfx::allocInstanceDataBuffer(&idb, n, stride);
    float* out = reinterpret_cast<float*>(idb.data);
    for (const Ball& b : balls) {
        // Camera-relative in double first, so only small numbers reach the GPU.
        out[0] = static_cast<float>(world::wrap_dx(b.x - cam.x));
        out[1] = static_cast<float>(b.y - cam.y);
        out[2] = static_cast<float>(b.alt);
        out[3] = b.radius;
        std::copy(b.turn, b.turn + 4, out + 4);
        std::copy(b.rgb[0], b.rgb[0] + 3, out + 8);
        out[11] = static_cast<float>(b.pattern);
        std::copy(b.rgb[1], b.rgb[1] + 3, out + 12);
        out[15] = 0;
        out += 16;
    }

    const float cylinder[4] = {static_cast<float>(m_radius), static_cast<float>(cam.alt), 0, 0};
    float fog_u[8], fog_color[4], light_color[4];
    haze_uniform(fog, light, m_radius, fog_u);
    haze_color(fog, light, fog_color);
    light.color(light_color);
    const float shadow_uv[4] = {static_cast<float>(world::wrap_x(cam.x) / map_w), static_cast<float>(cam.y / map_h),
                                static_cast<float>(1.0 / map_w), static_cast<float>(1.0 / map_h)};
    bgfx::setUniform(u_cylinder, cylinder);
    bgfx::setUniform(u_shadow_uv, shadow_uv);
    bgfx::setUniform(u_fog, fog_u, 2);
    bgfx::setUniform(u_fog_color, fog_color);
    bgfx::setUniform(u_light_color, light_color);
    m_shade.bind(shade, cam, shadow_uv, map_w, map_h);
    bgfx::setVertexBuffer(0, m_vb);
    bgfx::setIndexBuffer(m_ib);
    bgfx::setInstanceDataBuffer(&idb);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_MSAA | BGFX_STATE_CULL_CW
                   | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS));
    bgfx::submit(view, m_prog);
}

} // namespace render
