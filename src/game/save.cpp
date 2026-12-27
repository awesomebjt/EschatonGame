#include "game/save.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <type_traits>

#include <entt/entity/registry.hpp>

#include "core/json.h"
#include "game/craft.h"
#include "game/hubs.h"
#include "game/trains.h"

namespace game {

namespace {

// -- Writing and reading are one list of fields (fields(), below), gone through by a Writer or a Reader ----------------------

struct Writer
{
    std::string out;
    int         depth = 0;
    bool        first = true;

    void line(const char* key)
    {
        out += first ? "\n" : ",\n";
        first = false;
        out.append(static_cast<size_t>(2 * depth), ' ');
        if (key) out += '"', out += key, out += "\": ";
    }
    void value(bool v) { out += v ? "true" : "false"; }
    void value(const std::string& s)
    {
        out += '"';
        for (const char c : s) {
            if (c == '"' || c == '\\') out += '\\', out += c;
            else if (static_cast<unsigned char>(c) < 0x20) {
                char b[8];
                std::snprintf(b, sizeof b, "\\u%04x", static_cast<unsigned>(c));
                out += b;
            } else out += c;
        }
        out += '"';
    }
    template <class T> requires std::is_arithmetic_v<T>
    void value(T v)
    {
        // The shortest that reads back as the same number, whatever the locale's decimal point is.
        if constexpr (std::is_floating_point_v<T>)
            if (!std::isfinite(v)) v = 0;
        char       b[40];
        const auto r = std::to_chars(b, b + sizeof b, v);
        out.append(b, r.ptr);
    }
    template <class T> void operator()(const char* key, const T& v) { line(key), value(v); }
    template <class T, size_t N> void operator()(const char* key, const T (&v)[N])
    {
        line(key);
        out += '[';
        for (size_t k = 0; k < N; ++k) {
            if (k) out += ", ";
            value(v[k]);
        }
        out += ']';
    }
    void open(char c) { out += c, ++depth, first = true; }
    void close(char c)
    {
        --depth;
        if (!first) out += '\n', out.append(static_cast<size_t>(2 * depth), ' ');
        out += c, first = false;
    }
    template <class F> void part(const char* key, F&& f) { line(key), open('{'), f(*this), close('}'); }
};

// What a file hasn't got keeps the value it had, so that a save from before a field was added still loads.
struct Reader
{
    const json::Value& from;

