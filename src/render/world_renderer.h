#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <bgfx/bgfx.h>

#include "render/culling.h"
#include "render/tree_shadow.h"
#include "world/air.h"
#include "world/world_loader.h"   // BuildingInstance, held by value for the near ring

namespace render {

// Camera position in map space (x wraps at the circumference, alt is metres off
// the wall). Orientation lives in the view matrix; the world renderer only needs
// position because it builds every vertex relative to the camera.
struct CameraPos
{
    double x = 0, y = 0, alt = 0;
};

// Haze: clear air, thin enough that the far side of the habitat stays in view
// (docs/decisions/0005-clear-air-haze.md). Each colour has its own extinction:
// molecules (Rayleigh, ~1/λ⁴, scaled by the pressure) plus aerosol, alike for every
// colour. Density falls toward the axis with the centrifugal pressure gradient,
// exp(-(R/2H)(1 - r²/R²)), 21% thinner at the axis, so a look across the diameter
// crosses less air than one along the floor. `shaders/fog.sh` integrates it.
//
// The defaults are Earth air at 1.5 atm (oxygen at its usual 21 kPa), humidity held
// down and coarse particles filtered: ~130 km visibility. Looking up at the far side
// costs a third of the blue and an eighth of the red; 16 km along the floor, 60% of
// the blue. Dark distant ground turns blue, bright distant ground a little warm.
// The air's own colour where it is optically thick; also the view clear colour.
inline constexpr uint32_t k_fog_rgba = 0xC4D0E0ff;

struct FogParams
{
    float    pressure     = float(world::Air::k_pressure);       // atmospheres at the floor; scales the molecular part
    float    aerosol      = 1.0e-5f;    // per metre at the floor, every colour alike
    float    scale_height = float(world::Air::k_scale_height);   // m: kT / mg for air at 15 °C
    uint32_t rgba         = k_fog_rgba; // 0xRRGGBBAA, as bgfx::setViewClear takes it; under white light

    // Rayleigh extinction of sea-level air (1 atm, 15 °C) per metre, at 680, 550 and
    // 440 nm: the usual stand-ins for red, green and blue.
    static constexpr float k_rayleigh[3] = {5.802e-6f, 13.558e-6f, 33.1e-6f};

    // And of something else than air, per colour: the water the eye is in (WaterRenderer::immerse).
    float extra[3] = {0, 0, 0};
    // The altitude of the water's surface while things under it are seen from over it (water_murk in fog.sh); 0: none.
    float water = 0;

    // Clear-air extinction per metre at the floor (r, g, b).
    void extinction(float out[3]) const
    {
        for (int k = 0; k < 3; ++k) out[k] = pressure * k_rayleigh[k] + aerosol + extra[k];
    }

    // R / 2H: how fast the air thins toward the axis (shaders/fog.sh).
    float falloff(double radius) const
    {
        return scale_height > 0 ? static_cast<float>(radius / (2.0 * scale_height)) : 0.0f;
    }

    // The colour as the u_fogColor uniform wants it.
    void color(float out[4]) const
    {
        out[0] = ((rgba >> 24) & 0xff) / 255.0f;
        out[1] = ((rgba >> 16) & 0xff) / 255.0f;
        out[2] = ((rgba >> 8) & 0xff) / 255.0f;
        out[3] = 1.0f;
    }
};

// The light the column gives: its colour times its strength. Everything is lit by
// the column alone, so every lit shader multiplies by it (u_lightColor); the end
// caps' metal reflects it most visibly. White leaves the world as authored. The
// light modes (day, dawn, dusk, night: light_modes.h) and the console set it.
struct LightParams
{
    float rgb[3]    = {1.0f, 1.0f, 1.0f};
    // Colour left in the final image, 1 = all. Night lowers it: by moonlight the eye
    // sees with its rods, which don't see colour. Applied at the end of every world
    // fragment shader (shaders/fog.sh), through u_fogColor.w.
    float saturation = 1.0f;
    // Night mist: extinction per metre at the floor, every colour alike, on top of the
    // clear air. As the air cools at night its humidity rises and a thin mist forms.
    float mist = 0.0f;
    // How brightly the air glows, relative to lit air (1). Night takes it near 0, so
    // the mist is a dark veil: physically a moonlit mist glows a little, but night
    // vision loses faint distant detail, and this is how the far side overhead goes
    // nearly black for the monuments' lights to read as stars against.
    float air = 1.0f;
    // Strength of the monuments' lights (MonumentLights): 0 by day, 1 at night.
    float beacons = 0.0f;
    // Strength of the city's own lights: the street lamps (their glow and their pools of light) and the
    // lit windows. 0 by day, 1 at night; they come on through dusk and go off through dawn.
    float lamps = 0.0f;

