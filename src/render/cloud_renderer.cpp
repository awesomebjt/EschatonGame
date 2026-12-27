#include "render/cloud_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "render/shader.h"
#include "render/world_renderer.h"
#include "world/wrap.h"

namespace render {

namespace {

// ~49 m per texel over the 25.1 × 32 km floor: clouds are 300–900 m across and the
// shadows are soft along the axis anyway.
constexpr int k_shadow_w = 512;

struct PuffInstance
{
    float x, y, alt, radius;
    float base, height, shade, opacity;
};
static_assert(sizeof(PuffInstance) == 32);

} // namespace

bool CloudRenderer::create(double radius, double map_w, double map_h, int spin)
{
    if (spin < 0) {
        m_params.wind_x = -m_params.wind_x;
        m_params.lean   = -m_params.lean;
    }
    m_radius = radius;
    m_map_w  = map_w;
    m_map_h  = map_h;

    m_prog = load_program("vs_cloud.sc", "fs_cloud.sc");
    if (!bgfx::isValid(m_prog)) return false;

    bgfx::VertexLayout layout;
    layout.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();
    const float quad[6][3] = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, -1, 0}, {1, 1, 0}, {-1, 1, 0}};
    m_quad = bgfx::createVertexBuffer(bgfx::copy(quad, sizeof(quad)), layout);

    // Shared by name with the world renderer; bgfx refcounts them.
    u_cylinder  = bgfx::createUniform("u_cylinder", bgfx::UniformType::Vec4);
    u_fog       = bgfx::createUniform("u_fog", bgfx::UniformType::Vec4, 2);
    u_fog_color = bgfx::createUniform("u_fogColor", bgfx::UniformType::Vec4);
    u_light_color = bgfx::createUniform("u_lightColor", bgfx::UniformType::Vec4);

    set_params(m_params);
    return true;
}

void CloudRenderer::destroy()
{
    if (bgfx::isValid(m_prog))   bgfx::destroy(m_prog);
    if (bgfx::isValid(m_quad))   bgfx::destroy(m_quad);
    if (bgfx::isValid(m_shadow)) bgfx::destroy(m_shadow);
    for (auto* u : {&u_cylinder, &u_fog, &u_fog_color, &u_light_color}) if (bgfx::isValid(*u)) bgfx::destroy(*u);
    m_prog = BGFX_INVALID_HANDLE;
    m_quad = BGFX_INVALID_HANDLE;
    m_shadow = BGFX_INVALID_HANDLE;
    u_cylinder = u_fog = u_fog_color = u_light_color = BGFX_INVALID_HANDLE;
    m_field = {};
}

void CloudRenderer::set_params(const world::CloudParams& params)
{
    m_params = params;
    m_sorted.clear();
    m_field  = world::generate_clouds(params, m_map_w, m_map_h, m_radius);

    const int sh = static_cast<int>(std::lround(k_shadow_w * m_map_h / m_map_w));
    const std::vector<uint8_t> shadow =
        world::cloud_shadow_map(m_field, params, k_shadow_w, sh, m_map_w, m_map_h, m_radius);
    if (bgfx::isValid(m_shadow)) bgfx::destroy(m_shadow);
    // Default sampler state: linear, repeat in both axes, matching the field's wrap.
    m_shadow = bgfx::createTexture2D(static_cast<uint16_t>(k_shadow_w), static_cast<uint16_t>(sh), false, 1,
                                     bgfx::TextureFormat::R8, 0, bgfx::copy(shadow.data(), uint32_t(shadow.size())));
}

void CloudRenderer::update(double dt)
{
    // Wind is true metres per second at the cloud layer; map x is floor metres.
    const double sx = world::cloud_x_scale(m_radius, m_params.base_alt);
    m_offset_x = std::fmod(m_offset_x + m_params.wind_x * sx * dt, m_map_w);
    m_offset_y = std::fmod(m_offset_y + m_params.wind_y * dt, m_map_h);
}

