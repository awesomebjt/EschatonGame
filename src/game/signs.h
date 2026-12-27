#pragma once

#include <array>
#include <string>
#include <unordered_map>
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
    std::string small{};    // after it, a gap on and k_small its size, on the same line (squeezed with it)
};
constexpr float k_small = 0.58f;

struct SignBar
{
    float     x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    SignColor rgb{0, 0, 0};
};

// A printed card on a split leaf: its upper half falls over a hinge across the middle, and shows another. `turn` is how
// far the leaf has fallen from the old card to the new; 1, at rest.
struct SignCard
{
    float           x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float           cap = 0.1f, turn = 1;
    SignText::Align align = SignText::Middle;
    std::string     text, old;
    SignColor       ink{1, 1, 1}, ground{0, 0, 0}, old_ink{1, 1, 1}, old_ground{0, 0, 0};
};

// A number wheel behind its window, `at` the figure before it, in between while it rolls.
struct SignWheel
{
    float     x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float     cap = 0.1f, at = 0;
    int       figures = 10;             // round the wheel
    bool      blank = false;            // nothing in the place of its 0
    SignColor ink{1, 1, 1};
};

// A sign's face as it reads now, in render space (the camera at the origin; shaders/cylinder.sh).
struct SignFace
{
    float                 at[3]{}, right[3]{}, up[3]{};
    float                 fade = 1;     // near the distance it is drawn to
    bool                  painted = false;  // a street sign's blade; the others are boards, with a lamp in the hood over them
    bool                  outdoors = false; // a board that daylight falls on too
    float                 height = 0;       // a board's
    std::vector<SignBar>  bars;
    std::vector<SignCard> cards;
    std::vector<SignWheel> wheels;
    std::vector<SignText> texts;            // enamelled on
};

// What calls at one place, as a board tells it.
struct SignLine
{
    std::string line;                   // who: "LATERAL", "LOCAL", "EXPRESS", "AIRCRAFT", or a pad's number
    std::string to;                     // where it goes on to
    std::string from;                   // where to get on: "UPPER LEVEL", ...
    SignColor   rgb{1, 1, 1};           // the line's colour, or its strip's
    bool        called = true;          // false: nothing ever comes
    std::string instead;                // of a status and a time, for one that isn't called
    bool        here   = false;
    bool        shut   = false;         // here, but its door is shut
    double      left   = 0;             // s until what is here leaves, or the next arrives
    double      next   = 0;             // s until the one after it arrives
};

