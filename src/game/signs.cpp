#include "game/signs.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <string_view>

#include "world/wrap.h"

namespace game {

namespace {

constexpr double k_pi = std::numbers::pi;

constexpr SignColor k_white{0.95f, 0.95f, 0.92f};
constexpr SignColor k_dark{0.07f, 0.06f, 0.04f};        // on a road's pale blade
constexpr SignColor k_loop{0.05f, 0.52f, 0.50f};
constexpr SignColor k_local{0.14f, 0.46f, 0.20f};
constexpr SignColor k_express{0.66f, 0.12f, 0.12f};
constexpr SignColor k_air{0.30f, 0.34f, 0.40f};

// How far off a sign is still written, in its heights: there a row is down to two or three pixels.
constexpr double k_far = 85.0;

// ... and a street sign, m: its letters are most of its height.
constexpr double k_far_corner = 70.0;

SignColor lit(SignColor c, float k) { return {std::min(1.0f, c[0] * k), std::min(1.0f, c[1] * k), std::min(1.0f, c[2] * k)}; }

std::string upper(std::string s)
{
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

const char* status(const SignLine& l) { return l.here ? l.shut ? "DOORS SHUT" : "DEPARTS" : "ARRIVES"; }

} // namespace

std::string SignSystem::clock_text(double seconds)
{
    const int s = std::max(0, static_cast<int>(std::ceil(seconds - 1e-6)));
    char buf[24];
    std::snprintf(buf, sizeof buf, "%d:%02d", s / 60, s % 60);
    return buf;
}

std::string SignSystem::ordinal(int n)
{
    const int  ten = n % 100, one = n % 10;
    const char* end = ten >= 11 && ten <= 13 ? "th" : one == 1 ? "st" : one == 2 ? "nd" : one == 3 ? "rd" : "th";
    return std::to_string(n) + end;
}

// -- Where they are -------------------------------------------------------------------

int SignSystem::station_at(double x, double y, double within) const
{
    for (size_t k = 0; k < m_stations.size(); ++k)
        if (std::hypot(world::wrap_dx(x - m_stations[k].x), y - m_stations[k].y) < within) return static_cast<int>(k);
    return -1;
}

int SignSystem::zone_at(double x) const
{
    int    zone = 0;
    double best = 1e18;
    for (const Station& s : m_stations)
        if (const double d = std::fabs(world::wrap_dx(x - s.x)); d < best) best = d, zone = s.zone;
    return zone;
}

std::string SignSystem::station_name(int station) const
{
    const Station& s = m_stations[static_cast<size_t>(station)];
    return strip_name(s.zone) + " " + std::to_string(s.index + 1);
}

std::string SignSystem::strip_name(int zone) const
{
    const size_t k = static_cast<size_t>(zone);
    if (k < m_grids.size() && !m_grids[k].name.empty()) return upper(m_grids[k].name);
    return "STRIP " + std::string(1, static_cast<char>('A' + zone));     // a world from before their names
}

// Where a street's middle is from its post: the roads are 30 and 8 m wide, the posts BACK behind the kerb
// (tools/street_signs.py). And how far from the corner the map has its name.
constexpr double k_broad_half = 15.0, k_road_half = 4.0, k_kerb = 0.55, k_map_along = 40.0;
constexpr double k_round_reach = 115.0;     // of a post from the middle of its roundabout: the largest's roadway is 100 m out

// -- The streets' names and signs ----------------------------------------------------------

const char* SignSystem::word(Way way)
{
    static const char* const k_words[] = {"Avenue", "Street", "Boulevard", "Road"};
    return k_words[static_cast<size_t>(way)];
}

std::string SignSystem::plain(const std::string& utf8)
{
    std::string out;
    for (size_t k = 0; k < utf8.size(); ++k) {
        const auto b = static_cast<unsigned char>(utf8[k]);
        if (b < 0x80) {
            out += utf8[k];
            continue;
        }
        if (b < 0xC0 || k + 1 >= utf8.size()) continue;
        // Two bytes reach all of Latin: its first block by rows of letters, then the few others in the names.
        const unsigned c = (b & 0x1Fu) << 6 | (static_cast<unsigned char>(utf8[++k]) & 0x3Fu), low = c | 0x20u;
        char l = '?';
        if (c < 0x100) {
            if (low <= 0xE6) l = 'a';
            else if (low == 0xE7) l = 'c';
            else if (low <= 0xEB) l = 'e';
            else if (low <= 0xEF) l = 'i';
            else if (low == 0xF1) l = 'n';
            else if (low <= 0xF8) l = 'o';
            else if (low <= 0xFC) l = 'u';
            else l = 'y';
            if (c < 0xDF) l = static_cast<char>(l - 32);
        } else if (c == 0x10C || c == 0x10D) l = c & 1 ? 'c' : 'C';
        else if (c == 0x150 || c == 0x151) l = c & 1 ? 'o' : 'O';
        out += l;
    }
    return out;
}

namespace {

// A name down to its letters and digits, for finding it however it is written.
std::string fold(const std::string& s)
{
    std::string out;
    for (const char c : SignSystem::plain(s))
        if (std::isalnum(static_cast<unsigned char>(c))) out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

} // namespace

int SignSystem::intern(const std::string& name)
{
    const auto [at, fresh] = m_name_of.try_emplace(name, static_cast<int>(m_names.size()));
    if (fresh) {
        m_names.push_back(name);
        m_folded.push_back(fold(name));
    }
    return at->second;
}

void SignSystem::create_corners(const world::Manifest& m, const std::vector<std::vector<world::BridgeInstance>>& street_signs,
                                const std::vector<std::vector<uint16_t>>& sign_names,
                                const std::vector<std::vector<world::BridgeInstance>>& landmarks)
{
    m_corners.clear();
    m_blades.clear();
    m_map_names.clear();
    m_names.clear();
    m_folded.clear();
    m_name_of.clear();
    for (auto& f : m_faces) f.clear();
    m_grids = m.grids;
    if (!m.street_signs || m.grids.empty()) return;
    const auto& types   = m.street_signs->types;
    const auto  type_of = [&](const char* name) {
        for (size_t k = 0; k < types.size() && k < street_signs.size(); ++k)
            if (types[k].name == name) return static_cast<int>(k);
        return -1;
    };
    const int corner = type_of("corner"), post = type_of("post");
    int       blade[4];
    static const char* const k_types[] = {"avenue", "street", "boulevard", "road"};
    for (int w = 0; w < 4; ++w) {
        blade[w] = type_of(k_types[w]);
        if (blade[w] < 0 || types[static_cast<size_t>(blade[w])].screens.empty()) return;
        m_faces[static_cast<size_t>(w)] = types[static_cast<size_t>(blade[w])].screens;
    }
    const auto place = [&](const world::BridgeInstance& b, double& x, double& y) {
        x = world::wrap_x((b.col + 0.5) * m.chunk_x + b.x);
        y = (b.row + 0.5) * m.chunk_y + b.y;
    };

    // The strips' corners, square to the map, name the avenue and the street whose middles are nearest.
    if (corner >= 0 && types[static_cast<size_t>(corner)].screens.size() == 4) {
        const auto& on = types[static_cast<size_t>(corner)].screens;     // the avenue's two, then the street's
        for (const world::BridgeInstance& b : street_signs[static_cast<size_t>(corner)]) {
            Corner c;
            place(b, c.x, c.y);
            c.z = b.z;
            double                    best = 1e18;
            const world::StreetGrid*  grid = nullptr;
            const world::StreetGrid::Avenue* avenue = nullptr;
            for (const world::StreetGrid& g : m_grids)
                for (const auto& a : g.avenues)
                    if (const double d = std::fabs(world::wrap_dx(a.x - c.x)); d < best) best = d, grid = &g, avenue = &a;
            const int street = std::clamp(static_cast<int>(std::lround((c.y - grid->street_y) / grid->pitch)) + 1, grid->first, grid->streets);
            c.name[0] = intern(avenue->name);
            c.name[1] = intern(ordinal(street));
            constexpr float k_back = 2.9f;      // the pavements are 4 and 5 m wide
            c.stand_x = world::wrap_dx(c.x - avenue->x) > 0 ? k_back : -k_back;
            c.stand_y = c.y > grid->street_y + (street - 1) * grid->pitch ? k_back : -k_back;
            m_corners.push_back(c);
            m_blades.push_back({c.x, c.y, c.z + on[0].z - m_faces[0][0].z, static_cast<float>(0.5 * k_pi), Way::Avenue, c.name[0]});
            m_blades.push_back({c.x, c.y, c.z + on[2].z - m_faces[1][0].z, 0.0f, Way::Street, c.name[1]});
            const double middle = grid->street_y + (street - 1) * grid->pitch;
            m_map_names.push_back({avenue->x, middle + (c.stand_y > 0 ? 0.5 : -0.5) * std::fabs(grid->pitch), static_cast<float>(0.5 * k_pi), Way::Avenue, c.name[0]});
            m_map_names.push_back({world::wrap_x(avenue->x + (c.stand_x > 0 ? k_map_along : -k_map_along)), middle, 0.0f, Way::Street, c.name[1]});
        }
    }
    // The old city's: posts and blades, each its own module, a blade's number its name. A post's stand in the same spot.
    std::unordered_map<uint64_t, size_t> post_at;
    const auto spot = [](const world::BridgeInstance& b) {
        return static_cast<uint64_t>(static_cast<uint16_t>(b.col)) << 48 | static_cast<uint64_t>(static_cast<uint16_t>(b.row)) << 32
             | static_cast<uint64_t>(static_cast<uint16_t>(std::lround((b.x + 300.0f) * 100.0f))) << 16
             | static_cast<uint64_t>(static_cast<uint16_t>(std::lround((b.y + 300.0f) * 100.0f)));
    };
    if (post >= 0)
        for (const world::BridgeInstance& b : street_signs[static_cast<size_t>(post)]) {
            Corner c;
            place(b, c.x, c.y);
            c.z = b.z;
            constexpr float k_back = 2.8f;      // the old city's pavement is 3 m wide; its heading is away from both roads
            c.stand_x = k_back * std::cos(b.rot);
            c.stand_y = k_back * std::sin(b.rot);
            c.name[0] = c.name[1] = -1;
            post_at.emplace(spot(b), m_corners.size());
            m_corners.push_back(c);
        }
    std::vector<std::array<float, 2>> lies(m_corners.size());      // the blades' headings
    for (int w = 0; w < 4; ++w) {
        const size_t t = static_cast<size_t>(blade[w]);
        for (size_t k = 0; k < street_signs[t].size(); ++k) {
            const world::BridgeInstance& b = street_signs[t][k];
            const size_t n = t < sign_names.size() && k < sign_names[t].size() ? sign_names[t][k] : m.sign_names.size();
            const auto   p = post_at.find(spot(b));
            if (n >= m.sign_names.size() || p == post_at.end()) continue;
            Blade q{0, 0, b.z, b.rot, static_cast<Way>(w), intern(m.sign_names[n])};
            place(b, q.x, q.y);
            m_blades.push_back(q);
            // The upper blade first.
            Corner&   c  = m_corners[p->second];
            const int at = b.z > c.z + 3.0f ? 0 : 1;
            c.way[at]    = q.way;
            c.name[at]   = q.name;
            lies[p->second][static_cast<size_t>(at)] = q.heading;
        }
    }
    std::vector<std::array<double, 2>> rounds;
    for (const auto& kind : landmarks)
        for (const world::BridgeInstance& b : kind) {
            std::array<double, 2> r{};
            place(b, r[0], r[1]);
            rounds.push_back(r);
        }
    // On the map a name goes on the street's middle: from the post toward the road, then along it away from the corner.
    for (size_t k = 0; k < m_corners.size(); ++k) {
        const Corner& c = m_corners[k];
        if (c.name[0] < 0 || c.name[1] < 0 || c.way[1] == Way::Street || c.way[0] == Way::Street) continue;
        // A post at a roundabout is beside the one boulevard's mouth or the other's: both lie away from the middle.
        const auto middle = std::find_if(rounds.begin(), rounds.end(), [&](const std::array<double, 2>& r) {
            return std::hypot(world::wrap_dx(c.x - r[0]), c.y - r[1]) < k_round_reach;
        });
        if (c.way[0] == Way::Boulevard && c.way[1] == Way::Boulevard && middle != rounds.end()) {
            const double out = std::hypot(world::wrap_dx(c.x - (*middle)[0]), c.y - (*middle)[1]) + k_map_along;
            for (size_t b = 0; b < 2; ++b)
                m_map_names.push_back({world::wrap_x((*middle)[0] + out * std::cos(lies[k][b])), (*middle)[1] + out * std::sin(lies[k][b]), lies[k][b],
                                       c.way[b], c.name[b]});
            continue;
        }
        for (size_t b = 0; b < 2; ++b) {
            const double cs = std::cos(lies[k][b]), sn = std::sin(lies[k][b]);
            const double half  = (c.way[b] == Way::Road ? k_road_half : k_broad_half) + k_kerb;
            const double side  = -sn * c.stand_x + cs * c.stand_y > 0 ? -half : half;     // away from where one stands
            const double along = cs * c.stand_x + sn * c.stand_y > 0 ? k_map_along : -k_map_along;
            m_map_names.push_back({world::wrap_x(c.x - sn * side + cs * along), c.y + cs * side + sn * along, lies[k][b], c.way[b], c.name[b]});
        }
    }
    std::sort(m_map_names.begin(), m_map_names.end(), [](const MapName& p, const MapName& q) { return p.y < q.y; });
    std::erase_if(m_corners, [](const Corner& c) { return c.name[0] < 0 || c.name[1] < 0; });
    std::sort(m_corners.begin(), m_corners.end(), [](const Corner& p, const Corner& q) { return p.y < q.y; });
    std::sort(m_blades.begin(), m_blades.end(), [](const Blade& p, const Blade& q) { return p.y < q.y; });
}

std::string SignSystem::strip_at(double x, double y) const
{
    for (size_t k = 0; k < m_grids.size(); ++k) {
        const world::StreetGrid& g = m_grids[k];
        if (g.avenues.empty() || world::wrap_dx(x - g.avenues.front().x) < -20.0 || world::wrap_dx(x - g.avenues.back().x) > 20.0) continue;
        const double street = (y - g.street_y) / g.pitch + 1.0;
        if (street > g.first - 0.2 && street < g.streets + 0.2) return strip_name(static_cast<int>(k));
    }
    return {};
}

std::vector<SignSystem::Stop> SignSystem::stops() const
{
    std::vector<Stop> out;
    for (size_t k = 0; k < m_stations.size(); ++k)
        out.push_back({m_stations[k].x, m_stations[k].y, station_name(static_cast<int>(k)), strip_color(m_stations[k].zone), m_stations[k].pad >= 0});
    return out;
}

std::string SignSystem::crossing(const Corner& c) const
{
    return name(c.name[0]) + " " + word(c.way[0]) + " & " + name(c.name[1]) + " " + word(c.way[1]);
}

std::string SignSystem::address(double x, double y) const
{
    for (const world::StreetGrid& g : m_grids) {
        const world::StreetGrid::Avenue* near = nullptr;
        for (const auto& a : g.avenues)
            if (!near || std::fabs(world::wrap_dx(a.x - x)) < std::fabs(world::wrap_dx(near->x - x))) near = &a;
        // The strips' middle blocks are 255 m across; past the outermost avenues' middles is the old city.
        const bool   inside = near && (near != &g.avenues.front() || world::wrap_dx(x - near->x) > -20.0)
                           && (near != &g.avenues.back() || world::wrap_dx(x - near->x) < 20.0);
        const double street = (y - g.street_y) / g.pitch + 1.0;
        if (!inside || std::fabs(world::wrap_dx(near->x - x)) > 130.0 || street < g.first - 0.2 || street > g.streets + 0.2) continue;
        return near->name + " Avenue & " + ordinal(static_cast<int>(std::lround(street))) + " Street";
    }
    constexpr double k_reach = 400.0;
    const Corner*    best    = nullptr;
    double           nearest = k_reach;
    auto c = std::lower_bound(m_corners.begin(), m_corners.end(), y - k_reach, [](const Corner& p, double v) { return p.y < v; });
    for (; c != m_corners.end() && c->y < y + k_reach; ++c)
        if (const double d = std::hypot(world::wrap_dx(c->x - x), c->y - y); d < nearest) nearest = d, best = &*c;
    return best ? crossing(*best) : std::string();
}

const SignSystem::Corner* SignSystem::find_corner(const std::string& text, std::string& note) const
{
    note.clear();
    // Two parts, each a name and perhaps the word for its kind. "&", a comma or "and" parts them; without one, the
    // words are tried at every place they could be parted.
    struct Part
    {
        std::string name;
        int         way = -1;
    };
    std::vector<std::string> words;
    size_t                   parted = 0;
    std::string              word_now;
    for (const char c : plain(text) + " ") {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '\'' || c == '-') {
            word_now += c;
            continue;
        }
        const std::string w = fold(word_now);
        word_now.clear();
        if (w == "and" || w == "at") parted = words.size();
        else if (!w.empty()) words.push_back(w);
        if (c == '&' || c == ',') parted = words.size();
    }
    const auto part = [&](size_t from, size_t to) {
        Part p;
        for (size_t k = from; k < to; ++k) {
            const std::string& w = words[k];
            if (w == "avenue" || w == "ave") p.way = static_cast<int>(Way::Avenue);
            else if (w == "street" || w == "st") p.way = static_cast<int>(Way::Street);
            else if (w == "boulevard" || w == "blvd") p.way = static_cast<int>(Way::Boulevard);
            else if (w == "road" || w == "rd") p.way = static_cast<int>(Way::Road);
            else p.name += w;
        }
        // A number is a street's, "45" or "45th".
        if (!p.name.empty() && std::isdigit(static_cast<unsigned char>(p.name[0]))) p.name = ordinal(std::atoi(p.name.substr(0, 6).c_str()));
        return p;
    };
    // The names a part may be: the one it is, or all that start so.
    const auto names_like = [&](const Part& p) {
        std::vector<int> out;
        for (size_t k = 0; k < m_folded.size(); ++k)
            if (m_folded[k] == p.name) return std::vector<int>{static_cast<int>(k)};
        if (!std::isdigit(static_cast<unsigned char>(p.name[0])))
            for (size_t k = 0; k < m_folded.size(); ++k)
                if (m_folded[k].compare(0, p.name.size(), p.name) == 0) out.push_back(static_cast<int>(k));
        return out;
    };
    const auto is = [](const Corner& c, int blade, const Part& p, int name) {
        return c.name[blade] == name && (p.way < 0 || static_cast<int>(c.way[blade]) == p.way);
    };

