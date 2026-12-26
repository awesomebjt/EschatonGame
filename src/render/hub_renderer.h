#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <bgfx/bgfx.h>

#include "render/culling.h"
#include "render/world_renderer.h"
#include "world/hub.h"
#include "world/hub_models.h"

namespace game { class CraftSystem; }

namespace render {

struct HubStats
{
    uint32_t draws     = 0;
    uint64_t triangles = 0;
    std::array<int, 2> lod{-1, -1};     // of each end's hub last frame, -1 if culled
    std::array<int, 2> spar{-1, -1};    // and of its spar
};

// The hubs at the apexes (docs/decisions/0015-hubs-at-the-apexes.md): both ends' shells, fixed to
// the habitat, and their drums, turning inside them at the clock's angle, with their furniture; and
// beyond each, the spar: the cap on the light column's end and the trusses that hold it. Each part is
// placed by a transform from its hub's frame (world/hub.h) to render space, worked out in double on
// the CPU, so the models are drawn as they were made, rigid. One LOD per hub by its distance, and one
// for its spar by its own; the furniture only at LOD0. And in each hangar bay its moving parts: the trap
// door's leaves, the harness and the gate's leaves, where its craft's timetable says (game::CraftSystem),
// or shut and parked in a hub without craft. At the south end the Heat Works, one part, stand in the hub's
// place (docs/decisions/0032-heat-works.md). At most 16 draws for the hubs, and 60 for the bays.
class HubRenderer
{
public:
    // `interior`, if any, lays out the drums' furniture and says which hubs are lit.
    bool create(const world::Manifest& m, world::HubModels models, const world::HubInterior* interior = nullptr);
    void destroy();
    bool ready() const { return bgfx::isValid(m_prog) && !m_ends.empty(); }

    // `clock`: seconds, the server's in a session (TrainSystem::clock), for the drums' angle.
    void submit(bgfx::ViewId view, const CameraPos& cam, const Sight& view_proj, bool reversed_z,
                const FogParams& fog, const LightParams& light, double clock, const game::CraftSystem* craft = nullptr);

    const HubStats& stats() const { return m_stats; }

private:
    struct Mesh
    {
        bgfx::VertexBufferHandle vb = BGFX_INVALID_HANDLE;
        bgfx::IndexBufferHandle  ib = BGFX_INVALID_HANDLE;
        uint32_t                 solid = 0, glass = 0;    // indices: the solid ones first
    };
    struct End
    {
        world::HubFrame       frame;
        std::array<float, 4>  hatch{};
        float                 lamps = 1.0f;   // its own lights: the south hub's are off
        bool                  works = false;  // the Heat Works: no drum, furniture or bays
        uint8_t               lod = world::k_hub_lods - 1, spar_lod = world::k_hub_lods - 1;
        Mesh                  interior;       // the drum's furniture, in the drum's frame
    };

    void draw(bgfx::ViewId view, const Mesh& mesh, const float mtx[16], const float* colors, const float end[4],
              uint64_t solid, uint64_t glass);

    std::array<Mesh, world::k_hub_lods> m_shell, m_drum, m_spar, m_works;
    std::array<std::array<Mesh, world::k_bay_lods>, world::k_bay_parts> m_bay;
    world::HubHangar                    m_hangar;
    std::vector<End>                    m_ends;
    float m_spar_z[2] = {0, 0}, m_spar_r = 0;   // the spar's extent in z, and from the axis
    std::vector<float>                  m_colors;     // u_hub, by HubMaterial
    std::array<float, world::k_hub_lods - 1> m_bands{};
    double m_radius = 0, m_omega = 0, m_spin = 0;
    float  m_shell_r = 0, m_length = 0;
    float  m_light[4]{}, m_shape[8]{}, m_rooms[8]{};   // m_rooms: the Heat Works' m_shape
    float  m_cylinder[4]{}, m_fog[8]{}, m_fog_color[4]{}, m_light_color[4]{};   // this frame's
    HubStats m_stats;

    bgfx::ProgramHandle m_prog        = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_cylinder    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fog         = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fog_color   = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_light_color = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_hub         = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_hub_light   = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_hub_shape   = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_hub_end     = BGFX_INVALID_HANDLE;
};

} // namespace render
