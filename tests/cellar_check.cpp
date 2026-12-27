// The cellars under the skyscrapers and their lifts, the first work order played through every way there is, and the
// notebook's pairs against what can come to be written in it.

#include <functional>
#include <map>
#include <set>

#include "game/cellars.h"
#include "game/notebook.h"
#include "game/talk.h"
#include "sim.h"

namespace {

using Kind = game::TalkScene::Step::Kind;

std::string story_file(const char* name) { return std::string(ASSETS_DIR) + "/story/" + name; }

} // namespace

void check_cellars(const world::WorldData& w, const physics::CollisionWorld& cw)
{
    char                   buf[512];
    const world::Manifest& m = w.manifest;
    game::Cellars          cellars;
    cellars.create(m, w.cellars);
    if (m.lobbies) {
        size_t lobbies = 0;
        for (const auto& t : w.lobbies) lobbies += t.size();
        std::snprintf(buf, sizeof buf, "%zu under %zu lobbies", cellars.count(), lobbies);
        check(cellars.count() == lobbies && lobbies > 0, "a cellar under every skyscraper", buf);
    }
    if (cellars.count() == 0) return;

    // -- Both ends of the lift, in one of every kind of lobby ---------------------------------
    {
        int         tried = 0, bad = 0;
        double      worst = 0;
        std::string which;
        for (size_t t = 0; t < w.lobbies.size(); ++t) {
            if (w.lobbies[t].empty()) continue;
            // The first and the middle one of the kind: two places, two headings.
            for (const size_t k : {size_t{0}, w.lobbies[t].size() / 2}) {
                const world::BridgeInstance& b = w.lobbies[t][k];
                const double x = (b.col + 0.5) * m.chunk_x + b.x, y = (b.row + 0.5) * m.chunk_y + b.y;
                const int    c = cellars.nearest(x, y);
                ++tried;
                bool ok = true;
                for (const bool down : {false, true}) {
                    const auto to = down ? cellars.car(c) : cellars.lobby(c);
                    Sim        s(cw, m);
                    s.place(to.x, to.y, to.alt + 0.02);
                    s.run(1.0);
                    const auto   v   = s.view();
                    const double off = std::hypot(world::wrap_dx(v.x - to.x), v.y - to.y) + std::fabs(v.alt - to.alt);
                    worst = std::max(worst, off);
                    const bool there = (cellars.in(v.x, v.y, v.alt + 1.65) == c) == down && cellars.in_car(c, v.x, v.y, v.alt + 1.65) == down;
                    ok = ok && off < 0.08 && v.grounded && there && s.worst_penetration < 0.02f;
                    if (!down) {
                        // Turned round, the lift's doors are what one looks at; facing out they aren't.
                        const double in[3] = {-std::sin(to.yaw), -std::cos(to.yaw), 0}, out[3] = {std::sin(to.yaw), std::cos(to.yaw), 0};
                        ok = ok && cellars.lift_in_view(v.x, v.y, v.alt + 1.65, in) == c && cellars.lift_in_view(v.x, v.y, v.alt + 1.65, out) < 0;
                    }
                    // Out of the car or away from the doors, the way one faces.
                    s.run(1.0, 1, 0, to.yaw);
                    const auto far = s.view();
                    ok = ok && std::hypot(world::wrap_dx(far.x - v.x), far.y - v.y) > 1.5;
                }
                if (!ok) {
                    ++bad;
                    if (which.size() < 200) which += " " + m.lobbies->types[t].name;
                }
            }
        }
        std::snprintf(buf, sizeof buf, "%d lobbies, %d bad%s, at most %.0f mm off", tried, bad, which.c_str(), 1000 * worst);
        check(bad == 0 && tried > 20, "the lift, above and below", buf);
    }

    // -- One can walk up to everything, and nothing lets one out --------------------------------
    const int c = cellars.nearest(0.5 * m.map_w, 0.5 * m.map_h);
    {
        const auto car = cellars.car(c);
        Sim        s(cw, m);
        s.place(car.x, car.y, car.alt + 0.02);
        s.run(0.5);
        std::map<std::string, bool> seen;
        for (const auto& [name, p] : m.cellars->types[0].points)
            if (p[3] > 0) seen[name] = false;
        // From points of a grid over the room that one can stand at, looking at each thing.
        const auto& room = m.cellars->types[0].room;
        const auto  at   = cellars.place(c, "car");
        const double sx = std::cos(car.yaw), sy = -std::sin(car.yaw);      // the way to the right of one who faces out
        int stood = 0;
        for (double a = 0.6; a < -room[1]; a += 0.7) {
            for (double b = room[0] + 0.4; b < room[3]; b += 0.7) {
                const double fwd = a + 0.95;
                const double x = at.x + std::sin(car.yaw) * fwd - sx * b, y = at.y + std::cos(car.yaw) * fwd - sy * b;
                std::vector<physics::Tri> tris;
                cw.gather(x, y, car.alt, 1.0f, tris);
                if (physics::capsule_penetration(tris, {}) > 0.01f) continue;
                ++stood;
                for (auto& [name, got] : seen) {
                    const auto   p  = cellars.place(c, name);
                    const double dx = world::wrap_dx(p.x - x), dy = p.y - y, dz = p.alt - (car.alt + 1.65), d = std::sqrt(dx * dx + dy * dy + dz * dz);
                    const double dir[3] = {dx / d, dy / d, dz / d};
                    if (cellars.point_in_view(c, x, y, car.alt + 1.65, dir) == name) got = true;
                }
            }
        }
        std::string missing;
        for (const auto& [name, got] : seen)
            if (!got) missing += " " + name;
        std::snprintf(buf, sizeof buf, "%zu things from %d places%s%s", seen.size(), stood, missing.empty() ? "" : ", out of reach:", missing.c_str());
        check(missing.empty() && seen.size() >= 10 && stood > 60, "a cellar's things in reach", buf);

        // At a run and jumping, at every wall.
        bool inside = true;
        for (int k = 0; k < 12; ++k) {
            const float yaw = static_cast<float>(car.yaw + k * 2.39996);
            for (int n = 0; n < 4; ++n) s.run(0.8, 1, 0, yaw, true, true);
            const auto v = s.view();
            inside = inside && cellars.in(v.x, v.y, v.alt + 1.0) == c && v.alt > car.alt - 0.05;
        }
        std::snprintf(buf, sizeof buf, "%s, %.1f mm into a wall at most", inside ? "never out" : "got out", 1000 * s.worst_penetration);
        check(inside && s.worst_penetration < 0.02f, "a cellar's walls", buf);
    }

    // -- The scene: every way of looking at things, in any order ---------------------------------
    const auto scene = game::TalkScene::load(story_file("first_cellar.talk"));
    std::string error;
    game::Notebook book;
    if (!scene || !book.load(story_file("notebook.pairs"))) {
        check(false, "the first work order", "doesn't read");
        return;
    }
    std::string no_node;
    for (const auto& [name, p] : m.cellars->types[0].points)
        if (p[3] > 0 && scene->find(name) < 0) no_node += " " + name;
    check(no_node.empty(), "something to say of each thing", no_node.empty() ? "all" : no_node.c_str());

    // The states that matter: the marks and what is written down. From each, look at each thing and give each answer.
    std::set<std::string> lines, nodes, ids, finished;
    std::set<std::string> known;
    std::vector<game::Story> todo;
    int stuck = 0, crowd = 0;
    const auto key = [](const game::Story& s) {
        std::string k;
        for (const auto& q : s.marks) k += q + ",";
        k += "|";
        std::set<std::string> c;
        for (const auto& q : s.claims) c.insert(q.id);
        for (const auto& q : c) k += q + ",";
        return k;
    };
    const auto keep = [&](const game::Story& s) {
        if (!known.insert(key(s)).second) return;
        for (const auto& q : s.claims) ids.insert(q.id);
        if (s.has("work_order_1_done")) finished.insert(s.has("signed_gauge") ? "gauge" : "part");
        todo.push_back(s);
    };
    // Plays one look, taking `take`'s answers and then the first; what else could be answered into `offered`.
    const auto look = [&](game::Story s, const std::string& node, const std::vector<size_t>& take, std::vector<size_t>& offered) {
        game::Talk t;
        t.start(*scene, s, node);
        size_t k = 0;
        double at = 0;
        for (; t.active() && at < 120; at += 0.25) {
            t.update(0.25, 0, 0);
            if (!t.active()) break;
            nodes.insert(t.node());
            if (!t.line_name().empty()) lines.insert(t.line_name());
            const auto open = t.answers();
            if (open.empty()) {
                if (at > 0.5 && t.waits()) t.go_on();
                continue;
            }
            if (open.size() > 4) ++crowd;
            const size_t a = k < take.size() ? take[k] : open.size() - 1;      // the last is always to leave it
            if (k >= take.size()) offered.push_back(open.size());
            ++k;
            t.pick(a);
        }
        if (t.active()) ++stuck;
        keep(s);
    };
    {
        game::Story              fresh;
        std::vector<size_t>      offered;
        look(fresh, "order", {}, offered);
    }
    int looks = 0;
    while (!todo.empty() && known.size() < 200000) {
        const game::Story s = std::move(todo.back());
        todo.pop_back();
        for (const auto& [name, p] : m.cellars->types[0].points) {
            if (scene->find(name) < 0) continue;
            std::function<void(std::vector<size_t>)> branch = [&](std::vector<size_t> take) {
                std::vector<size_t> offered;
                look(s, name, take, offered);
                ++looks;
                if (offered.empty() || take.size() > 5) return;
                for (size_t a = 0; a + 1 < offered[0]; ++a) {
                    std::vector<size_t> next = take;
                    next.push_back(a);
                    branch(next);
                }
            };
            branch({});
        }
    }
    std::snprintf(buf, sizeof buf, "%zu states, %d looks, %d that don't end, %d crowded, signed for %zu ways", known.size(), looks, stuck, crowd, finished.size());
    check(stuck == 0 && crowd == 0 && finished.size() == 2 && known.size() < 200000, "the first work order, every way", buf);
    std::string unsaid;
    size_t      written = 0;
    for (const auto& n : scene->nodes) {
        if (!nodes.count(n.name) && !n.steps.empty()) unsaid += " " + n.name;
        for (const auto& q : n.steps)
            if (q.kind == Kind::Line && ++written && !lines.count(q.name)) unsaid += " " + q.name;
    }
    std::snprintf(buf, sizeof buf, "%zu of %zu lines%s%s", lines.size(), written, unsaid.empty() ? "" : "; never:", unsaid.c_str());
    check(unsaid.empty(), "every line of it can be read", buf);

    // -- The notebook -------------------------------------------------------------------------
    const auto flight  = game::TalkScene::load(story_file("flight_down.talk"));
    const auto arrival = game::TalkScene::load(story_file("arrival.talk")), lounge = game::TalkScene::load(story_file("lounge.talk"));
    // The {words} in what is said and written are ones that main.cpp has a place for; an answer has none, as they aren't filled in.
    std::string odd;
    int         filled = 0;
    for (const auto* t : {&scene, &flight, &arrival, &lounge})
        for (size_t n = 0; *t && n < (*t)->nodes.size(); ++n) {
            for (const auto& q : (*t)->nodes[n].steps)
                for (size_t k = q.text.find('{'); k != std::string::npos; k = q.text.find('{', k + 1)) {
                    const std::string word = q.text.substr(k + 1, q.text.find('}', k) - k - 1);
                    if (word == "job" || word == "flat" || word == "diner") ++filled;
                    else odd += " " + word;
                }
            for (const auto& q : (*t)->nodes[n].answers)
                if (q.text.find('{') != std::string::npos) odd += " " + q.text;
        }
    game::Story told;
    told.words = {{"flat", "Here & There"}};
    const bool fills = told.fill("At {flat}, {nowhere}. {") == "At Here & There, somewhere aboard. {";
    std::snprintf(buf, sizeof buf, "%d filled in%s%s", filled, odd.empty() ? "" : "; unknown:", odd.c_str());
    check(odd.empty() && filled >= 3 && fills, "the places the scenes name", buf);
    for (const auto* t : {&flight, &arrival, &lounge})
        for (size_t k = 0; *t && k < (*t)->nodes.size(); ++k)
            for (const auto& q : (*t)->nodes[k].steps)
                if ((q.kind == Kind::Claim || q.kind == Kind::Found) && !q.name.empty()) ids.insert(q.name);
    std::string           unknown;
    std::set<std::string> paired;
    for (const auto& p : book.pairs()) {
        paired.insert(p.a);
        paired.insert(p.b);
        if (!ids.count(p.a)) unknown += " " + p.a;
        if (!ids.count(p.b)) unknown += " " + p.b;
    }
    std::string idle;
    for (const auto& i : ids)
        if (!i.empty() && !paired.count(i)) idle += " " + i;
    std::snprintf(buf, sizeof buf, "%zu pairs of %zu entries%s%s; with nothing to be set against:%s", book.pairs().size(), ids.size(), unknown.empty() ? "" : ", never written:",
                  unknown.c_str(), idle.empty() ? " none" : idle.c_str());
    check(unknown.empty() && !book.pairs().empty(), "the notebook's pairs", buf);

    {
        game::Story s;
        s.note({game::Claim::Kind::Said, "gauges", "He sells gauges.", "Thad Martin", "The man in the suit", "him", 0});
        s.note({game::Claim::Kind::Seen, "frost", "White with frost.", {}, {}, {}, 1});
        s.note({game::Claim::Kind::Said, "order", "4 degrees.", "The Corporation", {}, "office", 2});
        s.note({game::Claim::Kind::Seen, "frost", "White with frost.", {}, {}, {}, 3});
        const bool once     = s.claims.size() == 3;
        const bool stranger = s.teller(s.claims[0]) == "The man in the suit";
        s.marks.insert("met_him");
        const bool named = s.teller(s.claims[0]) == "Thad Martin";
        const bool wrong = [&] {
            book.selected = 0, book.held = -1;
            book.pick(s, 4);
            book.selected = 1;
            return !book.pick(s, 4).empty() && s.claims.size() == 3 && book.held < 0;
        }();
        const bool right = [&] {
            book.selected = 1;
            book.pick(s, 5);
            const bool held = book.held == 1;
            book.selected   = 2;
            book.pick(s, 5);
            return held && s.claims.size() == 4 && s.claims[3].kind == game::Claim::Kind::Thought && book.selected == 3 && s.has("solved_gauge");
        }();
        book.selected = 1, book.held = -1;
        book.pick(s, 6);
        book.selected = 2;
        book.pick(s, 6);
        const bool again = s.claims.size() == 4;
        const bool bad = !game::Notebook::parse("a b: c\n", error) && !game::Notebook::parse("a + b:\n", error);
        std::snprintf(buf, sizeof buf, "written once %d, a stranger until named %d%d, a wrong pair %d, a right one %d, once %d, bad files refused %d", once, stranger, named, wrong,
                      right, again, bad);
        check(once && stranger && named && wrong && right && again && bad, "setting one entry against another", buf);
    }
}
