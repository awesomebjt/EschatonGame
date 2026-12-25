#pragma once

#include <cstdint>
#include <vector>

#include <bgfx/bgfx.h>

namespace render {

struct CameraPos;

// One light seen as a point: a bright core and a soft halo (vs_beacon, fs_beacon).
struct PointLight
{
    float x, y, alt, core_m;    // map position relative to the camera (x wrapped), altitude; the core's radius
    float r, g, b, core_px;     // colour times brightness, after the air; the core's least radius in pixels
};
static_assert(sizeof(PointLight) == 32);

// Metres of floor-density air from the eye to render-space p: air_path in shaders/fog.sh, in double.
double air_path(const double p[3], double R, double cam_alt, double falloff);

// Draws a frame's points in one draw: added to the opaque world and depth-tested, so that what is nearer
// hides them, never written. They light nothing. Shared by the monuments' lights and the craft's.
class PointLights
{
public:
    bool create();
    void destroy();
    // How many were drawn. Submit into a view after its opaque geometry (bgfx sorts blended draws last).
    uint32_t submit(bgfx::ViewId view, const CameraPos& cam, double radius, bool reversed_z,
                    const std::vector<PointLight>& lights);

private:
    bgfx::ProgramHandle      m_prog = BGFX_INVALID_HANDLE;
    bgfx::VertexBufferHandle m_quad = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_cylinder = BGFX_INVALID_HANDLE;
};

} // namespace render
