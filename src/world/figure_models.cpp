#include "world/figure_models.h"

#include <cstdio>
#include <fstream>
#include <sstream>

#include "core/json.h"

namespace world {

namespace {

constexpr const char* k_names[k_figures] = {"person_stand", "person_sit", "person_drive", "pigeon", "car", "van",
                                               "person_walk"};

} // namespace

std::optional<FigureModels> load_figure_models(const std::string& dir)
{
    const std::string path = dir + "/index.json";
    std::ifstream     in(path, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "figures: no %s; no people, pigeons or cars will be drawn\n", path.c_str());
        return std::nullopt;
    }
    std::stringstream text;
    text << in.rdbuf();
    const auto doc = json::parse(text.str());
    if (!doc || (*doc)["version"].as_int() != 2) {
        std::fprintf(stderr, "figures: %s is not a version-2 figure index; regenerate with tools/figures.py\n", path.c_str());
        return std::nullopt;
    }
    FigureModels out;
    out.wing_root = static_cast<float>((*doc)["wing_root"].as_double(0.035));
    const json::Value& models = (*doc)["models"];
    for (int k = 0; k < k_figures; ++k) {
        const json::Value* e = nullptr;
        for (size_t i = 0; i < models.size(); ++i)
            if (models[i]["name"].as_string() == k_names[k]) e = &models[i];
        if (!e) {
            std::fprintf(stderr, "figures: %s has no '%s'; regenerate with tools/figures.py\n", path.c_str(), k_names[k]);
            return std::nullopt;
        }
        FigureModel& m = out.models[static_cast<size_t>(k)];
        m.name = k_names[k];
        const json::Value& variants = (*e)["variants"];
        const json::Value& bands = (*e)["lod_bands"];
        if (variants.size() == 0) {
            std::fprintf(stderr, "figures: '%s' has no variants\n", k_names[k]);
            return std::nullopt;
        }
        for (size_t i = 0; i < bands.size(); ++i) m.lod_bands.push_back(static_cast<float>(bands[i].as_double()));
        for (size_t v = 0; v < variants.size(); ++v) {
            const json::Value& lods = variants[v]["lods"];
            if (bands.size() + 1 != lods.size()) {
                std::fprintf(stderr, "figures: '%s' needs one LOD band end fewer than LODs\n", k_names[k]);
                return std::nullopt;
            }
            FigureModel::Variant out_v;
            for (size_t i = 0; i < lods.size(); ++i) {
                auto mesh = load_vertex_color_glb(dir + "/" + lods[i]["glb"].as_string());
                if (!mesh) return std::nullopt;
                out_v.lods.push_back(std::move(*mesh));
                const std::string glass = lods[i]["glass"].as_string();
                if (glass.empty()) {
                    out_v.glass.emplace_back();
                    continue;
                }
                auto pane = load_vertex_color_glb(dir + "/" + glass);
                if (!pane) return std::nullopt;
                out_v.glass.push_back(std::move(*pane));
            }
            out_v.name = variants[v]["name"].as_string();
            m.variants.push_back(std::move(out_v));
        }
        m.length = static_cast<float>((*e)["length"].as_double());
        m.width  = static_cast<float>((*e)["width"].as_double());
        m.height = static_cast<float>((*e)["height"].as_double());
        const json::Value& seats = (*e)["seats"];
        for (size_t i = 0; i < seats.size(); ++i) {
            const json::Value& s = seats[i];
            if (s.size() != 5) continue;
            m.seats.push_back({static_cast<float>(s[0].as_double()), static_cast<float>(s[1].as_double()),
                               static_cast<float>(s[2].as_double()), static_cast<float>(s[3].as_double()),
                               static_cast<float>(s[4].as_double())});
        }
    }
    return out;
}

} // namespace world