    if (words.size() < 2) {
        note = "a crossing is two ways, as in \"Asimov & 45th\"";
        return nullptr;
    }
    const size_t from = parted > 0 && parted < words.size() ? parted : 1, to = parted > 0 && parted < words.size() ? parted : words.size() - 1;
    std::string  why = "no way of that name";
    for (size_t split = from; split <= to; ++split) {
        const Part p = part(0, split), q = part(split, words.size());
        if (p.name.empty() || q.name.empty()) continue;
        const std::vector<int> a = names_like(p), b = names_like(q);
        if (a.empty() || b.empty()) {
            // A number past every street's end is a street too, for the avenue's sake below.
            const std::string& number = a.empty() ? p.name : q.name;
            const auto&        other  = a.empty() ? b : a;
            if (!std::isdigit(static_cast<unsigned char>(number[0])) || other.size() != 1) continue;
        }
        if (a.size() > 1 || b.size() > 1) {
            why = "more than one name starts with \"" + (a.size() > 1 ? p.name : q.name) + "\"";
            continue;
        }
        // The corner itself, that of the broadest ways if roads elsewhere have the same names.
        const Corner* best = nullptr;
        const auto    rank = [](const Corner& c) { return static_cast<int>(c.way[0]) + static_cast<int>(c.way[1]); };
        if (!a.empty() && !b.empty()) {
            for (const Corner& c : m_corners)
                if (((is(c, 0, p, a[0]) && is(c, 1, q, b[0])) || (is(c, 1, p, a[0]) && is(c, 0, q, b[0]))) && (!best || rank(c) < rank(*best)))
                    best = &c;
            if (best) return best;
        }
        // An avenue and a street that have none: the nearest along the avenue.
        const bool  p_number = std::isdigit(static_cast<unsigned char>(p.name[0])) != 0;
        const Part& number   = p_number ? p : q;
        const auto& avenue   = p_number ? b : a;
        if (std::isdigit(static_cast<unsigned char>(number.name[0])) && !avenue.empty()) {
            const int street = std::atoi(number.name.c_str());
            for (const world::StreetGrid& g : m_grids)
                for (const auto& v : g.avenues) {
                    if (v.name != name(avenue[0])) continue;
                    if (street < g.first || street > g.streets) {
                        note = v.name + (street < g.first ? " Avenue starts at " + ordinal(g.first) : " Avenue ends at " + ordinal(g.streets)) + " Street";
                        return nullptr;
                    }
                    for (const Corner& c : m_corners)
                        if (c.way[0] == Way::Avenue && c.way[1] == Way::Street && c.name[0] == avenue[0]
                            && (!best || std::abs(std::atoi(name(c.name[1]).c_str()) - street) < std::abs(std::atoi(name(best->name[1]).c_str()) - street)))
                            best = &c;
                    if (best) note = "no corner at " + ordinal(street) + " Street; the nearest is " + name(best->name[1]);
                    return best;
                }
        }
        // Two boulevards that meet at a roundabout, with others between them there: a corner of the one by a corner of
        // the other.
        for (size_t k = 0; k < m_corners.size() && !a.empty() && !b.empty(); ++k) {
            const Corner& c = m_corners[k];
            if (!is(c, 0, p, a[0]) && !is(c, 1, p, a[0])) continue;
            const auto by = [&](const Corner& d) {
                return (is(d, 0, q, b[0]) || is(d, 1, q, b[0])) && std::hypot(world::wrap_dx(c.x - d.x), c.y - d.y) < 250.0;
            };
            for (size_t n = k; n-- > 0 && c.y - m_corners[n].y < 250.0;) if (by(m_corners[n])) best = &c;
            for (size_t n = k + 1; n < m_corners.size() && m_corners[n].y - c.y < 250.0; ++n) if (by(m_corners[n])) best = &c;
            if (best) {
                note = "they meet nearby";
                return best;
            }
        }
        why = plain(name(a.empty() ? b[0] : a[0])) + " and " + (b.empty() || a.empty() ? number.name : plain(name(b[0]))) + " don't meet at a sign";
    }
    note = why;
    return nullptr;
}

void SignSystem::create(const world::Manifest& m, const std::vector<std::vector<world::BridgeInstance>>& platforms,
                        const std::vector<std::vector<world::BridgeInstance>>& street_signs,
                        const std::vector<std::vector<uint16_t>>& sign_names,
                        const std::vector<std::vector<world::BridgeInstance>>& landmarks, const world::HubInterior* interior, const TrainSystem& trains, const CraftSystem& craft,
                        const HubSystem& hubs)
{
    m_signs.clear();
    m_stations.clear();
    m_trains = &trains;
    m_craft  = &craft;
    m_hubs   = &hubs;
    m_radius = m.radius;
    m_twin   = m.twin_title.empty() ? "The other cylinder" : m.twin_title;
    create_corners(m, street_signs, sign_names, landmarks);

    for (const world::StationPlot& p : m.stations) {
        Station s{world::wrap_x(p.x), p.y, p.zone, p.index, true, -1};
        for (const world::StationPlot& q : m.stations) s.last = s.last && !(q.zone == p.zone && q.index > p.index);
        for (size_t k = 0; k < craft.pads().size() && craft.enabled(); ++k)
            if (std::hypot(world::wrap_dx(craft.pads()[k].x - p.x), craft.pads()[k].y - p.y) < 150.0) s.pad = static_cast<int>(k);
        m_stations.push_back(s);
    }

    // The stations': the boards are modules of theirs, and what is written on each goes by where it is.
    const std::vector<TrainSystem::Halt>& halts = trains.halts();
    if (m.platforms && !halts.empty()) {
        for (size_t type = 0; type < m.platforms->types.size() && type < platforms.size(); ++type) {
            const world::BridgeType& t = m.platforms->types[type];
            for (const world::BridgeInstance& b : platforms[type]) {
                if (t.screens.empty()) break;
                const double x = (b.col + 0.5) * m.chunk_x + b.x, y = (b.row + 0.5) * m.chunk_y + b.y;
                const double c = std::cos(b.rot), sn = std::sin(b.rot);
                const int    station = station_at(x, y, 150.0);
                if (station < 0) continue;
                const Station& at = m_stations[static_cast<size_t>(station)];
                for (const world::Screen& q : t.screens) {
                    Sign s;
                    s.kind  = t.name == "sign_hang" || t.name == "sign_isle" ? Kind::Platform : Kind::Station;
                    s.where = Where::Map;
                    s.x     = world::wrap_x(x + c * q.x - sn * q.y);
                    s.y     = y + sn * q.x + c * q.y;
                    s.z     = b.z + q.z;
                    const double a = b.rot + q.facing * k_pi / 180.0;
                    s.n[0] = std::cos(a);
                    s.n[1] = std::sin(a);
                    s.width  = q.width;
                    s.height = q.height;
                    s.index  = station;
                    for (size_t h = 0; h < halts.size(); ++h) {
                        const TrainSystem::Halt& halt = halts[h];
                        const double dx = std::fabs(world::wrap_dx(halt.x - x)), dy = std::fabs(halt.y - y);
                        if (s.kind == Kind::Station) {
                            // Along the line it is the station's; across it, one of its tracks.
                            if (std::hypot(world::wrap_dx(halt.x - at.x), halt.y - at.y) < 20.0 && !halt.turns) s.halts.push_back(h);
                            continue;
                        }
                        // A platform's own tracks are within 5 m of its middle, on its level.
                        if (s.z < halt.alt || s.z > halt.alt + 4.5) continue;
                        if (halt.axial ? dx < 5.5 && std::fabs(halt.y - at.y) < 1.0
                                       : dy < 5.5 && std::fabs(world::wrap_dx(halt.x - at.x)) < 1.0)
                            s.halts.push_back(h);
                    }
                    // The lines round first, then the locals north and south, the express last.
                    std::stable_sort(s.halts.begin(), s.halts.end(), [&](size_t p, size_t r) {
                        const auto key = [&](const TrainSystem::Halt& v) { return static_cast<int>(v.service) * 2 + (v.way < 0); };
                        return key(halts[p]) < key(halts[r]);
                    });
                    m_signs.push_back(std::move(s));
                }
            }
        }
    }

    if (!craft.enabled() || !m.hubs) return;
    m_drum      = craft.hub();
    m_frames[0] = craft.frame();
    for (const world::HubEnd& e : m.hubs->ends)
        if (e.inward != m_frames[0].inward) m_frames[1] = {m.radius, e.apex_y, e.inward};

    // The hub's: on its furniture, and on the bays' decks.
    if (interior && m_drum < static_cast<int>(interior->ends.size())) {
        const double sector = interior->wrap / craft.bays();
        for (const world::HubPlaced& p : interior->ends[static_cast<size_t>(m_drum)].props) {
            const world::HubProp& prop = interior->props[static_cast<size_t>(p.prop)];
            const bool   ferry = prop.name == "door_sign" && m_frames[0].inward * p.y < 0.5 * (m.hubs->drum_z0 + m.hubs->bulkhead);
            if (ferry && craft.ferry() < 0) continue;
            const double c = std::cos(p.heading), sn = std::sin(p.heading);
            for (size_t k = 0; k < prop.screens.size(); ++k) {
                const world::Screen& q = prop.screens[k];
                Sign s;
                s.kind  = ferry ? Kind::Ferry : prop.name == "door_sign" || prop.name == "gate_sign" ? k ? Kind::Number : Kind::Door : Kind::Departures;
                s.where = Where::Drum;
                s.x     = p.x + c * q.x - sn * q.y;
                s.y     = p.y + sn * q.x + c * q.y;
                s.z     = q.z;
                const double a = p.heading + q.facing * k_pi / 180.0;
                s.n[0] = std::cos(a);
                s.n[1] = std::sin(a);
                s.width  = q.width;
                s.height = q.height;
                s.index  = static_cast<int>(std::lround(p.x / sector)) % craft.bays();
                m_signs.push_back(std::move(s));
            }
        }
        // Either side of each trap door, to be read from the gates: up is away from them, along the axis.
        const world::HubHangar& g = m.hubs->hangar;
        const double way = m_frames[0].inward;
        for (int k = 0; k < craft.bays(); ++k)
            for (const double side : {-1.0, 1.0}) {
                Sign s;
                s.kind  = Kind::Floor;
                s.where = Where::Drum;
                s.x     = sector * k + side * (g.trap_half + 2.2);
                s.y     = way * (g.gate_z + 4.0);
                s.z     = 0.07;         // clear of the deck's facets
                s.n[2]  = 1;
                s.u[1]  = way;
                s.u[2]  = 0;
                s.width = s.height = 3.0f;
                s.index = k;
                m_signs.push_back(s);
            }
    }

    // The gallery's: over the doorways, facing in along the axis.
    const world::HubWorks& w = craft.works();
    for (int k = 0; k < craft.berths() && w.berth_sign[1] > w.berth_sign[0]; ++k) {
        const double a = w.berth_at[static_cast<size_t>(k)] * k_pi / 180.0, r = 0.5 * (w.berth_sign[0] + w.berth_sign[1]);
        Sign s;
        s.kind  = Kind::Berth;
        s.where = Where::South;
        s.x     = r * std::cos(a);
        s.y     = r * std::sin(a);
        s.z     = w.berth_sign[3];
        s.n[2]  = -1;
        s.u[0]  = -std::cos(a);
        s.u[1]  = -std::sin(a);
        s.u[2]  = 0;
        s.width  = 2 * w.berth_sign[2] - 0.1f;
        s.height = w.berth_sign[1] - w.berth_sign[0] - 0.1f;
        s.index  = k;
        m_signs.push_back(s);
    }
}

// -- What they say --------------------------------------------------------------------

SignColor SignSystem::strip_color(int zone) const
{
    // The craft's liveries, one to a strip and the gallery's after them.
    const auto& c = m_craft->shape(0).accents;
    return c[static_cast<size_t>(std::clamp(zone, 0, static_cast<int>(c.size()) - 1))];
}

SignLine SignSystem::pad_line(int bay, double t) const
{
    SignLine l;
    l.line = std::to_string(bay + 1);
    const CraftSystem::Visit v = m_craft->at_bay(bay, t);
    if ((l.called = v.craft >= 0)) {
        const int pad = m_craft->pad(v.craft);
        l.to   = pad >= 0 ? strip_name(zone_at(m_craft->pads()[static_cast<size_t>(pad)].x)) : "HEAT WORKS";
        l.from = pad >= 0 ? "STATION " + std::to_string(m_stations[static_cast<size_t>(station_at(m_craft->pads()[static_cast<size_t>(pad)].x,
                                                                m_craft->pads()[static_cast<size_t>(pad)].y, 150.0))].index + 1)
                          : "GALLERY";
        l.rgb  = strip_color(m_craft->livery(v.craft));
        l.here = v.here;
        l.shut = v.here && v.left < 60.0 && m_craft->bay(bay, t).gate < 0.5f;
        l.left = v.left;
        l.next = v.next;
    }
    return l;
}

SignLine SignSystem::aircraft_line(int pad, double t) const
{
    SignLine l;
    l.from = "ROOF PAD";
    l.rgb  = k_air;
    const CraftSystem::Visit v = m_craft->at_pad(pad, t);
    if ((l.called = v.craft >= 0)) {
        const bool shuttle = m_craft->service(v.craft) == CraftService::Shuttle;
        l.line = shuttle ? "SHUTTLE" : "AIRCRAFT";
        l.to   = shuttle ? "HEAT WORKS" : "NORTH HUB, PAD " + std::to_string(m_craft->bay_of(v.craft) + 1);
        l.here = v.here;
        l.shut = v.here && m_craft->pose(v.craft, t).door < 0.5f && v.left < 0.5 * m_craft->leg(v.craft, CraftPhase::Pad);
        l.left = v.left;
        l.next = v.next;
    }
    return l;
}

SignLine SignSystem::berth_line(int berth, double t) const
{
    SignLine l;
    l.line = std::to_string(berth + 1);
    const CraftSystem::Visit v = m_craft->at_berth(berth, t);
    if ((l.called = v.craft >= 0)) {
        const int pad = m_craft->pad(v.craft);
        l.to   = pad >= 0 ? strip_name(zone_at(m_craft->pads()[static_cast<size_t>(pad)].x)) : "NORTH HUB";
        l.from = pad >= 0 ? "STATION " + std::to_string(m_stations[static_cast<size_t>(station_at(m_craft->pads()[static_cast<size_t>(pad)].x,
                                                                m_craft->pads()[static_cast<size_t>(pad)].y, 150.0))].index + 1)
                          : "PAD " + std::to_string(m_craft->bay_of(v.craft) + 1);
        l.rgb  = strip_color(pad >= 0 ? zone_at(m_craft->pads()[static_cast<size_t>(pad)].x) : m_craft->livery(v.craft));
        l.here = v.here;
        l.shut = v.here && m_craft->berth_gate(berth, t) < 0.5f && v.left < 0.5 * m_craft->leg(v.craft, CraftPhase::Berth);
        l.left = v.left;
        l.next = v.next;
    }
    return l;
}

SignLine SignSystem::ferry_line(double t) const
{
    SignLine l;
    l.line = "FERRY";
    l.to   = upper(plain(m_twin));
    const int c = m_craft->ferry();
    l.rgb  = m_craft->shape(c).accents[0];
    double left = 0;
    l.here = m_craft->phase(c, t, &left) == CraftPhase::Lounge;
    const bool earth = m_craft->from_earth.has(t);
    if (earth) l.to = "FROM EARTH";
    if (!m_craft->lounge_open(t) || (earth && l.here)) {
        l.called  = false;
        l.instead = earth ? "ARRIVED" : "CLOSED";
        l.here    = earth;      // shut, nobody is told that it is there
        return l;
    }
    const double day = m_craft->cycle(c), since = std::fmod(t - m_craft->release(c) - m_craft->start(c, CraftPhase::Lounge), day);
    l.left = l.here ? left : day - (since < 0 ? since + day : since);
    l.next = l.here ? l.left + day - m_craft->leg(c, CraftPhase::Lounge) : l.left + day;
    l.shut = l.here && left < 0.5 * m_craft->leg(c, CraftPhase::Lounge) && m_craft->lobby_gate(t) < 0.5f;
    return l;
}

SignLine SignSystem::train_line(const TrainSystem::Halt& h, double t) const
{
    SignLine l;
    if (h.axial) {
        const bool express = h.service == Service::Express;
        l.line = express ? "EXPRESS" : "LOCAL";
        l.rgb  = express ? k_express : k_local;
        l.from = "UPPER LEVEL";
        const int end = station_at(h.x, h.to, 20.0);
        l.to = h.turns ? "TURNS BACK HERE"
                       : "TO " + (end >= 0 ? station_name(end) : std::string("THE END"));
    } else {
        l.line = "LATERAL";
        l.rgb  = k_loop;
        l.from = "LOWER LEVEL";
        l.to   = "TO " + strip_name(zone_at(h.to));
    }
    const TrainSystem::Call c = m_trains->call(h, t);
    l.here = c.here;
    l.left = c.left;
    l.next = c.next;
    return l;
}

std::vector<SignLine> SignSystem::lines(const Sign& s, double t) const
{
    std::vector<SignLine> out;
    switch (s.kind) {
    case Kind::Departures:
        for (int k = 0; k < m_craft->bays(); ++k) out.push_back(pad_line(k, t));
        break;
    case Kind::Door:
    case Kind::Number:
    case Kind::Floor: out.push_back(pad_line(s.index, t)); break;
    case Kind::Berth: out.push_back(berth_line(s.index, t)); break;
    case Kind::Ferry: out.push_back(ferry_line(t)); break;
    case Kind::Platform:
    case Kind::Station:
        for (const size_t h : s.halts) out.push_back(train_line(m_trains->halts()[h], t));
        if (const int pad = m_stations[static_cast<size_t>(s.index)].pad; s.kind == Kind::Station && pad >= 0)
            out.push_back(aircraft_line(pad, t));
        break;
    }
    return out;
}

// -- How they are laid out ---------------------------------------------------------------

// What moves on a board, and when. Its enamel is black, its cards are black with cream figures, but for those in a colour.
namespace {

constexpr SignColor k_enamel{0.030f, 0.034f, 0.032f};
constexpr SignColor k_card{0.075f, 0.075f, 0.070f};
constexpr SignColor k_cream{0.93f, 0.88f, 0.76f};
constexpr SignColor k_worn{0.62f, 0.59f, 0.51f};        // the lesser figures'
constexpr SignColor k_green_card{0.07f, 0.34f, 0.15f};
constexpr SignColor k_amber_card{0.80f, 0.50f, 0.06f};
constexpr SignColor k_red_card{0.58f, 0.07f, 0.05f};

// The cards on a letter's drum, in their order: it only turns one way, so to go back a letter it goes all the way round.
constexpr std::string_view k_deck = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789,&'";
constexpr double k_cards_a_second = 24.0, k_stagger = 0.03;
constexpr double k_leaf = 0.30;             // s a printed card's fall takes
constexpr double k_spin = 0.8;              // s the wheels take to a new time
constexpr double k_roll = 0.25;             // s of every second that a wheel is on its way to the next figure

float ease(double u)
{
    const double c = std::clamp(u, 0.0, 1.0);
    return static_cast<float>(c * c * (3.0 - 2.0 * c));
}

SignColor status_card(const SignLine& l) { return l.here ? l.shut ? k_red_card : k_green_card : k_amber_card; }
SignColor status_ink(const SignLine& l) { return l.here ? k_cream : k_dark; }

struct Maker
{
    SignFace& out;