// The boards that say what comes and goes where, and when (docs/decisions/0036-signs-and-countdowns.md): in the
// north hub the departures boards, and over every doorway and gate its pad's number, on the floor too; on every
// platform of the maglev; on the end stations' concourses; and over the gallery's berths. What a board says is
// worked out from the timetables, which are functions of the clock, whenever it is looked at: nothing is kept.
// They are clockwork (docs/decisions/0044-tubes-and-flaps.md): cards that fall and wheels that roll, whose motion is a
// function of the clock too, from what the board said k_settle ago.
//
// The strips have their names from the manifest (Xanadu, Shakari, Trantor), a strip's stations 1 to 6 from the south, and the hangar's bays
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
        Ferry,          // over its doorway from the hub's lounge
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

    // The kinds of way, the broadest first; each has a word, and a colour of its own on the signs.
    enum class Way : uint8_t { Avenue, Street, Boulevard, Road };

    // A street sign (docs/decisions/0037-street-names.md): a post at a corner with two blades painted with the names
    // of the ways that meet there.
    struct Corner
    {
        double x = 0, y = 0;
        float  z = 0;
        float  stand_x = 0, stand_y = 0;    // from the post to where one stands on the pavement and reads both
        Way    way[2]  = {Way::Avenue, Way::Street};    // the upper blade's, and the lower's
        int    name[2] = {0, 0};            // of names()
    };

    // `landmarks` say where the roundabouts are, a statue or hall in the middle of each. `interior` may be null; the trains, craft and hubs must have been created, and outlive this.
    void create(const world::Manifest& m, const std::vector<std::vector<world::BridgeInstance>>& platforms,
                const std::vector<std::vector<world::BridgeInstance>>& street_signs,
                const std::vector<std::vector<uint16_t>>& sign_names,
                const std::vector<std::vector<world::BridgeInstance>>& landmarks,
                const world::HubInterior* interior, const TrainSystem& trains, const CraftSystem& craft,
                const HubSystem& hubs);

    const std::vector<Sign>& signs() const { return m_signs; }
    const std::vector<Corner>& corners() const { return m_corners; }     // from south to north

    // What sign s says at time t, a line for each place it is about.
    std::vector<SignLine> lines(const Sign& s, double t) const;
    // Its face at time t, before it is placed.
    void compose(const Sign& s, double t, SignFace& out) const;
    static constexpr double k_settle = 2.4;                 // s from a change until everything on a board is still
    // What is heard of the boards: those within `reach` of the camera on which a line changed between the times t0 and t1,
    // a frame apart, so that its cards rattle round (`lines` of them), or a wheel went to its next figure (`lines` 0).
    struct Turn { size_t sign; int lines; float at[3]; };
    void turned(double cam_x, double cam_y, double cam_alt, double t0, double t1, double reach, std::vector<Turn>& out) const;
    // Where a sign's middle is in render space at time t, and if asked for, the way it faces and its up.
    void stand(const Sign& s, double cam_x, double cam_y, double cam_alt, double t, double at[3], double n[3] = nullptr, double u[3] = nullptr) const;
    // Every sign that can be read from the camera, as it reads at time t.
    void gather(double cam_x, double cam_y, double cam_alt, double t, std::vector<SignFace>& out) const;

    // The corner that a cross street means: "Asimov & 45th", "Hadfield Road & Armstrong Boulevard", "asimov_45"; any
    // case, accents or none, and as much of a name as tells it from the rest. Where an avenue and a street have no
    // corner (the river, a park or a station is there), the nearest on the avenue that has one; `note` says so, or
    // what is wrong if there is none.
    const Corner* find_corner(const std::string& text, std::string& note) const;
    // Where a place is: in the strips the crossing of the nearest avenue and street, elsewhere the nearest corner
    // with a sign, or "" if that is far off.
    std::string address(double x, double y) const;
    std::string crossing(const Corner& c) const;            // "Asimov Avenue & 45th Street"
    const std::string& name(int k) const { return m_names[static_cast<size_t>(k)]; }
    static const char* word(Way way);                       // "Avenue"
    static std::string plain(const std::string& utf8);      // without its accents, for the console
    const std::vector<world::StreetGrid>& grids() const { return m_grids; }

    // For the tablet's map: a street's name to be written on the street, beside a corner it has a sign at. `heading` is
    // the street's, from +x toward +y. By y, as the corners are.
    struct MapName
    {
        double x = 0, y = 0;
        float  heading = 0;
        Way    way  = Way::Road;
        int    name = 0;
    };
    const std::vector<MapName>& map_names() const { return m_map_names; }
    // The strip there, "XANADU", or "" in the old city; and the stations.
    std::string strip_at(double x, double y) const;
    struct Stop
    {
        double      x = 0, y = 0;
        std::string name;               // "XANADU 1"
        SignColor   rgb;                // its strip's
        bool        pad = false;        // craft land there
    };
    std::vector<Stop> stops() const;

    std::string station_name(int station) const;            // "XANADU 1"
    static std::string ordinal(int n);                      // "1st"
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
    SignLine ferry_line(double t) const;
    SignColor strip_color(int zone) const;
    int      zone_at(double x) const;
    bool     worth(const Sign& s, double cam_x, double cam_y, double cam_alt, double reach) const;
    int      station_at(double x, double y, double within) const;
    // A row as it is, as it was before its last change, and how long ago that was (k_settle or more: it is still).
    struct Row
    {
        SignLine now, old;
        double   since = k_settle;
    };
    std::vector<Row> rows(const Sign& s, double t) const;
    void     table(const Sign& s, const std::vector<Row>& rows, const std::string& title, const std::string& corner,
                   const char* const heads[5], const float cols[5], int room, SignFace& out) const;
    // `far`: the distance it is written to.
    bool     place(const Sign& s, double far, double cam_x, double cam_y, double cam_alt, double t, SignFace& out) const;
    void     create_corners(const world::Manifest& m, const std::vector<std::vector<world::BridgeInstance>>& street_signs,
                            const std::vector<std::vector<uint16_t>>& sign_names,
                            const std::vector<std::vector<world::BridgeInstance>>& landmarks);
    int      intern(const std::string& name);
    std::string strip_name(int zone) const;                 // "XANADU"
    void     gather_corners(double cam_x, double cam_y, double cam_alt, std::vector<SignFace>& out) const;

    std::vector<Sign>    m_signs;
    std::vector<Corner>  m_corners;     // by y, so that those near the camera are a run of them
    std::vector<world::StreetGrid> m_grids;
    struct Blade
    {
        double x = 0, y = 0;
        float  z = 0, heading = 0;          // the way it lies, from +x toward +y
        Way    way  = Way::Road;
        int    name = 0;
    };
    std::vector<Blade>         m_blades;                    // by y too
    std::vector<MapName>       m_map_names;                 // likewise
    std::array<std::vector<world::Screen>, 4> m_faces;      // a blade's, by its way
    std::vector<std::string>   m_names, m_folded;           // the second for find_corner: "O'Neill", "oneill"
    std::unordered_map<std::string, int> m_name_of;
    std::vector<Station> m_stations;
    std::array<world::HubFrame, 2> m_frames{};      // of the hub's end, and of the gallery's
    const TrainSystem*   m_trains = nullptr;
    const CraftSystem*   m_craft  = nullptr;
    const HubSystem*     m_hubs   = nullptr;
    double               m_radius = 0;
    std::string          m_twin;                    // where the ferry goes
    int                  m_drum   = 0;              // HubSystem's index of the hub with the craft
};

} // namespace game
