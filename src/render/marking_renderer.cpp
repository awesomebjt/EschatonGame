#include "render/marking_renderer.h"

#include <algorithm>
#include <cmath>

#include "render/shader.h"
#include "render/world_renderer.h"
#include "world/formats.h"
#include "world/markings.h"
#include "world/world_loader.h"
#include "world/wrap.h"

namespace render {

namespace {
// Pieces along a strip: 6 m of the longest line, so that it bends with the terrain (its facets are 24 m).
constexpr uint16_t k_pieces = 8;
constexpr float    k_pixel  = 2.0f * 0.7002f / 720.0f;   // radians: the 70° view over the window's height
} // namespace

bool MarkingRenderer::create(const world::Manifest& m, const world::Markings& markings)
{
    m_radius  = m.radius;
    m_map_w   = m.map_w;
    m_map_h   = m.map_h;
    m_chunk_x = m.chunk_x;
    m_chunk_y = m.chunk_y;
    m_columns = m.columns;
    m_rows    = m.rows;
    m_facet   = world::terrain_facet(m.chunk_x);
    m_offsets = markings.offsets;
    if (markings.instances.empty()) return false;

    m_prog = load_program("vs_marking.sc", "fs_marking.sc");
    if (!bgfx::isValid(m_prog)) return false;
    // A line may reach out of its chunk by half its length.
    const double reach = 25.0;
    const double lo[3] = {-0.5 * m_chunk_x - reach, -0.5 * m_chunk_y - reach, -0.2};
    const double hi[3] = {0.5 * m_chunk_x + reach, 0.5 * m_chunk_y + reach, 7.0};
    m_bounds = cyl_box_sphere(m_radius, lo, hi);

    std::vector<float>    strip;
    std::vector<uint16_t> index;
    for (uint16_t k = 0; k <= k_pieces; ++k) {
        const float s = static_cast<float>(k) / k_pieces;
        strip.insert(strip.end(), {s, -1.0f, 0.0f, s, 1.0f, 0.0f});
        if (k == k_pieces) break;
        const uint16_t a = static_cast<uint16_t>(2 * k);
        for (int q : {0, 2, 1, 1, 2, 3}) index.push_back(static_cast<uint16_t>(a + q));
    }
    bgfx::VertexLayout layout;
    layout.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();
    m_strip = bgfx::createVertexBuffer(bgfx::copy(strip.data(), static_cast<uint32_t>(strip.size() * sizeof(float))), layout);
    m_index = bgfx::createIndexBuffer(bgfx::copy(index.data(), static_cast<uint32_t>(index.size() * sizeof(uint16_t))));
    bgfx::VertexLayout inst;
    inst.begin()
        .add(bgfx::Attrib::TexCoord7, 4, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord6, 4, bgfx::AttribType::Float)
        .end();
    static_assert(sizeof(world::MarkingInstance) == 32);
    m_instances = bgfx::createVertexBuffer(
        bgfx::copy(markings.instances.data(), static_cast<uint32_t>(markings.instances.size() * sizeof(world::MarkingInstance))),
        inst);
    const uint8_t none[4] = {0, 0, 0, 255};
    m_no_shadow    = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::RGBA8, 0, bgfx::copy(none, 4));
    u_cylinder     = bgfx::createUniform("u_cylinder",    bgfx::UniformType::Vec4);
    u_offset       = bgfx::createUniform("u_offset",      bgfx::UniformType::Vec4);
    u_marking      = bgfx::createUniform("u_marking",     bgfx::UniformType::Vec4);
    u_shadow_uv    = bgfx::createUniform("u_shadowUv",    bgfx::UniformType::Vec4);
    u_cloud_shadow = bgfx::createUniform("u_cloudShadow", bgfx::UniformType::Vec4);
    s_cloud_shadow = bgfx::createUniform("s_cloudShadow", bgfx::UniformType::Sampler);
    u_light_color  = bgfx::createUniform("u_lightColor",  bgfx::UniformType::Vec4);
    u_fog          = bgfx::createUniform("u_fog",         bgfx::UniformType::Vec4, 2);
    u_fog_color    = bgfx::createUniform("u_fogColor",    bgfx::UniformType::Vec4);
    m_shade.create();
    m_count = static_cast<uint32_t>(markings.instances.size());
    return true;
}

