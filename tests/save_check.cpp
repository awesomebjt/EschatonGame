// Saved games: that a file reads back as it was written, that a player saved anywhere goes on from there as if they had
// never stopped, and the addresses the story sends one to.

#include <filesystem>
#include <fstream>
#include <functional>

#include "game/cellars.h"
#include "game/craft.h"
#include "game/ground_seats.h"
#include "game/opening.h"
#include "game/save.h"
#include "game/seats.h"
#include "game/story_places.h"
#include "sim.h"
#include "world/craft_shape.h"
#include "world/hub_interior.h"
#include "world/hub_models.h"
#include "world/train_shape.h"
#include "world/wrap.h"

namespace {

// A world of its own to run a player in: everything that goes by the clock, and the player.
struct Run
{
    Sim               sim;
    game::TrainSystem trains;
    game::HubSystem   hubs;
    game::CraftSystem craft;
    double            gap;
    bool              ok = false;

    Run(const physics::CollisionWorld& cw, const world::Manifest& m, const world::TrainShape& ts, const world::HubInterior& in, const world::CraftShape& cs)
        : sim(cw, m), gap(m.column_gap)
    {
        ok = trains.create(m, ts) && hubs.create(m, in) && craft.create(m, cs, hubs);
    }
    void at(double clock) { trains.clock = hubs.clock = craft.clock = clock; }
    void go(double secs, const game::PlayerInput& in)
    {
        const int n = static_cast<int>(std::lround(secs * 60));
        for (int k = 0; k < n; ++k) {
            at(trains.clock + 1.0 / 60);
            game::update_player(sim.reg, sim.player, in, sim.world, sim.frame, sim.map_h, 1.0 / 60, &trains, &hubs, &craft, gap);
        }
    }
};

} // namespace

