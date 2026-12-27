// physics_check's signs: what the boards say of the trains and craft is what those then do.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "game/craft.h"
#include "game/signs.h"
#include "sim.h"
#include "world/craft_shape.h"
#include "world/hub_interior.h"
#include "world/train_shape.h"
#include "world/wrap.h"

namespace {

char buf[400];
using Kind = game::SignSystem::Kind;

// Whether a call (here, left, next) agrees with `there(t)`, which says whether anything stands there: now, just
// before and after what it says will change, and at the next arrival; and that nothing comes in between.
template <typename Call, typename There> bool agrees(const Call& c, double t, There&& there)
{
    constexpr double e = 0.02;
    if (c.here != there(t)) return false;
    if (c.left > 2 * e && there(t + c.left - e) != c.here) return false;
    if (there(t + c.left + e) == c.here) return false;
    if (!(c.next > c.left) || there(t + c.next - e) || !there(t + c.next + e)) return false;
    for (int k = 1; k < 8; ++k)
        if (there(t + c.left * k / 8.0) != c.here) return false;
    return true;
}

} // namespace

void check_signs(const world::WorldData& w)
{
    const world::Manifest& m = w.manifest;
    const std::string dir = std::string(ASSETS_DIR) + "/models/";
    game::TrainSystem trains;
    game::HubSystem   hubs;
    game::CraftSystem craft;
    auto shape = world::load_train_shape(dir + "trains");
    const auto cabin = world::load_craft_shape(dir + "craft"), ferry = world::load_craft_shape(dir + "ferry");
    std::vector<std::string> names;
    if (m.hubs) for (const world::HubEnd& e : m.hubs->ends) names.push_back(e.name);
    const auto interior = world::load_hub_interior(dir + "hub", names);
    if (!shape || !cabin || !ferry || !interior || !trains.create(m, std::move(*shape)) || !hubs.create(m, *interior)
        || !craft.create(m, *cabin, hubs, &*ferry)) {
        check(false, "the signs' trains and craft", "not loaded");
        return;
    }
    game::SignSystem signs;
    signs.create(m, w.platforms, w.street_signs, w.sign_names, w.landmarks, &*interior, trains, craft, hubs);

    // -- The trains' calls, against where the trains are ----------------------------------------
    {
        size_t bad = 0, n = 0, here = 0;
        for (const auto& h : trains.halts()) {
            const auto there = [&](double t) {
                for (int k = 0; k < static_cast<int>(trains.count()); ++k) {
                    const game::TrainState s = trains.state(k, t);
                    if (s.stopped && s.service == h.service && s.axial == h.axial
                        && std::hypot(world::wrap_dx(s.x - h.x), s.y - h.y) < 0.01) return true;
                }
                return false;
            };
            for (int k = 0; k < 9; ++k, ++n) {
                const double t = 1000.0 + 173.31 * k;
                const auto c = trains.call(h, t);
                here += c.here;
                bad += !agrees(c, t, there);
            }
        }
        std::snprintf(buf, sizeof buf, "%zu stops, %zu calls, %zu with a train there; %zu wrong", trains.halts().size(), n, here, bad);
        check(!bad && here > 10 && trains.halts().size() == 18 * 2 + 36 + 6, "the trains come and go when their boards say", buf);
    }
    // -- The craft's --------------------------------------------------------------------------------
    {
        size_t bad = 0, n = 0, here = 0;
        const auto run = [&](int count, auto&& at, auto&& mine, game::CraftPhase stands) {
            for (int k = 0; k < count; ++k)
                for (int i = 0; i < 40; ++i, ++n) {
                    const double t = 500.0 + 61.7 * i;
                    const auto v = at(k, t);
                    here += v.here;
                    bad += v.craft < 0 || !agrees(v, t, [&](double q) {
                        for (int c = 0; c < static_cast<int>(craft.count()); ++c)
                            if (mine(c) == k && craft.phase(c, q) == stands) return true;
                        return false;
                    });
                }
        };
        run(craft.bays(), [&](int k, double t) { return craft.at_bay(k, t); }, [&](int c) { return craft.bay_of(c); }, game::CraftPhase::Bay);
        run(static_cast<int>(craft.pads().size()), [&](int k, double t) { return craft.at_pad(k, t); }, [&](int c) { return craft.pad(c); }, game::CraftPhase::Pad);
        run(craft.berths(), [&](int k, double t) { return craft.at_berth(k, t); }, [&](int c) { return craft.berth_of(c); }, game::CraftPhase::Berth);
        std::snprintf(buf, sizeof buf, "%zu calls at %d bays, %zu pads and %d berths, %zu with one there; %zu wrong", n, craft.bays(),
                      craft.pads().size(), craft.berths(), here, bad);
        check(!bad && here > 100, "the craft come and go when their boards say", buf);
    }
    // -- What is written ------------------------------------------------------------------------------
    {
        std::map<Kind, size_t> count;
        size_t wrong = 0;
        std::string first;
        for (const auto& s : signs.signs()) {
            ++count[s.kind];
            const auto rows = signs.lines(s, 1234.5);
            const bool end = s.where == game::SignSystem::Where::Map
                          && (m.stations[static_cast<size_t>(s.index)].index == 0 || m.stations[static_cast<size_t>(s.index)].index == 5);
            size_t want = 1;
            if (s.kind == Kind::Departures) want = 6;
            if (s.kind == Kind::Station) want = end ? 5 : 4;
            if (s.kind == Kind::Platform && rows.size() == 2) {     // an island, between the express and a local
                want = 2;
                if (!end || rows[0].line != "LOCAL" || rows[1].line != "EXPRESS") want = 0;
            }
            bool ok = rows.size() == want;
            for (const auto& r : rows) ok = ok && r.called && !r.line.empty() && !r.to.empty() && r.left >= 0 && r.next >= r.left;
            if (!ok && first.empty())
                first = " (kind " + std::to_string(static_cast<int>(s.kind)) + ", " + std::to_string(rows.size()) + " rows, station "
                      + std::to_string(s.index) + ")";
            wrong += !ok;
        }
        std::snprintf(buf, sizeof buf, "%zu in the hub, %zu over doorways and gates, %zu on platforms, %zu of whole stations, %zu at berths; %zu wrong%s",
                      count[Kind::Departures], count[Kind::Door], count[Kind::Platform], count[Kind::Station], count[Kind::Berth], wrong, first.c_str());
        check(!wrong && count[Kind::Departures] == 16 && count[Kind::Door] == 12 && count[Kind::Floor] == 12 && count[Kind::Berth] == 4 && count[Kind::Ferry] == 1
                  && count[Kind::Platform] > 300 && count[Kind::Station] == 18 * 8 + 12, "every board has what it should", buf);
    }
    // -- The ferry's, over its doorway ----------------------------------------------------------------
    for (const auto& s : signs.signs()) {
        if (s.kind != Kind::Ferry) continue;
        size_t bad = 0, here = 0;
        const int f = craft.ferry();
        for (int i = 0; i < 200; ++i) {
            const double t = 800.0 + 13.37 * i;
            const auto   l = signs.lines(s, t).front();
            const auto   in = [&](double q) { return craft.phase(f, q) == game::CraftPhase::Lounge; };
            here += l.here;
            bad += !l.called || l.here != in(t) || in(t + l.left - 0.05) != l.here || in(t + l.left + 0.05) == l.here;
        }
        craft.lounge_shut = true;
        const bool shut = !signs.lines(s, 5000.0).front().called && craft.lobby_gate(craft.release(f) + craft.start(f, game::CraftPhase::Lounge) + 30.0) == 0;
        craft.lounge_shut = false;
        const auto l = signs.lines(s, 5000.0).front();
        std::snprintf(buf, sizeof buf, "%s to %s; in at %zu of 200 times, %zu wrong; shut, it says so: %s", l.line.c_str(), l.to.c_str(), here, bad, shut ? "yes" : "no");
        check(!bad && here > 30 && shut && !l.to.empty(), "the ferry's board", buf);
    }
    // -- The street signs: every corner names the ways that meet there --------------------------------
    {
        using Way = game::SignSystem::Way;
        const auto& corners = signs.corners();
        size_t      wrong = 0, avenues = 0, grid = 0;
        std::set<std::string> names;
        std::map<std::string, std::pair<double, double>> where;     // a crossing's names, and one of its corners
        size_t twice = 0, count[4] = {};
        std::string first;
        for (const auto& g : m.grids) avenues += g.avenues.size();
        double nearest = 1e9;
        for (const auto& c : corners) {
            ++count[static_cast<size_t>(c.way[1])];
            // Two names meet at one place in the habitat: a crossing's corners, or a roundabout's.
            const std::string both = signs.crossing(c);
            const auto [at, fresh] = where.try_emplace(both, c.x, c.y);
            if (!fresh && std::hypot(world::wrap_dx(at->second.first - c.x), at->second.second - c.y) > 250.0) {
                ++twice;
                if (first.empty()) first = both;
            }
            if (c.way[0] != Way::Avenue || c.way[1] != Way::Street) continue;
            ++grid;
            names.insert(signs.name(c.name[0]));
            const world::StreetGrid* g = nullptr;
            double ax = 0;
            for (const auto& q : m.grids)
                for (const auto& a : q.avenues) if (a.name == signs.name(c.name[0])) ax = a.x, g = &q;
            const int street = std::atoi(signs.name(c.name[1]).c_str());
            // On a corner: just past the kerbs of an avenue (15 m from its middle; the malls 25) and of a street (7, 15 or 25).
            const double dx = std::fabs(world::wrap_dx(c.x - ax)), dy = std::fabs(c.y - (g->street_y + (street - 1) * g->pitch));
            const auto off = [](double d, std::initializer_list<double> kerbs) {
                double best = 1e9;
                for (const double k : kerbs) best = std::min(best, std::fabs(d - k - 0.55));
                return best;
            };
            wrong += off(dx, {15, 25}) > 0.01 || off(dy, {7, 15, 25}) > 0.01 || street < g->first || street > g->streets;
        }
        for (size_t k = 1; k < corners.size(); ++k)
            for (size_t q = k; q-- > 0 && corners[k].y - corners[q].y < 5.0;)
                nearest = std::min(nearest, std::hypot(world::wrap_dx(corners[k].x - corners[q].x), corners[k].y - corners[q].y));
        std::snprintf(buf, sizeof buf, "%zu corners on %zu avenues of %zu strips; %zu wrong", grid, names.size(), m.grids.size(), wrong);
        check(!wrong && grid > 10000 && names.size() == avenues && avenues == 27, "the strips' signs stand on their corners", buf);
        std::snprintf(buf, sizeof buf, "%zu corners where a road ends, %zu where a boulevard does or at a roundabout; none nearer another than %.1f m; "
                      "%zu pairs of names at two places%s%s", count[3], count[2], nearest, twice, first.empty() ? "" : ": ", first.c_str());
        check(!twice && count[3] > 6000 && count[2] > 800 && nearest > 1.0, "two names meet at one place only", buf);

        // The posts stand on the pavement or in a park, out of the road, and one can stand and read them.
        physics::CollisionWorld ground;
        ground.build(w);
        size_t sunk = 0, walled = 0, looked = 0;
        for (size_t k = 0; k < corners.size(); k += 7, ++looked) {
            const auto& c = corners[k];
            const auto  under = [&](double x, double y) -> std::optional<double> {
                const auto hit = ground.raycast_down(world::wrap_x(x), y, 2.0);
                return hit ? std::optional<double>(hit->alt) : std::nullopt;
            };
            const auto  a = under(c.x + 0.1 * c.stand_x, c.y + 0.1 * c.stand_y), b = under(c.x + c.stand_x, c.y + c.stand_y);
            sunk += !a || std::fabs(*a) > 0.06;
            walled += !b || std::fabs(*b) > 0.06;
        }
        std::snprintf(buf, sizeof buf, "%zu looked at: %zu not on the pavement, %zu with no room to stand before them", looked, sunk, walled);
        check(!sunk && walled < looked / 100, "the signs stand on the pavement", buf);

        // The tablet's map writes the names on the streets themselves: there is road there, or a bridge's.
        size_t off = 0, named = 0;
        std::set<std::string> on_map;
        std::string astray;
        for (size_t k = 0; k < signs.map_names().size(); ++k) {
            const auto& n = signs.map_names()[k];
            on_map.insert(signs.name(n.name) + " " + game::SignSystem::word(n.way));
            if (k % 7) continue;
            ++named;
            const auto hit = ground.raycast_down(n.x, n.y, 9.0);
            if (hit && !hit->building && (std::fabs(hit->alt + 0.12) < 0.03 || hit->alt > 0.3)) continue;
            // A mall's middle is lawn, under the maglev.
            if (n.way == Way::Avenue && hit) continue;
            ++off;
            astray = signs.name(n.name) + " " + game::SignSystem::word(n.way);
        }
        size_t unnamed = 0;
        for (const auto& c : corners)
            for (int b = 0; b < 2; ++b) unnamed += !on_map.count(signs.name(c.name[b]) + " " + game::SignSystem::word(c.way[b]));
        std::snprintf(buf, sizeof buf, "%zu names, %zu looked at, %zu off the road %s; %zu blades whose way the map doesn't name",
                      signs.map_names().size(), named, off, astray.c_str(), unnamed);
        check(signs.map_names().size() > 25000 && off < named / 50 && unnamed < corners.size() / 100, "the map's names lie on their streets", buf);

        // 1st Street is the northmost, and a number is the same distance south in every strip.
        bool level = true;
        for (const auto& g : m.grids) level = level && g.pitch < 0 && g.street_y == m.grids[0].street_y;
        std::string note;
        const auto at = [&](const char* text, const char* crossing) {
            const auto* c = signs.find_corner(text, note);
            return c && signs.crossing(*c) == crossing && note.empty() && signs.address(c->x, c->y) == crossing;
        };
        // Each avenue's corner nearest a number: where a river or park lies, some have none.
        const auto by_number = [&](const std::string& avenue, int about) {
            int best = 0;
            for (const auto& c : corners)
                if (c.way[0] == Way::Avenue && c.way[1] == Way::Street && signs.name(c.name[0]) == avenue)
                    if (const int n = std::atoi(signs.name(c.name[1]).c_str()); std::abs(n - about) < std::abs(best - about)) best = n;
            return best;
        };
        const auto nth = [&](int n) {
            for (const auto& c : corners)
                if (c.way[1] == Way::Street && std::atoi(signs.name(c.name[1]).c_str()) == n) return signs.name(c.name[1]);
            return std::string();
        };
        const std::string a = nth(by_number("Asimov", 45)), o = nth(by_number("O'Neill", 12)), p = nth(by_number("O'Neill", 111)), t = nth(by_number("Tsiolkovsky", 2));
        const bool found = at(("Asimov & " + a).c_str(), ("Asimov Avenue & " + a + " Street").c_str()) && at((a + " Street, asimov avenue").c_str(), ("Asimov Avenue & " + a + " Street").c_str())
                        && at(("ONeill " + std::to_string(std::atoi(o.c_str()))).c_str(), ("O'Neill Avenue & " + o + " Street").c_str()) && at(("O'Neill & " + p).c_str(), ("O'Neill Avenue & " + p + " Street").c_str())
                        && at(("tsiol_" + std::to_string(std::atoi(t.c_str()))).c_str(), ("Tsiolkovsky Avenue & " + t + " Street").c_str());
        const bool refused = !signs.find_corner("Asimov", note) && !signs.find_corner("T & 45", note) && !signs.find_corner("Nobody & 3rd", note)
                          && !signs.find_corner("Musk & 900th", note) && !signs.find_corner("Musk & Card", note);
        // Every one of the old city's by its own words, and by its bare names when only one way has each.
        size_t lost = 0, tried = 0;
        for (size_t k = 0; k < corners.size(); k += 97, ++tried) {
            const auto* c = signs.find_corner(game::SignSystem::plain(signs.crossing(corners[k])), note);
            const std::set<int> want{corners[k].name[0], corners[k].name[1]};      // a roundabout's in either order
            lost += !c || std::set<int>{c->name[0], c->name[1]} != want;
        }
        // A station stands across the mall, so the street in its middle doesn't cross it: the next one's corner is found.
        // Which number that is depends on how far north the strips reach.
        const auto& mall    = m.grids[1];
        const int   number  = 1 + static_cast<int>(std::lround((m.stations[1].y - mall.street_y) / mall.pitch));
        const std::string asked = "Turing & " + std::to_string(number);
        const auto* by = signs.find_corner(asked, note);
        std::snprintf(buf, sizeof buf, "%zu corners asked for by name, %zu lost; %s: %s", tried, lost, asked.c_str(),
                      by ? note.empty() ? "a corner" : note.c_str() : "nowhere");
        check(level && found && refused && !lost && by && signs.name(by->name[0]) == "Turing", "a cross street is found by its names", buf);

        // From under a sign both its blades read, in a strip and in the old city.
        std::string read;
        size_t      unread = 0;
        for (const auto& c : corners) {
            // And from a step to either side, since from one spot a blade may be seen end on.
            std::vector<game::SignFace> faces, more;
            for (const double aside : {0.0, -0.3, 0.3}) {
                signs.gather(c.x + c.stand_x - aside * c.stand_y, c.y + c.stand_y + aside * c.stand_x, 1.65, 0.0, more);
                faces.insert(faces.end(), more.begin(), more.end());
            }
            std::set<std::string> seen;
            for (const auto& f : faces)
                if (f.painted && std::hypot(double(f.at[0]), double(f.at[1]), double(f.at[2])) < 6.0) seen.insert(f.texts[0].text + " " + f.texts[0].small);
            for (int b = 0; b < 2; ++b)
                if (!seen.count(signs.name(c.name[b]) + " " + game::SignSystem::word(c.way[b]))) {
                    ++unread;
                    read = signs.crossing(c);
                }
        }
        std::snprintf(buf, sizeof buf, "%zu not seen %s", unread, read.c_str());
        check(!unread, "both blades read from the pavement", buf);
    }
    // -- Where the hub's pads go: the board's strip against where the craft comes down -----------------
    {
        std::string all;
        bool ok = false;
        for (const auto& s : signs.signs()) {
            if (s.kind != Kind::Departures) continue;
            ok = true;
            std::set<std::string> strips;
            for (double t : {0.0, 97.0, 211.0, 402.0}) {
                const auto rows = signs.lines(s, t);
                for (int k = 0; k < craft.bays(); ++k) {
                    const auto& r = rows[static_cast<size_t>(k)];
                    const int c = craft.at_bay(k, t).craft;
                    std::string want = "HEAT WORKS";
                    if (craft.service(c) == game::CraftService::Pads) {
                        const double land = t + craft.at_bay(k, t).left + (craft.at_bay(k, t).here ? 0.0 : craft.leg(c, game::CraftPhase::Bay))
                                          + craft.start(c, game::CraftPhase::Pad) + 5.0;
                        double x = 0, y = 0, alt = 0;
                        craft.rider_to_map({c, 0, 0, 1}, land, x, y, alt);
                        for (const auto& p : m.stations)
                            if (std::hypot(world::wrap_dx(p.x - x), p.y - y) < 100.0) {
                                want.clear();
                                for (const char ch : m.grids[static_cast<size_t>(p.zone)].name) want += static_cast<char>(std::toupper(ch));
                            }
                    }
                    ok = ok && r.to == want && r.line == std::to_string(k + 1);
                    strips.insert(r.to);
                    if (t == 0.0) all += (k ? ", " : "") + r.line + " " + r.to;
                }
            }
            ok = ok && strips.size() == 4;
            break;
        }
        check(ok, "the pads' strips are where their craft land", all.c_str());
    }
    // -- What one reads from the start, and that it is the right way round -------------------------------
    {
        const auto start = hubs.spawn();
        std::vector<game::SignFace> faces;
        double x = 0, y = 0, alt = 0;
        if (start) {
            game::DrumPlace eye = start->at;
            eye.alt += 1.65;
            hubs.clock = craft.clock = 100.0;
            hubs.to_map(eye, x, y, alt);
            signs.gather(x, y, alt, 100.0, faces);
        }
        bool board = false, square = !faces.empty();
        double nearest = 1e9;
        for (const auto& f : faces) {
            double rr = 0, uu = 0, ru = 0, toward = 0;
            // The face's own way, right × up in render space's left-handed axes, is away from the reader.
            const double look[3] = {f.right[1] * f.up[2] - f.right[2] * f.up[1], f.right[2] * f.up[0] - f.right[0] * f.up[2],
                                    f.right[0] * f.up[1] - f.right[1] * f.up[0]};
            for (int k = 0; k < 3; ++k) {
                rr += f.right[k] * f.right[k];
                uu += f.up[k] * f.up[k];
                ru += f.right[k] * f.up[k];
                toward += look[k] * f.at[k];
            }
            square = square && std::fabs(rr - 1) < 1e-4 && std::fabs(uu - 1) < 1e-4 && std::fabs(ru) < 1e-4 && toward > 0;
            if (!f.texts.empty() && f.texts[0].text == "DEPARTURES") {
                board = true;
                nearest = std::min(nearest, std::hypot(double(f.at[0]), double(f.at[1]), double(f.at[2])));
            }
        }
        std::snprintf(buf, sizeof buf, "%zu signs in reach of the eye, a departures board %.1f m away", faces.size(), nearest);
        check(board && square && nearest < 15.0, "the departures are there to read from the start", buf);
    }
    {
        // The clockwork: once a board is still its cards and wheels say what the timetable does, and nothing on it jumps.
        // Reads a face's rows: letters' cards have at most one letter each and touch; the wheels come in fours.
        const auto read = [](const game::SignFace& f, std::vector<std::string>& times) {
            times.clear();
            for (size_t k = 0; k + 3 < f.wheels.size(); k += 4) {      // as they are made: seconds first
                int v[4];
                for (size_t q = 0; q < 4; ++q) {
                    const auto& w = f.wheels[k + q];
                    v[q] = ((static_cast<int>(std::lround(w.at)) % w.figures) + w.figures) % w.figures;
                }
                times.push_back(std::to_string(10 * v[3] + v[2]) + ":" + std::to_string(v[1]) + std::to_string(v[0]));
            }
        };
        const auto cards = [](const game::SignFace& f) {
            std::string all;
            for (const auto& c : f.cards) all += c.text;
            return all;
        };
        int    stills = 0, wrong = 0, jumps = 0, turning = 0, stuck = 0;
        double worst = 0;
        std::string first;
        const auto& all = signs.signs();
        std::map<Kind, int> tried, seen, have;
        for (const auto& s : all) ++have[s.kind];
        for (const auto& s : all) {
            // Two dozen of each kind, from all over.
            if (s.kind == Kind::Number || s.kind == Kind::Floor || seen[s.kind]++ % std::max(1, have[s.kind] / 24)) continue;
            ++tried[s.kind];
            game::SignFace a, b;
            std::vector<std::string> times;
            for (int k = 0; k < 40; ++k) {
                const double t = 500.0 + 31.7 * k;
                const auto now = signs.lines(s, t), old = signs.lines(s, t - game::SignSystem::k_settle);
                bool still = now.size() == old.size();
                for (size_t q = 0; still && q < now.size(); ++q)
                    still = now[q].to == old[q].to && now[q].line == old[q].line && now[q].here == old[q].here && now[q].shut == old[q].shut
                         && now[q].from == old[q].from;
                if (!still) continue;
                // In the first half of a second every wheel stands.
                const double left = now.empty() ? 0 : now[0].left;
                if (now.empty() || !now[0].called || std::ceil(left) - left > 0.6) continue;
                a = {};
                signs.compose(s, t, a);
                read(a, times);
                ++stills;
                std::string words = cards(a);
                if (s.kind == Kind::Ferry)      // where it goes is enamelled on, not a card
                    for (const auto& x : a.texts)
                        for (const char c : x.text)
                            if (c != ' ') words += c;
                const std::string clock = game::SignSystem::clock_text(left);
                bool there = false, turns = false;
                for (const auto& c : times) there = there || c == clock;
                std::string to;
                for (const char c : now[0].to) if (c != ' ') to += c;
                for (const auto& c : a.cards) turns = turns || c.turn < 1;
                stuck += turns;
                if (!there || words.find(to) == std::string::npos) {
                    if (!wrong++) first = now[0].to + " " + clock + ": " + words + " " + (times.empty() ? "" : times[0]);
                }
            }
            if (tried[s.kind] > 2) continue;
            // Through a minute and a half in hundredths: every wheel turns by little, the way round it is shorter.
            for (int k = 0; k < 9000; ++k) {
                b = {};
                signs.compose(s, 800.0 + 0.01 * k, b);
                for (const auto& c : b.cards) turning += c.turn > 0 && c.turn < 1;
                if (k && a.wheels.size() == b.wheels.size())
                    for (size_t q = 0; q < b.wheels.size(); ++q) {
                        const double by = std::fabs(std::remainder(double(b.wheels[q].at) - a.wheels[q].at, b.wheels[q].figures));
                        worst = std::max(worst, by);
                        jumps += by > 0.35;
                    }
                std::swap(a, b);
            }
        }
        std::snprintf(buf, sizeof buf, "%d looks, %d wrong (%s), %d with a card still falling; a wheel moves %.2f of a figure at most in 0.01 s, %d jumps; %d cards seen falling",
                      stills, wrong, first.c_str(), stuck, worst, jumps, turning);
        check(stills > 100 && !wrong && !stuck && !jumps && turning > 100, "the boards' cards and wheels say what the timetable does", buf);
    }
    check(game::SignSystem::clock_text(65.0) == "1:05" && game::SignSystem::clock_text(59.2) == "1:00"
              && game::SignSystem::clock_text(0.0) == "0:00" && game::SignSystem::clock_text(0.3) == "0:01", "a countdown's text", "rounded up");
}
