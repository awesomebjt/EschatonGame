#include "render/lamp_lights.h"

#include <algorithm>
#include <cmath>

#include "render/shader.h"
#include "render/world_renderer.h"
#include "world/formats.h"
#include "world/world_loader.h"
#include "world/wrap.h"

namespace render {

namespace {
// The lantern's glowing core, metres, and its least radius in pixels far off; the lamplight's colour
// and its brightness at full strength (over 1 saturates the core and widens the halo a little).
constexpr float k_core_m   = 0.22f;
constexpr float k_core_px  = 0.9f;
constexpr float k_level    = 1.1f;
constexpr float k_rgb[3]   = {1.0f, 0.80f, 0.55f};
} // namespace

std::vector<TreeRenderer::LampPool> LampLights::pools_of(const world::Manifest& m, const world::BridgeManifest& block,
                                                         const std::vector<std::vector<world::BridgeInstance>>& modules)
{
    std::vector<TreeRenderer::LampPool> out;
    for (size_t t = 0; t < modules.size() && t < block.types.size(); ++t) {
        const world::BridgeType& type = block.types[t];
        if (type.power <= 0) continue;
        for (const world::BridgeInstance& b : modules[t]) {
            const float  c = std::cos(b.rot), s = std::sin(b.rot);
            const double x = (b.col + 0.5) * m.chunk_x + b.x + c * type.glow[0] - s * type.glow[1];
            const double y = (b.row + 0.5) * m.chunk_y + b.y + s * type.glow[0] + c * type.glow[1];
            out.push_back({world::wrap_x(x), y, b.z + type.glow[2], type.reach, type.power});
        }
    }
    return out;
}

bool LampLights::create(const world::Manifest& m, const world::BridgeManifest& block,
                        const std::vector<std::vector<world::BridgeInstance>>& lamps)
{
    m_radius = m.radius;
    m_map_w  = m.map_w;
    m_pools  = pools_of(m, block, lamps);
    std::vector<float> points;
    points.reserve(4 * m_pools.size());
    for (const TreeRenderer::LampPool& p : m_pools)
        points.insert(points.end(), {static_cast<float>(p.x), static_cast<float>(p.y), p.top, k_core_m});
    m_count = static_cast<uint32_t>(m_pools.size());
    if (m_count == 0) return false;

    m_prog = load_program("vs_lamp_glow.sc", "fs_beacon.sc");
    if (!bgfx::isValid(m_prog)) {
        m_count = 0;
        return false;
    }
    bgfx::VertexLayout quad;
    quad.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();
    const float corners[6][3] = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, -1, 0}, {1, 1, 0}, {-1, 1, 0}};
    m_quad = bgfx::createVertexBuffer(bgfx::copy(corners, sizeof(corners)), quad);
    bgfx::VertexLayout inst;
    inst.begin().add(bgfx::Attrib::TexCoord7, 4, bgfx::AttribType::Float).end();
    m_points = bgfx::createVertexBuffer(bgfx::copy(points.data(), static_cast<uint32_t>(points.size() * sizeof(float))),
                                        inst);
    u_cylinder  = bgfx::createUniform("u_cylinder",  bgfx::UniformType::Vec4);
    u_lamp_cam  = bgfx::createUniform("u_lampCam",   bgfx::UniformType::Vec4);
    u_lamp_glow = bgfx::createUniform("u_lampGlow",  bgfx::UniformType::Vec4);
    u_fog       = bgfx::createUniform("u_fog",       bgfx::UniformType::Vec4, 2);
    u_fog_color = bgfx::createUniform("u_fogColor",  bgfx::UniformType::Vec4);
    return true;
}

void LampLights::destroy()
{
    for (bgfx::VertexBufferHandle* h : {&m_quad, &m_points})
        if (bgfx::isValid(*h)) bgfx::destroy(*h), *h = BGFX_INVALID_HANDLE;
    if (bgfx::isValid(m_prog)) bgfx::destroy(m_prog);
    m_prog = BGFX_INVALID_HANDLE;
    for (bgfx::UniformHandle* h : {&u_cylinder, &u_lamp_cam, &u_lamp_glow, &u_fog, &u_fog_color})
        if (bgfx::isValid(*h)) bgfx::destroy(*h), *h = BGFX_INVALID_HANDLE;
    m_pools.clear();
    m_count = 0;
}

void LampLights::submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, const FogParams& fog,
                        const LightParams& light)
{
    const float strength = light.lamps * scale;
    if (!enabled || strength <= 1e-3f || !ready()) return;
    const float cylinder[4] = {static_cast<float>(m_radius), static_cast<float>(cam.alt), 0, 0};
    const float lamp_cam[4] = {static_cast<float>(world::wrap_x(cam.x)), static_cast<float>(cam.y),
                               static_cast<float>(m_map_w), strength * k_level};
    const float glow[4]     = {k_rgb[0], k_rgb[1], k_rgb[2], k_core_px};
    float fog_u[8], fog_color[4];
    haze_uniform(fog, light, m_radius, fog_u);
    haze_color(fog, light, fog_color);
    bgfx::setUniform(u_cylinder, cylinder);
    bgfx::setUniform(u_lamp_cam, lamp_cam);
    bgfx::setUniform(u_lamp_glow, glow);
    bgfx::setUniform(u_fog, fog_u, 2);
    bgfx::setUniform(u_fog_color, fog_color);
    bgfx::setVertexBuffer(0, m_quad);
    bgfx::setInstanceDataBuffer(m_points, 0, m_count);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_BLEND_ADD | BGFX_STATE_MSAA
                   | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS));
    bgfx::submit(view, m_prog);
}

} // namespace render
