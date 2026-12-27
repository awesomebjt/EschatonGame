#include "game/talk.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace game {

namespace {

constexpr double k_answers_after = 0.7;     // s: a line is seen to be said before one is asked to answer it

std::string_view trim(std::string_view s)
{
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

bool starts(std::string_view s, std::string_view with) { return s.substr(0, with.size()) == with; }

// Takes "[...]" off the end of s, if it ends in one.
std::string take_when(std::string_view& s)
{
    s = trim(s);
    if (s.empty() || s.back() != ']') return {};
    const size_t k = s.rfind('[');
    if (k == std::string_view::npos) return {};
    const std::string when(trim(s.substr(k + 1, s.size() - k - 2)));
    s = trim(s.substr(0, k));
    return when;
}

} // namespace

// -- What is remembered ------------------------------------------------------

bool Story::has(std::string_view mark) const
{
    const auto k = marks.lower_bound(std::string(mark));
    if (k != marks.end() && *k == mark) return true;
    const std::string kind = std::string(mark) + "_";
    const auto        q    = marks.lower_bound(kind);
    return q != marks.end() && starts(*q, kind);
}

bool Story::holds(std::string_view when) const
{
    while (!when.empty()) {
        const size_t     k    = when.find(',');
        std::string_view one  = trim(when.substr(0, k));
        when                  = k == std::string_view::npos ? std::string_view{} : when.substr(k + 1);
        const bool       want = !starts(one, "not ");
        if (!want) one = trim(one.substr(4));
        if (has(one) != want) return false;
    }
    return true;
}

std::string Story::fill(std::string_view text) const
{
    std::string out;
    while (!text.empty()) {
        const size_t a = text.find('{'), b = a == std::string_view::npos ? a : text.find('}', a);
        out += text.substr(0, b == std::string_view::npos ? b : a);
        if (b == std::string_view::npos) break;
        const auto w = words.find(std::string(text.substr(a + 1, b - a - 1)));
        out += w != words.end() ? w->second : "somewhere aboard";       // a world without such a place
        text.remove_prefix(b + 1);
    }
    return out;
}

void Story::note(Claim c)
{
    for (const Claim& k : claims)
        if (c.id.empty() ? k.text == c.text : k.id == c.id) return;
    claims.push_back(std::move(c));
}

const std::string& Story::teller(const Claim& c) const
{
    return c.stranger.empty() || has("met_" + c.tag) ? c.who : c.stranger;
}

// -- Reading a scene -----------------------------------------------------------

int TalkScene::find(std::string_view node) const
{
    for (size_t k = 0; k < nodes.size(); ++k)
        if (nodes[k].name == node) return static_cast<int>(k);
    return -1;
}

std::optional<TalkScene> TalkScene::parse(std::string_view text, std::string& error)
{
    TalkScene s;
    int       number = 0, last_speaker = 0;
    const auto fail = [&](const std::string& why) {
        error = "line " + std::to_string(number) + ": " + why;
        return std::nullopt;
    };
    while (!text.empty()) {
        const size_t     nl = text.find('\n');
        std::string_view l  = trim(text.substr(0, nl));
        text                = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
        ++number;
        if (l.empty() || starts(l, "//")) continue;
        if (starts(l, "scene ")) {
            s.name = trim(l.substr(6));
            continue;
        }
        if (l == "waits" && s.nodes.empty()) {
            s.waits = true;
            continue;
        }
        if (l.front() == '#') {
            std::istringstream in{std::string(l.substr(1))};
            Node               n;
            std::string        word;
            in >> n.name;
            while (in >> word) {
                if (word == "always") n.always = true;
                else if (word.size() > 1 && word[0] == '@') n.at = std::atof(word.c_str() + 1);
                else return fail("\"" + word + "\" in a node's heading");
            }
            if (n.name.empty()) return fail("a node without a name");
            if (s.find(n.name) >= 0) return fail("a second node called " + n.name);
            if (n.always && !n.at) return fail("a node that always comes needs its time");
            s.nodes.push_back(std::move(n));
            continue;
        }
        if (s.nodes.empty()) {
            // him = Thad Martin (The man in the next seat)
            const size_t eq = l.find('=');
            if (eq == std::string_view::npos) return fail("neither a speaker nor a node");
            Speaker          who;
            std::string_view names = trim(l.substr(eq + 1));
            who.tag                = trim(l.substr(0, eq));
            if (const size_t k = names.find('('); k != std::string_view::npos && names.back() == ')') {
                who.stranger = trim(names.substr(k + 1, names.size() - k - 2));
                names        = trim(names.substr(0, k));
            }
            who.name = names;
            s.speakers.push_back(std::move(who));
            continue;
        }
        Node& n = s.nodes.back();
        if (n.end || !n.to.empty()) return fail("something after the end of " + n.name);
        if (l == "end") {
            n.end = true;
        } else if (starts(l, "-> ")) {
            n.to = trim(l.substr(3));
        } else if (starts(l, "- ")) {
            const size_t arrow = l.rfind("->");
            if (arrow == std::string_view::npos) return fail("an answer that leads nowhere");
            Answer a;
            a.to              = trim(l.substr(arrow + 2));
            std::string_view b = trim(l.substr(2, arrow - 2));
            for (size_t k; (k = b.rfind(' ')) != std::string_view::npos && b[k + 1] == '+'; b = trim(b.substr(0, k)))
                a.marks.emplace_back(b.substr(k + 2));
            a.when = take_when(b);
            a.text = b;
            if (a.text.empty()) return fail("an answer without words");
            n.answers.push_back(std::move(a));
        } else if (!n.answers.empty()) {
            return fail("something said after the answers of " + n.name);
        } else if (l.front() == '+') {
            Step q;
            q.kind = Step::Kind::Mark;
            q.text = l.substr(1);
            n.steps.push_back(std::move(q));
        } else if (starts(l, "claim ") || starts(l, "found ")) {
            // claim (id) him: He sells gauges.
            Step q;
            q.kind             = l.front() == 'c' ? Step::Kind::Claim : Step::Kind::Found;
            q.speaker          = last_speaker;
            std::string_view b = trim(l.substr(6));
            if (starts(b, "(")) {
                const size_t k = b.find(')');
                if (k == std::string_view::npos) return fail("an id that isn't closed");
                q.name = trim(b.substr(1, k - 1));
                b      = trim(b.substr(k + 1));
            }
            for (size_t k = 0; k < s.speakers.size(); ++k)
                if (starts(b, s.speakers[k].tag + ": ")) {
                    q.speaker = static_cast<int>(k);
                    b         = trim(b.substr(s.speakers[k].tag.size() + 2));
                    break;
                }
            q.text = b;
            if (q.text.empty()) return fail("nothing to write down");
            n.steps.push_back(std::move(q));
        } else {
            const size_t colon = l.find(": ");
            const size_t gap   = l.find(' ');
            if (colon == std::string_view::npos || gap > colon) return fail("not something this format has");
            Step q;
            q.text                 = trim(l.substr(colon + 2));
            std::string_view label = l.substr(gap + 1, colon - gap - 1);
            q.when                 = take_when(label);
            q.name                 = trim(label);
            q.speaker              = -1;
            for (size_t k = 0; k < s.speakers.size(); ++k)
                if (s.speakers[k].tag == l.substr(0, gap)) q.speaker = static_cast<int>(k);
            if (q.speaker < 0) return fail("nobody is called " + std::string(l.substr(0, gap)));
            for (const Node& o : s.nodes)
                for (const Step& p : o.steps)
                    if (p.kind == Step::Kind::Line && p.name == q.name) return fail("a second line called " + q.name);
            last_speaker = q.speaker;
            n.steps.push_back(std::move(q));
        }
    }
    if (s.nodes.empty()) return fail("no nodes");
    for (const Node& n : s.nodes) {
        if (n.answers.empty() && n.to.empty() && !n.end) return fail(n.name + " leads nowhere");
        if (!n.answers.empty() && (n.end || !n.to.empty())) return fail(n.name + " has answers and goes on without them");
        if (!n.to.empty() && s.find(n.to) < 0) return fail(n.name + " leads to " + n.to + ", which isn't there");
        for (const Answer& a : n.answers)
            if (s.find(a.to) < 0) return fail(n.name + " leads to " + a.to + ", which isn't there");
    }
    return s;
}

std::optional<TalkScene> TalkScene::load(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "story: can't read %s\n", path.c_str());
        return std::nullopt;
    }
    std::stringstream all;
    all << in.rdbuf();
    std::string error;
    auto        s = parse(all.str(), error);
    if (!s) std::fprintf(stderr, "story: %s: %s\n", path.c_str(), error.c_str());
    return s;
}

