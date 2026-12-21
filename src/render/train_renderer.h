#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <bgfx/bgfx.h>

#include "render/tree_shadow.h"
#include "render/world_renderer.h"
#include "world/train_models.h"

namespace game { class TrainSystem; }

namespace render {

struct TrainStats
{
    std::array<uint32_t, world::k_train_lods> drawn{};   // cars last frame, by LOD
    uint32_t draws     = 0;
    uint64_t triangles = 0;
};

// The maglev's trains, wherever TrainSystem's clock says they are. A few hundred cars, each with
// its own LOD, culled and sorted into (car, LOD) buckets every frame. Near ones are drawn in two
// passes: everything solid, the inside included, then their windows, blended over it.
class TrainRenderer
{
public:
    bool create(const world::Manifest& m, const world::TrainShape& shape, const world::TrainModels& models);
    void destroy();
    bool ready() const { return !m_cars.empty(); }

    void submit(bgfx::ViewId view, const CameraPos& cam, const float view_proj[16], bool reversed_z,
                const FogParams& fog, const LightParams& light, const CloudShadowBinding& cloud,
                const TreeShadowBinding& shade, const game::TrainSystem& trains);

    const TrainStats& stats() const { return m_stats; }

private:
    struct Instance { float data[8]; };    // see vs_train.sc
    struct Mesh
    {
        bgfx::VertexBufferHandle vb = BGFX_INVALID_HANDLE;
        bgfx::IndexBufferHandle  ib = BGFX_INVALID_HANDLE;
        uint32_t                 solid = 0, glass = 0;    // indices: the solid ones first
        std::vector<Instance>    bucket;                  // per frame
    };
    struct Car
    {
        std::array<Mesh, world::k_train_lods> lods;
        float                                 half = 0;   // its length
    };

    std::vector<Car>     m_cars;       // by kind
    std::vector<uint8_t> m_lod;        // of every car of every train, for hysteresis
    std::vector<float>   m_colors;     // u_train
    std::array<float, 8> m_accents{};
    std::array<float, world::k_train_lods - 1> m_bands{};
    double m_radius = 0, m_map_w = 0, m_map_h = 0;
    TrainStats m_stats;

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
    bgfx::TextureHandle m_no_cloud     = BGFX_INVALID_HANDLE;
};

} // namespace render
