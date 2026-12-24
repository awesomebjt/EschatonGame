#pragma once

#include <cstdint>
#include <vector>

#include <bgfx/bgfx.h>

#include "render/tree_renderer.h"   // TreeRenderer::LampPool

namespace world {
struct BridgeManifest;
struct BridgeInstance;
struct Manifest;
}

namespace render {

struct CameraPos;
struct FogParams;
struct LightParams;

// The street lamps' glow at night: a small warm point with a soft halo at every lantern on the cylinder
// (387,000 of them on the default seed), from one static instance buffer in one draw. The vertex shader
// does what MonumentLights does on the CPU: the wrap, the clear air's transmittance, and a least size
// in pixels, so the far side's streets show as strings of faint points; a far lamp's light is spread
// over that pixel rather than kept whole, or the far side would be a sheet of light. What the lamps
// light (their pools on the ground and the walls) is TreeRenderer's window and far map.
class LampLights
{
public:
    // Every lamp of the manifest's `lamps` block (their types' glow points, reach and power).
    bool create(const world::Manifest& m, const world::BridgeManifest& block,
                const std::vector<std::vector<world::BridgeInstance>>& lamps);
    void destroy();
    bool ready() const { return m_count > 0; }

    // The pools of light for TreeRenderer::lamps of a module set whose types have a glow: the lamps', and what
    // falls out of the diners' windows, which have no lantern to draw.
    static std::vector<TreeRenderer::LampPool> pools_of(const world::Manifest& m, const world::BridgeManifest& block,
                                                        const std::vector<std::vector<world::BridgeInstance>>& modules);
    // These lamps'.
    const std::vector<TreeRenderer::LampPool>& pools() const { return m_pools; }

    // Additive, after the opaque world, depth-tested; LightParams::lamps is its strength.
    void submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, const FogParams& fog,
                const LightParams& light);

    bool  enabled = true;
    float scale   = 1.0f;   // brightness on top of LightParams::lamps (console)
    uint32_t count() const { return m_count; }

private:
    std::vector<TreeRenderer::LampPool> m_pools;
    double                   m_radius = 0, m_map_w = 0;
    uint32_t                 m_count  = 0;
    bgfx::ProgramHandle      m_prog   = BGFX_INVALID_HANDLE;
    bgfx::VertexBufferHandle m_quad   = BGFX_INVALID_HANDLE;
    bgfx::VertexBufferHandle m_points = BGFX_INVALID_HANDLE;   // instance data: x, y, altitude, core radius
    bgfx::UniformHandle      u_cylinder = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_lamp_cam = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_lamp_glow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_fog = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_fog_color = BGFX_INVALID_HANDLE;
};

} // namespace render
