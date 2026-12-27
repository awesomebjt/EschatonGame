#include "input/input.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace input {

namespace {

constexpr float k_dead = 0.18f;     // of a stick's travel, that does nothing

struct Default
{
    const char* name;
    std::vector<const char*> bound;
};
const std::array<Default, k_actions>& defaults()
{
    static const std::array<Default, k_actions> d{{
        {"forward", {"W", "Pad -lefty"}},
        {"back", {"S", "Pad +lefty"}},
        {"left", {"A", "Pad -leftx"}},
        {"right", {"D", "Pad +leftx"}},
        {"jump", {"Space", "Pad a"}},
        {"down", {"Left Ctrl", "C", "Pad b"}},
        {"sprint", {"Left Shift", "Pad leftstick"}},
        {"use", {"E", "Pad x"}},
        {"suit", {"Q", "Pad y"}},
        {"roll", {"R", "Pad leftshoulder"}},
        {"throw", {"Mouse 1", "Pad +righttrigger"}},
        {"tablet", {"Tab", "Pad back"}},
        {"map_in", {"=", "Keypad +", "Pad dpup"}},
        {"map_out", {"-", "Keypad -", "Pad dpdown"}},
        {"map_north", {"N", "Pad dpleft"}},
        {"map_up", {"Up"}},
        {"map_down", {"Down"}},
        {"map_left", {"Left"}},
        {"map_right", {"Right"}},
        {"map_mark", {"M", "Pad dpright"}},
        {"notebook", {"J", "Pad rightshoulder"}},
        {"noclip", {"F"}},
        {"telemetry", {"F3"}},
        {"menu", {"Escape", "Pad start"}},
        {"pick_1", {"1"}},
        {"pick_2", {"2"}},
        {"pick_3", {"3"}},
        {"pick_4", {"4"}},
        {"pick_5", {"5"}},
        {"pick_6", {"6"}},
        {"pick_7", {"7"}},
        {"pick_8", {"8"}},
        {"pick_9", {"9"}},
    }};
    return d;
}

float past_dead(float v)
{
    const float a = std::fabs(v);
    return a <= k_dead ? 0.0f : std::copysign((a - k_dead) / (1.0f - k_dead), v);
}

} // namespace

const char* name(Action a) { return defaults()[static_cast<size_t>(a)].name; }

std::optional<Input::Binding> Input::parse(const std::string& t)
{
    if (t.rfind("Mouse ", 0) == 0) {
        const int n = std::atoi(t.c_str() + 6);
        if (n >= 1 && n <= 5) return Binding{Kind::Mouse, n, 1};
        return std::nullopt;
    }
    if (t.rfind("Pad ", 0) == 0) {
        const std::string c = t.substr(4);
        if (!c.empty() && (c[0] == '+' || c[0] == '-')) {
            const SDL_GamepadAxis a = SDL_GetGamepadAxisFromString(c.c_str() + 1);
            if (a != SDL_GAMEPAD_AXIS_INVALID) return Binding{Kind::Axis, a, c[0] == '-' ? -1 : 1};
            return std::nullopt;
        }
        const SDL_GamepadButton b = SDL_GetGamepadButtonFromString(c.c_str());
        if (b != SDL_GAMEPAD_BUTTON_INVALID) return Binding{Kind::Button, b, 1};
        return std::nullopt;
    }
    const SDL_Scancode s = SDL_GetScancodeFromName(t.c_str());
    if (s != SDL_SCANCODE_UNKNOWN) return Binding{Kind::Key, s, 1};
    return std::nullopt;
}

std::string Input::text(const Binding& b)
{
    switch (b.kind) {
        case Kind::Key:    return SDL_GetScancodeName(static_cast<SDL_Scancode>(b.code));
        case Kind::Mouse:  return "Mouse " + std::to_string(b.code);
        case Kind::Button: return std::string("Pad ") + SDL_GetGamepadStringForButton(static_cast<SDL_GamepadButton>(b.code));
        case Kind::Axis:
            return std::string("Pad ") + (b.way < 0 ? "-" : "+") + SDL_GetGamepadStringForAxis(static_cast<SDL_GamepadAxis>(b.code));
    }
    return {};
}