    void color(float out[4]) const
    {
        out[0] = rgb[0];
        out[1] = rgb[1];
        out[2] = rgb[2];
        out[3] = 1.0f;
    }

    // The column as seen, rather than the light it gives. Like the moon, it stays
    // the brightest thing in view when it lights the floor dimly, which an LDR image
    // can only show by not dimming it as far: its hue, at 55% plus 45% of its strength.
    void glow(float out[3]) const
    {
        const float peak = std::max(std::max(rgb[0], rgb[1]), std::max(rgb[2], 1e-4f));
        const float level = 0.55f + 0.45f * std::min(peak, 1.0f);
        for (int k = 0; k < 3; ++k) out[k] = rgb[k] / peak * level;
    }
};

// The haze as drawn: the fog's colour under the column's light (the haze is lit by
// it like everything else), times how brightly the air glows. FogParams keeps the
// colour under white light. w carries the light's saturation to the shaders.
inline void haze_color(const FogParams& fog, const LightParams& light, float out[4])
{
    fog.color(out);
    for (int k = 0; k < 3; ++k) out[k] *= light.rgb[k] * light.air;
    out[3] = light.saturation;
}

// The u_fog uniform, two vec4s (shaders/fog.sh): [0] clear-air extinction per metre
// at the floor (r, g, b) and R / 2H; [1] x the light's mist.
inline void haze_uniform(const FogParams& fog, const LightParams& light, double radius, float out[8])
{
    fog.extinction(out);
    out[3] = fog.falloff(radius);
    out[4] = light.mist;
    out[5] = fog.water;
    out[6] = out[7] = 0.0f;
}

// The same as 0xRRGGBBAA, for bgfx::setViewClear.
inline uint32_t haze_rgba(const FogParams& fog, const LightParams& light)
{
    float c[4];
    haze_color(fog, light, c);
    uint32_t rgba = 0xff;
    for (int k = 0; k < 3; ++k) {
        const float v = c[k] < 0.0f ? 0.0f : c[k] > 1.0f ? 1.0f : c[k];
        rgba |= static_cast<uint32_t>(v * 255.0f + 0.5f) << (24 - 8 * k);
    }
    return rgba;
}

// Cloud shadow map over the whole floor (u = x / map_w, v = y / map_h, both
// repeating), sampled by map position. The cloud field drifts as one, so the map
// never changes as it moves; the drift is an offset into it.
struct CloudShadowBinding
{
    bgfx::TextureHandle texture  = BGFX_INVALID_HANDLE;   // R8; none = no shadow
    float               strength = 1.0f;
    double              offset_x = 0, offset_y = 0;       // field drift, map metres
};

struct WorldStats
{
    uint64_t terrain_triangles = 0;       // the whole cylinder's, end caps included
    uint64_t building_instances = 0;      // likewise
    // Last frame, after culling.
    uint32_t terrain_draws = 0;           // terrain, the light column and the end caps
    uint32_t building_draws = 0;          // far + near
    uint64_t terrain_drawn = 0;           // triangles, without the end caps
    uint32_t far_instances = 0;
    uint32_t near_instances = 0;          // in the per-instance LOD ring
    uint64_t building_triangles = 0;      // near ring only (far is ~20 per building)
};

// Owns the GPU copy of a loaded cylinder: merged terrain groups, building
// prototypes at every LOD, the central light column and the two hemispherical end
// caps (built here from the radius; the mountains under them are terrain).
//
// Terrain and buildings outside the camera's frustum are skipped. That is a matter of
// drawing only: this class keeps its own copy of the buildings, and nothing it decides
// is to be read by the simulation. The collision world, the trains, the street life and
// whatever physics comes to run out of sight work from world::WorldData and the clock.
//
// Buildings draw in two parts. Far: one instanced draw per type at the coarsest LOD,
// of the instances in every chunk in view outside the ring round the camera, copied
// chunk by chunk into a transient buffer, or straight from the static one if that is
// mostly in view. Near: the ring's own instances in view are
// re-bucketed every frame by (type, LOD) from their own distance, with hysteresis,
// and drawn from transient buffers, with glazing and interiors where the band
// has them.
class WorldRenderer
{
public:
    // assets_dir: for the ground's textures (textures/ground).
    bool create(const world::WorldData& world, const std::string& assets_dir);
    void destroy();

