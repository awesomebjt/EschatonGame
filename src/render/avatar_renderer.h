#pragma once

#include <cstdint>
#include <vector>

#include <bgfx/bgfx.h>

namespace render {

struct CameraPos;
struct FogParams;
struct LightParams;

// One player to draw: map position of the feet, facing, colour.
struct Avatar
{
    double x = 0, y = 0, alt = 0;
    // The way they face and the way from their feet to their head, along the map's axes there (spinward, axial, up).
    float  fwd[3] = {0, 1, 0};
    float  up[3]  = {0, 0, 1};
    float  rgb[3] = {1, 1, 1};
    float  canopy = 0;        // an open parachute over them, 0 none to 1 full; and with `only_canopy`, nothing else
    bool   only_canopy = false;
};

// Other players as their collision capsule (radius and height from the
// player's CapsuleCollider), one instanced draw for all of them.
class AvatarRenderer
{
public:
    bool create(double radius, float capsule_radius, float capsule_height);
    void destroy();

    void submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, const FogParams& fog,
                const LightParams& light, const std::vector<Avatar>& avatars);

private:
    double                   m_radius = 0;
    bgfx::VertexBufferHandle m_vb   = BGFX_INVALID_HANDLE;
    bgfx::IndexBufferHandle  m_ib   = BGFX_INVALID_HANDLE;
    bgfx::VertexBufferHandle m_canopy_vb = BGFX_INVALID_HANDLE;     // a ram-air wing and its lines
    bgfx::IndexBufferHandle  m_canopy_ib = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle      m_prog = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_cylinder  = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_fog       = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_fog_color = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_light_color = BGFX_INVALID_HANDLE;
};

} // namespace render