void Input::bind(std::map<std::string, std::vector<std::string>>& bindings)
{
    for (size_t a = 0; a < k_actions; ++a) {
        const Default& d = defaults()[a];
        m_bound[a].clear();
        const auto own = bindings.find(d.name);
        std::vector<std::string> from(d.bound.begin(), d.bound.end());
        if (own != bindings.end()) from = own->second;
        for (const std::string& t : from) {
            if (const auto b = parse(t)) m_bound[a].push_back(*b);
            else std::fprintf(stderr, "settings: no key, button or stick called \"%s\" (for %s)\n", t.c_str(), d.name);
        }
        bindings[d.name] = from;
    }
}

float Input::value(const Binding& b) const
{
    switch (b.kind) {
        case Kind::Key:    return SDL_GetKeyboardState(nullptr)[b.code] ? 1.0f : 0.0f;
        case Kind::Mouse:  return SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_MASK(b.code) ? 1.0f : 0.0f;
        case Kind::Button: return m_pad && SDL_GetGamepadButton(m_pad, static_cast<SDL_GamepadButton>(b.code)) ? 1.0f : 0.0f;
        case Kind::Axis:
            return m_pad ? std::max(0.0f, past_dead(b.way * SDL_GetGamepadAxis(m_pad, static_cast<SDL_GamepadAxis>(b.code)) / 32767.0f)) : 0.0f;
    }
    return 0.0f;
}

float Input::held(Action a) const
{
    float most = 0;
    for (const Binding& b : m_bound[static_cast<size_t>(a)]) most = std::max(most, value(b));
    return std::min(most, 1.0f);
}

void Input::look(float& right, float& up) const
{
    right = up = 0;
    if (!m_pad) return;
    right = past_dead(SDL_GetGamepadAxis(m_pad, SDL_GAMEPAD_AXIS_RIGHTX) / 32767.0f);
    up    = -past_dead(SDL_GetGamepadAxis(m_pad, SDL_GAMEPAD_AXIS_RIGHTY) / 32767.0f);
    // Fine near the middle, quick at the end.
    right *= std::fabs(right);
    up *= std::fabs(up);
}

const std::vector<Input::Press>& Input::event(const SDL_Event& e)
{
    m_presses.clear();
    const auto press = [&](const Binding& b, bool down, bool repeat) {
        for (size_t a = 0; a < k_actions; ++a)
            if (std::find(m_bound[a].begin(), m_bound[a].end(), b) != m_bound[a].end())
                m_presses.push_back({static_cast<Action>(a), down, repeat});
        if (!m_presses.empty()) m_pad_last = b.kind == Kind::Button || b.kind == Kind::Axis;
    };
    switch (e.type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: press({Kind::Key, e.key.scancode, 1}, e.key.down, e.key.repeat); break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: press({Kind::Mouse, e.button.button, 1}, e.button.down, false); break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP: press({Kind::Button, e.gbutton.button, 1}, e.gbutton.down, false); break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
            if (e.gaxis.axis >= m_axis.size()) break;
            // Pushed past half, and let go of under a third, so that one held there doesn't chatter.
            int8_t&     was = m_axis[e.gaxis.axis];
            const float v   = e.gaxis.value / 32767.0f;
            const int8_t now = v > 0.5f ? 1 : v < -0.5f ? -1 : std::fabs(v) < 0.33f ? 0 : v * was > 0 ? was : int8_t{0};
            if (now == was) break;
            if (was) press({Kind::Axis, e.gaxis.axis, was}, false, false);
            if (now) press({Kind::Axis, e.gaxis.axis, now}, true, false);
            was = now;
            break;
        }
        case SDL_EVENT_GAMEPAD_ADDED:
            if (!m_pad) m_pad = SDL_OpenGamepad(e.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (m_pad && SDL_GetGamepadID(m_pad) == e.gdevice.which) {
                close();
                int n = 0;
                if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) {
                    if (n > 0) m_pad = SDL_OpenGamepad(ids[0]);
                    SDL_free(ids);
                }
            }
            break;
        default: break;
    }
    return m_presses;
}

std::string Input::label(Action a) const
{
    const auto& list = m_bound[static_cast<size_t>(a)];
    for (const Binding& b : list)
        if ((b.kind == Kind::Button || b.kind == Kind::Axis) == (m_pad_last && m_pad)) return text(b);
    return list.empty() ? "-" : text(list.front());
}

void Input::close()
{
    if (m_pad) SDL_CloseGamepad(m_pad);
    m_pad = nullptr;
    m_axis.fill(0);
}

} // namespace input