    static void value(const json::Value& j, bool& v) { v = j.as_bool(v); }
    static void value(const json::Value& j, std::string& v) { if (j.type == json::Value::Type::String) v = j.string; }
    template <class T> requires std::is_arithmetic_v<T>
    static void value(const json::Value& j, T& v)
    {
        if (!j.is_number() || !std::isfinite(j.number)) return;
        if constexpr (std::is_floating_point_v<T>) v = static_cast<T>(j.number);
        else v = static_cast<T>(std::llround(std::clamp(j.number, -2147483648.0 * 4096, 2147483648.0 * 4096)));
    }
    template <class T> void operator()(const char* key, T& v) { value(from[key], v); }
    template <class T, size_t N> void operator()(const char* key, T (&v)[N])
    {
        for (size_t k = 0; k < N; ++k) value(from[key][k], v[k]);
    }
    template <class F> void part(const char* key, F&& f)
    {
        Reader r{from[key]};
        f(r);
    }
};

template <class Io, class B> void body_fields(Io& io, B& b)
{
    io.part("at", [&](auto& q) { q("r", b.at.r), q("theta", b.at.theta), q("z", b.at.z); });
    io.part("velocity", [&](auto& q) { q("x", b.v.x), q("y", b.v.y), q("z", b.v.z); });
    io.part("feet", [&](auto& q) { q("grounded", b.feet.grounded), q("normal", b.feet.ground_normal); });
    io.part("train", [&](auto& q) { q("train", b.train.train), q("s", b.train.s), q("t", b.train.t), q("z", b.train.z); });
    io.part("hub", [&](auto& q) { q("hub", b.hub.hub), q("x", b.hub.x), q("y", b.hub.y), q("alt", b.hub.alt); });
    io.part("craft", [&](auto& q) { q("craft", b.craft.craft), q("x", b.craft.x), q("y", b.craft.y), q("z", b.craft.z); });
    io.part("floating", [&](auto& q) { q("on", b.floating.on), q("forward", b.floating.f), q("up", b.floating.u); });
    io.part("seated", [&](auto& q) {
        q("seat", b.seated.seat), q("eye", b.seated.eye), q("held", b.seated.held), q("strapped", b.seated.strapped);
        q("ground", b.seated.ground), q("back", b.seated.back);
    });
    io.part("suit", [&](auto& q) {
        q("on", b.suit.on), q("heading", b.suit.heading), q("stick", b.suit.stick), q("bank", b.suit.bank), q("alpha", b.suit.alpha);
        q("canopy", b.suit.canopy);
    });
    io.part("injury", [&](auto& q) {
        q("level", b.injury.level), q("speed", b.injury.speed), q("count", b.injury.count), q("since", b.injury.since);
        q("health", b.injury.health), q("down", b.injury.down);
    });
    // Whoever is climbing out of the water starts to again.
    io.part("swimming", [&](auto& q) { q("wet", b.swimming.wet), q("on", b.swimming.on), q("breath", b.swimming.breath); });
}

template <class Io, class S> void fields(Io& io, S& s)
{
    io("name", s.name), io("where", s.where), io("saved_at", s.saved_at);
    io("cylinder", s.cylinder), io("seed", s.seed);
    io("home", s.home), io("job", s.job), io("flat", s.flat), io("diner", s.diner);
    io("clock", s.clock), io("day", s.story.day);
    io("first_name", s.story.first_name), io("task", s.task);
    io("opening", s.opening), io("boarding", s.boarding), io("he_left", s.he_left);
    io.part("flight", [&](auto& q) {
        q("craft", s.flight.craft), q("seat", s.flight.seat), q("his_seat", s.flight.his_seat), q("out", s.flight.out), q("seated", s.flight.seated), q("walks", s.flight.walks);
    });
    io.part("body", [&](auto& q) { body_fields(q, s.body); });
    io("yaw", s.yaw), io("pitch", s.pitch), io("noclip", s.noclip), io("camera", s.cam);
    io("marked", s.marked), io("mark", s.mark), io("north", s.north), io("across", s.across);
}

template <class Io, class C> void claim_fields(Io& io, C& c)
{
    io("id", c.id), io("text", c.text), io("who", c.who), io("stranger", c.stranger), io("tag", c.tag), io("clock", c.clock);
}

constexpr const char* k_kinds[] = {"said", "seen", "thought"};      // by Claim::Kind

} // namespace

std::string SaveGame::write() const
{
    Writer w;
    w.open('{');
    w("eschaton_save", k_version);
    fields(w, *this);
    w.line("marks"), w.open('[');
    for (const std::string& m : story.marks) w.line(nullptr), w.value(m);
    w.close(']');
    w.line("claims"), w.open('[');
    for (const Claim& c : story.claims)
        w.part(nullptr, [&](Writer& q) { q("kind", std::string(k_kinds[static_cast<size_t>(c.kind)])), claim_fields(q, c); });
    w.close(']');
    w.close('}');
    return w.out + "\n";
}

std::optional<SaveGame> SaveGame::read(std::string_view text, std::string& error)
{
    const auto doc = json::parse(text);
    if (!doc || !doc->is_object() || !(*doc)["eschaton_save"].is_number()) {
        error = "not a saved game, or a damaged one";
        return std::nullopt;
    }
    if ((*doc)["eschaton_save"].as_int() > k_version) {
        error = "from a newer version of the game";
        return std::nullopt;
    }
    SaveGame s;
    Reader   r{*doc};
    fields(r, s);
    for (const json::Value& m : (*doc)["marks"].items) s.story.marks.insert(m.as_string());
    for (const json::Value& j : (*doc)["claims"].items) {
        Claim c;
        for (size_t k = 0; k < std::size(k_kinds); ++k)
            if (j["kind"].as_string() == k_kinds[k]) c.kind = static_cast<Claim::Kind>(k);
        Reader q{j};
        claim_fields(q, c);
        s.story.claims.push_back(std::move(c));
    }
    if (s.body.at.r <= 0) {
        error = "it doesn't say where the player is";
        return std::nullopt;
    }
    return s;
}

// -- The player -----------------------------------------------------------------

void save_body(const entt::registry& reg, entt::entity e, SaveGame& to)
{
    SaveGame::Body& b = to.body;
    b.at       = reg.get<ecs::CylindricalPosition>(e);
    b.v        = reg.get<ecs::Velocity>(e);
    b.feet     = reg.get<ecs::CharacterState>(e);
    b.train    = reg.get<ecs::Passenger>(e);
    b.hub      = reg.get<ecs::InHub>(e);
    b.craft    = reg.get<ecs::InCraft>(e);
    b.floating = reg.get<ecs::Floating>(e);
    b.seated   = reg.get<ecs::Seated>(e);
    b.suit     = reg.get<ecs::Wingsuit>(e);
    b.injury   = reg.get<ecs::Injury>(e);
    b.swimming = reg.get<ecs::Swimming>(e);
}

bool restore_body(entt::registry& reg, entt::entity e, const SaveGame& from, const TrainSystem& trains, const HubSystem& hubs, const CraftSystem& craft)
{
    const SaveGame::Body& b     = from.body;
    const auto            there = [](int k, size_t count) { return k < static_cast<int>(count); };
    if (!there(b.train.train, trains.count()) || !there(b.hub.hub, hubs.count()) || !there(b.craft.craft, craft.count())) return false;
    // A seat on the ground is only a place; the others are looked up.
    if (b.seated.seat >= 0 && !b.seated.ground) {
        if (b.train.train >= 0 ? !there(b.seated.seat, trains.seats(b.train.train).size())
                               : b.craft.craft < 0 || !there(b.seated.seat, craft.shape(b.craft.craft).seats.size()))
            return false;
    }
    reg.get<ecs::PlayerControl>(e)       = {};
    reg.get<ecs::CylindricalPosition>(e) = b.at;
    reg.get<ecs::Velocity>(e)            = b.v;
    reg.get<ecs::CharacterState>(e)      = b.feet;
    reg.get<ecs::Passenger>(e)           = b.train;
    reg.get<ecs::InHub>(e)               = b.hub;
    reg.get<ecs::InCraft>(e)             = b.craft;
    reg.get<ecs::Floating>(e)            = b.floating;
    reg.get<ecs::Seated>(e)              = b.seated;
    reg.get<ecs::Wingsuit>(e)            = b.suit;
    reg.get<ecs::Injury>(e)              = b.injury;
    reg.get<ecs::Swimming>(e)            = b.swimming;
    return true;
}

// -- The files ---------------------------------------------------------------------

void Saves::open(std::string dir)
{
    m_dir = std::move(dir);
    refresh();
}

void Saves::refresh()
{
    m_list.clear();
    std::error_code e;
    for (std::filesystem::directory_iterator it(m_dir, e), end; !e && it != end; it.increment(e)) {
        if (it->path().extension() != ".json") continue;
        std::ifstream     in(it->path(), std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        std::string error;
        auto        game = SaveGame::read(text.str(), error);
        if (!game) {
            std::fprintf(stderr, "saves: %s: %s\n", it->path().string().c_str(), error.c_str());
            continue;
        }
        m_list.push_back({it->path().string(), std::move(*game)});
    }
    std::sort(m_list.begin(), m_list.end(), [](const Entry& a, const Entry& b) {
        return a.game.saved_at != b.game.saved_at ? a.game.saved_at > b.game.saved_at : a.path > b.path;
    });
}

const Saves::Entry* Saves::find(std::string_view name) const
{
    for (const Entry& q : m_list)
        if (q.game.name == name) return &q;
    return nullptr;
}

std::string Saves::free_name(const std::string& wanted) const
{
    std::string name = wanted;
    for (int k = 2; find(name); ++k) name = wanted + " (" + std::to_string(k) + ")";
    return name;
}

bool Saves::add(const SaveGame& game, std::string& error)
{
    std::error_code e;
    std::filesystem::create_directories(m_dir, e);
    // The file's name is the moment, so that nothing the player types has to be fit for one, and no save lands on another.
    char              stamp[32] = "save";
    const std::time_t t         = static_cast<std::time_t>(game.saved_at);
    if (const std::tm* u = std::gmtime(&t)) std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", u);
    std::filesystem::path path;
    for (int k = 1; path.empty() || std::filesystem::exists(path, e); ++k) {
        char number[8];
        std::snprintf(number, sizeof number, "-%03d", k);
        path = std::filesystem::path(m_dir) / (std::string(stamp) + number + ".json");
    }
    // Beside it, then in its place: a crash can't leave half a save.
    const std::filesystem::path part = path.string() + ".part";
    {
        std::ofstream out(part, std::ios::binary);
        out << game.write();
        out.close();
        if (!out) {
            error = "can't write " + part.string();
            std::filesystem::remove(part, e);
            return false;
        }
    }
    std::filesystem::rename(part, path, e);
    if (e) {
        error = "can't write " + path.string();
        return false;
    }
    refresh();
    return true;
}

bool Saves::remove(size_t which)
{
    if (which >= m_list.size()) return false;
    std::error_code e;
    const bool gone = std::filesystem::remove(m_list[which].path, e);
    refresh();
    return gone;
}

} // namespace game
