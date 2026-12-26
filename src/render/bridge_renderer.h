#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <bgfx/bgfx.h>

#include "render/culling.h"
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
// others of these, the maglev lines' guideway and pillars, and their stations. Every module is an instance with
// its own LOD, like the buildings near the camera. They are kept by chunk: a frame passes over the chunks
// out of view, and culls and sorts the modules of the others into (type, LOD) buckets.
class BridgeRenderer
{
public:
    bool create(const world::Manifest& m, std::vector<std::vector<world::BridgeInstance>> modules,
                const world::BridgeModels& models);
    void destroy();
    bool ready() const { return !m_types.empty(); }

    double time = 0;    // seconds, for what the monitors show

    void submit(bgfx::ViewId view, const CameraPos& cam, const Sight& view_proj, bool reversed_z,
                const FogParams& fog, const LightParams& light, const CloudShadowBinding& cloud,
                const TreeShadowBinding& shade, bgfx::TextureHandle walls,    // WorldRenderer::walls()
                const Mirrored* mirrored = nullptr);   // given, in the coarser LODs as that water mirrors them

    // Appends what the modules keep the light off (BridgeType::shade) to `out`
    // (TreeRenderer::covers). The bridges' types don't say: theirs are the decks between the pillars,
    // `underside` metres below the roadway.
    static void shade_covers(const world::Manifest& m, const world::BridgeManifest& block,
                             const std::vector<std::vector<world::BridgeInstance>>& modules,
                             const world::BridgeModels& models, std::vector<ShadeCover>& out, float underside = 0);

    const BridgeStats& stats() const { return m_stats; }

    // A type's modules, which may be moved (the transfer tables' decks); empty for a type it doesn't have.
    std::vector<world::BridgeInstance>& instances(size_t type)
    {
        static std::vector<world::BridgeInstance> none;
        if (type >= m_types.size()) return none;
        m_types[type].moves = true;
        return m_types[type].instances;
    }

    // One more of a type, which is to be moved (a boat under way): its index among instances(type).
    size_t add(size_t type, const world::BridgeInstance& b)
    {
        std::vector<world::BridgeInstance>& list = instances(type);
        list.push_back(b);
        m_types[type].lod.push_back(world::k_bridge_lods - 1);
        return list.size() - 1;
    }

    // Makes a type turn about its own x axis, at height `z` over its origin, by each instance's `slope` in
    // radians (which then shears nothing): a Ferris wheel, whose angle main.cpp sets every frame. Its
    // bounding sphere grows to hold every angle.
    void spin(size_t type, float z);

    bool  enabled = true;
    float far     = 0;   // m: none drawn farther (0: no limit); the benches stop where they'd be a pixel

private:
    struct Mesh
    {
        bgfx::VertexBufferHandle vb = BGFX_INVALID_HANDLE;
        bgfx::IndexBufferHandle  ib = BGFX_INVALID_HANDLE;
        uint32_t                 triangles = 0;
        uint32_t                 solid     = 0;   // indices before the glass, which come last
    };
    struct Type
    {
        std::array<Mesh, world::k_bridge_lods> lods;
        std::vector<world::BridgeInstance>     instances;
        std::vector<uint8_t>                   lod;      // each one's current LOD, for hysteresis
        float                                  mid = 0, radius = 0;   // bounding sphere over the origin
        float                                  spin_z = -1;   // >= 0: turned about its x axis at this height
        std::array<std::vector<world::BridgeInstance>, world::k_bridge_lods> bucket;   // per frame
        bool moves = false;      // given out to be moved: no chunk holds them, so all are visited
        // The instances' indices by chunk, chunk (col, row - m_row0) from first[col * m_rows + row]
        // to the next, so a frame visits only the chunks within reach (387,000 lamps).
        std::vector<uint32_t> first, order;
    };
    void index_chunks();
    int m_row0 = 0, m_rows = 0;
    std::vector<float>  m_cell;   // per chunk, how far from its middle, at the ground, anything of its modules is; 0: empty
    std::vector<size_t> m_near;   // per frame: the chunks visited, as first[] numbers them

    std::vector<Type>                           m_types;
    std::array<float, world::k_bridge_lods - 1> m_bands{};
    std::array<float, 16>                       m_stone{};   // u_stone: the stone's colour, the paving's, the iron's, the paint's
    std::array<float, 4 * world::k_palette>     m_palette{}; // u_palette: index.json's palette
    std::array<float, 4 * world::k_accents>     m_accents{}; // u_accents: index.json's accents
    bool   m_accented = false;
    double m_radius = 0, m_map_w = 0, m_map_h = 0, m_chunk_x = 0, m_chunk_y = 0;
    int    m_columns = 0;
    BridgeStats m_stats;

    TreeShadowUniforms  m_shade;
    bgfx::ProgramHandle m_prog         = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_mirror_prog  = BGFX_INVALID_HANDLE;   // loaded when first mirrored
    bgfx::UniformHandle u_mirror       = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_glass        = BGFX_INVALID_HANDLE;   // only for a set with glass in it
    bgfx::UniformHandle u_cylinder     = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_cam_chunk    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_grid         = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_material     = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fog          = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fog_color    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_shadow_uv    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_cloud_shadow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_cloud_shadow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_walls        = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_light_color  = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_stone        = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_palette      = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_accents      = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_spin         = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_no_cloud     = BGFX_INVALID_HANDLE;
};

} // namespace render
