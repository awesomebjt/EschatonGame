#include "world/train_shape.h"

#include <cstdio>
#include <fstream>
#include <sstream>

#include "core/json.h"

namespace world {

namespace {

float number(const json::Value& v) { return static_cast<float>(v.as_double()); }

} // namespace

std::optional<TrainShape> load_train_shape(const std::string& dir)
{
    const std::string path = dir + "/index.json";
    std::ifstream     in(path, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "trains: no %s; none run\n", path.c_str());
        return std::nullopt;
    }
    std::ostringstream text;
    text << in.rdbuf();
    const auto doc = json::parse(text.str());
    auto bad = [&](const char* what) {
        std::fprintf(stderr, "trains: %s: %s; regenerate with tools/trains.py or lifts.py\n", path.c_str(), what);
        return std::nullopt;
    };
    if (!doc || (*doc)["version"].as_int() != 1) return bad("not a version-1 train index");

    TrainShape s;
    s.length     = number((*doc)["length"]);
    s.half_width = number((*doc)["half_width"]);
    s.floor      = number((*doc)["floor"]);
    s.roof       = number((*doc)["roof"]);
    s.underside  = number((*doc)["underside"]);
    s.track      = number((*doc)["track"]);

    const json::Value& bands = (*doc)["lod_bands"];
    const json::Value& mats  = (*doc)["materials"];
    const json::Value& acc   = (*doc)["accents"];
    if (bands.size() != s.lod_bands.size() || mats.size() != k_train_materials || acc.size() != s.accents.size())
        return bad("wrong number of LOD bands, materials or accents");
    for (size_t k = 0; k < bands.size(); ++k) s.lod_bands[k] = number(bands[k]);
    auto color = [](const json::Value& v) { return std::array<float, 3>{number(v[0]), number(v[1]), number(v[2])}; };
    for (size_t k = 0; k < mats.size(); ++k) {
        if (mats[k]["color"].size() != 3) return bad("a material has no colour");
        s.colors.push_back(color(mats[k]["color"]));
    }
    for (size_t k = 0; k < acc.size(); ++k) {
        if (acc[k].size() != 3) return bad("an accent has no colour");
        s.accents[k] = color(acc[k]);
    }

    const json::Value& cars = (*doc)["cars"];
    for (size_t k = 0; k < cars.size(); ++k) {
        TrainCar c;
        c.name   = cars[k]["name"].as_string();
        c.length = number(cars[k]["length"]);
        const json::Value& boxes = cars[k]["boxes"];
        for (size_t n = 0; n < boxes.size(); ++n) {
            if (boxes[n].size() != 6) return bad("a collision box isn't six numbers");
            std::array<float, 6> b{};
            for (size_t i = 0; i < 6; ++i) b[i] = number(boxes[n][i]);
            c.boxes.push_back(b);
        }
        const json::Value& doors = cars[k]["doors"];
        for (size_t n = 0; n < doors.size(); ++n) {
            const float side = doors[n]["side"].as_int() < 0 ? -1.0f : 1.0f;
            c.doors.push_back({number(doors[n]["x"]), number(doors[n]["half"]), side * number(doors[n]["y"]),
                               number(doors[n]["z0"]), number(doors[n]["z1"])});
        }
        const json::Value& buttons = cars[k]["buttons"];
        for (size_t n = 0; n < buttons.size(); ++n) {
            if (buttons[n].size() != 3) return bad("a button isn't three numbers");
            c.buttons.push_back({number(buttons[n][0]), number(buttons[n][1]), number(buttons[n][2])});
        }
        const json::Value& lods = cars[k]["lods"];
        if (lods.size() != c.glbs.size()) return bad("a car lacks a LOD");
        for (size_t l = 0; l < lods.size(); ++l) c.glbs[l] = lods[l]["glb"].as_string();
        s.cars.push_back(std::move(c));
    }
    const json::Value& train = (*doc)["train"];
    for (size_t k = 0; k < train.size(); ++k) {
        TrainPlace p;
        p.car = -1;
        for (size_t c = 0; c < s.cars.size(); ++c)
            if (s.cars[c].name == train[k]["car"].as_string()) p.car = static_cast<int>(c);
        p.x      = number(train[k]["x"]);
        p.turned = train[k]["turned"].as_bool();
        if (p.car < 0) return bad("the train has a car that isn't there");
        s.train.push_back(p);
    }
    if (const std::string& gate = (*doc)["gate"].as_string(); !gate.empty()) {
        for (size_t c = 0; c < s.cars.size(); ++c)
            if (s.cars[c].name == gate) s.gate = static_cast<int>(c);
        if (s.gate < 0) return bad("its gate isn't among the cars");
        s.gate_at = static_cast<float>((*doc)["gate_at"].as_double());
    }
    if (s.train.empty() || !(s.length > 0) || !(s.half_width > 0)) return bad("incomplete");
    return s;
}

} // namespace world
