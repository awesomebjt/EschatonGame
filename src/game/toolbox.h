#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "game/talk.h"
#include "game/thrown.h"

namespace game {

// What the player gathers intelligence with (docs/decisions/0051-tools-from-friends.md). Each comes from somebody, who gives it in a
// conversation by leaving its mark: `+has_wingsuit`. The marks are the story's, so a saved game has them.
enum class Tool : uint8_t { Wingsuit, HeatCamera, Telescope, Antenna, count };

inline constexpr size_t k_tools = static_cast<size_t>(Tool::count);

struct ToolSpec
{
    const char* key;        // the console's name for it
    const char* name;
    const char* mark;       // the story's, once it is the player's
    bool        built;      // there is something to do with it yet
};

inline constexpr std::array<ToolSpec, k_tools> k_tool_specs{{
    {"wingsuit", "wingsuit", "has_wingsuit", true},
    {"heat_camera", "heat camera", "has_heat_camera", false},
    {"telescope", "telescope", "has_telescope", false},
    {"antenna", "directional antenna", "has_antenna", false},
}};

inline constexpr const ToolSpec& spec(Tool t) { return k_tool_specs[static_cast<size_t>(t)]; }

// Whether the story has got to where the ferry to the other cylinder takes the player (docs/decisions/0052-the-ferry.md): once
// they have their first tool, the heat camera from their flat. With no story under way it always does.
inline bool ferry_open(const Story& story) { return story.marks.empty() || story.has(spec(Tool::HeatCamera).mark); }

// What one can have in hand, in the order of the number keys: the tools one holds (the wingsuit is worn), then what there is to
// throw. A key always means the same thing, whichever tools the player has yet.
inline constexpr std::array<Tool, 3> k_handheld{Tool::HeatCamera, Tool::Telescope, Tool::Antenna};
inline constexpr int k_hand_throw = static_cast<int>(k_handheld.size());                    // the first to throw
inline constexpr int k_hand       = k_hand_throw + k_thrown_to_hand;
inline constexpr int k_hand_ball  = k_hand_throw + static_cast<int>(ThrownKind::ball);      // what one starts with

inline constexpr int hand_slot(Tool t)      // -1: not one for the hand
{
    for (size_t k = 0; k < k_handheld.size(); ++k)
        if (k_handheld[k] == t) return static_cast<int>(k);
    return -1;
}

// Which of them the player has: what the story gave, and over that whatever the console switched. The switches
// aren't the story's: they leave no mark, and no saved game has them.
class Toolbox
{
public:
    // As the story has it. With none under way (EXPLORE, a session) there is nobody to be given anything by, so all are there.
    static bool given(const Story& story, Tool t) { return story.marks.empty() || story.marks.count(spec(t).mark) > 0; }

    bool has(const Story& story, Tool t) const
    {
        const Switch s = m_switch[static_cast<size_t>(t)];
        return s == Switch::None ? given(story, t) : s == Switch::On;
    }
    void set(Tool t, bool on) { m_switch[static_cast<size_t>(t)] = on ? Switch::On : Switch::Off; }
    bool switched(Tool t) const { return m_switch[static_cast<size_t>(t)] != Switch::None; }
    bool can_hold(const Story& story, int slot) const
    {
        return slot >= k_hand_throw ? slot < k_hand : slot >= 0 && has(story, k_handheld[static_cast<size_t>(slot)]);
    }
    // The one `steps` further round (or back, below 0) of those one can hold.
    int next(const Story& story, int slot, int steps) const
    {
        const int way = steps < 0 ? -1 : 1;
        for (int n = steps * way; n > 0; --n)
            do slot = (slot + way + k_hand) % k_hand;
            while (!can_hold(story, slot));
        return slot;
    }
    // Back to what the story says of all of them.
    void reset() { m_switch.fill(Switch::None); }

private:
    enum class Switch : uint8_t { None, On, Off };
    std::array<Switch, k_tools> m_switch{};
};

} // namespace game
