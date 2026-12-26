#pragma once

#include <optional>
#include <vector>

#include "physics/drum_collision.h"
#include "physics/rotating_frame.h"
#include "world/hub.h"

namespace world { struct Manifest; struct HubInterior; }

namespace game {

// A place in a hub's drum, in its own map (world::DrumMap): round its floor, along the axis, up.
struct DrumPlace
{
    int    hub = -1;
    double x = 0, y = 0, alt = 0;
};

// The hubs at the apexes as somewhere to walk (docs/decisions/0015-hubs-at-the-apexes.md): each
// drum's own map, its spin and what one walks into there, and where all that is in the habitat at
// `clock`. One walks only in the drums for now: the bay, beyond the steel wall's closed hatch, is
// out of reach.
//
// A walker in a drum is simulated in its map, in its spinning frame, as a passenger is in a train's;
// the habitat sees them carried round with it. The drums turn by the trains' clock (the server's in a
// session), as the renderer turns them, so everyone's drum is where everyone else's is.
class HubSystem
{
public:
    bool   create(const world::Manifest& m, const world::HubInterior& interior);
    bool   enabled() const { return !m_hubs.empty(); }
    size_t count() const { return m_hubs.size(); }   // the ends with a drum
    double clock = 0;   // main.cpp keeps it at TrainSystem::clock

    const physics::RotatingFrame& frame(int hub) const { return m_hubs[static_cast<size_t>(hub)].frame; }
    const physics::DrumCollision& collision(int hub) const { return m_hubs[static_cast<size_t>(hub)].walls; }
    const world::DrumMap&         map(int hub) const { return m_hubs[static_cast<size_t>(hub)].map; }
    double                        wrap(int hub) const { return map(hub).wrap(); }
    bool                          lit(int hub) const { return m_hubs[static_cast<size_t>(hub)].lit; }

    // How far the drum has turned at time t (world::drum_angle).
    double angle(int hub, double t) const;

    // Where a place in a drum is in the habitat's map at `clock`.
    void to_map(const DrumPlace& p, double& x, double& y, double& alt) const;

    // The drum whose walkable space (floor to ceiling, steel wall to glass) holds map (x, y, alt) at
    // `clock`, and where in it; none if no drum does.
    std::optional<DrumPlace> find(double x, double y, double alt) const;

    // Whether y, in a drum's map, is between its steel wall and its glass end.
    bool within(int hub, double y) const;

    // A velocity relative to the drum, along its map's axes, as one relative to the habitat, along
    // the habitat's map axes there: they point the same ways, and the drum's floor runs spinward.
    void velocity_to_map(const DrumPlace& p, const float v[3], float out[3]) const;

    // Where one starts, the first lit hub's reception, and the view's yaw there.
    struct Spawn
    {
        DrumPlace at;
        double    yaw = 0;
    };
    std::optional<Spawn> spawn() const;

private:
    struct Hub
    {
        world::HubFrame        frame_in_habitat;
        world::DrumMap         map;
        physics::RotatingFrame frame;
        physics::DrumCollision walls;
        double                 spin = 0, omega = 0;
        double                 depth[2] = {0, 0};   // walkable, in from the apex
        double                 ceiling = 0;
        bool                   lit = false, has_spawn = false;
        double                 spawn[3] = {0, 0, 0};
    };
    std::vector<Hub> m_hubs;
};

} // namespace game
