#pragma once

#include <array>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "audio/mixer.h"

namespace game { class TrainSystem; class CraftSystem; class HubSystem; class SignSystem; class StreetLife; }
namespace physics { class CollisionWorld; }
namespace world { struct Manifest; struct HubPoint; }

namespace audio {

// What the soundscape is told about the game each frame.
struct Scene
{
    double clock = 0;                          // the trains' (and the drums' and craft's) clock
    double cam_x = 0, cam_y = 0, cam_alt = 0;  // the ears: the camera, in map space
    Vec3   forward{0, 0, 1}, up{0, 1, 0};      // the look and its up, in render space
    bool   active   = true;                    // false in the menu: the world falls quiet and nothing starts
    float  daylight = 1;                       // the light column's brightest channel: 1 by day, 0.25 at night

    // The player, walking rather than free-flying: their feet on the map; their velocity relative to what
    // they stand in, along its axes (x and y across its floor); whether they are on the ground; and the
    // hub's drum, craft or train they are in (−1: none).
    bool   walking = false;
    double feet_x = 0, feet_y = 0, feet_alt = 0;
    float  v[3]     = {0, 0, 0};
    bool   grounded = false;
    int    hub = -1, craft = -1, train = -1;
    float  airspeed = 0;                       // through the air, which turns with the habitat: the wind one hears
    bool   suit = false;                       // in the wingsuit
    float  wet = 0;                            // m of water over their feet
    bool   swimming = false;
    bool   under = false;                      // the ears are under water, walking or not
    bool   cellar = false;                     // ... or in the plant room under a skyscraper

    const game::TrainSystem*       trains    = nullptr;   // any may be null: not loaded
    const game::CraftSystem*       crafts    = nullptr;
    const game::HubSystem*         hubs      = nullptr;
    const physics::CollisionWorld* collision = nullptr;
    const game::SignSystem*        signs     = nullptr;
    const game::StreetLife*        life      = nullptr;
};

// A cathedral, for its bell: the middle of its nave on the map, how high its bell hangs, and which of the designs it is.
struct Belfry
{
    double x = 0, y = 0, alt = 0;
    int    design = 0;
};

// What the console sets (Audio.volume, Audio.music, Audio.mute).
struct Settings
{
    float master = 1.0f;
    float music  = 0.3f;
    bool  mute   = false;
};

// A sound the soundscape set off, for the checks: which kind, of which train, craft or bay, at what clock,
// and whether it was near enough to play.
enum class Cue : uint8_t { Step, Land, TrainDoor, Ramp, TrapDoor, Gate, Chime, Hurt, Knock, Splash, Stroke, Flaps, Tick, Bell, Lift };
struct CueEvent
{
    Cue    cue;
    int    which;
    double clock;
    bool   heard;
};

// The game's sounds (assets/audio/README.md says what each is): the player's footsteps by what they walk
// on; a bed for where they are (the skyscraper strips, among trees, the passenger terminal); a hum on every
// train and a whine on every craft while they move; a slide when train doors or a bay's gate move, hydraulics
// when a craft's ramp or a bay's trap door does; a clatter when a line on a travel board changes and a tick from the
// nearest one's number wheels; the cathedrals' bells; the talk of whoever is about; and the music. Doors, ramps and trap doors are pure functions
// of the clock, so the soundscape sets their sounds off when it sees them start to move, and every player in a
// session hears them at the same moment.
class Soundscape
{
public:
    // Loads assets/audio's clips into the mixer and starts the music; the beds start silent. False if the
    // mixer has no output or the clips can't be read.
    bool open(Mixer& mixer, const std::string& audio_dir);
    // The world: its radius, and where the skyscraper strips are.
    void set_world(const world::Manifest& m, std::vector<Belfry> belfries = {});
    // How often the bell of a cathedral has struck by a time on the clock: twelve at noon, six at dusk and at dawn, none
    // at midnight, each cathedral a little out of step with the rest and at its own pace.
    static int64_t strokes(size_t belfry, double clock);
    void close();

    void update(const Scene& s, double dt);
    // The player has been hurt (game::Hurt, 1 minor … 4 fatal): an impact and a voice, unplaced.
    void hurt(int level, double clock);
    // Something thrown (game::ThrownKind) has hit something at so many m/s, or been caught, at a map point.
    void knock(int kind, float speed, bool caught, double x, double y, double alt, double clock);

    // The lift to a cellar, or up from it: its doors, the ride, the doors.
    void lift(double clock);

