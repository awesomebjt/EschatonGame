#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "physics/character.h"
#include "physics/collision_world.h"
#include "world/craft_shape.h"
#include "world/formats.h"
#include "world/hub.h"

namespace game {

class HubSystem;
struct DrumPlace;

// Where a craft is in its day (docs/decisions/0015-hubs-at-the-apexes.md, phase 5): in its bay, falling
// out through the trap door, flying out to its pad, standing on it, flying back to the axis, coming in
// along it, and being put down in its bay again; or standing at the Heat Works' gallery (docs/decisions/0035).
// The ferry's day (docs/decisions/0052) is its own: in from the lock, onto the rails and up to the drum's speed; at the
// lounge; back the way it came; and away, in the lock and beyond it.
enum class CraftPhase : uint8_t { Bay, Drop, Out, Pad, Back, Axis, Dock, Berth, Arrive, Lounge, Depart, Away };

// What a craft does all day: between the hub and a north pad; between the hub and the gallery, direct; between a
// south pad and the gallery; or, the ferry, between the two cylinders' hubs.
enum class CraftService : uint8_t { Pads, Direct, Shuttle, Ferry };

// A craft at a moment, in the north hub's frame (world/hub.h), which turns with the habitat: its origin
// (between its feet), its axes, and the origin's motion. right = up × fwd, a mirror, as map space's axes
// are of the true ones: craft-local (x, y, z) is o + x·right + y·fwd + z·up.
struct CraftPose
{
    double o[3]{}, right[3]{}, fwd[3]{}, up[3]{};
    double v[3]{}, a[3]{};          // the origin's, in the hub's frame
    double w[3]{}, dw[3]{};         // its angular velocity in the hub's frame, and that's rate
    float  door = 0;                // 0 shut, 1 down
    CraftPhase phase = CraftPhase::Bay;
    bool   docked = false;          // standing in its bay (or lifted by the harness), or at the lounge: the drum carries it
    bool   landed = false;          // standing on its pad
    bool   berthed = false;         // standing at the gallery
};

// A bay's moving parts (tools/forma_hub.py: leaf_a, leaf_b, harness, gate_a, gate_b).
struct BayState
{
    float leaves = 0;               // the trap door: 0 shut, 1 open (each leaf slid hangar.leaf_slide round)
    float gate   = 0;               // the gate's glass leaves: 0 shut, 1 open
    float beam   = 0;               // m along the bay's radius from where the harness holds a craft at rest; < 0 in
};

// Where a rider is in a craft: cabin metres (world::CraftShape's craft-local axes).
struct CraftPlace
{
    int    craft = -1;
    double x = 0, y = 0, z = 0;
};

// A craft's cabin as somewhere to walk: its boxes, and the door at its angle. Craft-local metres, which
// are laid out as map space is (x right, y forward, z up), so the character controller walks in them as
// it does on the map.
class CabinWorld final : public physics::StaticWorld
{
public:
    CabinWorld(const world::CraftShape& shape, float door) : m_shape(shape), m_door(door) {}
    void gather(double ox, double oy, double oz, float half, std::vector<physics::Tri>& out) const override;

private:
    const world::CraftShape& m_shape;
    float                    m_door;
};

inline constexpr double k_visit_lead = 10.0;     // s in the lock before the ferry comes in: the hatch opens in the last 4

// In from Earth (docs/decisions/0055-in-from-earth.md): the ferry coasts for the first of these, s, and brakes for the second, to
// stand in the lock as it does before any visit. While it coasts nothing aboard weighs anything.
inline constexpr double k_coast = 95.0, k_brake = 65.0, k_approach = k_coast + k_brake;
// The other cylinder lies this far along the inertial y (CraftSystem::inertial), axis to axis, m.
inline constexpr double k_twin_y = 12000.0;

// The passenger craft (docs/decisions/0015-hubs-at-the-apexes.md): k_per_bay to each bay of the north
// hub's hangar, taking turns in it, each flying to one of the three pads at the north end stations and
// back, for ever, on a timetable that, as the trains', is a pure function of the clock (the server's in a
// session). Releases are evenly spread, each place given the bay that comes round to its pad's route
// then (bay_of), so a bay's craft are a whole number of the drum's turns apart.
//
// The routes are the manifest's (tools/craft_routes.py): out of the drop and down to the first pad, off
// it and back to the axis, and along the axis into the hangar, turned about the hub's axis for the other
// pads. What the routes leave out is worked out here at load:
//   - the timetable: a cycle of a whole number of the drum's turns on the habitat, so that every bay
//     comes round to where its craft must fall from at the same moment of every cycle; the craft's
//     releases spread evenly through it, a bay's a share of the cycle apart, and every pad's alike;
//   - the drop: a craft falls free, as anything let go of in a spinning drum does, straight on as seen
//     from outside, turning with the drum still;
//   - its attitude in flight: its up follows the specific force (what its fans give, per kg), so that a
//     rider is pressed into the floor, tilted toward the habitat's up near the axis where that is small;
//     its nose along its way. A critically damped follower, run at load and sampled;
//   - the docking: in the drum's frame, out beside its bay's harness beam, under it, taken by the clamps
//     and lowered onto its trap door;
//   - the bays' doors, gates and harnesses, from their craft's time.
//
// Two services besides go to the Heat Works' gallery at the south end (docs/decisions/0035): the craft of one bay
// fly to it instead of to a pad, k_direct of them taking their turns in the bay in the same moments; and shuttles
// climb to it from the south pads. All of it is in the north hub's frame too.
//
// A rider is simulated in the cabin (ecs::InCraft), its floor's specific force their weight; at the gallery, where
// nothing weighs much, whoever gets up from a seat floats, and the cabin is one more thing beside the axis.
class CraftSystem
{
public:
    // `ferry`, if there is a model of it and the manifest has its rails, is the last of the craft.
    bool   create(const world::Manifest& m, const world::CraftShape& shape, const HubSystem& hubs,
                  const world::CraftShape* ferry = nullptr);
    bool   enabled() const { return !m_craft.empty(); }
    size_t count() const { return m_craft.size(); }
    int    hub() const { return m_hub; }            // its index among the manifest's hub ends (HubSystem's)
    double cycle() const { return m_cycle; }        // of the hub's craft and the shuttles
    double cycle(int craft) const { return serving(craft).cycle; }
    double clock = 0;                               // main.cpp keeps it at TrainSystem::clock
    // One coming of the ferry to the lounge, by the clock: from shortly before it is in the lock until it leaves the lounge.
    struct Docking
    {
        double from = 0, until = 0;
        bool   has(double t) const { return t >= from && t < until; }
    };
    bool   lounge_shut = false;                     // the ferry's doors stay shut: main.cpp, while the story hasn't got to it
    Docking from_earth;                              // ... but not to those who come from Earth, as its board then says,
    Docking lets_off;                                // nor on whoever is aboard
    bool   lounge_open(double t) const { return !lounge_shut || from_earth.has(t) || lets_off.has(t); }
    Docking docking(double t) const;                   // the one going on at t, or the last