    void card(float x0, float mid, float x1, float high, float cap, SignText::Align align, const std::string& now, const std::string& old,
              double since, SignColor ink, SignColor ground, SignColor old_ink, SignColor old_ground)
    {
        SignCard c{x0, mid - 0.5f * high, x1, mid + 0.5f * high, cap, 1, align, now, old, ink, ground, old_ink, old_ground};
        if (now != old || ground != old_ground) {
            const double u = std::clamp(since / k_leaf, 0.0, 1.0);
            c.turn = static_cast<float>(u * u);         // it falls
        }
        out.cards.push_back(std::move(c));
    }

    void plain(float x0, float mid, float x1, float high, float cap, SignText::Align align, const std::string& now, const std::string& old,
               double since, SignColor ink = k_cream)
    {
        card(x0, mid, x1, high, cap, align, now, old, since, ink, k_card, ink, k_card);
    }

    // A word on as many letters' drums as `room`.
    void letters(float x0, float mid, float x1, float high, int room, const std::string& now, const std::string& old, double since)
    {
        const float  w = (x1 - x0) / static_cast<float>(room), gap = 0.07f * w;
        const int    n = static_cast<int>(k_deck.size());
        const auto   place = [&](const std::string& s, int k) {
            const size_t q = k < static_cast<int>(s.size()) ? k_deck.find(s[static_cast<size_t>(k)]) : 0;
            return q == std::string_view::npos ? 0 : static_cast<int>(q);
        };
        for (int k = 0; k < room; ++k) {
            const int    a = place(old, k), b = place(now, k), far = ((b - a) % n + n) % n;
            const double gone = std::clamp((since - k_stagger * k) * k_cards_a_second, 0.0, static_cast<double>(far));
            const int    step = std::min(static_cast<int>(gone), std::max(far - 1, 0));
            SignCard c{x0 + w * static_cast<float>(k) + gap, mid - 0.5f * high, x0 + w * static_cast<float>(k + 1) - gap, mid + 0.5f * high,
                       0.66f * high, far ? static_cast<float>(gone - step) : 1.0f, SignText::Middle, "", "", k_cream, k_card, k_cream, k_card};
            const auto letter = [&](int q) { return q % n ? std::string(1, k_deck[static_cast<size_t>(q % n)]) : std::string(); };
            c.old  = letter(a + step);
            c.text = letter(far ? a + step + 1 : b);
            out.cards.push_back(std::move(c));
        }
    }

