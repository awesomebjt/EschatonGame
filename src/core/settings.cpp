#include "core/settings.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <SDL3/SDL.h>

#include "core/json.h"

namespace core {

std::string Settings::default_path()
{
    char* dir = SDL_GetPrefPath("", "eschaton");
    if (!dir) return {};
    const std::string path = std::string(dir) + "settings.json";
    SDL_free(dir);
    return path;
}

bool Settings::load(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::stringstream text;
    text << in.rdbuf();
    const auto doc = json::parse(text.str());
    if (!doc || !doc->is_object()) {
        std::fprintf(stderr, "settings: %s isn't readable; using the defaults\n", path.c_str());
        return false;
    }
    volume = static_cast<float>((*doc)["volume"].as_double(volume));
    music  = static_cast<float>((*doc)["music"].as_double(music));
    mute   = (*doc)["mute"].as_bool(mute);
    mouse  = static_cast<float>((*doc)["mouse"].as_double(mouse));
    stick  = static_cast<float>((*doc)["stick"].as_double(stick));
    invert = (*doc)["invert"].as_bool(invert);
    const json::Value& b = (*doc)["bindings"];
    for (size_t k = 0; k < b.keys.size(); ++k) {
        std::vector<std::string> list;
        for (size_t q = 0; q < b.items[k].size(); ++q) list.push_back(b.items[k][q].as_string());
        bindings[b.keys[k]] = std::move(list);
    }
    return true;
}

bool Settings::save(const std::string& path) const
{
    if (path.empty()) return false;
    // Beside it, then in its place: a crash can't leave half a file.
    const std::string part = path + ".part";
    {
        std::ofstream out(part, std::ios::binary);
        out << "{\n  \"volume\": " << volume << ",\n  \"music\": " << music << ",\n  \"mute\": " << (mute ? "true" : "false")
            << ",\n  \"mouse\": " << mouse << ",\n  \"stick\": " << stick << ",\n  \"invert\": " << (invert ? "true" : "false")
            << ",\n  \"bindings\": {";
        const char* sep = "\n";
        for (const auto& [name, list] : bindings) {
            out << sep << "    \"" << name << "\": [";
            for (size_t k = 0; k < list.size(); ++k) {
                out << (k ? ", \"" : "\"");
                for (const char c : list[k]) out << (c == '"' || c == '\\' ? "\\" : "") << c;
                out << '"';
            }
            out << ']';
            sep = ",\n";
        }
        out << "\n  }\n}\n";
        if (!out) return false;
    }
    std::error_code e;
    std::filesystem::rename(part, path, e);
    return !e;
}

} // namespace core