    // On its way in from Earth: outside, up to the moment it stands in the lock. pose() has it in the lock all that while, so
    // that whoever rides in it keeps a place on the habitat's map, and near the lock (`near`) where it is; approach() says
    // where it is, in the hub's frame. The outer door of the lock is open for it at the end.
    bool      approaching(double t) const { return from_earth.until > 0 && t < from_earth.from && t >= from_earth.from - k_approach; }
    CraftPose approach(double t) const;
    bool      far_out(double t) const;              // ... and further than pose() follows it
    float     outer_door(double t) const;
    // How far the inertial frame has turned about the hub's z, seen from the hub: its x is the sky's east, its y south, its z
    // to the Moon (render::Outside).
    double    inertial(double t) const { return -m_inward * m_omega * t; }

    const world::CraftShape& shape(int craft) const { return craft >= 0 && craft == m_ferry ? m_ferry_shape : m_shape; }
    // The ferry's index, or -1; how far open the hub's outer hatch is, and the doorway from the lounge, 0 to 1; and the
    // middle of that doorway on the drum's map.
    int                      ferry() const { return m_ferry; }
    float                    hatch(double t) const;
    float                    lobby_gate(double t) const;
    double                   lobby_x() const { return m_drum.wrap() * m_rails.sector / m_rails.sectors; }
    const world::HubFerry&   rails() const { return m_rails; }
    const world::HubFrame&   frame() const { return m_frame; }
    CraftService             service(int craft) const { return m_craft[static_cast<size_t>(craft)].service; }
    // The pad it flies to, its bay in the hangar and its berth at the gallery; -1 for one it has none of.
    int                      pad(int craft) const { return m_craft[static_cast<size_t>(craft)].pad; }
    int                      bay_of(int craft) const { return m_craft[static_cast<size_t>(craft)].bay; }
    int                      berth_of(int craft) const { return m_craft[static_cast<size_t>(craft)].berth; }
    // Which of CraftShape::accents its stripe is in: its pad's, or the gallery's.
    int                      livery(int craft) const;
    const std::vector<world::LandingPad>& pads() const { return m_pads; }
    int                      bays() const { return m_hangar.bays; }
    // The craft whose doings bay k shows at t: one just gone from it (its doors shutting, its harness
    // going up), else one coming into it or standing in it, else the last to leave.
    int                      in_bay(int bay, double t) const;
    double                   release(int craft) const { return m_craft[static_cast<size_t>(craft)].release; }

