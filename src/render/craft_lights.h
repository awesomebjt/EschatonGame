#pragma once

#include <cstdint>

#include "render/point_lights.h"

namespace game { class CraftSystem; }

namespace render {

struct FogParams;
struct LightParams;

// The passenger craft's lights, as an airplane's, seen as points from as far as the other end of the
// cylinder. Where they are is the model's (world::CraftShape::lights); what they do is worked out here
// from the craft's own clock, so everyone in a session sees the same flash:
//   - navigation lights, steady, always: red on the left wingtip and green on the right, each showing from
//     dead ahead to 110 degrees round its own side, and a white one in the tail showing over the 140 degrees
//     behind, so that the colours one sees say which way a craft is going;
//   - anticollision beacons, red, flashing on its back and belly whenever its fans turn;
//   - strobes, white, a double flash at the wingtips, in flight;
//   - the landing light in its nose, white, ahead only, in flight.
// By day they burn too, but against the light only the flashes and the landing light carry far.
class CraftLights
{
public:
    bool create(double radius) { m_radius = radius; return m_points.create(); }
    void destroy() { m_points.destroy(); }

    // After the opaque world, as MonumentLights.
    void submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, const FogParams& fog,
                const LightParams& light, const game::CraftSystem& craft);

    bool     enabled = true;
    uint32_t drawn() const { return m_drawn; }

private:
    PointLights m_points;
    double      m_radius = 0;
    uint32_t    m_drawn  = 0;
};

} // namespace render
