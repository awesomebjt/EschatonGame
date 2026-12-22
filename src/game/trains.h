#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "physics/collision_world.h"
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

    // An elevator or a tram, which goes only when it is called. Its doors are 8 m wide (the
    // elevator's) or the trains' and slower; `hold` is how long it stands open on arriving before
    // a call can take it away again.
    struct OnCall { double accel, jerk, speed, door_time, hold; };
    // 20 m/s, or the Coriolis force (0.2 g) would have people off their feet. And at the top one
    // weighs a thirtieth of a g: an elevator that drops away any faster than this leaves them floating.
    OnCall elevator{0.25, 0.15, 20.0, 4.0, 3.0};
    OnCall tram{1.0, 0.6, 60.0, 1.3, 3.0};
    double call_lead = 0.3;     // s from a call to its doors' closing: time for it to reach everyone in a session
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

// Trains round the cylinder, along it stopping everywhere, and along it without a stop; the
// elevators up the masts; the trams along the arms at their tops.
enum class Service : uint8_t { Loop, Local, Express, Elevator, Tram };

// One trip of an elevator or a tram from one end to the other, which whoever calls it works out and
// everyone applies (TrainSystem::apply), so all agree where it is. Times are the session's clock.
struct Call
{
    int     train = -1;
    uint8_t from = 0, to = 0;   // stops
    double  t0   = 0;           // its doors start to close
    double  free = 0;           // it has arrived and stood open `hold` seconds: the next may start
};

struct TrainState
{
    Service service = Service::Loop;
    double x = 0, y = 0, alt = 0;   // the train's middle (map metres) on its guideway's running surface
    bool   axial    = false;        // its length lies along the axis (+y), rather than round the cylinder (+x)
    bool   vertical = false;        // it goes up (an elevator), not along its length
    double v = 0, a = 0;            // the way it goes, toward +x, +y or up: local m/s and m/s²
    int    heading = 1;             // the way it goes, or will when it leaves: +1 or −1
    bool   stopped = false;
    int    stop = 0;                // the stop it is at, or is going to, on its track
    double left = 0;                // seconds until it leaves, or arrives; < 0 waiting to be called
    float  open[2] = {0, 0};        // doors on its left (of +x or +y) and right, 0..1

    // Elevators and trams belong to a scaffold, a rigid thing (world/rigid.h): so do they.
    bool   rigid  = false;
    double radius = 0, anchor = 0;
    double across = 0, up = 0;      // their middle in its frame
};

// Everything that carries people: the maglev's trains, the elevators, the trams. The code calls all
// of them trains, for they work alike: cars with doors that go back and forth or round between
// stops.
//
// The timetable hangs together. At each crossing of the lines
//   - the trains round the cylinder stop on both tracks at once. There are as many on a track as it has
//     stops, evenly spaced and all in step, so whenever one stops they all do;
//   - a local on one of the strip's tracks stops `connection` seconds after them, and on the other
//     track that long before them, so one can change either way.
// An express goes from end to end between the locals' tracks.
//
// Where a train is is a pure function of time, so everyone in a session who agrees on the time
// (the server's) sees the same trains, and nothing about them is ever sent. The elevators and trams
// keep no timetable: they stand open at one end until someone presses a button, and go then. Where
// one is is a function of time and of its trips (Call), which are sent.
//
// Train-local metres: s along the train (+x or +y on the map), t to the left of that, z up from the
// running surface.
class TrainSystem
{
public:
    struct Local { double s = 0, t = 0, z = 0; };

    // From the manifest's lines, stations and masts. False, and no trains, if it has no lines.
    // Without a shape for the elevators or the trams there are none.
    bool create(const world::Manifest& m, world::TrainShape train, std::optional<world::TrainShape> elevator = {},
                std::optional<world::TrainShape> tram = {}, const TrainService& service = {});

    size_t                   count() const { return m_trains.size(); }
    // The kinds of vehicle there are, and which one a train is.
    size_t                   shapes() const { return m_bodies.size(); }
    const world::TrainShape& shape_of(size_t kind) const { return m_bodies[kind].shape; }
    size_t                   kind(int train) const { return track(train).body; }
    const world::TrainShape& shape(int train) const { return m_bodies[kind(train)].shape; }
    Service                  service_of(int train) const { return track(train).service; }
    const TrainService&      service() const { return m_service; }
    TrainState               state(int train, double time) const;
    const TrainRun&          run(int train) const;     // its fastest
    size_t                   stops(int train) const { return track(train).stops.size(); }   // on its track
    double                   cycle(int train) const { return track(train).cycle; }   // s until it is back where it was
    double                   period() const { return m_period; }     // between a crossing's trains round the cylinder

    static Local to_local(const TrainState& s, double x, double y, double alt);
    static void  to_map(const TrainState& s, const Local& p, double& x, double& y, double& alt);

