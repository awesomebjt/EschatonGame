#include "world/craft_shape.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <numbers>
#include <sstream>

#include "core/json.h"
#include "world/train_shape.h"

namespace world {

namespace {

float number(const json::Value& v) { return static_cast<float>(v.as_double()); }

bool box6(const json::Value& v, std::array<float, 6>& to)
{
    if (v.size() != 6) return false;
    for (size_t i = 0; i < 6; ++i) to[i] = number(v[i]);
    return true;
}

} // namespace

std::optional<CraftShape> load_craft_shape(const std::string& dir)
{
    const std::string path = dir + "/index.json";
    std::ifstream     in(path, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "craft: no %s; none fly\n", path.c_str());
        return std::nullopt;
    }
    std::ostringstream text;
    text << in.rdbuf();
    const auto doc = json::parse(text.str());
    auto bad = [&](const char* what) {
        std::fprintf(stderr, "craft: %s: %s; regenerate with tools/craft.py\n", path.c_str(), what);
        return std::nullopt;
    };
    if (!doc || (*doc)["version"].as_int() != 1) return bad("not a version-1 craft index");
    const json::Value& d = *doc;
    CraftShape s;
    s.length  = number(d["length"]);
    s.span    = number(d["span"]);
    s.height  = number(d["height"]);
    s.middle  = number(d["middle"]);
    s.floor   = number(d["floor"]);
    s.ceiling = number(d["ceiling"]);
    if (!box6(d["cabin"], s.cabin) || d["aisle"].size() != 3) return bad("no cabin");
    for (size_t k = 0; k < 3; ++k) s.aisle[k] = number(d["aisle"][k]);
    const json::Value& door = d["door"];
    if (door["hinge"].size() != 2 || !box6(door["box"], s.door)) return bad("no door");
    s.hinge[0]  = number(door["hinge"][0]);
    s.hinge[1]  = number(door["hinge"][1]);
    s.open      = static_cast<float>(door["open"].as_double() * std::numbers::pi / 180.0);
    s.slide     = number(door["slide"]);
    s.door_time = number(door["time"]);
    const json::Value& pouches = d["pouches"];
    for (size_t k = 0; k < pouches.size(); ++k) {
        if (pouches[k].size() != 5) return bad("a pouch isn't five numbers");
        s.pouches.push_back({static_cast<int>(number(pouches[k][0])), number(pouches[k][1]) > 0,
                             {number(pouches[k][2]), number(pouches[k][3]), number(pouches[k][4])}});
    }
    const json::Value& seats = d["seats"];
    for (size_t k = 0; k < seats.size(); ++k) {
        if (seats[k].size() != 5) return bad("a seat isn't five numbers");
        s.seats.push_back({number(seats[k][0]), number(seats[k][1]), number(seats[k][2]), number(seats[k][3]),
                           number(seats[k][4])});
    }
    const json::Value& fans = d["fans"];
    if (fans["z"].size() == 2) {
        s.duct_radius = number(fans["radius"]);
        for (size_t k = 0; k < 2; ++k) s.duct_z[k] = number(fans["z"][k]);
        for (size_t k = 0; k < fans["ducts"].size(); ++k)
            s.ducts.push_back({number(fans["ducts"][k][0]), number(fans["ducts"][k][1])});
    }
    static constexpr const char* k_lights[] = {"left", "right", "tail", "beacon", "strobe", "landing"};   // CraftLight::Kind
    const json::Value& lights = d["lights"];
    for (size_t k = 0; k < lights.size(); ++k) {
        const std::string  kind = lights[k]["kind"].as_string();
        const json::Value& at   = lights[k]["at"];
        size_t             i    = 0;
        while (i < std::size(k_lights) && kind != k_lights[i]) ++i;
        if (i == std::size(k_lights) || at.size() != 3) return bad("a light is of no known kind, or nowhere");
        s.lights.push_back({static_cast<CraftLight::Kind>(i), {number(at[0]), number(at[1]), number(at[2])}});
    }
    for (const auto& [key, to] : {std::pair{"hull", &s.hull}, std::pair{"boxes", &s.boxes}}) {
        const json::Value& list = d[key];
        for (size_t k = 0; k < list.size(); ++k) {
            std::array<float, 6> b{};
            if (!box6(list[k], b)) return bad("a collision box isn't six numbers");
            to->push_back(b);
        }
    }
    const json::Value& bands = d["lod_bands"];
    const json::Value& mats  = d["materials"];
    const json::Value& acc   = d["accents"];
    if (bands.size() != s.lod_bands.size() || mats.size() != k_train_materials || acc.size() != s.accents.size())
        return bad("wrong number of LOD bands, materials or accents");
    for (size_t k = 0; k < bands.size(); ++k) s.lod_bands[k] = number(bands[k]);
    auto color = [](const json::Value& v) { return std::array<float, 3>{number(v[0]), number(v[1]), number(v[2])}; };
    for (size_t k = 0; k < mats.size(); ++k) {
        if (mats[k]["color"].size() != 3) return bad("a material has no colour");
        s.colors.push_back(color(mats[k]["color"]));
    }
    for (size_t k = 0; k < acc.size(); ++k) s.accents[k] = color(acc[k]);
    const json::Value& parts = d["parts"];
    for (size_t k = 0; k < parts.size(); ++k) {
        const std::string name = parts[k]["name"].as_string();
        auto* to = name == "body" ? &s.body : name == "door" ? &s.door_glbs : nullptr;
        const json::Value& lods = parts[k]["lods"];
        if (!to || lods.size() != k_craft_lods) return bad("a part is unknown or lacks a LOD");
        for (size_t l = 0; l < lods.size(); ++l) (*to)[l] = lods[l]["glb"].as_string();
    }
    if (s.body[0].empty() || s.door_glbs[0].empty() || s.hull.empty() || s.boxes.empty() || !(s.middle > 0))
        return bad("incomplete");
    return s;
}

} // namespace world