    double     leg(int craft, CraftPhase p) const;   // how long that lasts in its day, s; 0 if it never does
    double     start(int craft, CraftPhase p) const; // when it begins, from its release
    // Its day from its release (the moment its fans take it out), phase by phase.
    struct Leg { CraftPhase phase; double time; };
    const std::vector<Leg>& day(int craft) const { return serving(craft).day; }
    CraftPose  pose(int craft, double t) const;
    CraftPhase phase(int craft, double t, double* left = nullptr) const;   // and the seconds left in it
    BayState   bay(int bay, double t) const;         // as its craft in_bay(bay, t) leaves it
    // The craft that stands in a bay, on a pad or at a berth, or is next to; for the boards.
    struct Visit
    {
        int    craft = -1;              // -1: none ever comes
        bool   here  = false;
        double left  = 0;               // s until it leaves, or arrives
        double next  = 0;               // ... and until the one after it arrives
    };
    Visit at_bay(int bay, double t) const;
    Visit at_pad(int pad, double t) const;
    Visit at_berth(int berth, double t) const;
    // How hard a craft's fans run, 0 to 1: up as it drops from its bay, full out and back, down on its pad
    // (and up again to leave) and once the harness has it. What its sound follows.
    float      fans(int craft, double t) const;
    // Berth k's doorway in the gallery's glass, 0 shut to 1 open, and the angle of the berth in its own end's frame.
    int        berths() const { return static_cast<int>(m_works.berth_at.size()); }
    float      berth_gate(int berth, double t) const;
    double     berth_angle(int berth) const;
    world::HubPoint berth_point(int berth) const;    // its doorway's middle, in the hub's frame
    const world::HubWorks& works() const { return m_works; }
    // The middle of bay k's trap door, and of its gate, in the hub's frame at t: they turn with the drum.
    world::HubPoint trap_point(int bay, double t) const;
    world::HubPoint gate_point(int bay, double t) const;

    // A craft-local point, and a direction, in the hub's frame; its velocity there, in the hub's frame.
    static world::HubPoint to_hub(const CraftPose& p, const double c[3]);
    static void            dir_to_hub(const CraftPose& p, const double d[3], double out[3]);
    static void            velocity_at(const CraftPose& p, const double c[3], const float v[3], double out[3]);

