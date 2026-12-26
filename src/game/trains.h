#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "physics/collision_world.h"
#include "world/formats.h"
#include "world/train_shape.h"

namespace world { struct Manifest; }

namespace game {

// What passengers put up with, and how the trains run. Speeds follow from these: an unhurried run
// is driven as fast as leaves `coast` seconds between speeding up and braking. On the lines round
// the cylinder there is a limit besides: going spinward adds to the spin and going against it takes
// from it, so a passenger's weight is (ωr ± v)² / r, and the faster the train, the farther that is
// from what they weigh standing still.
struct TrainService
{
    double accel      = 1.3;    // m/s², speeding up and braking: a brisk metro, standing passengers included
    double jerk       = 0.8;    // m/s³: how fast that comes on and goes off
    double coast      = 15.0;   // s, the least time at full speed
    double express    = 139.0;  // m/s (500 km/h): as fast as wheels in thick air have any business going
    double weight_min = 0.6;    // of the weight on the floor
    double weight_max = 1.5;
    double dwell      = 10.0;   // s, at every stop
    double door_wait  = 0.4;    // s from stopping until the doors move, and from their closing to leaving
    double door_time  = 1.3;    // s to open or close
    double connection = 45.0;   // s from one train's stopping at a crossing to the other's: the walk between, unhurried
    // The transfer tables at a strip's ends: on and off one slowly, across gently, a pause either side
    // while it locks.
    double table_speed  = 12.0;     // m/s, between the end station and the table
    double table_across = 1.5;      // m/s across
    double table_accel  = 0.25;     // m/s² across, and m/s³ for its jerk
    double table_pause  = 4.0;      // s
};

// From a standstill to a standstill over `distance`: jerk-limited acceleration, a coast at
// constant speed, the same in reverse.
class TrainRun
{
public:
    struct At { double s = 0, v = 0, a = 0; };   // metres, m/s, m/s²

    TrainRun() = default;
    // As fast as `max_speed` and `coast` seconds at speed allow.
    TrainRun(double distance, double max_speed, double coast, double accel, double jerk);
    // In exactly `time`, if it can be done; as fast as can be if not.
    static TrainRun timed(double distance, double time, double accel, double jerk);

    At     at(double t) const;
    double time() const { return 2 * m_ramp + m_coast; }
    double speed() const { return m_speed; }
    double coast() const { return m_coast; }

private:
    void set(double speed);

    double m_distance = 0, m_speed = 0, m_accel = 0, m_jerk = 0;
    double m_ease = 0;    // s for the acceleration to build up
    double m_ramp = 0;    // s from rest to speed
    double m_coast = 0;
};

// Trains round the cylinder, along it stopping everywhere, and along it without a stop.
enum class Service : uint8_t { Loop, Local, Express };

struct TrainState
{
    Service service = Service::Loop;
    double x = 0, y = 0, alt = 0;   // the train's middle (map metres) on its guideway's running surface
    bool   axial    = false;        // its length lies along the axis (+y), rather than round the cylinder (+x)
    double v = 0, a = 0;            // the way it goes, toward +x, +y or up: local m/s and m/s²
    double v_across = 0, a_across = 0;  // across its length (toward +x on a strip): on a transfer table
    int    heading = 1;             // the way it goes, or will when it leaves: +1 or −1
    bool   stopped = false;
    int    stop = 0;                // the stop it is at, or is going to, on its track
    double left = 0;                // seconds until it leaves, or arrives
    float  open[2] = {0, 0};        // doors on its left (of +x or +y) and right, 0..1
    double radius = 0;              // the cylinder's
};

// The maglev's trains: cars with doors that go round between stops, or back and forth.
//
// The timetable hangs together. At each crossing of the lines
//   - the trains round the cylinder stop on both tracks at once. There are as many on a track as it has
//     stops, evenly spaced and all in step, so whenever one stops they all do;
//   - the locals of a strip run round one circuit, up one local track and down the other, a transfer
//     table past either end taking each across; there are as many as it has stops, a hop apart, all in
//     step. At every crossing one stops `connection` seconds after the trains round the cylinder and the
//     next a hop later, so one can change either way.
// An express goes from end to end between the locals' tracks.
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