    // Landings with gates (the elevators' and trams'): how many a train has, and the train as it would
    // stand at one, its doors open only if it does stand there. A gate is modelled beside a car, on
    // its left, and stands on the sides whose doors open there.
    size_t     gates(int train) const { return m_bodies[kind(train)].shape.gate < 0 ? 0 : stops(train); }
    TrainState at_gate(int train, size_t gate, double time) const;
    bool       has_gate(int train, size_t gate, int side) const { return track(train).stops[gate].sides >> side & 1; }

    // What the train's boxes and shut doors have within `reach` of a body with its feet at
    // (x, y, alt), relative to it, in local metres. For someone `aboard` a car's own doors shut; for
    // anyone else a landing's gate does, if there is one, or one could be shut in between the two.
    void gather(int train, const TrainState& s, bool aboard, double x, double y, double alt, float reach,
                std::vector<physics::Tri>& out) const;
    // Likewise the gates of every landing near.
    void gather_gates(double time, bool aboard, double x, double y, double alt, float reach,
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

    // -- Elevators and trams: called, not timetabled --------------------------------------------
    bool on_call(int train) const { return track(train).on_call; }
    // A trip to `stop` asked for at `now`. Empty if it stands open there, or is on its way there;
    // if it is on its way elsewhere, or about to go, it comes as soon as it is free.
    std::optional<Call> call(int train, int stop, double now) const;
    // Takes a trip, called here or by another player. False, and nothing changes, if it doesn't
    // follow on from the last: from where that one went, no sooner than it is free.
    bool apply(const Call& c);
    const Call& last_call(int train) const { return m_trips[static_cast<size_t>(train)].back(); }
    // Takes a trip as where the car's story starts, whatever it had before: on joining a session.
    bool set_base(const Call& c);
    // Back to every one standing at its first stop, as at the start: on joining a session.
    void reset_calls();

    // The buttons: one at each landing, which calls the car there, and those inside, which send it
    // to the other end.
    struct Button
    {
        int    train  = -1;
        int    stop   = -1;     // the landing's; -1 inside
        double x = 0, y = 0, alt = 0;
    };
    void buttons(double time, std::vector<Button>& out) const;
    // What pressing it at `now` would do: the trip, or nothing (it is there already, or on its way;
    // one inside does nothing while it goes).
    std::optional<Call> press(const Button& b, double now) const;
    // The one of `list` that eyes at map (x, y, alt) looking along `dir` (unit: spinward, along the
    // axis, up) are on: the nearest within `reach` metres and a little cone round the gaze. −1 for none.
    static int aimed(const std::vector<Button>& list, double radius, double x, double y, double alt,
                     const double dir[3], double reach);

    // Simulated seconds; in a session, every client's is the server's.
    double clock   = 0;
    bool   enabled = true;

private:
    struct Stop
    {
        double  at    = 0;      // along the track
        uint8_t sides = 0;      // whose doors open there: bit 0 the left, 1 the right
    };
    struct Leg
    {
        double way  = 1;    // which way it goes
        double t0   = 0;    // when in the cycle it stops at `from`; it leaves `dwell` later
        int    from = 0, to = 0;
        TrainRun run;
    };
    struct Track
    {
        size_t           body    = 0;
        Service          service = Service::Loop;
        bool             axial = false, vertical = false, rigid = false;
        double           across = 0, z = 0;   // its own middle: y, or x if axial. Rigid: in the scaffold's frame
        double           y = 0, anchor = 0;   // of an elevator; of anything rigid
        double           scale = 1;           // map metres per metre along it
        double           dwell = 0;
        std::vector<Stop> stops;
        double           door_time = 0;
        bool             on_call = false;      // an elevator's or a tram's: no timetable
        double           hold = 0;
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
        std::vector<Local>                inside;  // its buttons, train-local
        std::vector<Local>                landing; // its gate's, beside a car on its left
    };

    const Track& track(int train) const
    {
        return m_tracks[static_cast<size_t>(m_trains[static_cast<size_t>(train)].track)];
    }
    void       add_body(world::TrainShape shape);
    // Runs `trains` over t's stops, round or back and forth. `run` makes a leg's of its length, and
    // the first train stops at the first leg's start at time `at`.
    template <typename Run> void add_track(Track t, bool loop, double way, int trains, double at, Run&& run);
    TrainState place(const Track& t, double along) const;
    TrainState on_call_state(int train, const Track& tk, double time) const;
    // The doors open as far as `opening` and `closing`, s after they start and before they end,
    // allow: the least of the two.
    void open_doors(TrainState& s, const Stop& at, double opening, double closing, double door_time) const;

    TrainService       m_service;
    double             m_radius = 0, m_period = 0;
    std::vector<Body>  m_bodies;
    std::vector<Track> m_tracks;
    std::vector<Train> m_trains;
    std::vector<std::vector<Call>> m_trips;     // by train: an elevator's or a tram's latest few
};

} // namespace game
