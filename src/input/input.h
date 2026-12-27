#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <SDL3/SDL.h>

namespace input {

// What a player can do, whatever they press for it.
enum class Action : uint8_t
{
    Forward, Back, Left, Right, Jump, Down, Sprint, Use, Suit, Roll, Throw,
    Tablet, MapIn, MapOut, MapNorth, MapUp, MapDown, MapLeft, MapRight, MapMark, Notebook, Noclip, Telemetry, Menu,
    Pick1, Pick2, Pick3, Pick4, Pick5, Pick6, Pick7, Pick8, Pick9,
    count
};
inline constexpr size_t k_actions = static_cast<size_t>(Action::count);

const char* name(Action a);     // as in settings.json

// The keyboard, the mouse's buttons and a gamepad, as actions. A binding is a key by SDL's name for it ("W", "Left
// Shift"), "Mouse 1" to "Mouse 5", a gamepad's button ("Pad a", "Pad leftshoulder") or one way of a stick or
// trigger ("Pad +leftx", "Pad -lefty", "Pad +righttrigger").
class Input
{
public:
    // The defaults, with those of `bindings` in their place. Writes back into it what every action has now.
    void bind(std::map<std::string, std::vector<std::string>>& bindings);

    // A key, button or stick that went down or up: the actions it does. Opens and closes gamepads.
    struct Press { Action action; bool down; bool repeat; };
    const std::vector<Press>& event(const SDL_Event& e);

    // How far one is held, 0 to 1.
    float held(Action a) const;
    // The way the right stick turns the head, -1 to 1 each: right, and up.
    void  look(float& right, float& up) const;
    bool  has_pad() const { return m_pad != nullptr; }

    // What to press for one, to say so on the screen: its first key, or with a gamepad in use, the first of that's.
    std::string label(Action a) const;

    void close();

private:
    enum class Kind : uint8_t { Key, Mouse, Button, Axis };
    struct Binding
    {
        Kind kind = Kind::Key;
        int  code = 0;
        int  way  = 1;      // of an axis
        bool operator==(const Binding&) const = default;
    };
    static std::optional<Binding> parse(const std::string& text);
    static std::string            text(const Binding& b);
    float value(const Binding& b) const;

    std::array<std::vector<Binding>, k_actions> m_bound;
    std::vector<Press>        m_presses;
    std::array<int8_t, SDL_GAMEPAD_AXIS_COUNT> m_axis{};     // which way each is pushed past half
    SDL_Gamepad*              m_pad  = nullptr;
    bool                      m_pad_last = false;            // the last thing pressed was on it
};

} // namespace input
