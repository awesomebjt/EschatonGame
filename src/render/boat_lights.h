#pragma once

#include <cstdint>

#include "render/point_lights.h"

namespace game { class StreetLife; }

namespace render {

struct FogParams;
struct LightParams;

// The lights of the boats under way, from dusk to dawn, by the rule of the road: red to port and green to starboard, each
// from dead ahead to 112 degrees round its side, a white one at the masthead over both, and a white one astern over the rest.
class BoatLights
{
public:
    bool create(double radius) { m_radius = radius; return m_points.create(); }
    void destroy() { m_points.destroy(); }
    // After the opaque world, as CraftLights.
    void submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, const FogParams& fog, const LightParams& light,
                const game::StreetLife& life, double t);

private:
    PointLights m_points;
    double      m_radius = 0;
};

} // namespace render
