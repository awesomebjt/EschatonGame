#include "game/notebook.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace game {

namespace {

std::string_view trim(std::string_view s)
{
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

} // namespace

std::optional<std::vector<Notebook::Pair>> Notebook::parse(std::string_view text, std::string& error)
{
    std::vector<Pair> out;
    int               number = 0;
    while (!text.empty()) {
        const size_t     nl = text.find('\n');
        std::string_view l  = trim(text.substr(0, nl));
        text                = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
        ++number;
        if (l.empty() || l.substr(0, 2) == "//") continue;
        // log + tag: What was he paid for? +doubt_log
        const size_t colon = l.find(": "), plus = l.find(" + ");
        if (colon == std::string_view::npos || plus == std::string_view::npos || plus > colon) {
            error = "line " + std::to_string(number) + ": not \"one + other: what it makes one ask\"";
            return std::nullopt;
        }
        Pair p;
        p.a                = trim(l.substr(0, plus));
        p.b                = trim(l.substr(plus + 3, colon - plus - 3));
        std::string_view b = trim(l.substr(colon + 2));
        for (size_t k; (k = b.rfind(' ')) != std::string_view::npos && b[k + 1] == '+'; b = trim(b.substr(0, k))) p.marks.emplace_back(b.substr(k + 2));
        p.text = b;
        if (p.a.empty() || p.b.empty() || p.text.empty()) {
            error = "line " + std::to_string(number) + ": something is missing";
            return std::nullopt;
        }
        out.push_back(std::move(p));
    }
    return out;
}

bool Notebook::load(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "story: can't read %s\n", path.c_str());
        return false;
    }
    std::stringstream all;
    all << in.rdbuf();
    std::string error;
    auto        p = parse(all.str(), error);
    if (!p) std::fprintf(stderr, "story: %s: %s\n", path.c_str(), error.c_str());
    else m_pairs = std::move(*p);
    return p.has_value();
}

void Notebook::select(int step, const Story& story)
{
    const int n = static_cast<int>(story.claims.size());
    selected    = n == 0 ? 0 : static_cast<size_t>(std::clamp(static_cast<int>(selected) + step, 0, n - 1));
}

bool Notebook::compare(Story& story, std::string_view a, std::string_view b, double clock, std::string* text)
{
    const auto has = [&](std::string_view id) {
        return std::any_of(story.claims.begin(), story.claims.end(), [&](const Claim& c) { return c.id == id && c.kind != Claim::Kind::Thought; });
    };
    if (!has(a) || !has(b)) return false;
    for (const Pair& p : m_pairs) {
        if (!((p.a == a && p.b == b) || (p.a == b && p.b == a))) continue;
        for (const std::string& m : p.marks) story.marks.insert(m);
        story.note({Claim::Kind::Thought, {}, p.text, {}, {}, {}, clock});
        if (text) *text = p.text;
        return true;
    }
    return false;
}

std::string Notebook::pick(Story& story, double clock)
{
    if (selected >= story.claims.size()) return {};
    const int s = static_cast<int>(selected);
    if (held == s) {
        held = -1;
        return {};
    }
    if (story.claims[selected].kind == Claim::Kind::Thought) return "That is what you made of it. Pick something you saw or were told.";
    if (held < 0 || held >= static_cast<int>(story.claims.size())) {
        held = s;
        return {};
    }
    std::string text;
    const bool  met = compare(story, story.claims[static_cast<size_t>(held)].id, story.claims[selected].id, clock, &text);
    held            = -1;
    if (!met) return "You can't see what those two have to do with each other.";
    // To where it is written.
    for (size_t k = 0; k < story.claims.size(); ++k)
        if (story.claims[k].text == text) selected = k;
    return "Written down.";
}

} // namespace game
