#pragma once

#include <cstdint>
#include <vector>

#include <bgfx/bgfx.h>

#include "render/culling.h"
#include "render/tree_shadow.h"

namespace world {
struct Manifest;
struct Markings;
}

namespace render {

struct CameraPos;
struct FogParams;
struct LightParams;
struct CloudShadowBinding;

// The lines, crossings and manhole covers on the roads (world::Markings), laid over the terrain as blended
// strips from one static instance buffer: a draw for each run of chunks in view. Each strip bends with
// the terrain's own facets (vs_marking), so it lies on the road rather than over it.
class MarkingRenderer
{
public:
    bool create(const world::Manifest& m, const world::Markings& markings);
    void destroy();
    bool ready() const { return m_count > 0; }

    // Any time in the world's view, after what the roads are part of is opaque: bgfx draws blended last.
    void submit(bgfx::ViewId view, const CameraPos& cam, const float view_proj[16], bool reversed_z,
                const FogParams& fog, const LightParams& light, const CloudShadowBinding& clouds,
                const TreeShadowBinding& shade);

    bool     enabled = true;
    // Where they have faded out: a lane line is a twentieth of a pixel there, and a crossing a few.
    float    far = 1400.0f;
    uint32_t count() const { return m_count; }
    uint32_t draws() const { return m_draws; }

private:
    double m_radius = 0, m_map_w = 0, m_map_h = 0, m_chunk_x = 0, m_chunk_y = 0, m_facet = 0;
    int    m_columns = 0, m_rows = 0;
    uint32_t                 m_count = 0, m_draws = 0;
    std::vector<uint32_t>    m_offsets;
    CylSphere                m_bounds;         // round any chunk's, from its centre
    bgfx::ProgramHandle      m_prog  = BGFX_INVALID_HANDLE;
    bgfx::VertexBufferHandle m_strip = BGFX_INVALID_HANDLE;
    bgfx::IndexBufferHandle  m_index = BGFX_INVALID_HANDLE;
    bgfx::VertexBufferHandle m_instances = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle      m_no_shadow = BGFX_INVALID_HANDLE;
    TreeShadowUniforms       m_shade;
    bgfx::UniformHandle      u_cylinder = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_offset = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_marking = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_shadow_uv = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_cloud_shadow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      s_cloud_shadow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_light_color = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_fog = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_fog_color = BGFX_INVALID_HANDLE;
};

} // namespace render