    // A rider's place in the habitat's map, and their velocity along its axes there, at time t.
    void rider_to_map(const CraftPlace& r, double t, double& x, double& y, double& alt) const;
    void rider_velocity_to_map(const CraftPlace& r, const float v[3], double t, float out[3]) const;

    // What a rider at cabin point c feels, the cabin being their frame: the specific force there (its
    // inertial acceleration) and the craft's spin seen from outside, both in cabin axes, the spin with
    // its sign turned for the mirror (physics::Carrier).
    physics::Carrier carrier(int craft, const double c[3], double t) const;

    // Whether a rider whose feet are at cabin point c is aboard; with `slack` m more room, for one
    // already aboard, so that the doorway isn't a flicker.
    bool holds(int craft, const double c[3], double slack = 0) const;

    // A docked craft's cabin and its drum's map; a landed craft's and the habitat's map. For walking in
    // and out of the door.
    void cabin_to_drum(int craft, const double c[3], double& x, double& y, double& alt) const;
    void drum_to_cabin(int craft, double x, double y, double alt, double c[3]) const;
    void cabin_to_map(int craft, const double c[3], double& x, double& y, double& alt) const;
    void map_to_cabin(int craft, double x, double y, double alt, double c[3]) const;
    // Axes of the cabin in the drum's or the habitat's map at the craft (±1: they are the map's, turned).
    double along_drum(int craft) const { return craft == m_ferry ? -m_drum_sign : m_drum_sign; }
    double along_map(int craft) const { return -m_pads[static_cast<size_t>(pad(craft))].end; }

    // For a walker in the drum (its map, `hub()`): every triangle of the bays' moving parts and the
    // craft standing in them within `reach` of (x, y, alt), relative to it in local metres; and the
    // craft whose cabin holds them, if any does and it is docked.
    void gather_drum(double x, double y, double alt, float reach, double t, std::vector<physics::Tri>& out) const;
    std::optional<CraftPlace> board_drum(double x, double y, double alt, double t) const;
    // Likewise for a walker in the habitat, near a craft on its pad.
    void gather_map(double x, double y, double alt, float reach, double t, std::vector<physics::Tri>& out) const;
    std::optional<CraftPlace> board_map(double x, double y, double alt, double t) const;

    // For who or what floats beside the axis, in the frame of the end `inward` (world::HubFrame): the gallery's
    // doorways and the craft near it, the cabin of one it is in; none at the hub's end, where they pass unmet.
    void gather_axis(int inward, double x, double y, double z, float reach, double t, std::vector<physics::Tri>& out) const;
    // The craft standing at the gallery whose cabin holds that point, and where in it; `shut`: with its door shut
    // too, about to leave.
    std::optional<CraftPlace> in_berth(int inward, double x, double y, double z, double t, bool shut) const;

    // A velocity in the frame of the end `inward`, in the axes of a craft that stands still.
    void axis_to_cabin(int craft, int inward, double t, const float v[3], float out[3]) const;

    // The view's axes for a rider: their look (yaw, pitch in cabin axes) and the cabin's up, along the
    // habitat's map axes at map x. (In the habitat's map the view goes by yaw and pitch alone.)
    void view_axes(int craft, float yaw, float pitch, double map_x, double t, double forward[3], double up[3]) const;
    // A look along local map axes at map x, as yaw and pitch in the cabin's axes; and back.
    void look_in_cabin(int craft, const double dir[3], double map_x, double t, float& yaw, float& pitch) const;
    void look_from_cabin(int craft, float yaw, float pitch, double map_x, double t, double dir[3]) const;

private:
    struct Sample
    {
        double q[4];                        // the attitude (a proper rotation: fwd × up, fwd, up)
        double w[3], dw[3];
    };
    struct Track                            // samples evenly spaced over a leg, its ends exact
    {
        std::vector<Sample> s;
        double step = 0.1;
    };
    struct Service
    {
        std::vector<Leg> day;
        double           cycle = 1;
    };
    struct Craft
    {
        CraftService service = CraftService::Pads;
        int    bay = -1;
        int    pad = -1;
        int    berth = -1;
        double release = 0;                 // its first release after 0, mod the cycle
        double turn = 0;                    // its pad's angle on the first pad's, about the hub's z
        Track  out, back;                   // the attitude, out from the drop's end, back from the pad
    };

