#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <bgfx/bgfx.h>

#include "render/tree_shadow.h"
#include "world/figure_models.h"

namespace render {

struct CameraPos;
struct FogParams;
struct LightParams;

// One person, pigeon or car to draw: its model's origin in map metres and its axes along the local map
// axes there (x spinward, y along +map y, z up), which need not be level: a rider in a craft, a banking
// pigeon.
struct FigureInstance
{
    world::Figure kind = world::Figure::Stand;
    uint8_t       seed = 0;           // its colours
    double        x = 0, y = 0, alt = 0;
    float         right[3] = {1, 0, 0}, fwd[3] = {0, 1, 0}, up[3] = {0, 0, 1};
    float         flap = 0;           // a pigeon's wings, radians up
    float         scale = 1;

    // Level, turned to face `yaw` (0 facing +y, a quarter turn facing +x), nose up by `pitch`, rolled to
    // its right by `roll`.
    void face(float yaw, float pitch = 0, float roll = 0);
};

// The low-polygon people, pigeons and cars (tools/figures.py), instanced: one draw per model and LOD, each
// instance with its own place, axes and colours, beyond `far` not at all.
class FigureRenderer
{
public:
    bool create(double radius, const world::FigureModels& models);
    void destroy();
    bool ready() const { return bgfx::isValid(m_prog); }

    // How far each model is drawn, m: about where it shrinks under two pixels (a standing person at 650 m,
    // a car at 1.1 km), and nearer for those hidden inside something (a seated rider, a driver).
    std::array<float, world::k_figures> far{{650, 300, 250, 450, 1100, 1100}};

    void submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, const FogParams& fog,
                const LightParams& light, const TreeShadowBinding& shade, double map_w, double map_h,
                const std::vector<FigureInstance>& figures);

    size_t drawn() const { return m_drawn; }

private:
    struct Lod
    {
        bgfx::VertexBufferHandle vb = BGFX_INVALID_HANDLE;
        bgfx::IndexBufferHandle  ib = BGFX_INVALID_HANDLE;
    };
    struct Model
    {
        std::vector<Lod>   lods;
        std::vector<float> bands;
    };

    double                              m_radius = 0;
    std::array<Model, world::k_figures> m_models;
    bgfx::ProgramHandle                 m_prog = BGFX_INVALID_HANDLE;
    TreeShadowUniforms                  m_shade;       // for the lamps' light, not the crowns' shade
    bgfx::UniformHandle                 u_shadow_uv = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle                 u_cylinder = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle                 u_fog = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle                 u_fog_color = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle                 u_light_color = BGFX_INVALID_HANDLE;
    std::vector<std::vector<uint32_t>>  m_buckets;   // per (model, LOD): indices into the frame's figures
    size_t                              m_drawn = 0;
};

} // namespace render