// -- Saying it -------------------------------------------------------------------

double Talk::reading_time(std::string_view line)
{
    const auto words = 1 + std::count(line.begin(), line.end(), ' ');
    return 1.2 + static_cast<double>(words) / 2.6;
}

void Talk::start(TalkScene scene, Story& story, std::string_view node)
{
    m_scene = std::move(scene);
    m_story = &story;
    m_visited.assign(m_scene.nodes.size(), false);
    const int first = node.empty() ? 0 : std::max(0, m_scene.find(node));
    // Come in on in the middle, what was to be said before that has been.
    if (const auto& at = m_scene.nodes[static_cast<size_t>(first)].at)
        for (size_t k = 0; k < m_scene.nodes.size(); ++k)
            if (m_scene.nodes[k].at && *m_scene.nodes[k].at < *at) m_visited[k] = true;
    begin(first);
}

bool Talk::says_nothing(int node) const
{
    const TalkScene::Node& n = m_scene.nodes[static_cast<size_t>(node)];
    return !n.at && !n.answers.empty()
        && std::none_of(n.steps.begin(), n.steps.end(), [&](const TalkScene::Step& q) { return q.kind == TalkScene::Step::Kind::Line && m_story->holds(q.when); });
}

void Talk::begin(int node, bool keep_line)
{
    m_node    = node;
    m_step    = 0;
    m_waiting = m_scene.nodes[static_cast<size_t>(node)].at.has_value();
    m_said    = false;
    m_visited[static_cast<size_t>(node)] = true;
    if (keep_line) return;
    m_shown = m_left = 0;
    m_line.clear();
    m_line_name.clear();
}