    // Draws the plate, the plan of the whole floor the river reflects, the first time
    // it is called; `view` must come after the world's, and is only used that once.
    void update_plate(bgfx::ViewId view);

    // Submits what is in view to `view`. The caller sets the view transform with the
    // eye at the origin, and passes view × projection; `reversed_z` selects the depth test.
    void submit(bgfx::ViewId view, const CameraPos& cam, const float view_proj[16], bool reversed_z);

    // The ground and the buildings within `reach` metres, plainly, as water at altitude `level` mirrors them.
    void submit_mirror(bgfx::ViewId view, const CameraPos& cam, const float view_proj[16], bool reversed_z, float level,
                       float reach);

    // For whoever draws something with the ground's shaders' includes (WaterRenderer): sets, for the next draw, every
    // uniform and texture that the ground's have, as of the camera given.
    void bind_ground(const CameraPos& cam);

    // Chunks (row * columns + col) whose water someone else draws; it is left out of the ground's.
    std::vector<uint8_t> water_elsewhere;
    // The nearby bank as the water mirrors it (WaterRenderer), for water.sh: u_mirrorMap, and the picture.
    float               mirror_map[4] = {0, 0, 0, 0};
    bgfx::TextureHandle mirror        = BGFX_INVALID_HANDLE;

    const WorldStats& stats() const { return m_stats; }

    // Read every submit, so they can be tuned live (the debug console does).
    FogParams          fog;
    LightParams        light;
    CloudShadowBinding cloud_shadow;
    bgfx::TextureHandle walls() const { return m_walls; }   // for whatever else fs_building draws

    TreeShadowBinding  tree_shadow;   // from TreeRenderer::shadow(); default: no trees
    double             time = 0;      // seconds; moves the river's ripples
    bool               culling = true;   // off: draw the whole cylinder, to compare

private:
    struct Group
    {
        double                  centre_x = 0, centre_y = 0;
        bgfx::VertexBufferHandle vb = BGFX_INVALID_HANDLE;
        bgfx::IndexBufferHandle  ib = BGFX_INVALID_HANDLE;
        // A chunk's indices: all of them `dry`, or, in the runs after those, its water's, and none. `chunk`: row * columns + col,
        // -1 beyond the ends.
        struct Run { uint32_t first, count, dry; int32_t chunk; CylSphere bounds; };
        std::vector<Run>         runs;
    };
    void add_water(const world::TerrainGroup& g, const std::vector<uint32_t>& wet, std::vector<world::Vertex>& vertices,
                   std::vector<uint32_t>& indices, Group& out) const;
    struct Mesh
    {
        bgfx::VertexBufferHandle vb = BGFX_INVALID_HANDLE;
        bgfx::IndexBufferHandle  ib = BGFX_INVALID_HANDLE;
        uint32_t                 triangles = 0;
    };
    struct BuildingType
    {
        std::vector<std::array<Mesh, world::k_part_count>> lods;   // [lod][part]; no collision
        bgfx::VertexBufferHandle instances = BGFX_INVALID_HANDLE;   // all of them, as in m_instances
        uint32_t                 count  = 0;
        float                    height = 0;   // metres
        // A sphere round every LOD and part, however the building is turned: centred this
        // high above the origin.
        float                    centre_z = 0, radius = 0;
        // How far LOD distances are measured to its footprint rather than its street door: half
        // its front, and its depth. Only the factories', which are up to 300 m long.
        float                    half_front = 0, depth = 0;
    };

    void submit_buildings(bgfx::ViewId view, const Mesh& mesh, const bgfx::InstanceDataBuffer* near,
                          bgfx::VertexBufferHandle far, uint32_t far_first, uint32_t far_count,
                          float mode, uint64_t state, bool mirrored = false) const;

    // What every draw of a frame shares, worked out once for its camera.
    struct Frame
    {
        CameraPos cam;
        float cylinder[4], fog[8], fog_color[4], shadow_uv[4], shadow_k[4], light_color[4];
        float ground[2][4], water[4][4], paving[4][4];
        bgfx::TextureHandle shadow;
    };
    void prepare(const CameraPos& cam);
    void bind_light() const;       // the cylinder, the haze, the light and the shade
    void bind_surfaces() const;    // and what the ground's patterns need

    Frame                     m_frame{};
    bool                      m_mirroring = false;   // in submit_mirror
    std::vector<Group>        m_groups;
    std::vector<BuildingType> m_types;

