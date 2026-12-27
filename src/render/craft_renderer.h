#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <bgfx/bgfx.h>

#include "render/culling.h"
#include "render/tree_shadow.h"
#include "render/world_renderer.h"
#include "world/craft_models.h"

namespace game { class CraftSystem; }

namespace render {

struct CraftStats
{
    std::array<uint32_t, world::k_craft_lods> drawn{};   // craft last frame, by LOD
    uint32_t draws     = 0;
    uint64_t triangles = 0;
};

// The passenger craft (game::CraftSystem), wherever its clock says they are: each placed rigidly from its
// pose in the north hub's frame, worked out in double on the CPU, so that one a player rides keeps still
// around them; its door turned about its hinge, or slid. One LOD per craft by its distance; solid, then the glass
// blended, as the trains. The ferry between the cylinders is one of them, with a model of its own.
class CraftRenderer
{
public:
    bool create(const world::Manifest& m, const game::CraftSystem& craft, const world::CraftModels& models,
                const world::CraftModels* ferry = nullptr);
    void destroy();
    bool ready() const { return bgfx::isValid(m_prog); }

    void submit(bgfx::ViewId view, const CameraPos& cam, const Sight& view_proj, bool reversed_z,
                const FogParams& fog, const LightParams& light, const CloudShadowBinding& cloud,
                const TreeShadowBinding& shade, const game::CraftSystem& craft, int only = -1);

    const CraftStats& stats() const { return m_stats; }

private:
    struct Mesh
    {
        bgfx::VertexBufferHandle vb = BGFX_INVALID_HANDLE;
        bgfx::IndexBufferHandle  ib = BGFX_INVALID_HANDLE;
        uint32_t                 solid = 0, glass = 0;    // indices: the solid ones first
    };

    struct Model
    {
        std::array<Mesh, world::k_craft_lods> body, door;
        std::array<float, world::k_craft_lods - 1>  bands{};
        std::array<float, 4 * world::k_craft_accents> accents{};
        float reach = 0;                  // from its middle to the farthest of it, its door down
    };

    void draw(bgfx::ViewId view, const Model& model, const Mesh& mesh, const float mtx[16], uint64_t solid, uint64_t glass);

    Model                m_models[2];     // the passenger craft's, the ferry's
    std::vector<float>   m_spin;          // how far each craft's fans have turned, radians
    double               m_clock = 0;     // when they had
    std::vector<uint8_t> m_lod;           // of each craft, for hysteresis
    std::vector<float>   m_colors;        // u_train
    double m_radius = 0, m_map_w = 0, m_map_h = 0;
    CraftStats m_stats;

    // This frame's, for draw().
    float m_cylinder[4]{}, m_fog[8]{}, m_fog_color[4]{}, m_light_color[4]{}, m_shadow_uv[4]{}, m_cloud_k[4]{};
    float m_craft[4]{};
    bool  m_has_cloud = false;
    CloudShadowBinding m_cloud;
    TreeShadowBinding  m_shade_binding;
    CameraPos          m_cam;

    TreeShadowUniforms  m_shade;
    bgfx::ProgramHandle m_prog         = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_cylinder     = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fog          = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fog_color    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_shadow_uv    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_cloud_shadow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_cloud_shadow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_light_color  = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_train        = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_accent       = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_craft        = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_no_cloud     = BGFX_INVALID_HANDLE;
};

} // namespace render
