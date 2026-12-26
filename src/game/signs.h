#pragma once

#include <array>
#include <string>
#include <vector>

#include "game/craft.h"
#include "game/hubs.h"
#include "game/trains.h"
#include "world/hub.h"
#include "world/hub_interior.h"
#include "world/world_loader.h"

namespace game {

using SignColor = std::array<float, 3>;

// A line of text on a sign: metres from the face's middle, right and up; the height of a capital; and the
// widest it may be, past which it is squeezed (0: any).
struct SignText
{
    enum Align : uint8_t { Left, Middle, Right };
    float       x = 0, y = 0, cap = 0.1f, fit = 0;
    Align       align = Left;
    SignColor   rgb{1, 1, 1};
    std::string text;
};

struct SignBar
{
    float     x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    SignColor rgb{0, 0, 0};
};

// A sign's face as it reads now, in render space (the camera at the origin; shaders/cylinder.sh).
struct SignFace
{
    float                 at[3]{}, right[3]{}, up[3]{};
    float                 fade = 1;     // near the distance it is drawn to
    std::vector<SignBar>  bars;
    std::vector<SignText> texts;
};

// What calls at one place, as a board tells it.
struct SignLine
{
    std::string line;                   // who: "LATERAL", "LOCAL", "EXPRESS", "AIRCRAFT", or a pad's number
    std::string to;                     // where it goes on to
    std::string from;                   // where to get on: "UPPER LEVEL", ...
    SignColor   rgb{1, 1, 1};           // the line's colour, or its strip's
    bool        called = true;          // false: nothing ever comes
    bool        here   = false;
    bool        shut   = false;         // here, but its door is shut
    double      left   = 0;             // s until what is here leaves, or the next arrives
    double      next   = 0;             // s until the one after it arrives
};

// The boards that say what comes and goes where, and when (docs/decisions/0036-signs-and-countdowns.md): in the
// north hub the departures boards, and over every doorway and gate its pad's number, on the floor too; on every
// platform of the maglev; on the end stations' concourses; and over the gallery's berths. What a board says is
// worked out from the timetables, which are functions of the clock, whenever it is looked at: nothing is kept.
//
// The strips are A, B and C round the cylinder, a strip's stations 1 to 6 from the south, and the hangar's bays
// pads 1 to 6 round the drum.
class SignSystem
{
public:
    enum class Kind : uint8_t
    {
        Departures,     // every pad of the hub
        Door,           // one pad, over its doorway or gate
        Number,         // a pad's number alone
        Floor,          // ... painted on the bay's deck
        Platform,       // a platform's own trains
        Station,        // everything that calls at a station
        Berth,          // one of the gallery's berths
    };
    enum class Where : uint8_t { Map, Drum, South };
    struct Sign
    {
        Kind   kind  = Kind::Departures;
        Where  where = Where::Map;
        // Its middle: on the habitat's map, on the drum's, or in the south end's own frame. n is the way it
        // faces and u its up, along the map's axes there (round, along, up), or that frame's.
        double x = 0, y = 0, z = 0;
        double n[3]{}, u[3]{0, 0, 1};
        float  width = 0, height = 0;
        int    index = 0;               // the bay, the berth, or the station (Manifest::stations)
        std::vector<size_t> halts;      // of the trains' halts, those it is about
    };

    // `interior` may be null; the trains, craft and hubs must have been created, and outlive this.
    void create(const world::Manifest& m, const std::vector<std::vector<world::BridgeInstance>>& platforms,
                const world::HubInterior* interior, const TrainSystem& trains, const CraftSystem& craft,
                const HubSystem& hubs);

    const std::vector<Sign>& signs() const { return m_signs; }

    // What sign s says at time t, a line for each place it is about.
    std::vector<SignLine> lines(const Sign& s, double t) const;
    // Every sign that can be read from the camera, as it reads at time t.
    void gather(double cam_x, double cam_y, double cam_alt, double t, std::vector<SignFace>& out) const;

    std::string station_name(int station) const;            // "A1"
    static std::string clock_text(double seconds);          // "1:05"; what is left, so rounded up

private:
    struct Station
    {
        double x = 0, y = 0;
        int    zone = 0, index = 0;
        bool   last = false;            // the strip's northmost
        int    pad = -1;                // CraftSystem's, on its concourse
    };

    SignLine pad_line(int bay, double t) const;
    SignLine train_line(const TrainSystem::Halt& h, double t) const;
    SignLine aircraft_line(int pad, double t) const;
    SignLine berth_line(int berth, double t) const;
    SignColor strip_color(int zone) const;
    int      zone_at(double x) const;
    int      station_at(double x, double y, double within) const;
    void     compose(const Sign& s, double t, SignFace& out) const;
    void     table(const Sign& s, const std::vector<SignLine>& rows, const std::string& title, const std::string& corner,
                   const char* const heads[5], const float cols[5], int room, SignFace& out) const;
    bool     place(const Sign& s, double cam_x, double cam_y, double cam_alt, double t, SignFace& out) const;

    std::vector<Sign>    m_signs;
    std::vector<Station> m_stations;
    std::array<world::HubFrame, 2> m_frames{};      // of the hub's end, and of the gallery's
    const TrainSystem*   m_trains = nullptr;
    const CraftSystem*   m_craft  = nullptr;
    const HubSystem*     m_hubs   = nullptr;
    double               m_radius = 0;
    int                  m_drum   = 0;              // HubSystem's index of the hub with the craft
};

} // namespace game
