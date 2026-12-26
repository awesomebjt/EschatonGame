#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include <bgfx/bgfx.h>

#include "render/culling.h"
#include "render/wake.h"
#include "render/world_renderer.h"

namespace world {
struct WaterGrid;
struct WorldData;
}

namespace render {

// The river and the lakes near the camera (docs/decisions/0042-water.md): the bed, the surface one sees it through,
// the nearby banks mirrored in it, the waves and foam things make (Wake), and the spray they throw up. Farther than
// it can be seen into, water is part of the ground (fs_world), and looks the same where the two meet.
class WaterRenderer
{
public:
    bool create(const world::WorldData& world);
    void destroy();
    float level() const { return m_mirrored.level; }     // the surface's altitude
    bool ready() const { return m_grid != nullptr && bgfx::isValid(m_surface); }

    // Something hit the water at `speed` m/s across `radius` m: a hole, rings, foam and spray.
    void splash(double x, double y, float speed, float radius);
    // Drops off something that stirs it, without the hole.
    void spray(double x, double y, const float v[3], int count, float size);
    // The waves and the spray, `dt` on; after the frame's bodies are told to `wake`.
    void update(double dt, const CameraPos& cam);

    // Which chunks' water is drawn here this frame; tells `world` to leave it out of the ground.
    void begin(WorldRenderer& world, const CameraPos& cam, const Sight& view_proj);
    // The picture of the banks, drawn into `view`, which must come before the world's, by the caller: if true, submit
    // to it what stands by the water, mirrored as `mirrored()` says.
    bool begin_mirror(bgfx::ViewId view, WorldRenderer& world, const float view_mtx[16], const float proj[16],
                      uint16_t width, uint16_t height, bool reversed_z);
    const Mirrored& mirrored() const { return m_mirrored; }
    // The bed goes with the world; the surface over it into a view of its own after it, and before what glows.
    void submit_bed(bgfx::ViewId view, WorldRenderer& world, const CameraPos& cam, bool reversed_z);
    void submit(bgfx::ViewId view, WorldRenderer& world, const CameraPos& cam, bool reversed_z);

    // How far under the surface the eye is, m; 0 or less when it isn't. (At the surface it is one or the other.)
    float under(const CameraPos& cam) const;
    // The haze, as it is with the eye that far under.
    void  immerse(FogParams& fog, LightParams& light, float depth) const;

    // The wash behind each boat under way, set every frame: seen from much farther than `wake` reaches.
    struct Trail
    {
        static constexpr int   k_points = 16;
        static constexpr float k_step   = 4.8f;     // m between them
        double x[k_points], y[k_points];            // where its bow was, from now back
        float  beam = 2;
    };
    std::vector<Trail> trails;

    Wake  wake;
    bool  enabled = true;
    bool  mirrors = true;       // the banks in the water; off to compare
    uint32_t mirror_draws = 0, chunks_drawn = 0;

private:
    struct Chunk
    {
        int       col = 0, row = 0;
        bgfx::VertexBufferHandle vb = BGFX_INVALID_HANDLE;
        bgfx::IndexBufferHandle  ib = BGFX_INVALID_HANDLE;    // invalid: no water in it
        CylSphere bounds;
        uint32_t  used = 0;       // the frame it was last wanted
        bool      seen = false;
        double    dx = 0, dy = 0; // its centre from the camera
        bgfx::OcclusionQueryHandle shown = BGFX_INVALID_HANDLE;   // whether any of its surface was, some frames ago
        uint32_t  drawn = 0;      // the last frame it was
        int       hidden = 0;     // frames in a row that something has stood before all of it
    };
    // A pier with the current running past it.
    struct Pier
    {
        double x, y;
        float  along, across;       // half its size down the current and over it
        float  flow[2], speed;
    };
    struct Drop
    {
        double x, y;
        float  z, v[3], size, life, age, seed;
    };
    float  over(const CameraPos& cam) const;
    void   submit_trails(bgfx::ViewId view, WorldRenderer& world, const CameraPos& cam, bool reversed_z);
    Chunk* chunk(int col, int row, int& budget);
    void   build(Chunk& c) const;
    void   bind(const CameraPos& cam, const Chunk& c, bool bed, float eye) const;
    void   submit_drops(bgfx::ViewId view, WorldRenderer& world, const CameraPos& cam, bool reversed_z);

    std::shared_ptr<const world::WaterGrid> m_grid;
    double   m_chunk_x = 0, m_chunk_y = 0;
    int      m_columns = 0, m_rows = 0;
    float    m_body[3] = {0.16f, 0.27f, 0.34f};
    double   m_time = 0;
    uint32_t m_frame = 0, m_rng = 1;
    std::vector<Chunk>  m_chunks;       // built, the ones not wanted for longest dropped
    std::vector<size_t> m_drawn;        // this frame's
    std::vector<Drop>   m_drops;
    std::vector<Pier>   m_piers;        // by y
    double              m_ran = 0;      // s update has run
    Mirrored m_mirrored;

    uint32_t m_wake_version = 0;
    uint16_t m_mirror_w = 0, m_mirror_h = 0;
    bgfx::FrameBufferHandle m_mirror  = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_wake_tex    = BGFX_INVALID_HANDLE;
    bgfx::VertexBufferHandle m_quad   = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_surface     = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_bed         = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_spray       = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_boat_wake   = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_offset      = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_pool        = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_flow        = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_pool_at     = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_wake_map    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_water_body  = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_wake        = BGFX_INVALID_HANDLE;
    float    m_wake_map[4] = {0, 0, 0, 0};
    float    m_mirror_in = 1;       // 0 .. 1: how far the banks' picture has come in
};

} // namespace render
