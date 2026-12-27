#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "physics/axis_world.h"
#include "physics/drum_collision.h"
#include "physics/rotating_frame.h"
#include "world/formats.h"
#include "world/hub.h"

namespace world { struct Manifest; struct HubInterior; struct HubModels; struct PipeBundle; }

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

    // The ways one sees out of a drum's walkable space, each flat and convex, in the frame of its hub (`habitat_frame`)
    // at `clock`: through one of `first`, the bulkhead's glass and doorways, unless one is past it and there are none;
    // then through one of `last`, the glass at the hangar's end and the bays' trap doors, those whose bit of `open_bays`
    // is set. The rest is steel, or glass that looks into the drum or the shut shell
    // (docs/decisions/0045-seen-from-indoors.md).
    struct WaysOut { std::vector<std::vector<world::HubPoint>> first, last; };
    void ways_out(const DrumPlace& from, uint32_t open_bays, WaysOut& out) const;
    const world::HubFrame& habitat_frame(int hub) const { return m_hubs[static_cast<size_t>(hub)].frame_in_habitat; }

    // Whether y, in a drum's map, is between its steel wall and its glass end.
    bool within(int hub, double y) const;

    // A velocity relative to the drum, along its map's axes, as one relative to the habitat, along
    // the habitat's map axes there: they point the same ways, and the drum's floor runs round faster.
    void velocity_to_map(const DrumPlace& p, const float v[3], float out[3]) const;

    // Where one starts, the first lit hub's reception, and the view's yaw there.
    struct Spawn
    {
        DrumPlace at;
        double    yaw = 0;
    };
    std::optional<Spawn> spawn() const;

    // Those who wait there to be talked to (world::HubPerson), in the first lit hub, and which of them are there now, a bit to each:
    // the story says. Whoever is there is in the way of a walker.
    struct Person
    {
        std::string name, look;
        uint8_t     seed = 0;
        bool        sits = false;
        DrumPlace   at;                 // the feet, or of one who sits the cushion
        double      yaw = 0;
    };
    const std::vector<Person>& people() const { return m_people; }
    uint32_t                   present = 0;
    void gather_people(int hub, double x, double y, double alt, float reach, std::vector<physics::Tri>& out) const;
    // The one that the eyes at (x, y, alt) of the drum are on, looking along `dir`; -1 for none.
    int  person_in_view(const DrumPlace& eye, const double dir[3], double reach = 3.0) const;

    // Beside the axis (docs/decisions/0033-weightless.md): what is solid there, by end, from what is drawn, and where
    // one floats rather than walks. Without `add_solids` there is nowhere to float.
    void add_solids(const world::Manifest& m, const world::HubModels& models,
                    const std::vector<world::PipeBundle>* pipes);
    bool has_axis() const { return !m_axis.empty(); }
    // The nearer end to map y, for the frame and the solids there.
    int                       axis_end(double y) const { return y > 0.5 * m_map_h ? m_far_end : 1 - m_far_end; }
    const world::HubFrame&    axis_frame(int end) const { return m_axis_frames[static_cast<size_t>(end)]; }
    const physics::AxisWorld& axis_solids(int end) const { return m_axis[static_cast<size_t>(end)]; }

private:
    struct Hub
    {
        world::HubFrame        frame_in_habitat;
        world::DrumMap         map;
        physics::RotatingFrame frame;
        physics::DrumCollision walls;
        double                 spin = 0, omega = 0;     // rad/s, both below 0 where the floor runs toward −x
        double                 depth[2] = {0, 0};   // walkable, in from the apex
        double                 ceiling = 0;
        double                 end = 0, radius = 0;     // the hangar's glass, and the drum's outside
        double                 bulkhead = 0, bulkhead_glass = 0, door[2] = {0, 0};
        world::HubHangar       hangar;
        bool                   lit = false, has_spawn = false;
        double                 spawn[3] = {0, 0, 0};
    };
    std::vector<Hub> m_hubs;
    std::vector<Person> m_people;

    std::vector<physics::AxisWorld> m_axis;          // two, or none
    std::array<world::HubFrame, 2>  m_axis_frames{};
    double                          m_map_h   = 0;
    int                             m_far_end = 0;   // which of them is at map_h
};

// Within this of the axis (m, the eyes) one floats, at under a twentieth of a g; past the second, falling out, one is
// upright again.
inline constexpr double k_float_in  = 180.0;
inline constexpr double k_float_out = 200.0;

} // namespace game
