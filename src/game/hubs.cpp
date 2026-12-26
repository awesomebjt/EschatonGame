#include "game/hubs.h"

#include <cmath>
#include <cstdio>

#include "world/formats.h"
#include "world/hub_interior.h"

namespace game {

bool HubSystem::create(const world::Manifest& m, const world::HubInterior& interior)
{
    m_hubs.clear();
    if (!m.hubs || m.hubs->ends.size() != interior.ends.size()) return false;
    const world::HubManifest& h = *m.hubs;
    if (std::fabs(interior.floor_radius - h.floor_radius) > 1e-3) {
        std::fprintf(stderr, "hubs: interior.json is for a floor %.2f m out, the manifest's is %.2f; "
                             "regenerate with tools/forma_hub.py\n", interior.floor_radius, double{h.floor_radius});
        return false;
    }
    const double omega = physics::RotatingFrame::for_radius(m.radius).omega;
    for (size_t e = 0; e < h.ends.size(); ++e) {
        if (h.ends[e].works) break;     // no drum: such ends come last, so a hub's index is its end's
        const world::HubEndInterior& in = interior.ends[e];
        Hub hub;
        hub.frame_in_habitat = {m.radius, h.ends[e].apex_y, h.ends[e].inward};
        hub.map              = {interior.floor_radius, h.ends[e].inward};
        hub.spin             = h.spin;
        hub.omega            = omega;
        hub.frame            = {hub.spin, interior.floor_radius, 1.0};   // its floor runs toward +x
        hub.depth[0]         = interior.depth[0];
        hub.depth[1]         = interior.depth[1];
        hub.ceiling          = interior.ceiling;
        hub.lit              = in.lit;
        hub.has_spawn        = in.has_spawn;
        for (int k = 0; k < 3; ++k) hub.spawn[k] = in.spawn[k];
        hub.walls.build(interior, in);
        m_hubs.push_back(std::move(hub));
    }
    return true;
}

double HubSystem::angle(int hub, double t) const
{
    const Hub& h = m_hubs[static_cast<size_t>(hub)];
    return world::drum_angle(h.spin, h.omega, h.map.inward, t);
}

void HubSystem::to_map(const DrumPlace& p, double& x, double& y, double& alt) const
{
    const Hub& h = m_hubs[static_cast<size_t>(p.hub)];
    const world::HubPoint q = world::turn_about_z(h.map.to_drum(p.x, p.y, p.alt), angle(p.hub, clock));
    h.frame_in_habitat.to_map(q, x, y, alt);
}

std::optional<DrumPlace> HubSystem::find(double x, double y, double alt) const
{
    for (size_t k = 0; k < m_hubs.size(); ++k) {
        const Hub& h = m_hubs[k];
        const world::HubPoint q = world::turn_about_z(h.frame_in_habitat.from_map(x, y, alt), -angle(static_cast<int>(k), clock));
        DrumPlace p{static_cast<int>(k), 0, 0, 0};
        h.map.from_drum(q, p.x, p.y, p.alt);
        const double depth = h.map.inward * p.y;
        if (depth > h.depth[0] && depth < h.depth[1] && p.alt > -0.5 && p.alt < h.ceiling) return p;
    }
    return std::nullopt;
}

bool HubSystem::within(int hub, double y) const
{
    const Hub&   h     = m_hubs[static_cast<size_t>(hub)];
    const double depth = h.map.inward * y;
    return depth > h.depth[0] - 1.0 && depth < h.depth[1] + 1.0;
}

void HubSystem::velocity_to_map(const DrumPlace& p, const float v[3], float out[3]) const
{
    const Hub& h = m_hubs[static_cast<size_t>(p.hub)];
    out[0] = v[0] + static_cast<float>((h.spin - h.omega) * (h.map.floor_radius - p.alt));
    out[1] = v[1];
    out[2] = v[2];
}

std::optional<HubSystem::Spawn> HubSystem::spawn() const
{
    for (size_t k = 0; k < m_hubs.size(); ++k)
        if (m_hubs[k].lit && m_hubs[k].has_spawn)
            return Spawn{{static_cast<int>(k), m_hubs[k].spawn[0], m_hubs[k].spawn[1], 0.0}, m_hubs[k].spawn[2]};
    return std::nullopt;
}

} // namespace game
