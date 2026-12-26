#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <bgfx/bgfx.h>

#include "render/culling.h"
#include "render/tree_shadow.h"
#include "render/world_renderer.h"   // CameraPos, FogParams, LightParams, CloudShadowBinding
#include "world/tree_models.h"
#include "world/world_loader.h"

namespace render {

struct TreeStats
{
    uint64_t trees = 0;                  // in the world
    uint32_t chunks_drawn = 0;           // last frame: chunks with trees in view
    std::array<uint32_t, world::k_tree_lods> drawn{};   // last frame, instances per LOD
    uint64_t triangles = 0;              // last frame
    uint32_t draws = 0;                  // last frame
    uint32_t dropped = 0;                // last frame: instances the transient buffer couldn't hold
};

// Something flat overhead that shades what is below it like a crown does: one length of
// a bridge's deck, a rectangle in map space.
struct ShadeCover
{
    double x = 0, y = 0;          // its middle, map metres
    float  ax = 0, ay = 0;        // from there to the middle of its far end
    float  half_width = 0;
    float  z0 = 0, z1 = 0;        // altitude of the underside at the near and far end
};

// Draws the park and forest trees (tools/forma_trees.py models, world/trees.bin
// placement), and makes their shade.
//
// Every frame the CPU picks what to draw from per-chunk lists: chunks outside the
// view are skipped; trees within the LOD2 band's reach get
// their own LOD by distance; beyond, a chunk is drawn at LOD3 and, past
// `thin_distance`, only a share of its trees (each chunk's trees are stored in a
// shuffled order, so the first k are an even sample), each with its crown spread
// to cover for the rest. The forests hold millions of trees; the far side of a
// forest is drawn with a few percent of them. Instances go out in transient
// buffers, one draw per (species, LOD).
class TreeRenderer
{
public:
    // Takes the world's trees (moved in: the forests hold millions).
    bool create(const world::Manifest& manifest, world::TreeSet trees, const world::TreeModels& models);
    void destroy();
    bool ready() const { return !m_species.empty(); }

    // Keeps the shade window around the camera: when the camera has moved far
    // enough, gathers the trees around it and renders them straight down into the
    // spare window, `shadow_slice` trees a frame (into `view`), then swaps it in.
    void update_shadow(bgfx::ViewId view, const CameraPos& cam);
    // The window around the camera is drawn and in use (for --shot).
    bool shadow_settled() const { return !ready() || !enabled || (m_have_window && !m_pending && !m_swap_next); }

    // Once `lamps` and `covers` are set: the whole floor's shade map, which else the first frame waits for.
    void finish() { if (ready() && !bgfx::isValid(m_far_shadow)) build_far_shadow(); }

    // `view_proj` is view × proj (bx row-vector order), for culling.
    void submit(bgfx::ViewId view, const CameraPos& cam, const Sight& view_proj, bool reversed_z,
                const FogParams& fog, const LightParams& light, const CloudShadowBinding& cloud,
                const Mirrored* mirrored = nullptr);   // given, in the coarser LODs as that water mirrors them

    // Shades the window as well; set before the first update_shadow.
    std::vector<ShadeCover> covers;
    // The street lamps' pools of light, drawn into the window's g (how bright) and b (the lamp's height,
    // over which it lights nothing) and the far map's b (tree_shadow.sh's lamp_light). Set before the
    // first update_shadow, which builds the far map.
    struct LampPool
    {
        double x = 0, y = 0;     // map metres
        float  top   = 0;        // the lantern's altitude
        float  reach = 0;        // m to the pool's edge
        float  power = 0;        // at its middle, 0..1
    };
    std::vector<LampPool> lamps;

    // What the lit world shaders sample; WorldRenderer::tree_shadow takes a copy each frame.
    const TreeShadowBinding& shadow() const { return m_binding; }
    const TreeStats&         stats() const { return m_stats; }

