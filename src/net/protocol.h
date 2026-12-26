#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Wire protocol shared by the headless server and the game client. ENet carries
// it over UDP: channel 0 is reliable and ordered (handshake, thrown things), channel 1 is
// unreliable and sequenced (player states and snapshots, where only the newest
// matters). Every message starts with a MsgType byte; numbers are little-endian.
namespace net {

inline constexpr uint16_t k_default_port     = 47210;
inline constexpr uint32_t k_magic            = 0x48435345;   // "ESCH" as little-endian bytes
inline constexpr uint16_t k_protocol_version = 9;
inline constexpr int      k_max_players      = 4;
inline constexpr size_t   k_max_thrown       = 128;          // things in the world at once
inline constexpr size_t   k_invite_bytes     = 16;           // 128 bits: not guessable

// How often clients report their state and the server broadcasts the ledger.
// Remote players are drawn k_interp_delay in the past, between two snapshots.
inline constexpr double k_send_hz      = 30.0;
inline constexpr double k_snapshot_hz  = 30.0;
inline constexpr double k_interp_delay = 0.1;

enum Channel : uint8_t
{
    k_channel_control = 0,   // reliable
    k_channel_state   = 1,   // unreliable, sequenced
    k_channel_count
};

// Each player is a colour; there are as many colours as seats, so the colour is
// also the ledger slot and the player's name.
enum class PlayerColor : uint8_t { Blue, Green, Red, Yellow };

const char* color_name(PlayerColor c);                 // "BLUE", ...
std::array<float, 3> color_rgb(PlayerColor c);        // linear-ish display colour

// What a player is doing besides moving. Only None is sent today; the field and
// its sequence number exist so later actions (interacting, using items, emotes)
// need no protocol change. States are sent continuously and may be dropped, so
// a one-shot action is recognised by action_seq changing, not by seeing the
// action once.
enum class Action : uint8_t
{
    None     = 0,
    Jump     = 1,
    Interact = 2,
    UseItem  = 3,
};

enum StateFlags : uint8_t
{
    k_flag_grounded = 1 << 0,
    k_flag_noclip   = 1 << 1,
    k_flag_floating = 1 << 2,    // beside the axis, turned any way: yaw, pitch and roll are the whole body's
    k_flag_suit     = 1 << 3,    // in the wingsuit: lying along their velocity, banked by roll
    k_flag_seated   = 1 << 4,
    k_flag_canopy   = 1 << 5,    // under the suit's parachute: upright, hanging from it
};

// One player's state as clients report it and the server relays it. Map space:
// x around the circumference (wraps), y along the axis, alt off the wall; the
// position is the feet (the bottom of the collision capsule).
//
// In or on a train, the position is their place in it instead (game::TrainSystem::Local: along it,
// to its left, up from its running surface), and the velocity is relative to it. Trains run by the
// server's clock, so whoever draws the player adds where that one is for them: at 139 m/s, a
// position 100 ms old would be half a carriage away.
//
// In a hub's drum, likewise, the position is their place in its own map (game::DrumPlace: round its
// floor, wrapping at its circumference, along map y less the apex's, up from its floor) and the
// velocity is relative to it: the drum turns by the same clock.
//
// Aboard a craft, the position is their place in its cabin (game::CraftPlace: to its right, forward, up
// from its feet), the velocity relative to it, and the yaw and pitch in its axes: it flies by the clock.
struct PlayerState
{
    double  x = 0, y = 0, alt = 0;
    float   yaw = 0, pitch = 0;        // radians; yaw 0 looks along +y
    float   roll = 0;                  // to the right, about the look
    float   vel[3] = {0, 0, 0};        // m/s along (spinward, axial, up)
    uint8_t flags = 0;                 // StateFlags
    Action  action = Action::None;
    uint8_t action_seq = 0;            // bumped every time a new action starts
    int16_t train = -1;                // the train they ride, or -1
    int8_t  hub   = -1;                // the hub whose drum they are in, or -1
    int8_t  craft = -1;                // the craft they are aboard, or -1
};

// One thrown thing (game/thrown.h). Every client flies it for itself, from the same state at the same moment of
// the clock they share, and the server, which holds no world, only rules on who touched it first: whoever throws,
// catches or knocks one says so (an event), and it is theirs if nobody else's word came between. Its owner is the
// last to touch it, and says now and then where it really is (a correction), for flights part ways at a bounce.
//
// The place and velocity are in the frame it is in, exactly as a PlayerState's.
struct ThrownState
{
    static constexpr uint8_t k_event   = 1 << 0;   // touched by its owner; else a correction
    static constexpr uint8_t k_held    = 1 << 1;   // in its owner's hand: the place means nothing
    static constexpr uint8_t k_resting = 1 << 2;   // lies still
    static constexpr uint8_t k_gone    = 1 << 3;   // no more; the rest means nothing