// On to the next line that is said, doing what lies between; or to the end of the node.
void Talk::step(double clock)
{
    const TalkScene::Node& n = m_scene.nodes[static_cast<size_t>(m_node)];
    while (m_step < n.steps.size()) {
        const TalkScene::Step& q = n.steps[m_step];
        if (q.kind == TalkScene::Step::Kind::Line) {
            if (!m_story->holds(q.when)) {
                ++m_step;
                continue;
            }
            if (m_left > 0) return;
            ++m_step;
            m_speaker   = q.speaker;
            m_line      = m_story->fill(q.text);
            m_line_name = q.name;
            m_shown     = 0;
            m_left      = m_scene.waits ? 1e9 : reading_time(m_line);
            continue;       // what follows it up to the next line is done as it is said
        }
        if (q.kind == TalkScene::Step::Kind::Mark) {
            m_story->marks.insert(q.text);
        } else if (q.kind == TalkScene::Step::Kind::Found) {
            m_story->note({Claim::Kind::Seen, q.name, m_story->fill(q.text), {}, {}, {}, clock});
        } else {
            const TalkScene::Speaker& who = m_scene.speakers[static_cast<size_t>(q.speaker)];
            m_story->note({Claim::Kind::Said, q.name, m_story->fill(q.text), who.name, who.stranger, who.tag, clock});
        }
        ++m_step;
    }
    m_said = true;
}

void Talk::update(double dt, double at, double clock)
{
    if (!active()) return;
    m_shown += dt;
    m_left = std::max(0.0, m_left - dt);
    // A node that always comes cuts the rest short, but not a line that is being read.
    if (m_left <= 0)
        for (size_t k = 0; k < m_scene.nodes.size(); ++k)
            if (m_scene.nodes[k].always && !m_visited[k] && at >= *m_scene.nodes[k].at) begin(static_cast<int>(k));
    // A few nodes may pass in one go, if they have nothing to say; never all of them.
    for (size_t guard = 0; guard <= m_scene.nodes.size(); ++guard) {
        const TalkScene::Node& n = m_scene.nodes[static_cast<size_t>(m_node)];
        if (m_waiting) {
            if (at < *n.at) return;
            m_waiting = false;
        }
        step(clock);
        if (!m_said || !n.answers.empty()) return;
        // On to one that says nothing at once: its answers are to the line on show.
        const int next = n.end ? -1 : m_scene.find(n.to);
        if (next >= 0 && !m_line.empty() && says_nothing(next)) {
            begin(next, true);
            continue;
        }
        if (m_left > 0) return;
        if (n.end) {
            stop();
            m_line.clear();
            return;
        }
        begin(next);
    }
}

std::string Talk::speaker() const
{
    if (m_line.empty()) return {};
    const TalkScene::Speaker& who = m_scene.speakers[static_cast<size_t>(m_speaker)];
    return who.stranger.empty() || m_story->has("met_" + who.tag) ? who.name : who.stranger;
}

std::vector<const TalkScene::Answer*> Talk::answers() const
{
    std::vector<const TalkScene::Answer*> out;
    if (!active() || m_waiting || !m_said || m_shown < k_answers_after) return out;
    for (const TalkScene::Answer& a : m_scene.nodes[static_cast<size_t>(m_node)].answers)
        if (m_story->holds(a.when)) out.push_back(&a);
    return out;
}

void Talk::pick(size_t answer)
{
    const auto open = answers();
    if (answer >= open.size()) return;
    for (const std::string& m : open[answer]->marks) m_story->marks.insert(m);
    begin(m_scene.find(open[answer]->to));
}

void Talk::go_on()
{
    if (active() && !m_line.empty() && m_shown > 0.25) m_left = 0;
}

bool Talk::waits() const
{
    return active() && m_scene.waits && !m_line.empty() && !(m_said && !m_scene.nodes[static_cast<size_t>(m_node)].answers.empty());
}

const std::string& Talk::node() const
{
    static const std::string none;
    return active() ? m_scene.nodes[static_cast<size_t>(m_node)].name : none;
}

} // namespace game
