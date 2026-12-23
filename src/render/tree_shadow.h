#pragma once

#include <bgfx/bgfx.h>

namespace render {

struct CameraPos;

// The trees' shade as the lit world shaders sample it (shaders/tree_shadow.sh):
// a window around the camera with the crowns drawn straight down (r: the shade,
// a: the altitude of the lowest crown surface), and a coarse coverage map of the
// whole floor for beyond it. Both are in map space.
struct TreeShadowBinding
{
    bgfx::TextureHandle near_texture = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle far_texture  = BGFX_INVALID_HANDLE;
    double              near_x = 0, near_y = 0;   // window centre, map metres
    float               near_extent   = 1;        // window side, metres
    float               fade_start    = 0;        // the window gives way to the far map
    float               fade_end      = 0;        //   between these distances from the camera
    float               altitude_unit = 64;       // metres per unit of the window's alpha
    float               strength      = 0;        // 0: no trees
    float               lamps         = 0;        // the street lamps' strength (LightParams::lamps; 0 by day)
};

// Uniforms and samplers for TreeShadowBinding; every renderer that draws lit,
// floor-standing surfaces holds one (bgfx shares the handles by name).
class TreeShadowUniforms
{
public:
    void create();
    void destroy();
    // Stages 1 (window) and 2 (whole floor). `cloud_uv` is the camera's cloud-map uv
    // as u_shadowUv carries it (xy, wrapped to [0, 1)), which the far map is offset from.
    void bind(const TreeShadowBinding& b, const CameraPos& cam, const float cloud_uv[2], double map_w,
              double map_h) const;

private:
    bgfx::UniformHandle u_tree_shadow     = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_tree_shadow_far = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_tree_shadow_map = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_tree_shadow     = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_tree_shadow_far = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_none            = BGFX_INVALID_HANDLE;   // 1×1, no shade
};

} // namespace render
