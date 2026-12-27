// Conversations: the format, and the opening scene played through every way there is, against the flight it goes by.

#include <functional>
#include <map>
#include <set>

#include "game/craft.h"
#include "game/opening.h"
#include "game/seats.h"
#include "game/talk.h"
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
    const auto interior = world::load_hub_interior(std::string(ASSETS_DIR) + "/models/hub", names);
    game::HubSystem   hubs;
    game::CraftSystem craft;
    if (!shape || !interior || !hubs.create(m, *interior) || !craft.create(m, *shape, hubs)) {
        check(false, "the opening's flight", "the craft don't load");
        return;
    }
    const auto o = game::plan_opening(craft, hubs, 2, 1200.0, 76.0);
    if (!o) {
        check(false, "the opening's flight", "none");
        return;
    }
    const auto& seats = craft.shape().seats;
    const world::Seat &mine = seats[static_cast<size_t>(o->seat)], &his = seats[static_cast<size_t>(o->his_seat)];
    const double fly  = craft.leg(o->craft, game::CraftPhase::Out);
    const double noon = std::remainder(o->out + 0.5 * fly, 1200.0);
    const bool   side = mine.y == his.y && std::fabs(mine.x) > std::fabs(his.x) && mine.x * his.x > 0
                   && !game::seat_taken(game::craft_key(o->craft), o->seat, game::k_craft_riders)
                   && game::seat_taken(game::craft_key(o->craft), o->his_seat, game::k_craft_riders);
    std::snprintf(buf, sizeof buf, "craft %d at %.0f s, seats %d and %d, halfway %.0f s from noon, %.0f s down", o->craft, o->out, o->seat, o->his_seat, noon, fly);
    check(side && std::fabs(noon) < 150 && craft.phase(o->craft, o->start) == game::CraftPhase::Bay
              && craft.phase(o->craft, o->out + 1) == game::CraftPhase::Out
              && craft.phase(o->craft, o->out - 1) == game::CraftPhase::Drop && std::fabs(fly - 187) < 2,
          "the opening's flight", buf);

    // -- From the gate to the seat, and strapped in until the pad ------------------------
    {
        Sim s(cw, m);
        s.hubs = &hubs;
        hubs.clock = craft.clock = o->start;
        game::place_in_hub(s.reg, s.player, m.radius, hubs, o->gate.at);
        double t = o->start, aboard = -1, freed = -1;
        const auto step = [&](const game::PlayerInput& in) {
            t += 0.05;
            hubs.clock = craft.clock = t;
            game::update_player(s.reg, s.player, in, cw, s.frame, m.map_h, 0.05, nullptr, &hubs, &craft);
        };
        // Straight ahead at a walk, as one faces, and on down the aisle to the row.
        game::PlayerInput walk;
        walk.yaw     = static_cast<float>(o->gate.yaw);
        walk.forward = 1;
        while (t < o->out - 24 && aboard < 0) {
            step(walk);
            if (game::player_craft(s.reg, s.player).craft == o->craft) aboard = t - o->start;
        }
        walk.yaw = 3.14159265f;     // the cabin's: from the nose to the back
        while (aboard >= 0 && t < o->out - 24 && game::player_craft(s.reg, s.player).y > mine.y + 0.6) step(walk);
        const game::CraftPlace at = game::player_craft(s.reg, s.player);
        std::snprintf(buf, sizeof buf, "aboard after %.1f s, by the row after %.1f, %.1f before the gate shuts", aboard, t - o->start, o->out - 24 - t);
        check(aboard > 0 && at.craft == o->craft && std::fabs(at.y - mine.y) < 1.0 && o->out - 24 - t > 25, "boarding on foot", buf);

        game::sit(s.reg, s.player, nullptr, &craft, o->seat);
        game::strap_in(s.reg, s.player);
        bool stayed = true;
        while (t < o->out + fly + 20) {
            step({});
            stayed = stayed && game::player_craft(s.reg, s.player).craft == o->craft && game::player_seat(s.reg, s.player) == o->seat;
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
        const world::LandingPad& pad = m.pads[2];
        std::snprintf(buf, sizeof buf, "off after %.1f s, %.1f m from the pad's middle, %.2f m over it", t - up, std::hypot(v.x - pad.x, v.y - pad.y), v.alt - pad.alt);
        check(game::player_craft(s.reg, s.player).craft < 0 && std::hypot(v.x - pad.x, v.y - pad.y) < 14 && std::fabs(v.alt - pad.alt) < 1.5, "getting off", buf);
    }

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
    const auto play = [&](std::vector<size_t> take, double from, double pause, std::vector<size_t>& offered) {
        game::Story st;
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
    for (const auto& [from, pause] : {std::pair{-62.0, 2.0}, std::pair{-26.0, 6.0}}) {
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