    const Service& serving(int craft) const { return m_services[static_cast<size_t>(service(craft))]; }
    Visit  visit(int Craft::*where, int k, CraftPhase stands, double t) const;
    double local(int craft, double t) const;     // time since its release, in [0, its cycle)
    const std::vector<world::CraftKnot>& route(int craft, int leg) const;  // out (0) or back (1)
    void   standing(int craft, CraftPhase where, CraftPose& out) const;    // on its pad or in its berth
    world::HubPoint across(int inward, double x, double y, double z) const;    // from an end's frame to the hub's
    void   drum_locked(int bay, double t, double rho_feet, double across, double z, double drho, double dacross,
                       double ddrho, double ddacross, CraftPose& out) const;
    void   route_at(const std::vector<world::CraftKnot>& route, double turn, double t, double p[3], double v[3],
                    double a[3]) const;
    void   attitude_at(const Track& s, double t, CraftPose& out) const;
    void   from_middle(const double p[3], const double v[3], const double a[3], CraftPose& out) const;
    void   target(int craft, int leg, double t, const double p[3], const double v[3], const double a[3],
                  double fwd[3], double up[3]) const;
    Track  follow(int craft, int leg, double t0, double t1, const double q0[4], const double w0[3]) const;
    double bay_angle(int bay, double t) const;     // its hub angle
    double drum_x(int bay) const;                  // its middle line in the drum's map
    void   drum_place(int craft, double& x, double& y) const;  // a docked craft's middle there
    void   ferry_pose(double tau, double t, CraftPose& out) const;
    void   approach_at(double t, double o[3], double fwd[3], double up[3]) const;
    float  station(int craft, CraftPhase stands, double t, double after, double time, double before) const;

    world::CraftShape  m_shape;
    world::HubFrame    m_frame;
    world::HubFlights  m_routes;
    world::HubHangar   m_hangar;
    world::DrumMap     m_drum;
    world::HubWorks    m_works;
    std::vector<world::LandingPad> m_pads;
    std::array<Service, 4> m_services;
    std::vector<Craft> m_craft;
    int    m_hub = -1;
    int    m_inward = -1;
    double m_omega = 0, m_spin = 0, m_rel = 0;     // the habitat's, the drum's, the drum's on the habitat; all below 0 in a
                                                   // cylinder that turns the other way
    double m_turn = 0;                             // the drum's turn on the habitat, s
    double m_cycle = 0;
    double m_length = 0;                           // from apex to apex
    double m_axis = 0, m_dock = 0, m_bay = 0;      // these legs' lengths, s
    double m_drum_sign = 1;
    world::CraftShape m_ferry_shape;
    world::HubFerry   m_rails;
    int    m_ferry = -1;
    double m_aside = 0;                            // m round the floor a docking craft moves aside, and which way
};

// What is solid at time t to whoever or whatever floats beside the axis at an end: what the hubs' models are there
// (HubSystem::axis_solids), and the craft and doorways at the gallery (`craft` may be null).
class BesideAxis final : public physics::StaticWorld
{
public:
    BesideAxis(const HubSystem& hubs, int end, const CraftSystem* craft, double t)
        : m_hubs(hubs), m_end(end), m_craft(craft), m_t(t) {}
    void gather(double x, double y, double z, float half, std::vector<physics::Tri>& out) const override;

private:
    const HubSystem&   m_hubs;
    int                m_end;
    const CraftSystem* m_craft;
    double             m_t;
};

} // namespace game
