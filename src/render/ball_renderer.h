#pragma once

#include <vector>

#include <bgfx/bgfx.h>

#include "render/tree_shadow.h"

namespace render {

struct CameraPos;
struct FogParams;
struct LightParams;

// One thing thrown: where its middle is on the map, which way round it is, its two colours.
struct Ball
{
    double x = 0, y = 0, alt = 0;
    float  radius = 0.05f;
    float  turn[4] = {0, 0, 0, 1};        // a quaternion in the local map axes
    float  rgb[2][3] = {{1, 1, 1}, {0, 0, 0}};
    int    pattern = 0;                   // fs_ball's: 0 mottled, 1 a seam, 2 six panels, 3 halves, 4 a knot
};

// Balls, all in one instanced draw.
class BallRenderer
{
public:
    bool create(double radius);
    void destroy();

    void submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, const FogParams& fog,
                const LightParams& light, const TreeShadowBinding& shade, double map_w, double map_h,
                const std::vector<Ball>& balls);

private:
    double                   m_radius = 0;
    bgfx::VertexBufferHandle m_vb   = BGFX_INVALID_HANDLE;
    bgfx::IndexBufferHandle  m_ib   = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle      m_prog = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_cylinder    = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_shadow_uv   = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_fog         = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_fog_color   = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_light_color = BGFX_INVALID_HANDLE;
    TreeShadowUniforms       m_shade;      // for the lamps' light
};

} // namespace render
