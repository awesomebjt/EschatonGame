// physics_check's signs: what the boards say of the trains and craft is what those then do.

#include <algorithm>
#include <cmath>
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
    const auto cabin = world::load_craft_shape(dir + "craft");
    std::vector<std::string> names;
    if (m.hubs) for (const world::HubEnd& e : m.hubs->ends) names.push_back(e.name);
    const auto interior = world::load_hub_interior(dir + "hub", names);
    if (!shape || !cabin || !interior || !trains.create(m, std::move(*shape)) || !hubs.create(m, *interior)
        || !craft.create(m, *cabin, hubs)) {
        check(false, "the signs' trains and craft", "not loaded");
        return;
    }
    game::SignSystem signs;
    signs.create(m, w.platforms, &*interior, trains, craft, hubs);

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
        check(!wrong && count[Kind::Departures] == 16 && count[Kind::Door] == 12 && count[Kind::Floor] == 12 && count[Kind::Berth] == 4
                  && count[Kind::Platform] > 300 && count[Kind::Station] == 18 * 8 + 12, "every board has what it should", buf);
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
                            if (std::hypot(world::wrap_dx(p.x - x), p.y - y) < 100.0)
                                want = std::string("STRIP ") + static_cast<char>('A' + p.zone);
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
    check(game::SignSystem::clock_text(65.0) == "1:05" && game::SignSystem::clock_text(59.2) == "1:00"
              && game::SignSystem::clock_text(0.0) == "0:00" && game::SignSystem::clock_text(0.3) == "0:01", "a countdown's text", "rounded up");
}
