#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <bgfx/bgfx.h>

#include "render/culling.h"
#include "render/world_renderer.h"
#include "world/hub.h"
#include "world/pipes.h"

namespace render {

struct PipeStats
{
    uint32_t draws     = 0;
    uint64_t triangles = 0;
};

// The cooling's pipes on the struts, the hubs' shells and the domes (world/pipes.h). The tubes are swept
// here at load from their middle lines: the vertex shader stands each vertex off its line by the radius, or
// by just over half a pixel where a pixel is wider, thinned by as much, so a pipe 5 m across is still an
// even line from the other end of the habitat rather than a row of dots. An end's bundle is one mesh, drawn
// once a strut, cut in sections by the distance from the apex; each section picks its own LOD (24, 12 or 6
// sides, the same vertices) and neighbours of one LOD go in one draw. What holds them is drawn near only.
class PipeRenderer
{
public:
    bool create(const world::Manifest& m, const std::vector<world::PipeBundle>& ends);
    void destroy();
    bool ready() const { return bgfx::isValid(m_prog) && !m_ends.empty(); }

    void submit(bgfx::ViewId view, const CameraPos& cam, const Sight& view_proj, bool reversed_z, const FogParams& fog,
                const LightParams& light);

    const PipeStats& stats() const { return m_stats; }

private:
    static constexpr size_t k_lods = 3;
    struct Section
    {
        std::array<float, 3>                c{};           // a sphere round it, in the hub's frame
        float                               radius = 0;
        std::array<uint32_t, k_lods + 2>    start{}, count{};  // indices: the tubes by LOD, the supports, the shade
    };
    struct End
    {
        world::HubFrame          frame;
        std::vector<Section>     sections;
        bgfx::VertexBufferHandle vb = BGFX_INVALID_HANDLE;
        bgfx::IndexBufferHandle  ib = BGFX_INVALID_HANDLE;
    };

    std::vector<End>   m_ends;
    int                m_bundles = 0;
    double             m_radius  = 0;
    std::vector<float> m_colors;            // u_pipe, by world::PipeKind
    float              m_light[4]{};
    PipeStats          m_stats;

    bgfx::ProgramHandle m_prog        = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_cylinder    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fog         = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fog_color   = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_light_color = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_pipe        = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_pipe_light  = BGFX_INVALID_HANDLE;
};

} // namespace render
