// Conversations: the format, and the opening scene played through every way there is, against the flight it goes by.

#include <functional>
#include <map>
#include <optional>
#include <set>

#include "game/craft.h"
#include "game/opening.h"
#include "game/seats.h"
#include "game/talk.h"
#include "game/toolbox.h"
#include "sim.h"
#include "world/craft_shape.h"
#include "world/hub_interior.h"

namespace {

bool refuses(const char* text)
{
    std::string why;
    return !game::TalkScene::parse(text, why) && !why.empty();
}

} // namespace

void check_talk(const world::Manifest& m, const physics::CollisionWorld& cw)
{
    char buf[512];

    // -- The format ------------------------------------------------------------------
    {
        const char* head = "a = Ann (A woman)\n";
        const bool ok = refuses("") && refuses((std::string(head) + "# x\na l1: Hi.\n").c_str())
                     && refuses((std::string(head) + "# x\na l1: Hi.\n- Yes -> y\n").c_str())
                     && refuses((std::string(head) + "# x\nb l1: Hi.\nend\n").c_str())
                     && refuses((std::string(head) + "# x\na l1: Hi.\na l1: Ho.\nend\n").c_str())
                     && refuses((std::string(head) + "# x\na l1: Hi.\nend\na l2: Ho.\n").c_str());
        std::string why;
        const auto  s = game::TalkScene::parse(std::string(head) + "# x @5\na l1 [p, not q]: One: two.\n+met_a\n- Yes. [p] +r +t -> y\n- No. [q] -> y\n# y\nend\n", why);
        const bool  read = s && s->nodes.size() == 2 && s->nodes[0].at == 5.0 && s->nodes[0].steps[0].text == "One: two."
                       && s->nodes[0].steps[0].when == "p, not q" && s->nodes[0].answers[0].marks == std::vector<std::string>({"t", "r"})
                       && s->nodes[0].answers[0].when == "p" && s->nodes[0].answers[1].text == "No.";
        game::Story st;
        st.marks = {"caught_drop", "met"};
        const bool marks = st.has("caught") && st.has("met") && !st.has("caught_d") && st.holds("met, not told") && !st.holds("not caught");
        std::snprintf(buf, sizeof buf, "%s, %s, marks %s %s", ok ? "bad scenes refused" : "a bad scene passes", read ? "a good one read" : "a good one misread",
                      marks ? "hold" : "don't hold", why.c_str());
        check(ok && read && marks, "a conversation's format", buf);
    }

    // -- The opening's flight ----------------------------------------------------------
    if (!m.hubs || !m.hubs->flights || m.pads.empty()) return;      // a world without craft has no story
    std::vector<std::string> names;
    for (const world::HubEnd& e : m.hubs->ends) names.push_back(e.name);
    const auto shape    = world::load_craft_shape(std::string(ASSETS_DIR) + "/models/craft");
    const auto ferry    = world::load_craft_shape(std::string(ASSETS_DIR) + "/models/ferry");
    const auto interior = world::load_hub_interior(std::string(ASSETS_DIR) + "/models/hub", names);
    game::HubSystem   hubs;
    game::CraftSystem craft;
    if (!shape || !ferry || !interior || !hubs.create(m, *interior) || !craft.create(m, *shape, hubs, &*ferry) || craft.ferry() < 0) {
        check(false, "the opening's flight", "the craft don't load");
        return;
    }
    const auto& seats = craft.shape(0).seats;

    // -- The tools: given in a conversation by a mark, and switched without the story ------------
    {
        std::string  why;
        const auto   gives = game::TalkScene::parse("scene gift\nher = Her\n# a\nher gift_1: Take it.\n+has_wingsuit\nend\n", why);
        game::Story  st;
        game::Toolbox box;
        const auto   all = [&](bool on) {
            for (size_t k = 0; k < game::k_tools; ++k)
                if (box.has(st, static_cast<game::Tool>(k)) != on) return false;
            return true;
        };
        const bool exploring = all(true) && game::ferry_open(st);
        st.marks = {"arrived"};
        const bool locked = all(false) && !game::ferry_open(st);
        game::Talk t;
        if (gives) t.start(*gives, st);
        for (int k = 0; k < 400 && t.active(); ++k) t.update(0.1, 0, 0);
        const bool given = box.has(st, game::Tool::Wingsuit) && !box.has(st, game::Tool::Telescope);
        // The ferry waits for the heat camera, whatever else one has.
        game::Story later = st;
        const bool  waits = !game::ferry_open(later);
        later.marks.insert(game::spec(game::Tool::HeatCamera).mark);
        check(waits && game::ferry_open(later), "the ferry opens with the heat camera", waits ? "not with the wingsuit" : "OPEN with the wingsuit");
        const auto marks = st.marks;
        for (size_t k = 0; k < game::k_tools; ++k) box.set(static_cast<game::Tool>(k), true);
        const bool on = all(true);
        for (size_t k = 0; k < game::k_tools; ++k) box.set(static_cast<game::Tool>(k), false);
        const bool off = all(false) && st.marks == marks;
        box.reset();
        const bool back = box.has(st, game::Tool::Wingsuit) && !box.has(st, game::Tool::Antenna);
        std::snprintf(buf, sizeof buf, "exploring %s, in the story %s, one %s; switched on %s and off %s, and back %s", exploring ? "all there" : "BAD", locked ? "locked" : "BAD",
                      given ? "given" : "NOT GIVEN", on ? "ok" : "BAD", off ? "ok" : "BAD", back ? "ok" : "BAD");
        check(exploring && locked && given && on && off && back, "the tools, locked and given", buf);

        // In hand: the wheel goes round what there is, past the tools one hasn't got, and back the same way.
        const auto round = [&](int way) {
            std::string seen;
            int         slot = game::k_hand_ball;
            do seen += static_cast<char>('1' + (slot = box.next(st, slot, way)));
            while (slot != game::k_hand_ball && seen.size() < 20);
            return seen;
        };
        const std::string none = round(1), back_again = round(-1);
        box.set(game::Tool::Telescope, true);
        const std::string one = round(1);
        const bool keys = !box.can_hold(st, 0) && box.can_hold(st, 1) && !box.can_hold(st, 2) && box.can_hold(st, 3) && box.can_hold(st, 8) && !box.can_hold(st, 9);
        std::snprintf(buf, sizeof buf, "the wheel from the ball: %s, back %s, with the telescope %s; three notches to %d; keys %s", none.c_str(), back_again.c_str(), one.c_str(),
                      box.next(st, 8, 3) + 1, keys ? "ok" : "BAD");
        check(none == "678945" && back_again == "498765" && one == "6789245" && box.next(st, 8, 3) == 4 && keys, "what is in hand", buf);
    }

    // -- The first flight: whichever craft, whichever seat ------------------------------
    {
        int  joined = 0, craft_n = 0, alone = 0, crowded = 0, late = 0, wrong = 0, jumps = 0;
        double slowest = 0;
        for (int c = 0; c < craft.ferry(); ++c) {        // the last of them
            if (craft.service(c) == game::CraftService::Shuttle) continue;
            ++craft_n;
            const double out = craft.release(c) + craft.start(c, game::CraftPhase::Out) + craft.cycle(c);
            for (int k = 0; k < static_cast<int>(seats.size()); ++k) {
                if (game::rider_in(seats, game::craft_key(c), k, game::k_craft_riders, true)) continue;
                // From soon after it came in, which isn't as long before in every cylinder.
                for (const double before : {std::min(80.0, 0.92 * craft.leg(c, game::CraftPhase::Bay)), 38.0, 30.0, 20.0}) {
                    const auto o = game::join_flight(craft, c, k, out - before);
                    if (!o || std::fabs(o->out - out) > 1e-6) {
                        ++wrong;
                        continue;
                    }
                    ++joined;
                    const world::Seat &mine = seats[static_cast<size_t>(k)], &his = seats[static_cast<size_t>(o->his_seat)];
                    alone += mine.y != his.y || mine.x * his.x < 0 || o->his_seat == k;
                    crowded += game::rider_in(seats, game::craft_key(c), o->his_seat, game::k_craft_riders, true);
                    if (!o->walks) continue;
                    slowest = std::max(slowest, o->seated - (out - before));
                    late += o->seated > out - game::k_gate_shuts - 1.0;
                    // All the way there on his feet, and into the seat.
                    game::HisWalk was = game::his_walk(craft.shape(0), *o, out - before);
                    for (double t = out - before + 0.05; t < o->seated + 0.1; t += 0.05) {
                        const game::HisWalk h = game::his_walk(craft.shape(0), *o, t);
                        const double lift = h.sits && !was.sits ? h.z - was.z - 0.45 - 0.35 : h.z - was.z;     // from his feet to the cushion
                        if (std::hypot(h.x - was.x, h.y - was.y, lift) > 0.16) ++jumps;
                        was = h;
                    }
                    wrong += !was.sits || std::hypot(was.x - his.x, was.y - his.y, was.z - his.z) > 1e-6;
                }
            }
        }
        const bool shut = !game::join_flight(craft, 0, 0, craft.release(0) + craft.start(0, game::CraftPhase::Out) + 5);
        std::snprintf(buf, sizeof buf, "%d craft, %d times sat down; the seat beside taken %d, not beside %d; he took at most %.1f s, late %d, jumped %d; wrong %d",
                      craft_n, joined, crowded, alone, slowest, late, jumps, wrong);
        check(craft_n == 20 && joined > 2000 && !crowded && !alone && !late && !jumps && !wrong && slowest < game::k_his_walk && shut, "a seat for him in any craft", buf);
    }

    // -- The people in the hub ------------------------------------------------------------
    std::vector<game::TalkScene> hub_scenes;
    for (const char* name : {"arrival", "lounge"})
        if (auto s = game::TalkScene::load(std::string(ASSETS_DIR) + "/story/" + name + ".talk")) hub_scenes.push_back(std::move(*s));
    {
        std::string bad;
        double      nearest = 1e9;
        hubs.present = ~0u;
        for (size_t k = 0; k < hubs.people().size(); ++k) {
            const auto& p = hubs.people()[k];
            int has = 0;
            for (const auto& s : hub_scenes) has += s.find(p.name) >= 0 && s.find(p.name + "_again") >= 0;
            if (has != 1) bad += " " + p.name + " (no scene)";
            // In front of them, looking at their face; and walking into them.
            Sim s(cw, m);
            s.hubs = &hubs;
            game::DrumPlace at = p.at;
            at.x += 1.7 * std::sin(p.yaw), at.y += 1.7 * std::cos(p.yaw), at.alt = 0.02;
            game::place_in_hub(s.reg, s.player, m.radius, hubs, at);
            game::PlayerInput in;
            in.yaw = static_cast<float>(p.yaw + 3.14159265);
            game::update_player(s.reg, s.player, in, cw, s.frame, m.map_h, 0.5, nullptr, &hubs, &craft);
            game::DrumPlace me = s.in_hub();
            const auto away = [&](const game::DrumPlace& q) { return std::hypot(std::remainder(q.x - p.at.x, hubs.wrap(p.at.hub)), q.y - p.at.y); };
            if (me.hub != p.at.hub || std::fabs(away(me) - 1.7) > 0.25) bad += " " + p.name + " (no room before them)";
            game::DrumPlace eye = me;
            eye.alt += 1.65;
            const double dz = p.at.alt + (p.sits ? 0.7 : 1.5) - eye.alt, d[3] = {std::sin(in.yaw), std::cos(in.yaw), dz / away(me)};
            if (hubs.person_in_view(eye, d) != static_cast<int>(k)) bad += " " + p.name + " (not in view)";
            in.forward = 1;
            game::update_player(s.reg, s.player, in, cw, s.frame, m.map_h, 2.0, nullptr, &hubs, &craft);
            nearest = std::min(nearest, away(s.in_hub()));
        }
        std::snprintf(buf, sizeof buf, "%zu of them, walked up to within %.2f m%s%s", hubs.people().size(), nearest, bad.empty() ? "" : "; bad:", bad.c_str());
        check(hubs.people().size() == 6 && hub_scenes.size() == 2 && bad.empty() && nearest > 0.4, "the people in the hub", buf);
    }

    // -- From where one starts to a seat, and strapped in until the pad ------------------------
    std::optional<game::Opening> o;
    {
        Sim s(cw, m);
        s.hubs = &hubs;
        const auto spawn = hubs.spawn();
        // The bay ahead: one of its craft, with a minute and a half to go.
        int c = 0;
        while (craft.bay_of(c) != 1) ++c;
        double t = craft.release(c) + craft.start(c, game::CraftPhase::Out) + craft.cycle(c) - 85, start = t, aboard = -1, freed = -1;
        const double out = t + 85;
        hubs.clock = craft.clock = t;
        game::place_in_hub(s.reg, s.player, m.radius, hubs, spawn->at);
        const auto step = [&](const game::PlayerInput& in) {
            t += 0.05;
            hubs.clock = craft.clock = t;
            game::update_player(s.reg, s.player, in, cw, s.frame, m.map_h, 0.05, nullptr, &hubs, &craft);
        };
        // Straight ahead at a walk, past whoever met them, through the doorway and the gate, and down the aisle.
        game::PlayerInput walk;
        walk.yaw     = static_cast<float>(spawn->yaw);
        walk.forward = 1;
        while (t < out - 24 && aboard < 0) {
            step(walk);
            if (game::player_craft(s.reg, s.player).craft == c) aboard = t - start;
        }
        walk.yaw = 3.14159265f;     // the cabin's: from the nose to the back
        while (aboard >= 0 && t < out - 24 && game::player_craft(s.reg, s.player).y > 2.0) step(walk);
        const game::CraftPlace at = game::player_craft(s.reg, s.player);
        const int free = game::nearest_free_seat(seats, game::craft_key(c), game::k_craft_riders, at.x, at.y, true);
        o = game::join_flight(craft, c, free, t);
        std::snprintf(buf, sizeof buf, "aboard after %.1f s, in the cabin after %.1f, %.1f before the gate shuts; seat %d", aboard, t - start, out - 24 - t, free);
        check(aboard > 0 && at.craft == c && at.y < 2.1 && o && o->walks, "from the lounge to a seat on foot", buf);
        if (!o) return;
        const double fly = craft.leg(c, game::CraftPhase::Out);
        game::sit(s.reg, s.player, nullptr, &craft, o->seat);
        game::strap_in(s.reg, s.player);
        bool stayed = true;
        while (t < o->out + fly + 20) {
            step({});
            stayed = stayed && game::player_craft(s.reg, s.player).craft == c && game::player_seat(s.reg, s.player) == o->seat;
            if (freed < 0 && !game::player_held(s.reg, s.player)) freed = t - o->out - fly;
        }
        std::snprintf(buf, sizeof buf, "%s, let go %.1f s after landing", stayed ? "in the seat all the way" : "out of the seat", freed);
        check(stayed && freed > 1 && freed < 15, "strapped in until the pad", buf);

        // Up, along the aisle and out over the ramp.
        game::stand(s.reg, s.player, nullptr, &craft, m.radius);
        walk.yaw = 0;
        const double up = t;
        while (t < up + 12 && game::player_craft(s.reg, s.player).craft >= 0) step(walk);
        const game::PlayerView v = s.view();
        const world::LandingPad& pad = m.pads[static_cast<size_t>(craft.pad(c))];
        const double away = std::hypot(world::wrap_dx(v.x - pad.x), v.y - pad.y);
        std::snprintf(buf, sizeof buf, "off after %.1f s, %.1f m from the pad's middle, %.2f m over it", t - up, away, v.alt - pad.alt);
        check(game::player_craft(s.reg, s.player).craft < 0 && away < 14 && std::fabs(v.alt - pad.alt) < 1.5, "getting off", buf);
    }

    // -- Every way through what the people in the hub say ----------------------------------------
    // Every answer from every state there is: where it is and what marks there are. It goes back to the same question
    // only with one less to ask, so there are not many.
    {
        std::set<std::string> lines;
        std::string           bad;
        int                   ends = 0, most = 0;
        double                longest = 0, shortest = 1e9;
        const auto explore = [&](const game::TalkScene& scene, const std::string& from, const std::set<std::string>& marks, const auto& at_end) {
            std::set<std::string>            seen;
            std::vector<std::vector<size_t>> todo{{}};
            while (!todo.empty() && seen.size() < 20000) {
                const std::vector<size_t> take = todo.back();
                todo.pop_back();
                game::Story st;
                st.marks = marks;
                st.words = {{"job", "A & 1st"}, {"flat", "B & 2nd"}};
                game::Talk t;
                t.start(scene, st, from);
                size_t k    = 0;
                double real = 0;
                for (; t.active() && real < 900; real += 0.1) {
                    t.update(0.1, 0, 0);
                    if (!t.active()) break;
                    if (!t.line().empty()) lines.insert(scene.name + "/" + t.line_name());
                    const auto open = t.answers();
                    if (open.empty()) continue;
                    if (t.line().empty()) bad += " " + t.node() + " (asks out of nothing)";
                    most = std::max(most, static_cast<int>(open.size()));
                    real += 2.0;
                    if (k < take.size()) {
                        t.pick(take[k++]);
                        continue;
                    }
                    std::string state = t.node() + "|" + t.line_name();
                    for (const auto& q : st.marks) state += "|" + q;
                    if (seen.insert(state).second)
                        for (size_t a = 0; a < open.size(); ++a) {
                            todo.push_back(take);
                            todo.back().push_back(a);
                        }
                    break;
                }
                if (t.active()) {
                    if (real >= 900) bad += " " + from + " (never ends)";
                    continue;
                }
                ++ends;
                at_end(st, real);
            }
        };
        for (const auto& scene : hub_scenes)
            for (const auto& p : hubs.people()) {
                if (scene.find(p.name) < 0) continue;
                const bool ruth = p.name == "ruth";
                explore(scene, p.name, {"arrived"}, [&](const game::Story& st, double real) {
                    if (!st.has("met_" + p.name) || !st.has("talked_" + p.name)) bad += " " + p.name + " (a stranger still)";
                    if (!ruth) return;
                    // Whatever is said, the player leaves with what the story needs: the job, the flat and an opinion.
                    longest = std::max(longest, real), shortest = std::min(shortest, real);
                    std::set<std::string> ids;
                    for (const auto& c : st.claims) ids.insert(c.id);
                    for (const char* id : {"moved", "accidents", "order", "flat"})
                        if (!ids.count(id)) bad += std::string(" ruth (no ") + id + ")";
                    for (const char* mark : {"work_order_1", "staying", "plans", "move"})
                        if (!st.has(mark)) bad += std::string(" ruth (no ") + mark + ")";
                });
                explore(scene, p.name + "_again", {"arrived", "met_" + p.name, "talked_" + p.name}, [](const game::Story&, double) {});
                if (ruth) explore(scene, "ruth_again", {"arrived", "met_ruth", "work_order_1_done"}, [](const game::Story&, double) {});
            }
        size_t written = 0;
        for (const auto& scene : hub_scenes)
            for (const auto& n : scene.nodes) {
                for (const auto& q : n.steps)
                    if (q.kind == game::TalkScene::Step::Kind::Line && ++written && !lines.count(scene.name + "/" + q.name)) bad += " " + q.name + " (never)";
            }
        std::snprintf(buf, sizeof buf, "%zu lines, %d ways to the end of them, at most %d answers; the arrival %.0f to %.0f s%s%s", written, ends, most, shortest, longest,
                      bad.empty() ? "" : "; bad:", bad.substr(0, 300).c_str());
        check(bad.empty() && most <= 6 && ends > 100 && longest < 240, "every way through the hub's talks", buf);
    }

    // -- The guide of the ride in from Earth: each thing said when it is so, and done before the doors open --------------
    if (const auto guide = game::TalkScene::load(std::string(ASSETS_DIR) + "/story/guide.talk")) {
        const double open = game::k_approach + game::k_visit_lead + craft.leg(craft.ferry(), game::CraftPhase::Arrive);
        // From the start, and as somebody comes back to it who saved at `from`.
        double late = 0, over = 0;
        int    lines = 0, silent = 0;
        for (double from = 0; from <= *guide->nodes.back().at; from += 7.0) {
            game::Story st;
            game::Talk  t;
            std::string first, line;
            for (const auto& n : guide->nodes)
                if (first.empty() && n.at && *n.at >= from - 3.0) first = n.name;
            t.start(*guide, st, first);
            std::set<std::string> seen;
            for (double at = from; t.active() && at < 400; at += 0.05) {
                t.update(0.05, at, at);
                if (!t.active()) break;
                if (seen.insert(t.node()).second && t.node() != first)
                    late = std::max(late, at - *guide->nodes[static_cast<size_t>(guide->find(t.node()))].at);
                if (!t.line_name().empty() && t.line_name() != line) line = t.line_name(), lines += from == 0;
                if (!t.line().empty()) over = std::max(over, at);
            }
            silent += line.empty();
        }
        std::snprintf(buf, sizeof buf, "%d lines, none more than %.1f s behind its time; the last ends at %.0f s, the doors open at %.0f; %d places to come back to with nothing said",
                      lines, late, over, open, silent);
        check(lines >= 12 && late < 3.0 && over < open + 12 && !silent, "what the guide says on the way in", buf);
    } else check(false, "what the guide says on the way in", "doesn't read");

    // -- Every way through the scene ------------------------------------------------------
    const auto scene = game::TalkScene::load(std::string(ASSETS_DIR) + "/story/flight_down.talk");
    if (!scene) {
        check(false, "the opening scene", "doesn't read");
        return;
    }
    // Played as the game does, over and over, taking the answers listed in `take` and then the first; from each such
    // play, the ways that branch off after them.
    std::set<std::string> lines, nodes;
    int    ways = 0, cut = 0, twice = 0, crowd = 0;
    double done_by = 0, quiet = 1e9;
    std::set<std::string> before;       // what was done in the hub
    const auto play = [&](std::vector<size_t> take, double from, double pause, std::vector<size_t>& offered) {
        game::Story st;
        st.marks = before;
        game::Talk  t;
        t.start(*scene, st);
        size_t      k = 0;
        double      since = 0, talked_until = 0;
        std::string line, node;
        std::vector<std::string> said;
        for (double at = from; t.active() && at < 400; at += 0.1) {
            t.update(0.1, at, o->out + at);
            if (!t.active()) break;
            if (t.line_name() != line) {
                line = t.line_name();
                if (!line.empty()) {
                    lines.insert(line);
                    if (std::find(said.begin(), said.end(), line) != said.end()) ++twice;
                    said.push_back(line);
                }
            }
            nodes.insert(t.node());
            if (!t.line().empty() && t.node() != "card") talked_until = at;
            const auto open = t.answers();
            if (open.empty()) {
                since = 0;
                continue;
            }
            if (open.size() > 4) ++crowd;
            if ((since += 0.1) < pause) continue;
            since = 0;
            const size_t a = k < take.size() ? take[k] : 0;
            if (k >= take.size()) offered.push_back(open.size());
            ++k;
            t.pick(a);
        }
        // Everything got said, but what the pad cuts off.
        const std::string last = said.empty() ? "" : said.back();
        if (last.rfind("card", 0) != 0 || !st.has("met_him")) ++cut;
        done_by = std::max(done_by, talked_until);
        quiet   = std::min(quiet, 187 - talked_until);
        ++ways;
    };
    // Quick on the gangway and quick to answer; and put in the seat at the last moment, and slow.
    // The one at the window, having asked in the hub about people who move away, and the other not.
    for (const auto& [from, pause] : {std::pair{-62.0, 2.0}, std::pair{-26.0, 6.0}}) {
        before = from < -30 ? std::set<std::string>{"at_window", "asked_hanne_away"} : std::set<std::string>{};
        std::function<void(std::vector<size_t>)> branch = [&](std::vector<size_t> take) {
            std::vector<size_t> offered;
            play(take, from, pause, offered);
            for (size_t k = 0; k < offered.size(); ++k) {
                for (size_t a = 1; a < offered[k]; ++a) {
                    std::vector<size_t> next = take;
                    next.insert(next.end(), k, 0);
                    next.push_back(a);
                    branch(next);
                }
            }
        };
        branch({});
        std::snprintf(buf, sizeof buf, "seated at %.0f s, %.0f s to answer: %d ways, the last word before the pad at %.0f s, %d cut short", from, pause, ways, done_by, cut);
        check(ways > 500 && cut == 0 && twice == 0 && crowd == 0 && done_by < 186.5, "the opening, every way through", buf);
        ways = 0;
        done_by = 0;
    }
    size_t written = 0;
    std::string unsaid;
    for (const auto& n : scene->nodes) {
        if (!nodes.count(n.name)) unsaid += " " + n.name;
        for (const auto& q : n.steps)
            if (q.kind == game::TalkScene::Step::Kind::Line && ++written && !lines.count(q.name)) unsaid += " " + q.name;
    }
    std::snprintf(buf, sizeof buf, "%zu of %zu lines, %zu of %zu nodes%s%s", lines.size(), written, nodes.size(), scene->nodes.size(), unsaid.empty() ? "" : "; never:",
                  unsaid.c_str());
    check(unsaid.empty(), "every line can be heard", buf);

    // Somebody who answers nothing still gets the card, and a held clock holds nothing else up.
    {
        game::Story st;
        game::Talk  t;
        t.start(*scene, st);
        double at = -30, real = 0;
        for (; t.active() && real < 400; real += 0.1, at = std::min(at + 0.1, 200.0)) t.update(0.1, at, at);
        std::snprintf(buf, sizeof buf, "over after %.0f s, %zu claims kept, %s", real, st.claims.size(), st.has("met_him") ? "his name known" : "his name unknown");
        check(!t.active() && st.has("met_him") && !st.claims.empty(), "the opening, not a word said", buf);
    }
}