    // From the manifest's lines and stations. False, and no trains, if it has no lines.
    bool create(const world::Manifest& m, world::TrainShape train, const TrainService& service = {});

    size_t                   count() const { return m_trains.size(); }
    // The kinds of vehicle there are, and which one a train is.
    size_t                   shapes() const { return m_bodies.size(); }
    const world::TrainShape& shape_of(size_t kind) const { return m_bodies[kind].shape; }
    size_t                   kind(int train) const { return track(train).body; }
    const world::TrainShape& shape(int train) const { return m_bodies[kind(train)].shape; }
    Service                  service_of(int train) const { return track(train).service; }
    const TrainService&      service() const { return m_service; }
    TrainState               state(int train, double time) const;
    // Its doors, train-local: x along it, y > 0 on its left (TrainState::open[0]).
    const std::vector<world::TrainDoor>& doors(int train) const { return m_bodies[kind(train)].doors; }
    // Its seats, train-local as its doors are.
    const std::vector<world::Seat>& seats(int train) const { return m_bodies[kind(train)].seats; }
    const TrainRun&          run(int train) const;     // its fastest
    size_t                   stops(int train) const { return track(train).stops.size(); }   // on its track
    double                   cycle(int train) const { return track(train).cycle; }   // s until it is back where it was
    double                   period() const { return m_period; }     // between a crossing's trains round the cylinder
    double                   hop() const { return 0.5 * m_period; }  // between the locals' stops
    bool                     circuit(int train) const;    // a local round a strip's circuit

    // The transfer tables (world::Manifest::tables, in its order): where each one's deck is now, map x
    // of the track it carries. Tables the timetable doesn't use stay where they are.
    size_t tables() const { return m_tables.size(); }
    const world::TransferTable& table(int k) const { return m_tables[static_cast<size_t>(k)].geo; }
    double table_x(int k, double time) const;
    // What the tables' decks have within `reach` of a body with its feet at (x, y, alt), relative to it. Returns how far
    // the deck it stands on slides under it in `dt`, m along +x; 0 if it stands on none.
    double gather_tables(double x, double y, double alt, double time, double dt, float reach, std::vector<physics::Tri>& out) const;

    static Local to_local(const TrainState& s, double x, double y, double alt);
    static void  to_map(const TrainState& s, const Local& p, double& x, double& y, double& alt);

    // What the train's boxes and shut doors have within `reach` of a body with its feet at
    // (x, y, alt), relative to it, in local metres. A door is shut until it is half open.
    void gather(int train, const TrainState& s, double x, double y, double alt, float reach,
                std::vector<physics::Tri>& out) const;

    // Trains whose hull comes within `reach` of a body at (x, y, alt).
    void near(double x, double y, double alt, double time, double reach, std::vector<int>& out) const;

    // Whether a body with its feet at p is in the train or on its roof. `slack` widens it, for
    // someone who already is.
    bool holds(int train, const Local& p, double slack = 0) const;
    // Where a passenger can be put: standing in the aisle.
    Local aisle(int train) const;

    // Moves the clock on by dt, and toward `shared`, the session's time, if there is one. Only a
    // little at a time: at 139 m/s, 10 ms of network jitter would shake a passenger by 1.4 m.
    void advance(double dt, std::optional<double> shared);

    // A rider's place in a train (Ride, net::PlayerState) to map metres, now.
    void rider_to_map(int train, const Local& p, double& x, double& y, double& alt) const;

    // Simulated seconds; in a session, every client's is the server's.
    double clock   = 0;
    bool   enabled = true;
    double rate    = 1;      // of real time, for the clock out of a session; 0 holds it, for a picture