    // Something has gone into the water at so many m/s, there: the player themselves (radius 0.45) or a thrown thing.
    void splash(float speed, float radius, double x, double y, double alt, double clock);

    Settings               settings;
    std::vector<CueEvent>* log = nullptr;   // when set, every cue is appended to it

    // For the console's Audio.status.
    struct Levels
    {
        float  city = 0, forest = 0, terminal = 0, wind = 0, river = 0, under = 0;
        float  room = 0, street = 0;     // people talking, round one indoors and out
        int    trains = 0, crafts = 0;   // humming, whining
        size_t voices = 0;
    };
    Levels levels() const;

private:
    enum Surface { k_concrete, k_grass, k_metal, k_water, k_surfaces };
    enum Bed { k_city, k_forest, k_terminal, k_cellar, k_beds };
    enum class Follow : uint8_t { Map, Trap, Gate, Ramp, Sign };

    struct TrainVoice
    {
        Voice hum = 0;
        float gain = 0;
        float open[2] = {0, 0};
        bool  moving[2] = {false, false};
    };
    struct CraftVoice
    {
        Voice fans = 0;
        float gain = 0;
        float door = 0, leaves = 0, gate = 0;
        bool  door_moving = false, leaves_moving = false, gate_moving = false;
    };
    // A one-shot that follows something as it plays: a fixed map point, or a bay or craft that moves.
    struct Tail
    {
        Voice  voice;
        Follow follow;
        int    which;
        double x, y, alt;
    };

    Vec3   at_map(const Scene& s, double x, double y, double alt) const;
    Vec3   at_hub(const Scene& s, const world::HubPoint& p) const;
    void   cue(Cue c, int which, double clock, bool heard);
    void   footsteps(const Scene& s, double dt);
    void   beds(const Scene& s, double dt);
    void   trains(const Scene& s, double dt, bool fresh);
    void   crafts(const Scene& s, double dt, bool fresh);
    void   tails(const Scene& s);
    void   wind(const Scene& s, double dt);
    void   water(const Scene& s, double dt);
    void   boards(const Scene& s, double before, bool flowing);
    void   bells(const Scene& s, bool flowing);
    void   voices(const Scene& s, double dt);
    float  uniform(float a, float b);

    Mixer* m_mixer = nullptr;
    double m_radius = 0;
    double m_eye[3] = {0, 0, 0};       // the camera, as update last had it
    double m_knock_at = -1;            // the clock at the last knock
    std::vector<std::array<double, 4>> m_strips;

    std::vector<int> m_steps[k_surfaces];
    std::vector<int> m_doors;
    int m_bed_clip[k_beds] = {-1, -1, -1, -1};
    int m_chime = -1, m_music = -1, m_fans = -1, m_hum = -1, m_ramp = -1, m_trap = -1, m_wind = -1, m_lift = -1;
    int m_hurt[4] = {-1, -1, -1, -1};
    Voice m_wind_voice = 0;
    float m_wind_gain = 0;
    std::vector<int> m_strokes, m_splashes, m_plops;
    int    m_river = -1, m_under = -1;
    Voice  m_river_voice = 0, m_under_voice = 0;
    float  m_river_gain = 0, m_under_gain = 0, m_river_near = 0;
    double m_river_wait = 0, m_stroke_left = 0, m_splash_at = -1;

    std::vector<int>     m_flaps;
    int                  m_tick = -1, m_bell = -1, m_room = -1, m_street = -1;
    std::vector<Belfry>  m_belfries;
    std::vector<int64_t> m_struck;       // how often each one's stroke has reached the ears
    Voice  m_room_voice = 0, m_street_voice = 0;
    float  m_room_gain = 0, m_street_gain = 0, m_room_near = 0, m_street_near = 0;
    double m_people_wait = 0;

    Voice m_bed[k_beds] = {};
    float m_bed_gain[k_beds] = {};
    Voice m_music_voice = 0;
    bool  m_world_on = true;

    double m_stride_left = 0, m_air = 0;
    bool   m_was_grounded = true;
    int    m_last_step = -1;
    double m_tree_wait = 0;
    int    m_trees = 0;
    double m_chime_in = 30;

    std::vector<TrainVoice> m_train;
    std::vector<CraftVoice> m_craft;
    std::vector<CraftVoice> m_berth;     // the gallery's doorways: their gates alone
    std::vector<Tail>       m_tails;

    double       m_clock = 0;
    bool         m_have_clock = false;
    std::mt19937 m_rng{20261222u};
};

} // namespace audio