    // Minutes and seconds on four wheels that end at x1, `high` tall. Returns where they begin.
    float time(float x1, float mid, float high, double now, double old, double since, SignColor ink)
    {
        const float w = 0.60f * high, gap = 0.04f * high, colon = 0.24f * high;
        // Seconds left, rounded up, and in the last of each the wheels on their way to the next.
        struct Reading { float at[4]; };
        const auto read = [](double left) {
            const int    n = std::max(0, static_cast<int>(std::ceil(left - 1e-6)));
            const double r = n ? ease(1.0 - (left - (n - 1)) / k_roll) : 0.0;
            const int    m = n / 60, s = n % 60;
            Reading v;
            v.at[3] = static_cast<float>(s % 10 - r);
            v.at[2] = static_cast<float>(s / 10 - (s % 10 ? 0.0 : r));
            v.at[1] = static_cast<float>(m % 10 - (s ? 0.0 : r));
            v.at[0] = static_cast<float>(std::min(m / 10, 9) - (s || m % 10 ? 0.0 : r));
            return v;
        };
        // They spin to what it will be when they get there.
        Reading v = read(since < k_spin ? std::max(0.0, now - (k_spin - since)) : now);
        if (since < k_spin) {
            const Reading was = read(old);
            const float   u   = ease(since / k_spin);
            for (int k = 0; k < 4; ++k) v.at[k] = was.at[k] + (v.at[k] - was.at[k]) * u;
        }
        float x = x1;
        for (int k = 3; k >= 0; --k) {
            out.wheels.push_back({x - w, mid - 0.5f * high, x, mid + 0.5f * high, 0.62f * high, v.at[k], k == 2 ? 6 : 10, k == 0, ink});
            x -= w + gap;
            if (k != 2) continue;
            for (const float y : {-0.17f, 0.17f})
                out.bars.push_back({x + gap - 0.62f * colon, mid + (y - 0.05f) * high, x + gap - 0.62f * colon + 0.10f * high, mid + (y + 0.05f) * high, ink});
            x -= colon;
        }
        return x + gap;
    }
};

constexpr float k_time_wide = 4 * 0.60f + 2 * 0.04f + 0.24f;       // of Maker::time, in its heights

// Whether two lines have the same cards showing: all of it but the time.
bool same(const SignLine& a, const SignLine& b)
{
    return a.line == b.line && a.to == b.to && a.from == b.from && a.here == b.here && a.shut == b.shut && a.called == b.called && a.instead == b.instead;
}

} // namespace

std::vector<SignSystem::Row> SignSystem::rows(const Sign& s, double t) const
{
    std::vector<SignLine> now = lines(s, t), old = lines(s, t - k_settle);
    std::vector<Row>      out;
    for (size_t k = 0; k < now.size(); ++k) out.push_back({now[k], now[k], k_settle});
    if (old.size() != now.size()) return out;
    for (size_t k = 0; k < now.size(); ++k) {
        if (same(now[k], old[k])) continue;
        // When it changed. Two changes so close together are not in the timetables.
        double lo = t - k_settle, hi = t;
        for (int step = 0; step < 11; ++step) {
            const double mid = 0.5 * (lo + hi);
            (same(lines(s, mid)[k], now[k]) ? hi : lo) = mid;
        }
        out[k].old   = lines(s, lo)[k];
        out[k].since = t - hi;
    }
    return out;
}

// A title, a line of headings and a row each, `room` of them. The columns' left edges are shares of the width:
// the line (on its colour), where to, where from, the status, and the times, which end at the right.
void SignSystem::table(const Sign& s, const std::vector<Row>& rows, const std::string& title, const std::string& corner,
                       const char* const heads[5], const float cols[5], int room, SignFace& out) const
{
    const float w = s.width, h = s.height, x0 = -0.5f * w, m = 0.018f * w;
    const float unit = h / (static_cast<float>(room) + 2.15f);      // the title is 1.4 of a row, the headings 0.75
    float y = 0.5f * h;
    out.texts.push_back({x0 + m, y - 0.76f * unit, 0.56f * unit, 0.52f * w, SignText::Left, k_cream, title});
    out.texts.push_back({-x0 - m, y - 0.76f * unit, 0.40f * unit, 0.42f * w, SignText::Right, k_worn, corner});
    y -= 1.4f * unit;
    const auto col = [&](int k) { return x0 + cols[k] * w; };
    const float high = 0.80f * unit, small = 0.62f * unit, cap = 0.46f * unit;
    const float then = -x0 - m, time = then - k_time_wide * small - 0.22f * unit;
    for (int k = 0; k < 4; ++k)
        out.texts.push_back({col(k) + (k ? 0.0f : m), y - 0.36f * unit, 0.28f * unit, 0, SignText::Left, k_worn, heads[k]});
    out.texts.push_back({time - k_time_wide * high, y - 0.36f * unit, 0.28f * unit, 0, SignText::Left, k_worn, "TIME"});
    out.texts.push_back({then - k_time_wide * small, y - 0.36f * unit, 0.28f * unit, 0, SignText::Left, k_worn, "THEN"});
    y -= 0.75f * unit;
    Maker make{out};
    for (size_t k = 0; k < rows.size() && k < static_cast<size_t>(room); ++k, y -= unit) {
        const SignLine& l = rows[k].now;
        const SignLine& o = rows[k].old;
        const double since = rows[k].since;
        const float  mid   = y - 0.5f * unit;
        make.card(col(0) + m, mid, col(1) - 0.7f * m, high, cap, SignText::Middle, l.line, o.line, since, k_white, l.rgb, k_white, o.rgb);
        make.letters(col(1), mid, col(2) - 0.7f * m, high, s.kind == Kind::Departures ? 10 : 16, l.called ? l.to : "NO SERVICE", o.called ? o.to : "NO SERVICE", since);
        if (!l.called) continue;
        make.plain(col(2), mid, col(3) - 0.7f * m, high, 0.8f * cap, SignText::Left, l.from, o.from, since, k_worn);
        make.card(col(3), mid, col(4) - 0.7f * m, high, 0.9f * cap, SignText::Middle, status(l), status(o), since, status_ink(l), status_card(l),
                  status_ink(o), status_card(o));
        make.time(time, mid, high, l.left, o.left, since, k_cream);
        make.time(then, mid, small, l.next, o.next, since, k_worn);
    }
}

void SignSystem::compose(const Sign& s, double t, SignFace& out) const
{
    const float w = s.width, h = s.height, x0 = -0.5f * w, m = 0.03f * w;
    out.height   = h;
    out.outdoors = s.where == Where::Map;
    if (s.kind != Kind::Floor) out.bars.push_back({x0, -0.5f * h, -x0, 0.5f * h, k_enamel});
    const std::vector<Row> all = rows(s, t);
    if (all.empty()) return;
    const SignLine& l = all.front().now;
    const SignLine& o = all.front().old;
    const double    since = all.front().since;
    Maker make{out};

    switch (s.kind) {
    case Kind::Departures: {
        static const char* const heads[] = {"PAD", "TO", "", "STATUS", ""};
        static const float       cols[]  = {0.0f, 0.085f, 0.375f, 0.515f, 0.680f};
        table(s, all, "DEPARTURES", "NORTH HUB", heads, cols, static_cast<int>(all.size()), out);
        break;
    }
    case Kind::Station: {
        static const char* const heads[] = {"LINE", "TO", "FROM", "STATUS", ""};
        static const float       cols[]  = {0.0f, 0.130f, 0.465f, 0.600f, 0.735f};
        // Where it is in the city, in the corner.
        const Station&    at    = m_stations[static_cast<size_t>(s.index)];
        const std::string where = upper(plain(address(at.x, at.y)));
        table(s, all, strip_name(at.zone) + ", STATION " + std::to_string(at.index + 1), where, heads, cols, static_cast<int>(all.size()), out);
        break;
    }
    case Kind::Platform: {
        // One train: large, with the one after it and the station's name beneath. Two (the islands'): a line each.
        const float n = static_cast<float>(std::max<size_t>(all.size(), 1)), tall = all.size() > 1 ? h / n : 0.66f * h, gap = 0.012f * w;
        for (size_t k = 0; k < all.size(); ++k) {
            const SignLine& r = all[k].now;
            const SignLine& q = all[k].old;
            const double ago = all[k].since;
            const float  mid = 0.5f * h - (static_cast<float>(k) + 0.5f) * tall, high = 0.80f * tall, cap = 0.46f * tall;
            const float  figures = 0.72f * tall, wheels = make.time(-x0 - gap, mid, figures, r.left, q.left, ago, k_cream);
            make.card(x0 + gap, mid, x0 + 0.165f * w, high, 0.9f * cap, SignText::Middle, r.line, q.line, ago, k_white, r.rgb, k_white, q.rgb);
            make.letters(x0 + 0.165f * w + gap, mid, wheels - 0.155f * w - gap, 0.72f * tall, 15, r.to, q.to, ago);
            make.card(wheels - 0.155f * w, mid, wheels - gap, high, 0.8f * cap, SignText::Middle, status(r), status(q), ago, status_ink(r), status_card(r),
                      status_ink(q), status_card(q));
        }
        if (all.size() == 1) {
            const float mid = -0.5f * h + 0.18f * h, cap = 0.16f * h;
            out.texts.push_back({x0 + gap, mid, cap, 0.4f * w, SignText::Left, k_cream, station_name(s.index)});
            const float left = make.time(-x0 - gap, mid, 0.26f * h, l.next, o.next, since, k_worn);
            out.texts.push_back({left - gap, mid, cap, 0.4f * w, SignText::Right, k_worn, "NEXT AFTER"});
        }
        break;
    }
    case Kind::Door:
    case Kind::Berth: {
        // The number is enamelled on; the colour behind it, of where the next goes, is a card's.
        const float chip = 0.27f * w, gap = 0.012f * w;
        make.card(x0 + gap, 0, x0 + chip, 0.90f * h, 0.1f * h, SignText::Middle, "", "", since, k_white, l.rgb, k_white, o.rgb);
        out.texts.push_back({x0 + 0.33f * chip, 0.02f * h, 0.19f * h, 0.46f * chip, SignText::Middle, k_white, s.kind == Kind::Door ? "PAD" : "BERTH"});
        out.texts.push_back({x0 + 0.78f * chip, 0.0f, 0.56f * h, 0, SignText::Middle, k_white, l.line});
        if (!l.called) break;
        const float left = x0 + chip + gap, top = 0.235f * h, low = -0.235f * h, high = 0.42f * h;
        make.letters(left, top, -x0 - 0.235f * w, high, 10, l.to, o.to, since);
        make.plain(-x0 - 0.235f * w + gap, top, -x0 - gap, high, 0.20f * h, SignText::Middle, l.from, o.from, since);
        const float wheels = make.time(-x0 - gap, low, high, l.left, o.left, since, k_cream);
        make.card(left, low, wheels - gap, high, 0.25f * h, SignText::Middle, status(l), status(o), since, status_ink(l), status_card(l), status_ink(o),
                  status_card(o));
        break;
    }
    case Kind::Ferry: {
        // The only one there is: that is enamelled on.
        const float chip = 0.27f * w, gap = 0.012f * w, left = x0 + chip + gap, top = 0.235f * h, low = -0.235f * h, high = 0.42f * h;
        out.bars.push_back({x0 + gap, -0.45f * h, x0 + chip, 0.45f * h, l.rgb});
        out.texts.push_back({x0 + 0.5f * (gap + chip), 0, 0.30f * h, 0.9f * chip, SignText::Middle, k_white, l.line});
        make.letters(left, top, -x0 - gap, high, 14, l.to, o.to, since);
        const float wheels = l.called ? make.time(-x0 - gap, low, high, l.left, o.left, since, k_cream) : -x0;
        const auto  says   = [](const SignLine& q) { return q.called ? status(q) : q.instead; };
        const auto  ink    = [](const SignLine& q) { return q.called ? status_ink(q) : k_cream; };
        const auto  card   = [](const SignLine& q) { return q.called ? status_card(q) : q.here ? k_green_card : k_red_card; };
        make.card(left, low, wheels - gap, high, 0.25f * h, SignText::Middle, says(l), says(o), since, ink(l), card(l), ink(o), card(o));
        break;
    }
    case Kind::Number:
        out.bars.push_back({x0, -0.5f * h, -x0, 0.5f * h, l.rgb});
        out.texts.push_back({0, 0, 0.62f * h, 0.9f * w, SignText::Middle, k_white, "PAD " + l.line});
        break;
    case Kind::Floor:
        out.bars.push_back({x0, -0.5f * h, -x0, -0.44f * h, lit(l.rgb, 1.3f)});
        out.texts.push_back({0, 0.04f * h, 0.72f * h, 0, SignText::Middle, k_white, l.line});
        break;
    }
}

// -- To render space ------------------------------------------------------------------------

void SignSystem::stand(const Sign& s, double cam_x, double cam_y, double cam_alt, double t, double at[3], double n_out[3], double u_out[3]) const
{
    double n[3], u[3];
    if (s.where == Where::Map) {
        const double theta = world::wrap_dx(s.x - cam_x) / m_radius, c = std::cos(theta), sn = std::sin(theta), r = m_radius - s.z;
        const double half  = std::sin(0.5 * theta);
        at[0] = r * sn;
        at[1] = s.z - cam_alt + 2.0 * r * half * half;
        at[2] = s.y - cam_y;
        const auto turn = [&](const double d[3], double o[3]) {
            o[0] = d[0] * c - d[2] * sn;
            o[1] = d[0] * sn + d[2] * c;
            o[2] = d[1];
        };
        turn(s.n, n);
        turn(s.u, u);
    } else {
        const world::HubFrame& f = m_frames[s.where == Where::South ? 1 : 0];
        const world::HubBasis  b = world::hub_basis(f, cam_x, cam_y, cam_alt);
        const auto vec = [&](const world::HubPoint& p, double o[3]) {
            for (int k = 0; k < 3; ++k) o[k] = p.x * b.x[k] + p.y * b.y[k] + p.z * b.z[k];
        };
        world::HubPoint p{s.x, s.y, s.z}, pn{s.n[0], s.n[1], s.n[2]}, pu{s.u[0], s.u[1], s.u[2]};
        if (s.where == Where::Drum) {
            const world::DrumMap& map = m_hubs->map(m_drum);
            const double turned = m_hubs->angle(m_drum, t);
            double ax[3], ay[3], up[3];
            map.axes(s.x, ax, ay, up);
            const auto local = [&](const double d[3]) {
                return world::turn_about_z({d[0] * ax[0] + d[1] * ay[0] + d[2] * up[0], d[0] * ax[1] + d[1] * ay[1] + d[2] * up[1],
                                            d[0] * ax[2] + d[1] * ay[2] + d[2] * up[2]}, turned);
            };
            p  = world::turn_about_z(map.to_drum(s.x, s.y, s.z), turned);
            pn = local(s.n);
            pu = local(s.u);
        }
        vec(p, at);
        vec(pn, n);
        vec(pu, u);
        for (int k = 0; k < 3; ++k) at[k] += b.origin[k];
    }
    if (n_out) std::copy(n, n + 3, n_out);
    if (u_out) std::copy(u, u + 3, u_out);
}

bool SignSystem::place(const Sign& s, double far, double cam_x, double cam_y, double cam_alt, double t, SignFace& out) const
{
    double at[3], n[3], u[3];
    stand(s, cam_x, cam_y, cam_alt, t, at, n, u);
    // Seen from in front, and near enough to read.
    const double dist = std::hypot(at[0], at[1], at[2]);
    if (dist > far || n[0] * at[0] + n[1] * at[1] + n[2] * at[2] > -0.02 * dist) return false;
    // The reader looks along −n; render space is left-handed, so their right is up × look.
    const double right[3] = {n[1] * u[2] - n[2] * u[1], n[2] * u[0] - n[0] * u[2], n[0] * u[1] - n[1] * u[0]};
    for (int k = 0; k < 3; ++k) {
        out.at[k]    = static_cast<float>(at[k]);
        out.right[k] = static_cast<float>(right[k]);
        out.up[k]    = static_cast<float>(u[k]);
    }
    out.fade = static_cast<float>(std::clamp((far - dist) / (0.2 * far), 0.0, 1.0));
    return true;
}

void SignSystem::gather_corners(double cam_x, double cam_y, double cam_alt, std::vector<SignFace>& out) const
{
    if (cam_alt > 2.0 * k_far_corner) return;
    auto b = std::lower_bound(m_blades.begin(), m_blades.end(), cam_y - k_far_corner, [](const Blade& p, double y) { return p.y < y; });
    for (; b != m_blades.end() && b->y < cam_y + k_far_corner; ++b) {
        if (std::fabs(world::wrap_dx(b->x - cam_x)) > k_far_corner) continue;
        const double c = std::cos(b->heading), sn = std::sin(b->heading);
        for (const world::Screen& q : m_faces[static_cast<size_t>(b->way)]) {
            const double a = b->heading + q.facing * k_pi / 180.0;
            Sign s;
            s.x = b->x + c * q.x - sn * q.y, s.y = b->y + sn * q.x + c * q.y, s.z = b->z + q.z;
            s.n[0] = std::cos(a), s.n[1] = std::sin(a);
            SignFace f;
            if (!place(s, k_far_corner, cam_x, cam_y, cam_alt, 0, f)) continue;
            f.painted = true;
            f.texts.push_back({0, 0, 0.72f * q.height, 0.94f * q.width, SignText::Middle, b->way == Way::Road ? k_dark : k_white,
                               name(b->name), word(b->way)});
            out.push_back(std::move(f));
        }
    }
}

// Whether a sign is worth placing at all: the hubs' only from inside or beside them, the stations' by the map.
bool SignSystem::worth(const Sign& s, double cam_x, double cam_y, double cam_alt, double reach) const
{
    if (s.where == Where::Map) return std::fabs(s.y - cam_y) <= reach && std::fabs(world::wrap_dx(s.x - cam_x)) <= reach;
    const world::HubFrame& f = m_frames[s.where == Where::South ? 1 : 0];
    return f.radius > 0 && std::fabs(cam_y - f.apex_y) < 700.0 && m_radius - cam_alt < 400.0;
}

void SignSystem::turned(double cam_x, double cam_y, double cam_alt, double t0, double t1, double reach, std::vector<Turn>& out) const
{
    for (size_t k = 0; k < m_signs.size(); ++k) {
        const Sign& s = m_signs[k];
        if (s.kind == Kind::Number || s.kind == Kind::Floor || !worth(s, cam_x, cam_y, cam_alt, reach)) continue;
        double at[3];
        stand(s, cam_x, cam_y, cam_alt, t1, at);
        if (std::hypot(at[0], at[1], at[2]) > reach) continue;
        const std::vector<SignLine> was = lines(s, t0), now = lines(s, t1);
        int  changed = 0;
        bool wheel   = false;
        for (size_t i = 0; i < std::min(was.size(), now.size()); ++i) {
            if (!same(was[i], now[i])) ++changed;
            else if (now[i].called && std::ceil(now[i].left) != std::ceil(was[i].left)) wheel = true;
        }
        if (changed || wheel) out.push_back({k, changed, {static_cast<float>(at[0]), static_cast<float>(at[1]), static_cast<float>(at[2])}});
    }
}

void SignSystem::gather(double cam_x, double cam_y, double cam_alt, double t, std::vector<SignFace>& out) const
{
    gather_corners(cam_x, cam_y, cam_alt, out);
    for (const Sign& s : m_signs) {
        if (!worth(s, cam_x, cam_y, cam_alt, 400.0)) continue;
        SignFace f;
        if (!place(s, k_far * s.height, cam_x, cam_y, cam_alt, t, f)) continue;
        compose(s, t, f);
        out.push_back(std::move(f));
    }
}

} // namespace game