void MarkingRenderer::destroy()
{
    if (bgfx::isValid(m_prog)) bgfx::destroy(m_prog);
    m_prog = BGFX_INVALID_HANDLE;
    for (bgfx::VertexBufferHandle* h : {&m_strip, &m_instances})
        if (bgfx::isValid(*h)) bgfx::destroy(*h), *h = BGFX_INVALID_HANDLE;
    if (bgfx::isValid(m_index)) bgfx::destroy(m_index);
    m_index = BGFX_INVALID_HANDLE;
    if (bgfx::isValid(m_no_shadow)) bgfx::destroy(m_no_shadow);
    m_no_shadow = BGFX_INVALID_HANDLE;
    for (bgfx::UniformHandle* h : {&u_cylinder, &u_offset, &u_marking, &u_shadow_uv, &u_cloud_shadow, &s_cloud_shadow,
                                   &u_light_color, &u_fog, &u_fog_color})
        if (bgfx::isValid(*h)) bgfx::destroy(*h), *h = BGFX_INVALID_HANDLE;
    if (m_count) m_shade.destroy();
    m_offsets.clear();
    m_count = 0;
}

void MarkingRenderer::submit(bgfx::ViewId view, const CameraPos& cam_in, const float view_proj[16], bool reversed_z,
                             const FogParams& fog, const LightParams& light, const CloudShadowBinding& clouds,
                             const TreeShadowBinding& shade)
{
    m_draws = 0;
    if (!enabled || !ready() || cam_in.alt > far) return;
    CameraPos cam = cam_in;
    cam.x = world::wrap_x(cam.x);
    float planes[4][4];
    frustum_planes(view_proj, planes);

    const float cylinder[4] = {static_cast<float>(m_radius), static_cast<float>(cam.alt), 0, 0};
    float fog_u[8], fog_color[4], light_color[4];
    haze_uniform(fog, light, m_radius, fog_u);
    haze_color(fog, light, fog_color);
    light.color(light_color);
    const bool   has_cloud = bgfx::isValid(clouds.texture) && clouds.strength > 0;
    const double su = (cam.x - clouds.offset_x) / m_map_w;
    const double sv = (cam.y - clouds.offset_y) / m_map_h;
    const float shadow_uv[4] = {static_cast<float>(su - std::floor(su)), static_cast<float>(sv - std::floor(sv)),
                                static_cast<float>(1.0 / m_map_w), static_cast<float>(1.0 / m_map_h)};
    const float cloud_k[4]   = {has_cloud ? clouds.strength : 0.0f, 0, 0, 0};
    const float marking[4]   = {static_cast<float>(m_facet), static_cast<float>(std::fmod(cam.x, m_facet)), k_pixel, far};

    // The chunks within reach.
    const int c0 = static_cast<int>(std::floor((cam.x - far) / m_chunk_x)), c1 = static_cast<int>(std::floor((cam.x + far) / m_chunk_x));
    const int r0 = std::max(0, static_cast<int>(std::floor((cam.y - far) / m_chunk_y)));
    const int r1 = std::min(m_rows - 1, static_cast<int>(std::floor((cam.y + far) / m_chunk_y)));
    for (int r = r0; r <= r1; ++r) {
        for (int c = c0; c <= c1; ++c) {
            const size_t   chunk = static_cast<size_t>(r) * m_columns + static_cast<size_t>(((c % m_columns) + m_columns) % m_columns);
            const uint32_t first = m_offsets[chunk], n = m_offsets[chunk + 1] - first;
            if (n == 0) continue;
            const double dx = (c + 0.5) * m_chunk_x - cam.x, dy = (r + 0.5) * m_chunk_y - cam.y;
            float p[3];
            cyl_position(m_radius, cam.alt, dx + m_bounds.x, dy + m_bounds.y, m_bounds.z, p);
            if (std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]) > far + m_bounds.radius) continue;
            if (!sphere_visible(planes, p, m_bounds.radius)) continue;
            const float offset[4] = {static_cast<float>(dx), static_cast<float>(dy), 0, 0};
            bgfx::setUniform(u_cylinder, cylinder);
            bgfx::setUniform(u_offset, offset);
            bgfx::setUniform(u_marking, marking);
            bgfx::setUniform(u_shadow_uv, shadow_uv);
            bgfx::setUniform(u_cloud_shadow, cloud_k);
            bgfx::setTexture(0, s_cloud_shadow, has_cloud ? clouds.texture : m_no_shadow);
            bgfx::setUniform(u_light_color, light_color);
            bgfx::setUniform(u_fog, fog_u, 2);
            bgfx::setUniform(u_fog_color, fog_color);
            m_shade.bind(shade, cam, shadow_uv, m_map_w, m_map_h);
            bgfx::setVertexBuffer(0, m_strip);
            bgfx::setIndexBuffer(m_index);
            bgfx::setInstanceDataBuffer(m_instances, first, n);
            bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA
                           | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS));
            bgfx::submit(view, m_prog);
            ++m_draws;
        }
    }
}

} // namespace render
