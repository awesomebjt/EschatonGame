#include "render/tree_shadow.h"

#include "render/world_renderer.h"
#include "world/wrap.h"

namespace render {

void TreeShadowUniforms::create()
{
    u_tree_shadow     = bgfx::createUniform("u_treeShadow",    bgfx::UniformType::Vec4);
    u_tree_shadow_far = bgfx::createUniform("u_treeShadowFar", bgfx::UniformType::Vec4);
    u_tree_shadow_map = bgfx::createUniform("u_treeShadowMap", bgfx::UniformType::Vec4);
    u_craft_spot      = bgfx::createUniform("u_craftSpot",     bgfx::UniformType::Vec4, 3 * k_craft_spots);
    u_head_light      = bgfx::createUniform("u_headLight",     bgfx::UniformType::Vec4);
    s_head_light      = bgfx::createUniform("s_headLight",     bgfx::UniformType::Sampler);
    s_tree_shadow     = bgfx::createUniform("s_treeShadow",    bgfx::UniformType::Sampler);
    s_tree_shadow_far = bgfx::createUniform("s_treeShadowFar", bgfx::UniformType::Sampler);
    const uint8_t none[4] = {0, 0, 0, 255};
    m_none = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::RGBA8,
                                   BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP, bgfx::copy(none, 4));
}

void TreeShadowUniforms::destroy()
{
    for (bgfx::UniformHandle* h : {&u_tree_shadow, &u_tree_shadow_far, &u_tree_shadow_map, &u_craft_spot, &u_head_light, &s_head_light, &s_tree_shadow,
                                   &s_tree_shadow_far}) {
        if (bgfx::isValid(*h)) bgfx::destroy(*h);
        *h = BGFX_INVALID_HANDLE;
    }
    if (bgfx::isValid(m_none)) bgfx::destroy(m_none);
    m_none = BGFX_INVALID_HANDLE;
}

void TreeShadowUniforms::bind(const TreeShadowBinding& b, const CameraPos& cam, const float cloud_uv[2],
                              double map_w, double map_h) const
{
    // The maps carry the lamps' light as well as the shade: bound for either.
    const bool on = (b.strength > 0 || b.lamps > 0) && bgfx::isValid(b.far_texture);
    const bool near = on && bgfx::isValid(b.near_texture) && b.fade_end > 0;
    const double rx = world::wrap_dx(cam.x - b.near_x);
    const double ry = cam.y - b.near_y;
    const float window[4] = {static_cast<float>(0.5 + rx / b.near_extent),
                             static_cast<float>(0.5 + ry / b.near_extent),
                             static_cast<float>(1.0 / b.near_extent), on ? b.strength : 0.0f};
    // The far map spans the floor at (x / map_w, y / map_h); a fragment's cloud uv is
    // the camera's plus the same per-metre steps, so the two differ by a constant.
    const float far[4] = {static_cast<float>(world::wrap_x(cam.x) / map_w - cloud_uv[0]),
                          static_cast<float>(cam.y / map_h - cloud_uv[1]),
                          near ? b.fade_start : -2.0f, near ? b.fade_end : -1.0f};   // no window: far map only
    const float map[4] = {static_cast<float>(map_w), static_cast<float>(map_h), b.altitude_unit,
                          on ? b.lamps : 0.0f};
    bgfx::setUniform(u_tree_shadow, window);
    bgfx::setUniform(u_tree_shadow_far, far);
    bgfx::setUniform(u_tree_shadow_map, map);
    static_assert(sizeof(b.spots) == k_craft_spots * 3 * 4 * sizeof(float));
    bgfx::setUniform(u_craft_spot, b.spots.data(), 3 * k_craft_spots);
    const bool  lit = b.lamps > 0 && bgfx::isValid(b.head_texture);
    const float head[4] = {static_cast<float>(0.5 + world::wrap_dx(cam.x - b.head_x) / b.head_extent),
                           static_cast<float>(0.5 + (cam.y - b.head_y) / b.head_extent), 1.0f / b.head_extent,
                           lit ? 0.85f * b.lamps : 0.0f};
    bgfx::setUniform(u_head_light, head);
    bgfx::setTexture(9, s_head_light, lit ? b.head_texture : m_none);
    bgfx::setTexture(1, s_tree_shadow, near ? b.near_texture : m_none);
    bgfx::setTexture(2, s_tree_shadow_far, on ? b.far_texture : m_none);
}

} // namespace render
