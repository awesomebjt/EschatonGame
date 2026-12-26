#pragma once

#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "physics/collision_world.h"

namespace physics { struct CharacterBody; struct MovingRange; }
namespace world { struct Manifest; }

namespace game {

// Something standing still (people.bin, tools/street_life.py): someone on a pavement, a platform or a
// bench, or a car parked at the curb. Map metres; kind is a world::Figure.
struct StillFigure
{
    double  x = 0, y = 0, alt = 0;
    float   yaw = 0;            // 0 facing +y, a quarter turn facing +x
    uint8_t kind = 0, seed = 0;
    bool    indoors = false;    // in a lit room
};

struct MovingCar
{
    double  x = 0, y = 0, alt = 0;
    float   yaw = 0, pitch = 0, speed = 0;
    uint8_t kind = 0, seed = 0;
};

// Someone walking along a pavement: `phase` is how far through a stride they are, radians.
struct Walker
{
    double  x = 0, y = 0, alt = 0;
    float   yaw = 0, phase = 0;
    uint8_t seed = 0;
};

struct Pigeon
{
    double  x = 0, y = 0, alt = 0;
    float   yaw = 0, pitch = 0, bank = 0;   // bank: rolled to its right, radians
    float   flap = 0;                       // its wings raised, radians
    uint8_t seed = 0;
};

struct CarSize { float length = 4.4f, width = 1.8f, height = 1.4f; };

// The life of the streets, all of it a pure function of the clock (the trains'), so everyone in a session
// sees the same and nothing is sent:
//   - people and parked cars, which stand still;
//   - the moving cars, each going round its closed lane (out along a road on the right and back on the
//     left, round the roundabouts) at one speed for ever, so none ever catches another;
//   - the walkers, each going round the pavement of a block, or up and down one side of it, for ever, at a pace
//     of their own;
//   - the pigeons, flocks wheeling round a centre that wanders about their home, under 200 m.
// A moving car that reaches the player throws them aside, as a train does; people standing and all cars are solid.
// The walkers aren't: they keep to the clock, and couldn't step round anyone.
class StreetLife
{
public:
    // people.bin, traffic.bin and the manifest's pigeons block, from the world directory. Each is
    // optional: what is missing is just not there.
    void load(const std::string& world_dir, const world::Manifest& m);
    void set_sizes(const CarSize& car, const CarSize& van) { m_size[0] = car; m_size[1] = van; }

    bool   empty() const { return m_still.empty() && m_lanes.empty() && m_flocks.empty(); }
    size_t still_count() const { return m_count; }
    size_t car_count() const { return m_cars.size(); }
    size_t pigeon_count() const;
    // From a chunk's middle to its corners, and what stands on them.
    float  chunk_radius() const { return static_cast<float>(0.5 * std::hypot(m_chunk_x, m_chunk_y)) + 30.0f; }
    size_t walker_count() const { return m_walkers; }

    // Whether a parked car has someone in it (in its first seat).
    bool parked_rider(uint8_t seed) const { return seed < m_parked_riders * 256.0f; }

    // Those indoors only within `indoors`: no further off is there a room to see them in.
    // `seen`, given a chunk's middle, may pass it over (out of view).
    void still_near(double x, double y, double reach, std::vector<StillFigure>& out, double indoors = 260.0,
                    const std::function<bool(double, double)>& seen = {}) const;
    void cars_near(double x, double y, double reach, double t, std::vector<MovingCar>& out) const;
    void walkers_near(double x, double y, double reach, double t, std::vector<Walker>& out) const;
    void pigeons_near(double x, double y, double reach, double t, std::vector<Pigeon>& out) const;

    // The people standing and the parked and moving cars within `reach` of a body with its feet at (x, y, alt), as triangles
    // relative to it (physics::step_character's `moving`).
    // `ranges`: how fast each goes (physics::MovingRange).
    void gather(double x, double y, double alt, float reach, double t, std::vector<physics::Tri>& out,
                std::vector<physics::MovingRange>* ranges = nullptr) const;
    // A moving car that has run into a body throws it aside: how hard it hit it, m/s, or 0.
    float meet(double t, physics::CharacterBody& body, float radius) const;

    const CarSize& size(uint8_t kind) const { return m_size[kind == 5 ? 1 : 0]; }

private:
    struct Lane
    {
        uint32_t first = 0, points = 0;     // in m_points (x, y, z) and m_along
        uint32_t car_first = 0, cars = 0;   // in m_cars
        float    speed = 0;
        double   length = 0;
        float    x0 = 0, x1 = 0, y0 = 0, y1 = 0;   // bounds, x unwrapped as the points are
    };
    // A walkers' way: closed, x unwrapped, flat on the pavement.
    struct Walk
    {
        uint32_t first = 0, points = 0, people = 0;     // in m_walk_points
        float    length = 0;
        float    x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    };
    struct WalkPoint { float x, y, along; };
    // A stretch of a lane, up to k_stretch long, kept in the chunk its middle is in: a query looks only at the
    // cars on those near it.
    struct Stretch
    {
        uint32_t lane = 0;
        float    s0 = 0, s1 = 0;                    // along the lane
        float    x = 0, y = 0, hx = 0, hy = 0;      // its box: the middle (x wrapped) and half its sides
    };
    struct Car { float s0 = 0; uint8_t kind = 0, seed = 0; };
    struct Flock
    {
        double x = 0, y = 0;
        float  wander = 0, loop = 0, alt0 = 0, alt1 = 0;
        int    birds = 0;
        uint32_t seed = 0;
    };

    // Where along a lane s is: the point and the way ahead.
    void on_lane(const Lane& l, double s, double p[3]) const;
    void      index_lanes();
    MovingCar car_at(const Lane& l, const Car& c, double t) const;
    Pigeon    bird_at(const Flock& f, int bird, double t) const;
    void      bird_place(const Flock& f, int bird, double t, double p[3]) const;

    // people.bin
    std::vector<uint8_t>  m_still;      // the records
    std::vector<uint32_t> m_offsets;    // per chunk
    size_t                m_count = 0;
    int                   m_cols = 0, m_rows = 0;
    double                m_chunk_x = 0, m_chunk_y = 0, m_map_w = 0;
    float                 m_parked_riders = 0;
    // traffic.bin
    std::vector<Lane>   m_lanes;
    std::vector<float>  m_points;
    std::vector<double> m_along;        // per point, from the lane's first
    std::vector<Car>    m_cars;         // by lane, and along it
    std::vector<Stretch>  m_stretches;          // by chunk
    std::vector<uint32_t> m_stretch_offsets;    // per chunk
    float                 m_stretch_reach = 0;  // the largest half side of any's box
    // walks.bin
    std::vector<Walk>      m_walks;
    std::vector<WalkPoint> m_walk_points;
    std::vector<uint32_t>  m_walk_offsets, m_walk_lists;     // per chunk, the ways that pass through it
    size_t                 m_walkers = 0;
    // the pigeons
    std::vector<Flock> m_flocks;
    CarSize            m_size[2];
};

} // namespace game
