#pragma once

#include <vector>

#include <bgfx/bgfx.h>

namespace render {

struct CameraPos;
struct TreeShadowBinding;

// A moving car's headlights: the middle of its front on the road, map metres, and the way it faces.
struct HeadBeam
{
    double x = 0, y = 0, alt = 0;
    float  yaw = 0;
};

// The light of the cars' headlights: a map of the floor round the camera, drawn anew every frame, with each
// car's beams seen from above. Every lit shader reads it (head_light in shaders/tree_shadow.sh), so the light
// falls on roads, walls, people and other cars for one texture fetch, however many cars there are. There are
// no shadows in it: a beam ends after 32 m, before that shows.
class HeadLights
{
public:
    void create();
    void destroy();
    // Gives `out` the map drawn the frame before: `view` comes after the world's. Then draws this frame's.
    // Nothing by day (`lamps` 0).
    void bind(TreeShadowBinding& out) const;
    void draw(bgfx::ViewId view, const CameraPos& cam, float lamps, const std::vector<HeadBeam>& beams);

    bool enabled = true;

private:
    bgfx::FrameBufferHandle m_fb     = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle     m_prog   = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle     u_window = BGFX_INVALID_HANDLE;
    double                  m_x = 0, m_y = 0;       // the middle of the map drawn last
    bool                    m_drawn = false;
};

} // namespace render
