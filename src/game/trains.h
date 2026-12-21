#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "physics/collision_world.h"
#include "world/train_shape.h"

namespace world { struct Manifest; }

namespace game {

// What passengers put up with, and how the trains run. Speeds follow from these: each run is
// driven as fast as leaves `coast` seconds between speeding up and braking. On the lines round
// the cylinder a limit comes sooner: going spinward adds to the spin and going against it takes
// from it, so a passenger's weight is (ωr ± v)² / r, and the faster the train, the farther that is
// from what they weigh standing still.
struct TrainService
{
    double accel      = 1.3;    // m/s², speeding up and braking: a brisk metro, standing passengers included
    double jerk       = 0.8;    // m/s³: how fast that comes on and goes off
    double coast      = 15.0;   // s, the least time at full speed
    double weight_min = 0.6;    // of the weight on the floor
    double weight_max = 1.5;
    double dwell      = 10.0;   // s, at every stop
    double door_wait  = 0.4;    // s from stopping until the doors move, and from their closing to leaving
    double door_time  = 1.3;    // s to open or close
    int    per_loop   = 6;      // trains on each track of a line round the cylinder
};

// From a standstill to a standstill over `distance`: jerk-limited acceleration, a coast at
// constant speed, the same in reverse.
class TrainRun
{
public:
    struct At { double s = 0, v = 0, a = 0; };   // metres, m/s, m/s²

    TrainRun() = default;
    TrainRun(double distance, double max_speed, const TrainService& service);
    At     at(double t) const;
    double time() const { return 2 * m_ramp + m_coast; }
    double speed() const { return m_speed; }
    double coast() const { return m_coast; }

private:
    double m_distance = 0, m_speed = 0, m_accel = 0, m_jerk = 0;
    double m_ease = 0;    // s for the acceleration to build up
    double m_ramp = 0;    // s from rest to speed
    double m_coast = 0;
};

struct TrainState
{
    double x = 0, y = 0, alt = 0;   // the train's middle (map metres) on its guideway's running surface
    bool   axial = false;           // along the axis (+y), rather than round the cylinder (+x)
    double v = 0, a = 0;            // along that direction, local m/s and m/s²
    int    heading = 1;             // the way it goes, or will when it leaves: +1 or −1
    bool   stopped = false;
    int    stop = 0;                // the stop it is at, or is going to, on its track
    double left = 0;                // seconds until it leaves, or arrives
    float  open[2] = {0, 0};        // doors on its left (of +x or +y) and right, 0..1
};

// The maglev's trains. Every line has two tracks. Round the cylinder each track is a one-way loop
// with several trains on it, spinward on one and anti-spinward on the other; along a strip each
// has one train, which turns back at either end. They stop at every crossing of the lines.
//
// Where a train is is a pure function of time, so everyone in a session who agrees on the time
// (the server's) sees the same trains, and nothing about them is ever sent.
//
// Train-local metres: s along the train (+x or +y on the map), t to the left of that, z up from the
// running surface.
class TrainSystem
{
public:
    struct Local { double s = 0, t = 0, z = 0; };

    // From the manifest's lines and stations. False, and no trains, if it has none.
    bool create(const world::Manifest& m, world::TrainShape shape, const TrainService& service = {});

    size_t                   count() const { return m_trains.size(); }
    const world::TrainShape& shape() const { return m_shape; }
    const TrainService&      service() const { return m_service; }
    TrainState               state(int train, double time) const;
    const TrainRun&          run(int train) const;     // its fastest
    size_t                   stops(int train) const;   // on its track
    double                   cycle(int train) const;   // seconds until it is back where it was

    static Local to_local(const TrainState& s, double x, double y, double alt);
    static void  to_map(const TrainState& s, const Local& p, double& x, double& y, double& alt);

    // What the train's boxes and shut doors have within `reach` of a body with its feet at
    // (x, y, alt), relative to it.
    void gather(const TrainState& s, double x, double y, double alt, float reach, std::vector<physics::Tri>& out) const;

    // Trains whose hull comes within `reach` of a body at (x, y, alt).
    void near(double x, double y, double alt, double time, double reach, std::vector<int>& out) const;

    // Whether a body with its feet at p is in the train or on its roof. `slack` widens it, for
    // someone who already is.
    bool holds(const Local& p, double slack = 0) const;
    // Where a passenger can be put: standing in the aisle.
    Local aisle() const;

    // Moves the clock on by dt, and toward `shared`, the session's time, if there is one. Only a
    // little at a time: at 65 m/s, 10 ms of network jitter would shake a passenger by 65 cm.
    void advance(double dt, std::optional<double> shared);

    // A rider's offset from a train's middle (Ride, net::PlayerState) to map metres, now.
    void rider_to_map(int train, double& x, double& y) const;

    // Simulated seconds; in a session, every client's is the server's.
    double clock   = 0;
    bool   enabled = true;

private:
    struct Leg
    {
        double at   = 0;    // where it starts, along the track
        double way  = 1;    // which way it goes
        double t0   = 0;    // when in the cycle it stops there; it leaves `dwell` later
        int    from = 0, to = 0;
        TrainRun run;
    };
    struct Track
    {
        bool             axial = false;
        double           across = 0, z = 0;   // the track's own middle: y, or x if axial
        double           scale = 1;           // map metres per metre along it
        int              outer = 0;           // the side away from the line's other track: 0 left, 1 right
        size_t           stops = 0;
        double           cycle = 0;
        std::vector<Leg> legs;
        int              first = 0, count = 0;   // its trains
    };
    struct Train { int track = 0; double phase = 0; };

    void add_track(Track t, const std::vector<double>& stops, bool loop, double way, double max_speed, double phase,
                   int trains);

    world::TrainShape                 m_shape;
    TrainService                      m_service;
    std::vector<std::array<float, 6>> m_boxes;   // the whole train's, train-local
    std::vector<world::TrainDoor>     m_doors;
    std::vector<Track>                m_tracks;
    std::vector<Train>                m_trains;
};

} // namespace game