    // Read every frame, so they can be tuned live (the debug console does).
    bool     enabled         = true;
    float    thin_distance   = 900.0f;   // beyond, distant chunks draw a share of their trees
    float    max_spread      = 2.5f;     // crowns spread at most this much to cover
    float    shadow_strength = 1.0f;     // 0 turns the shade off
    uint32_t shadow_slice    = 25000;    // trees drawn into the shade window per frame

private:
    struct Mesh
    {
        bgfx::VertexBufferHandle vb = BGFX_INVALID_HANDLE;
        bgfx::IndexBufferHandle  ib = BGFX_INVALID_HANDLE;
        uint32_t                 triangles = 0;
    };
    struct Species
    {
        std::array<Mesh, world::k_tree_lods> lods;
        float bark   = 0;   // bark style for fs_tree
        float shade  = 0;   // fraction of the column's light the crown stops
        float mid    = 0;   // bounding sphere at scale 1: centre height
        float radius = 0;   //   and radius
        float crown  = 0;   // crown radius, for the far shade map
    };
    struct Chunk
    {
        int    i = 0, j = 0;
        double cx = 0, cy = 0;   // centre, map metres
    };
    using Bucket = std::vector<world::TreeInstance>;

    void build_far_shadow();
    void draw_covers(bgfx::ViewId view, uint64_t state, const float window[4]);   // into the pending window
    void draw_lamps(bgfx::ViewId view);                     // likewise
    // Instanced draw of list[first, first + count); returns how many the transient
    // pool had room for.
    uint32_t draw(bgfx::ViewId view, bgfx::ProgramHandle prog, const Mesh& mesh, const Bucket& list, size_t first,
                  size_t count, uint64_t state);

    std::vector<Species>                      m_species;
    world::TreeSet                            m_trees;
    std::vector<Chunk>                        m_chunks;   // chunks with trees
    std::array<float, world::k_tree_lods - 1> m_bands{};
    std::vector<std::array<Bucket, world::k_tree_lods>> m_bucket;   // per-frame scratch, [species][lod]

    // Shade window: two render targets, one sampled while the other is drawn.
    static constexpr int   k_window_res    = 2048;
    static constexpr float k_window_extent = 2048.0f;   // metres a side: 1 m a texel
    static constexpr float k_window_move   = 256.0f;    // recentre after the camera moves this far
    static constexpr float k_window_detail = 400.0f;    // LOD2 crowns within this of the centre, LOD3 beyond
    static constexpr float k_window_ceiling = 1000.0f;  // the camera this high over the floor, it isn't redrawn
    // The camera strays up to k_window_move from the window's centre before it is redrawn, so the window
    // reaches at least half its side less that.
    static constexpr float k_fade_end      = 0.5f * k_window_extent - k_window_move - 8.0f;
    static constexpr float k_fade_start    = k_fade_end - 160.0f;
    static constexpr float k_altitude_unit = 64.0f;     // metres per unit of the window's alpha
    std::array<bgfx::FrameBufferHandle, 2> m_window_fb{{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    int    m_front       = 0;
    size_t m_lamps_sorted = 0;     // how many of `lamps` are in order, by y
    bool   m_have_window = false;
    bool   m_pending     = false;   // the back window is being drawn
    bool   m_swap_next   = false;   // drawn; swap at the next update (its last slice renders after view 0)
    bool   m_first_slice = false;
    double m_pending_x = 0, m_pending_y = 0;
    std::vector<std::array<Bucket, 2>> m_window_list;   // [species][LOD2, LOD3]
    std::vector<std::array<size_t, 2>> m_window_done;
    bgfx::TextureHandle m_far_shadow = BGFX_INVALID_HANDLE;   // whole floor, RGBA8: shade, ground, lamps
    TreeShadowBinding   m_binding;

    bgfx::ProgramHandle m_prog         = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_mirror_prog  = BGFX_INVALID_HANDLE;   // loaded when first mirrored
    bgfx::UniformHandle u_mirror       = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_shadow_prog  = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_cover_prog   = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_lamp_prog    = BGFX_INVALID_HANDLE;   // the lamps' pools into the window
    bgfx::UniformHandle u_cylinder     = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_cam_chunk    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_grid         = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fog          = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fog_color    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_shadow_uv    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_cloud_shadow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_cloud_shadow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_light_color  = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_tree         = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_tree_window  = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_tree_opacity = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_no_cloud     = BGFX_INVALID_HANDLE;
    TreeShadowUniforms  m_shadow_uniforms;

    double    m_radius = 0, m_map_w = 0, m_map_h = 0, m_chunk_x = 0, m_chunk_y = 0;
    int       m_columns = 0;
    TreeStats m_stats;
};

} // namespace render
