#pragma once

#include <cstdint>
#include <vector>

#include <bgfx/bgfx.h>

namespace world {
struct WorldData;
}

namespace render {

struct CameraPos;
struct FogParams;
struct LightParams;

// The monuments' lights at night, and the small red beacons blinking softly on the skyscrapers of
// the two tallest types: a bright point with a soft halo above every one, painted after the opaque world (additive, depth-tested so nearer
// buildings hide them, never written). Not lights in the lighting sense: they light
// nothing. Seen overhead across the darkened far side they read as stars, the 32
// large domes the brightest, and they twinkle a little through kilometres of air.
//
// Each light keeps at least a pixel or two across however far it is, so a 3 m gold
// cylinder 8 km away is still a point; up close it is a small glowing orb on top of
// its monument. Their brightness is LightParams::beacons (0 by day, 1 at night) times
// the clear air's transmittance; the night mist doesn't dim them.
class MonumentLights
{
public:
    // One above every monument, and every building of a type the manifest marks `light`.
    bool create(const world::WorldData& w);
    void destroy();

    void update(double dt) { m_time += dt; }

    // Draws into `view` after its opaque geometry (bgfx sorts blended draws last);
    // clouds must come later, in a view of their own, to pass in front.
    void submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, const FogParams& fog,
                const LightParams& light);

    bool     enabled = true;
    float    scale   = 1.0f;   // brightness on top of LightParams::beacons (console)
    uint32_t drawn() const { return m_drawn; }

private:
    struct Light
    {
        double x, y;
        float  alt;     // where the light sits, above the floor
        uint8_t kind;   // S, M or L monument, or 3: a skyscraper
        float  phase;   // twinkle seed
    };

    double                   m_radius = 0, m_map_w = 0, m_time = 0;
    std::vector<Light>       m_lights;
    uint32_t                 m_drawn = 0;
    bgfx::ProgramHandle      m_prog = BGFX_INVALID_HANDLE;
    bgfx::VertexBufferHandle m_quad = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_cylinder = BGFX_INVALID_HANDLE;
};

} // namespace render
