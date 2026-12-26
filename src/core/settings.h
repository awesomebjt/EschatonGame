#pragma once

#include <map>
#include <string>
#include <vector>

namespace core {

// What a player sets and the game keeps between runs, in settings.json in their own folder for it
// (Settings::default_path). The file is written with every setting in it, so that it can be edited by hand.
struct Settings
{
    float volume = 1.0f, music = 0.3f;      // as audio::Settings
    bool  mute   = false;
    float mouse  = 1.0f, stick = 1.0f;      // how fast they turn the head
    bool  invert = false;                   // up looks down
    // By input::name(Action): the keys, mouse buttons and gamepad controls that do it. An action that isn't here
    // keeps its own.
    std::map<std::string, std::vector<std::string>> bindings;

    static std::string default_path();
    bool load(const std::string& path);         // false: no such file, or not one of ours
    bool save(const std::string& path) const;
    bool operator==(const Settings&) const = default;
};

} // namespace core