void CloudRenderer::submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, const FogParams& fog,
                           const LightParams& light)
{
    m_drawn = 0;
    if (!enabled || !bgfx::isValid(m_prog) || m_field.clouds.empty()) return;

    // Gather every puff with its camera distance, using the same projection as
    // cyl_position. The haze no longer hides anything, and the whole field is ~5k
    // puffs, so there is no distance cull.
    const double R = m_radius;
    m_at.resize(m_field.clouds.size());
    for (size_t ci = 0; ci < m_field.clouds.size(); ++ci) {
        const world::Cloud& c = m_field.clouds[ci];
        // The field repeats along the axis (so the wind can carry it), but the habitat
        // doesn't: each cloud is drawn once, at its position within [0, map_h), and
        // never over the mountains beyond the ends, where it would sit inside the range.
        double cy = std::fmod(c.y + m_offset_y, m_map_h);
        if (cy < 0.0) cy += m_map_h;
        m_at[ci] = {world::wrap_dx(c.x + m_offset_x - cam.x), cy - cam.y};
    }
    // The puffs stay in the last frame's order, which is nearly this one's.
    if (m_sorted.size() != m_field.puffs.size()) {
        m_sorted.clear();
        for (uint32_t ci = 0; ci < m_field.clouds.size(); ++ci)
            for (uint32_t k = 0; k < m_field.clouds[ci].puff_count; ++k)
                m_sorted.push_back({0, ci, m_field.clouds[ci].first_puff + k, {}});
    }
    if (m_sorted.empty()) return;
    for (Sorted& q : m_sorted) {
        const world::Puff& p = m_field.puffs[q.puff];
        const double alt = m_field.clouds[q.cloud].base + p.z;
        const double dx  = m_at[q.cloud][0] + p.x * world::cloud_x_scale(R, alt);
        const double dy  = m_at[q.cloud][1] + p.y;
        const double th  = dx / R, r = R - alt, s = std::sin(0.5 * th);
        const double rx  = r * std::sin(th);
        const double ry  = alt - cam.alt + 2.0 * r * s * s;
        q.dist   = static_cast<float>(std::sqrt(rx * rx + ry * ry + dy * dy));
        q.pos[0] = static_cast<float>(dx);
        q.pos[1] = static_cast<float>(dy);
        q.pos[2] = static_cast<float>(alt);
    }
    // Each into its place among those before it: a few steps from one frame to the next. After a jump, from scratch.
    size_t steps = 0;
    for (size_t k = 1; k < m_sorted.size() && steps < 8 * m_sorted.size(); ++k) {
        const Sorted q = m_sorted[k];
        size_t       at = k;
        for (; at > 0 && m_sorted[at - 1].dist < q.dist; --at, ++steps) m_sorted[at] = m_sorted[at - 1];
        m_sorted[at] = q;
    }
    if (steps >= 8 * m_sorted.size())
        std::sort(m_sorted.begin(), m_sorted.end(), [](const Sorted& a, const Sorted& b) { return a.dist > b.dist; });

    const uint32_t n = bgfx::getAvailInstanceDataBuffer(static_cast<uint32_t>(m_sorted.size()), sizeof(PuffInstance));
    if (n == 0) return;
    bgfx::InstanceDataBuffer idb;
    bgfx::allocInstanceDataBuffer(&idb, n, sizeof(PuffInstance));
    auto* out = reinterpret_cast<PuffInstance*>(idb.data);
    // If the buffer came up short, keep the nearest puffs (the end of the sort).
    const size_t first = m_sorted.size() - n;
    for (uint32_t k = 0; k < n; ++k) {
        const Sorted&       s = m_sorted[first + k];
        const world::Cloud& c = m_field.clouds[s.cloud];
        const float         r = m_field.puffs[s.puff].radius;
        // Fade puffs the camera is in or near, so noclip can fly through cloud.
        const float opacity = std::clamp((s.dist - 0.5f * r) / r, 0.0f, 1.0f);
        out[k] = {s.pos[0], s.pos[1], s.pos[2], r, c.base, c.height, c.shade, opacity};
    }
    m_drawn = n;

    const float cylinder[4]  = {static_cast<float>(R), static_cast<float>(cam.alt), 0, 0};
    float fog_u[8];
    haze_uniform(fog, light, R, fog_u);
    float fog_color[4];
    haze_color(fog, light, fog_color);
    bgfx::setUniform(u_cylinder, cylinder);
    bgfx::setUniform(u_fog, fog_u, 2);
    bgfx::setUniform(u_fog_color, fog_color);
    float light_color[4];
    light.color(light_color);
    bgfx::setUniform(u_light_color, light_color);
    bgfx::setVertexBuffer(0, m_quad);
    bgfx::setInstanceDataBuffer(&idb);
    // Depth-tested against the city (towers can hide low clouds near the horizon),
    // never written: the puffs overlap and are blended in sorted order.
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA
                   | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS));
    bgfx::submit(view, m_prog);
}

} // namespace render