void check_saves(const world::WorldData& w, const physics::CollisionWorld& cw)
{
    char                   buf[700];
    const world::Manifest& m = w.manifest;

    // -- The file --------------------------------------------------------------------------
    game::SaveGame full;
    full.name       = "The \"cellar\" \\ Aoife's, \xC3\x81 {1}";
    full.where      = "Under Asimov Avenue & 4th Street";
    full.saved_at   = 1798300000;
    full.cylinder   = m.cylinder;
    full.seed       = m.seed;
    full.home       = m.twin;
    full.job        = "12 Clarke Avenue";
    full.flat       = "Brae & Oak";
    full.diner      = "45th & Asimov";
    full.clock      = 1234567.1234567891;
    full.story.day  = 261;
    full.story.first_name = "Aoife";
    full.story.marks      = {"met_him", "work_order_1"};
    full.story.claims     = {{game::Claim::Kind::Said, "gauges", "He sells\ngauges.", "Thad Martin", "The man in the next seat", "him", 12.5},
                             {game::Claim::Kind::Seen, "frost", "White.", {}, {}, {}, 13},
                             {game::Claim::Kind::Thought, "", "Is it?", {}, {}, {}, 14}};
    full.task    = "cellar_1";
    full.opening = full.he_left = full.marked = full.north = true;
    full.flight  = {3, 7, 6, 1234.5, 1200.25, false};
    full.yaw     = 0.1f, full.pitch = -1.25e-7f;
    full.cam[0]  = 25099.999999, full.cam[2] = -6.6;
    full.mark[1] = 1e-300;
    full.body.at = {3994.7890716, 6.283, 17.5};
    full.body.injury.count = 4000000000u;
    full.body.seated.back[2] = -0.125;
    {
        const std::string text = full.write();
        std::string       why;
        const auto        back = game::SaveGame::read(text, why);
        const bool same  = back && back->write() == text && back->name == full.name && back->clock == full.clock && back->pitch == full.pitch
                       && back->flight.his_seat == 6 && back->flight.out == 1234.5 && !back->flight.walks && back->body.injury.count == full.body.injury.count && back->mark[1] == full.mark[1] && back->saved_at == full.saved_at
                       && back->story.claims.size() == 3 && back->story.claims[2].kind == game::Claim::Kind::Thought && back->story.claims[0].text == "He sells\ngauges."
                       && back->story.marks == full.story.marks;
        // Cut short anywhere, it is refused; from a newer game too. What an older one hadn't got is as in a new game.
        int read = 0;
        for (size_t k = 0; k + 2 < text.size(); k += 7) read += game::SaveGame::read(text.substr(0, k), why).has_value();
        std::string newer = text;
        newer.replace(newer.find("\"eschaton_save\": 1"), 18, "\"eschaton_save\": 9");
        const bool  refused = read == 0 && !game::SaveGame::read(newer, why) && !game::SaveGame::read("{}", why) && !game::SaveGame::read("[1]", why);
        std::string older = text;
        older.replace(older.find("\"across\""), 8, "\"unheard\"");
        older.replace(older.find("\"day\""), 5, "\"dax\"");
        const auto old  = game::SaveGame::read(older, why);
        const bool fits = old && old->across == game::SaveGame{}.across && old->story.day == game::Story{}.day && old->story.date() == "Day 260";
        std::snprintf(buf, sizeof buf, "%zu bytes, read back %s, %s, %s", text.size(), same ? "the same" : "different", refused ? "bad ones refused" : "a bad one read",
                      fits ? "an older one filled in" : "an older one isn't filled in");
        check(same && refused && fits, "a save's file", buf);
    }

    // -- The folder of them -------------------------------------------------------------------
    {
        const auto      dir = std::filesystem::temp_directory_path() / ("eschaton_save_check_" + std::to_string(std::hash<const void*>{}(&w) ^ static_cast<size_t>(std::time(nullptr))));
        std::error_code e;
        game::Saves     saves;
        saves.open((dir / "saves").string());
        const bool  none = saves.list().empty() && saves.free_name("Day 260") == "Day 260";
        std::string why;
        game::SaveGame s = full;
        s.name           = "Day 260";
        bool ok = saves.add(s, why);
        ok      = saves.add(s, why) && ok;       // the same name, the same second: another save
        s.name  = saves.free_name("Day 260");
        const bool second = s.name == "Day 260 (2)";
        s.saved_at += 5;
        ok      = saves.add(s, why) && ok;
        s.name  = "../../a/b";                   // any name does, and none is a path
        s.saved_at -= 50;
        ok      = saves.add(s, why) && ok;
        for (int k = 0; k < 200; ++k) ok = saves.add(s, why) && ok;
        std::ofstream(dir / "saves" / "broken.json") << "{\"eschaton_save\": 1, ";
        game::Saves again;
        again.open((dir / "saves").string());
        const bool all   = again.list().size() == 204 && again.list()[0].game.name == "Day 260 (2)" && again.find("../../a/b") && !again.find("nobody");
        const bool gone  = again.remove(0) && again.list().size() == 203 && again.list()[0].game.name == "Day 260" && !again.remove(5000);
        std::snprintf(buf, sizeof buf, "written %d, %zu listed, a free name %d, one deleted %d", ok, again.list().size(), second, gone);
        check(none && ok && second && all && gone, "as many saves as one likes", buf);
        std::filesystem::remove_all(dir, e);
    }

    // -- Where the story sends one -------------------------------------------------------------
    constexpr int           k_pad  = 2;     // Trantor's, as in main.cpp
    const game::StoryPlaces places = game::find_story_places(w, k_pad);
    // Only where the story is: the other cylinder is visited (docs/decisions/0053-crossing-to-the-other-cylinder.md).
    if (places.job && m.cylinder == "first") {
        const auto far = [](const auto& a, const auto& b) { return std::hypot(world::wrap_dx((*a)[0] - (*b)[0]), (*a)[1] - (*b)[1]); };
        bool in = false;
        if (places.flat) {
            // Off the pavement and through the lobby's door, whichever way it faces.
            for (int k = 0; k < 16 && !in; ++k) {
                const float yaw = static_cast<float>(k * 0.3927);
                Sim         s(cw, m);
                s.place((*places.flat)[0] - 3 * std::sin(yaw), (*places.flat)[1] - 3 * std::cos(yaw), 0.05);
                s.run(2.4, 1, 0, yaw);
                const auto v = s.view();
                const double a = world::wrap_dx(v.x - (*places.flat)[0]), b = v.y - (*places.flat)[1];
                const auto over = cw.raycast_down(v.x, v.y, 600.0);
                in = a * std::sin(yaw) + b * std::cos(yaw) > 1.0 && v.alt < 1.0 && over && over->building;
            }
        }
        std::snprintf(buf, sizeof buf, "the flat at %.0f, %.0f, in a tower of %.0f m, %.0f m from the first cellar%s; the diner at %.0f, %.0f, %.0f m from it", places.flat ? (*places.flat)[0] : 0,
                      places.flat ? (*places.flat)[1] : 0, places.flat_tower, places.flat ? far(places.job, places.flat) : 0, in ? ", its lobby open" : ", its lobby SHUT",
                      places.diner ? (*places.diner)[0] : 0, places.diner ? (*places.diner)[1] : 0, places.diner ? far(places.flat, places.diner) : 0);
        check(places.flat && places.diner && places.flat_tower >= 360 && in, "the story's addresses", buf);
    }

    // -- Going on from a save ---------------------------------------------------------------------
    if (!m.hubs || !m.hubs->flights || m.pads.empty() || m.lines.empty()) return;
    std::vector<std::string> names;
    for (const world::HubEnd& e : m.hubs->ends) names.push_back(e.name);
    const std::string dir      = std::string(ASSETS_DIR) + "/models/";
    const auto        ts       = world::load_train_shape(dir + "trains");
    const auto        interior = world::load_hub_interior(dir + "hub", names);
    const auto        cs       = world::load_craft_shape(dir + "craft");
    const auto        models   = world::load_hub_models(dir + "hub");
    if (!ts || !interior || !cs || !models) {
        check(false, "going on from a save", "the models don't load");
        return;
    }
    Run was(cw, m, *ts, *interior, *cs), now(cw, m, *ts, *interior, *cs);
    if (!was.ok || !now.ok) {
        check(false, "going on from a save", "the systems don't start");
        return;
    }
    was.hubs.add_solids(m, *models, nullptr);
    now.hubs.add_solids(m, *models, nullptr);
    const double     R     = m.radius;
    entt::registry&  reg   = was.sim.reg;
    const entt::entity me  = was.sim.player;
    game::Cellars    cellars;
    cellars.create(m, w.cellars);
    double sx = 0.5 * m.map_w, sy = 0.5 * m.map_h, salt = 0;
    game::find_spawn(cw, sx, sy, salt);
    // The first free seat of the first craft down from the hub, a minute before it goes.
    std::optional<game::Opening> plan;
    if (was.craft.enabled()) {
        const double out = was.craft.release(0) + was.craft.start(0, game::CraftPhase::Out) + was.craft.cycle(0);
        const int    free = game::nearest_free_seat(was.craft.shape(0).seats, game::craft_key(0), game::k_craft_riders, 0, 3, true);
        plan = game::join_flight(was.craft, 0, free, out - 60);
    }
    game::PlayerInput still, walk;
    walk.forward = 1, walk.yaw = 0.7f;
    const auto here = [&](double x, double y, double alt) { game::place_player(reg, me, R, x, y, alt, &was.trains, &was.hubs); };

    struct Case { const char* name; double clock; std::function<bool()> begin; game::PlayerInput in; };
    std::vector<Case> cases{
        {"walking", 100.0, [&] { return here(sx, sy, salt + 0.02), true; }, walk},
        {"falling", 200.0, [&] { return here(sx, sy, salt + 60), true; }, still},
        {"in a cellar", 300.0, [&] {
             if (cellars.count() == 0) return true;
             const auto c = cellars.car(cellars.nearest(sx, sy));
             return here(c.x, c.y, c.alt + 0.02), true;
         }, still},
        {"in a train's aisle", 5000.0, [&] { return game::board_train(reg, me, R, was.trains, 0), game::player_ride(reg, me).train == 0; }, still},
        {"in a train's seat", 90000.0, [&] {
             const int t = static_cast<int>(was.trains.count()) - 1;
             game::board_train(reg, me, R, was.trains, t);
             game::sit(reg, me, &was.trains, &was.craft, 3);
             return game::player_seat(reg, me) == 3;
         }, still},
        {"in the hub", 700.0, [&] {
             const auto s = was.hubs.spawn();
             if (s) game::place_in_hub(reg, me, R, was.hubs, s->at);
             return s && game::player_hub(reg, me).hub >= 0;
         }, walk},
        {"beside the axis", 800.0, [&] { return here(sx, 1200.0, R - 60.0), was.go(0.1, still), game::player_floating(reg, me); }, still},
        {"in the wingsuit", 900.0, [&] { return game::launch_suit(reg, me, R, sx, sy, 900, 0.4f, 38.0f), was.go(3, still), game::player_view(reg, me, R).suit; }, still},
        {"under the parachute", 950.0, [&] {
             game::launch_suit(reg, me, R, sx, sy, 900, 0.4f, 38.0f);
             was.go(1, still), game::queue_jump(reg, me), was.go(3, still);
             return game::player_view(reg, me, R).canopy > 0.5f;
         }, still},
        {"swimming", 1000.0, [&] {
             for (double y = 2000; y < m.map_h - 2000; y += 90)
                 for (double x = 0; x < m.map_w; x += 90)
                     if (const auto q = cw.water(x, y); q && q->depth > 3.5) {
                         here(x, y, q->level - 1.6), was.go(2, still);
                         if (game::player_view(reg, me, R).swimming) return true;
                     }
             return false;
         }, walk},
    };
    if (plan) {
        cases.push_back({"in the opening's seat", plan->out + 40, [&] {
                             const auto& aisle = was.craft.shape(0).aisle;
                             game::board_craft(reg, me, R, was.craft, {plan->craft, aisle[0], aisle[1], aisle[2]});
                             game::sit(reg, me, nullptr, &was.craft, plan->seat);
                             game::strap_in(reg, me);
                             return game::player_seat(reg, me) == plan->seat && game::player_held(reg, me);
                         }, still});
        cases.push_back({"in a craft's aisle", plan->out + 60, [&] {
                             const auto& aisle = was.craft.shape(0).aisle;
                             game::board_craft(reg, me, R, was.craft, {plan->craft, aisle[0], aisle[1], aisle[2]});
                             return game::player_craft(reg, me).craft == plan->craft;
                         }, still});
    }
    std::string bad;
    double      worst = 0;
    for (const Case& c : cases) {
        was.at(c.clock);
        here(sx, sy, salt + 0.02);
        const bool there = c.begin();
        was.go(1.0, c.in);
        // Through a file, into another game that was doing something else.
        game::SaveGame s;
        s.clock = was.trains.clock;
        game::save_body(reg, me, s);
        std::string why;
        const auto  back = game::SaveGame::read(s.write(), why);
        now.at(17.0);
        game::launch_suit(now.sim.reg, now.sim.player, R, sx + 300, sy, 500, 2.0f, 30.0f);
        now.go(0.5, walk);
        const bool put = back && game::restore_body(now.sim.reg, now.sim.player, *back, now.trains, now.hubs, now.craft);
        if (back) now.at(back->clock);
        was.go(4.0, c.in);
        now.go(4.0, c.in);
        const auto   a = was.sim.view(), b = now.sim.view();
        const double off = std::hypot(world::wrap_dx(a.x - b.x), a.y - b.y, a.alt - b.alt);
        worst = std::max(worst, off);
        const bool same = game::player_seat(reg, me) == game::player_seat(now.sim.reg, now.sim.player) && a.suit == b.suit && a.swimming == b.swimming && a.floating == b.floating
                       && game::player_ride(reg, me).train == game::player_ride(now.sim.reg, now.sim.player).train
                       && game::player_craft(reg, me).craft == game::player_craft(now.sim.reg, now.sim.player).craft
                       && game::player_hub(reg, me).hub == game::player_hub(now.sim.reg, now.sim.player).hub;
        if (!there || !put || !same || off > 0.02) {
            char one[120];
            std::snprintf(one, sizeof one, "; %s: there %d, put back %d, alike %d, %.3f m off", c.name, there, put, same, off);
            bad += one;
        }
    }
    std::snprintf(buf, sizeof buf, "%zu ways to be, at most %.1f mm apart 4 s on%s", cases.size(), 1000 * worst, bad.substr(0, 400).c_str());
    check(bad.empty() && cases.size() >= 12, "going on from a save", buf);

    // Aboard something this world hasn't got: refused, and nobody is moved.
    {
        game::SaveGame s;
        game::save_body(reg, me, s);
        const auto     before = was.sim.view();
        int            taken  = 0;
        game::SaveGame a = s, b = s, c = s, d = s;
        a.body.train.train = 100000;
        b.body.craft.craft = 1000;
        c.body.hub.hub     = 9;
        d.body.craft.craft = -1, d.body.train.train = -1, d.body.seated.seat = 4, d.body.seated.ground = false;
        for (const auto* q : {&a, &b, &c, &d}) taken += game::restore_body(reg, me, *q, was.trains, was.hubs, was.craft);
        const auto after = was.sim.view();
        std::snprintf(buf, sizeof buf, "%d of 4 taken", taken);
        check(taken == 0 && before.x == after.x && before.y == after.y, "a save from another world", buf);
    }
}
