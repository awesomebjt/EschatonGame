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

// The maglev's trains, the elevators, the trams and their landings' gates, wherever TrainSystem's clock
// says they are. A few hundred cars, each with its own LOD, culled and sorted into (car, LOD) buckets
// every frame. Near ones are drawn in two
// passes: everything solid, the inside included, then their windows, blended over it.
class TrainRenderer
{
public:
    // `models` by kind, as TrainSystem's shapes.
    bool create(const world::Manifest& m, const game::TrainSystem& trains, const std::vector<world::TrainModels>& models);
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
        size_t                                kind = 0;
    };
    struct Kind
    {
        size_t                                         first = 0;    // of its cars, in m_cars
        std::vector<float>                             colors;       // u_train
        std::array<float, 4 * world::k_train_accents>  accents{};
        std::array<float, world::k_train_lods - 1>     bands{};
    };

    std::vector<Kind>    m_kinds;
    std::vector<Car>     m_cars;       // every kind's
    std::vector<uint8_t> m_lod;        // of every car of every train and every gate, for hysteresis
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
