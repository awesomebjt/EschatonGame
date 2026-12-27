#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <bgfx/bgfx.h>

#include "render/culling.h"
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
    int8_t        variant = -1;       // which of its model's; -1: as the seed has it
    double        x = 0, y = 0, alt = 0;
    float         right[3] = {1, 0, 0}, fwd[3] = {0, 1, 0}, up[3] = {0, 0, 1};
    float         flap = 0;           // a pigeon's wings, radians up; how far through a stride a walker is, radians
    float         lights = 0;         // how bright a car's lights are, 0 to 1
    float         scale = 1;
    bool          indoors = false;    // lit by a room's lamps, not by the street's

    // Level, turned to face `yaw` (0 facing +y, a quarter turn facing +x), nose up by `pitch`, rolled to
    // its right by `roll`.
    void face(float yaw, float pitch = 0, float roll = 0);
};

// The people, pigeons and cars (tools/figures.py), instanced: one draw per variant of a model and LOD, each
// instance with its own place, axes and colours, beyond `far` not at all. Its seed picks its variant. The
// windows of the cars nearby are drawn after everything solid, blended.
class FigureRenderer
{
public:
    bool create(double radius, const world::FigureModels& models);
    void destroy();
    bool ready() const { return bgfx::isValid(m_prog); }

    // How far each model is drawn, m: about where it shrinks under two pixels (a standing person at 650 m,
    // a car at 1.1 km), and nearer for those hidden inside something: a seated rider, or a driver, whose car's
    // glass is dark from the third LOD on (tools/figures.py's bands).
    std::array<float, world::k_figures> far{{650, 300, 85, 450, 1100, 1100, 650}};

    void submit(bgfx::ViewId view, const CameraPos& cam, const Sight& view_proj, bool reversed_z, const FogParams& fog,
                const LightParams& light, const TreeShadowBinding& shade, double map_w, double map_h,
                const std::vector<FigureInstance>& figures);

    bool     enabled = true;
    size_t   drawn() const { return m_drawn; }
    uint64_t triangles() const { return m_triangles; }   // last frame's

private:
    struct Lod
    {
        bgfx::VertexBufferHandle vb = BGFX_INVALID_HANDLE;
        bgfx::IndexBufferHandle  ib = BGFX_INVALID_HANDLE;
        uint32_t                 triangles = 0;
    };
    struct Model
    {
        std::vector<std::vector<Lod>> variants, glass;   // [variant][LOD]; glass with no buffer: none
        std::vector<float>            bands;
    };

    double                              m_radius = 0;
    uint64_t                            m_triangles = 0;
    std::array<Model, world::k_figures> m_models;
    bgfx::ProgramHandle                 m_prog = BGFX_INVALID_HANDLE;
    TreeShadowUniforms                  m_shade;       // for the lamps' light, not the crowns' shade
    bgfx::UniformHandle                 u_shadow_uv = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle                 u_cylinder = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle                 u_fog = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle                 u_fog_color = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle                 u_light_color = BGFX_INVALID_HANDLE;
    std::vector<std::vector<uint32_t>>  m_buckets;   // per (model, variant, LOD): indices into the frame's figures
    size_t                              m_drawn = 0;
};

} // namespace render
