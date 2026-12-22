#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <bgfx/bgfx.h>

#include "render/tree_renderer.h"
#include "render/tree_shadow.h"
#include "render/world_renderer.h"
#include "world/bridge_models.h"
#include "world/world_loader.h"

namespace render {

struct BridgeStats
{
    std::array<uint32_t, world::k_bridge_lods> drawn{};   // modules last frame, by LOD
    uint32_t draws     = 0;
    uint64_t triangles = 0;
};

// The bridges' stonework: parapets, arches, pillars, pylons (their roadways are terrain); and, in
// others of these, the maglev lines' guideway and pillars, their stations, and the scaffolds at the
// strips' ends, which are rigid (BridgeManifest::rigid). Every module is an instance with
// its own LOD, like the buildings near the camera; there are only ~25,000 in all on the whole
// cylinder, so all of them are culled and sorted into (type, LOD) buckets each frame, with no
// far path.
class BridgeRenderer
{
public:
    bool create(const world::Manifest& m, std::vector<std::vector<world::BridgeInstance>> modules,
                const world::BridgeModels& models, bool rigid = false);
    void destroy();
    bool ready() const { return !m_types.empty(); }

    void submit(bgfx::ViewId view, const CameraPos& cam, const float view_proj[16], bool reversed_z,
                const FogParams& fog, const LightParams& light, const CloudShadowBinding& cloud,
                const TreeShadowBinding& shade);

    // Appends what the modules keep the light off (BridgeType::shade) to `out`
    // (TreeRenderer::covers). The bridges' types don't say: theirs are the decks between the pillars,
    // `underside` metres below the roadway.
    static void shade_covers(const world::Manifest& m, const world::BridgeManifest& block,
                             const std::vector<std::vector<world::BridgeInstance>>& modules,
                             const world::BridgeModels& models, std::vector<ShadeCover>& out, float underside = 0);

    const BridgeStats& stats() const { return m_stats; }

    bool enabled = true;

private:
    struct Mesh
    {
        bgfx::VertexBufferHandle vb = BGFX_INVALID_HANDLE;
        bgfx::IndexBufferHandle  ib = BGFX_INVALID_HANDLE;
        uint32_t                 triangles = 0;
    };
    struct Type
    {
        std::array<Mesh, world::k_bridge_lods> lods;
        std::vector<world::BridgeInstance>     instances;
        std::vector<uint8_t>                   lod;      // each one's current LOD, for hysteresis
        float                                  mid = 0, radius = 0;   // bounding sphere over the origin
        std::array<std::vector<world::BridgeInstance>, world::k_bridge_lods> bucket;   // per frame
        std::optional<world::Lattice>          lattice;
    };

    std::vector<Type>                           m_types;
    std::array<float, world::k_bridge_lods - 1> m_bands{};
    std::array<float, 16>                       m_stone{};   // u_stone: the stone's colour, the paving's, the iron's, the paint's
    bool   m_rigid = false;
    double m_radius = 0, m_map_w = 0, m_map_h = 0, m_chunk_x = 0, m_chunk_y = 0;
    int    m_columns = 0;
    BridgeStats m_stats;

    TreeShadowUniforms  m_shade;
    bgfx::ProgramHandle m_prog         = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_ribbon_prog  = BGFX_INVALID_HANDLE;    // vs_lattice, if any type needs it
    bgfx::VertexBufferHandle m_ribbon_vb = BGFX_INVALID_HANDLE;
    bgfx::IndexBufferHandle  m_ribbon_ib = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_lattice      = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_cylinder     = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_cam_chunk    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_grid         = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_material     = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fog          = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fog_color    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_shadow_uv    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_cloud_shadow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_cloud_shadow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_light_color  = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_stone        = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_no_cloud     = BGFX_INVALID_HANDLE;
};

} // namespace render
