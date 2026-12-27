#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "game/talk.h"

namespace game {

// The notebook on the tablet: everything in Story::claims, and what the player makes of it by setting one entry against
// another (assets/story/notebook.pairs; the format: docs/story/01-the-flight-down.md). It never says who is right, only
// what two entries have to do with each other.
class Notebook
{
public:
    // What two entries together make one ask. Given either way round.
    struct Pair
    {
        std::string a, b, text;
        std::vector<std::string> marks;
    };
    static std::optional<std::vector<Pair>> parse(std::string_view text, std::string& error);
    bool load(const std::string& path);         // says why not on stderr
    const std::vector<Pair>& pairs() const { return m_pairs; }

    size_t selected = 0;                        // among the claims
    int    held     = -1;                       // the one set aside to be compared, or -1

    void select(int step, const Story& story);
    // What picking the selected entry does: holds it, lets go of it, or sets it against the held one. What came of it,
    // for the player; empty for the first two.
    std::string pick(Story& story, double clock);
    // Sets two entries against each other by their ids: whether they had to do with each other.
    bool compare(Story& story, std::string_view a, std::string_view b, double clock, std::string* text = nullptr);

private:
    std::vector<Pair> m_pairs;
};

} // namespace game