    // CPU side of the buildings: every instance by type, sorted by chunk (row * columns +
    // col), where each chunk's begin (per type, one entry more than there are chunks), and
    // each instance's current LOD.
    std::vector<std::vector<world::BuildingInstance>> m_instances;
    std::vector<std::vector<uint32_t>> m_chunk_start;
    std::vector<std::vector<uint8_t>>  m_lod;
    std::vector<CylSphere>             m_chunk_bounds;   // round a chunk's buildings, relative to its centre
    // Per-frame scratch, [begin, end) each: the runs of chunks whose buildings are in view,
    // outside the near ring, and one type's runs of instances in them.
    std::vector<std::pair<uint32_t, uint32_t>> m_far_chunks;
    std::vector<std::pair<uint32_t, uint32_t>> m_far_runs;
    std::vector<float>                m_lod_max;        // band ends, metres
    std::vector<bool>                 m_lod_openings;
    float                             m_interior_max = 0;
    int                               m_ring = 0;       // near ring radius, in chunks
    std::array<float, 4>              m_facade{};
    float                             m_recess = 0;     // depth of the window openings
    std::array<float, 12>             m_tower{};        // u_tower: the skyscrapers' wall pattern
    // Per facade (world::Facade): colour and finish, and its trim's colour.
    std::array<std::array<float, 4>, world::k_max_facades> m_facades{}, m_facade_trim{};
    // Colour per BuildingMaterial (xyz), for those that don't vary by facade.
    std::array<std::array<float, 4>, world::k_mat_count> m_palette{};
    std::array<float, 4> m_bank{};   // u_bank: the river channel's concrete, and the water's level
    // Per-frame scratch, kept to avoid reallocating: [type][lod], and [type]. Door
    // panes are bucketed apart: only instances whose interior isn't drawn get them.
    std::vector<std::vector<std::vector<world::BuildingInstance>>> m_near;
    std::vector<std::vector<std::vector<world::BuildingInstance>>> m_near_doors;
    std::vector<std::vector<world::BuildingInstance>>              m_near_interior;
    bgfx::VertexBufferHandle  m_column_vb = BGFX_INVALID_HANDLE;
    bgfx::IndexBufferHandle   m_column_ib = BGFX_INVALID_HANDLE;
    double                    m_column_reach = 0;   // the column runs from -reach to map_h + reach
    double                    m_column_radius = 30;
    // End caps: [0] beyond y = 0, [1] beyond y = map_h.
    std::array<bgfx::VertexBufferHandle, 2> m_cap_vb{{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    std::array<bgfx::IndexBufferHandle, 2>  m_cap_ib{{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};

    // Surface textures (surface_textures.h) and the plate: a plan of the floor, drawn
    // once. It can be sampled the frame after, when its view has run.
    bgfx::TextureHandle     m_grass   = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle     m_paving[3] = {BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE};   // k_paving_files
    bgfx::TextureHandle     m_walls   = BGFX_INVALID_HANDLE;   // the buildings' (walls.sh)
    bgfx::TextureHandle     m_ripples = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle m_plate   = BGFX_INVALID_HANDLE;   // colour (with mips) and depth
    enum class Plate { none, drawn, ready } m_plate_state = Plate::none;

    TreeShadowUniforms  m_tree_shadow;
    bgfx::ProgramHandle m_plate_prog          = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_plate_building_prog = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_plate         = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_ground        = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_bank          = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_water         = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_grass         = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_paving[3]     = {BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE};
    bgfx::UniformHandle u_paving        = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_walls         = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_ripples       = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_plate         = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_terrain_prog  = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_building_prog = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_terrain_mirror_prog  = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_building_mirror_prog = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_mirror_map    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_mirror        = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_mirror        = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_cap_prog      = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_light_color   = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_column        = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_cap           = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_ring          = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_facade        = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_facades       = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_facade_trim   = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_palette       = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_tower         = BGFX_INVALID_HANDLE;

    bgfx::UniformHandle u_cylinder  = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_offset    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_cam_chunk = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_grid      = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_material  = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fog       = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fog_color = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_shadow_uv = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_cloud_shadow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_cloud_shadow = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_no_shadow    = BGFX_INVALID_HANDLE;   // 1×1 zero

    double   m_radius = 0, m_map_w = 0, m_map_h = 0;
    double   m_chunk_x = 0, m_chunk_y = 0;
    int      m_columns = 0, m_rows = 0;
    WorldStats m_stats;
};


} // namespace render