    // Somewhere trains of a track stop and go on from, for the boards: the track's middle there, the way they go
    // on (+1 toward +x or +y), the end of a strip or the next stop round the cylinder that they go to, and
    // whether they turn back here instead (over the strip's transfer table).
    struct Halt
    {
        Service service = Service::Loop;
        bool    axial = false, turns = false;
        double  x = 0, y = 0, alt = 0;
        double  way = 1;
        double  to = 0;                 // map y of that end, or map x of that stop
        int     track = 0;
        size_t  leg = 0;
    };
    const std::vector<Halt>& halts() const { return m_halts; }
    struct Call
    {
        bool   here = false;            // a train stands there
        double left = 0;                // s until it leaves; or until one arrives
        double next = 0;                // ... and until the one after it arrives
    };
    Call call(const Halt& h, double time) const;

private:
    struct Stop
    {
        double  at    = 0;      // along the track
        uint8_t sides = 0;      // whose doors open there: bit 0 the left, 1 the right
        double  across = 0;     // the track's middle there: x on a strip, y round the cylinder
    };
    // From an end station onto a transfer table, across to the other track, and back into the station.
    struct Turn
    {
        double   out = 0;           // from the station to where a train stands on the table
        TrainRun on, side, off;     // onto it, across, back off it
        double   pause = 0;         // standing on it before and after going across
        double   leaves = 0;        // s into `off` when the train's last car is off the deck
        int      table = -1;        // which (m_tables)
    };
    struct Leg
    {
        double way  = 1;    // which way it goes
        double t0   = 0;    // when in the cycle it stops at `from`; it leaves `dwell` later
        int    from = 0, to = 0;
        TrainRun run;
        int    turn = -1;   // a Turn (m_turns), in place of `run`
        double held = 0;    // s it had already stood at `from` by t0, the doors open: after a turn
    };
    struct Track
    {
        size_t           body    = 0;
        Service          service = Service::Loop;
        bool             axial = false;
        double           across = 0, z = 0;   // its own middle: y, or x if axial (for a circuit, the first stop's)
        double           across_lo = 0, across_hi = 0;   // as far as it goes either way
        double           scale = 1;           // map metres per metre along it
        double           dwell = 0;
        std::vector<Stop> stops;
        double           door_time = 0;
        double           cycle = 0;
        std::vector<Leg> legs;
        int              first = 0, count = 0;   // its trains
    };
    struct Train { int track = 0; double phase = 0; };
    struct Body
    {
        world::TrainShape                 shape;
        std::vector<std::array<float, 6>> boxes;   // the whole train's, train-local
        std::vector<world::TrainDoor>     doors;
        std::vector<world::Seat>          seats;   // train-local: x along it (s), y to its left (t)
    };

    const Track& track(int train) const
    {
        return m_tracks[static_cast<size_t>(m_trains[static_cast<size_t>(train)].track)];
    }
    void       add_body(world::TrainShape shape);
    // A strip's locals: t's stops are up one track and back down the other; across a table at either end,
    // a hop from stop to stop and from either end station to the other side of it; a train to a stop, the
    // first at the first stop at time `at`. False if the strip has no tables or their timing doesn't fit.
    bool       add_circuit(Track t, double hop, double at);
    // Runs `trains` over t's stops, round or back and forth. `run` makes a leg's of its length, and
    // the first train stops at the first leg's start at time `at`.
    template <typename Run> void add_track(Track t, bool loop, double way, int trains, double at, Run&& run);
    TrainState place(const Track& t, double along, double across) const;
    // Where in its turn a train is, w s into the turn leg (its dwell included).
    void       turning(const Track& tk, const Leg& leg, double w, TrainState& s) const;
    // The doors open as far as `opening` and `closing`, s after they start and before they end,
    // allow: the least of the two.
    void open_doors(TrainState& s, const Stop& at, double opening, double closing, double door_time) const;

    TrainService       m_service;
    double             m_radius = 0, m_period = 0;
    std::vector<Body>  m_bodies;
    std::vector<Track> m_tracks;
    std::vector<Train> m_trains;
    struct Table
    {
        world::TransferTable geo;
        int    track = -1;      // the circuit that uses it, and its turn leg there
        size_t leg = 0;
    };
    std::vector<Turn>  m_turns;
    std::vector<std::array<float, 6>> m_deck;    // a table's deck, about its track (the stations' `table_deck`)
    std::vector<Table> m_tables;
    std::vector<Halt>  m_halts;
    void               list_halts();
};

} // namespace game