    uint32_t id    = 0;       // picked at random by whoever first throws it
    uint32_t rev   = 0;       // from the server, how many times it has been touched; to it, the last the sender knew of
    uint8_t  owner = 0;       // a PlayerColor; the server fills it in
    uint8_t  flags = 0;
    uint8_t  kind  = 0;       // game::ThrownKind
    float    age   = 0;       // s since it was thrown
    double   time  = 0;       // the shared clock's, that the rest is true of
    double   x = 0, y = 0, alt = 0;
    float    vel[3]  = {0, 0, 0};
    float    spin[3] = {0, 0, 0};
    float    turn[4] = {0, 0, 0, 1};
    int16_t  train = -1;
    int8_t   hub   = -1;
    int8_t   craft = -1;

    bool is(uint8_t flag) const { return (flags & flag) != 0; }
};

enum class MsgType : uint8_t
{
    Hello    = 1,   // client → server: magic, version, invite code
    Welcome  = 2,   // server → client: assigned colour
    State    = 3,   // client → server: sequence number, PlayerState
    Snapshot = 4,   // server → client: tick, server time, every player's state and its age
    // 5 was Call, the elevators' and trams' trips (protocol 4), gone with them
    Thrown   = 6,   // both ways, reliable: one ThrownState. An accepted event goes back to its sender too
};

// Sent as the ENet disconnect data when the server turns a client away.
enum class Reject : uint32_t
{
    None       = 0,
    BadInvite  = 1,
    Full       = 2,
    Version    = 3,
    Malformed  = 4,
    Timeout    = 5,   // no Hello in time
    ServerQuit = 6,
};
const char* reject_text(Reject r);

// Disconnect data a client sends when it leaves on purpose; a timeout carries 0.
inline constexpr uint32_t k_client_bye = 0xB1E;

using Invite = std::array<uint8_t, k_invite_bytes>;

Invite                make_invite();                      // from the OS entropy source
std::string           invite_hex(const Invite& code);     // 32 lowercase hex digits
std::optional<Invite> parse_invite(const char* text);     // ignores '-' and spaces; any case
bool                  invite_equal(const Invite& a, const Invite& b);   // constant time

// Parses "host", "host:port" (port defaults to k_default_port).
bool parse_endpoint(const char* text, std::string& host, uint16_t& port);
// A whole decimal port number, 1-65535. std::from_chars rather than strtol: newer
// glibc headers redirect strtol to __isoc23_strtol, which alone would raise the
// dedicated server's glibc requirement to 2.38.
bool parse_port(const char* text, uint16_t& port);

// Sanity limits on a reported state: finite numbers, inside generous map bounds.
bool state_plausible(const PlayerState& s);
bool thrown_plausible(const ThrownState& t);

// -- Encoding -----------------------------------------------------------------

struct Writer
{
    std::vector<uint8_t> bytes;
    void u8(uint8_t v) { bytes.push_back(v); }
    void u16(uint16_t v);
    void u32(uint32_t v);
    void f32(float v);
    void f64(double v);
    void raw(const uint8_t* p, size_t n) { bytes.insert(bytes.end(), p, p + n); }
    void state(const PlayerState& s);
    void thrown(const ThrownState& t);
};

// Reads fail softly: once short, every read returns zero and ok() stays false.
struct Reader
{
    const uint8_t* p;
    size_t         left;
    bool           good = true;

    Reader(const uint8_t* data, size_t size) : p(data), left(size) {}
    bool     ok() const { return good; }
    bool     done() const { return good && left == 0; }
    uint8_t  u8();
    uint16_t u16();
    uint32_t u32();
    float    f32();
    double   f64();
    void     raw(uint8_t* out, size_t n);
    PlayerState state();
    ThrownState thrown();
};

struct SnapshotEntry
{
    PlayerColor color;
    float       age = 0;   // seconds between the server receiving this state and sending the snapshot
    PlayerState state;
};

std::vector<uint8_t> encode_hello(const Invite& code);
std::vector<uint8_t> encode_welcome(PlayerColor color);
std::vector<uint8_t> encode_state(uint32_t seq, const PlayerState& s);
std::vector<uint8_t> encode_thrown(const ThrownState& t);
std::vector<uint8_t> encode_snapshot(uint32_t tick, double server_time, const SnapshotEntry* entries, size_t count);

} // namespace net
