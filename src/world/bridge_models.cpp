#include "world/bridge_models.h"

#include <cstdio>
#include <fstream>
#include <sstream>

#include "core/json.h"
#include "world/building_models.h"

namespace world {

std::optional<BridgeModels> load_bridge_models(const std::string& dir, const std::vector<BridgeType>& types,
                                               const char* what)
{
    const std::string index_path = dir + "/index.json";
    std::ifstream     in(index_path, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "%s: no %s; not drawn\n", what, index_path.c_str());
        return std::nullopt;
    }
    std::ostringstream text;
    text << in.rdbuf();
    const auto doc = json::parse(text.str());
    if (!doc || (*doc)["version"].as_int() != 1) {
        std::fprintf(stderr, "%s: %s is not a version-1 module index\n", what, index_path.c_str());
        return std::nullopt;
    }

    BridgeModels out;
    const json::Value& bands = (*doc)["lod_bands"];
    const json::Value& color = (*doc)["color"];
    if (bands.size() != out.lod_bands.size() || color.size() != 3) {
        std::fprintf(stderr, "%s: %s needs %zu LOD band ends and a colour\n", what, index_path.c_str(),
                     out.lod_bands.size());
        return std::nullopt;
    }
    for (size_t k = 0; k < bands.size(); ++k) out.lod_bands[k] = static_cast<float>(bands[k].as_double());
    for (size_t k = 0; k < 3; ++k) out.rgb[k] = static_cast<float>(color[k].as_double());
    const json::Value& iron = (*doc)["iron"];
    for (size_t k = 0; k < 3 && iron.size() == 3; ++k) out.iron[k] = static_cast<float>(iron[k].as_double());

    const json::Value &frame = (*doc)["frame"], &floor = (*doc)["floor"];
    out.frame = out.iron;
    out.floor = out.rgb;
    for (size_t k = 0; k < 3 && frame.size() == 3; ++k) out.frame[k] = static_cast<float>(frame[k].as_double());
    for (size_t k = 0; k < 3 && floor.size() == 3; ++k) out.floor[k] = static_cast<float>(floor[k].as_double());

    const json::Value& palette = (*doc)["palette"];
    for (size_t k = 0; k < palette.size() && k < k_palette; ++k)
        for (size_t c = 0; c < palette[k].size() && c < 4; ++c)
            out.palette[k][c] = static_cast<float>(palette[k][c].as_double());
    const json::Value& accents = (*doc)["accents"];
    out.accented = accents.size() > 0;
    for (size_t k = 0; k < accents.size() && k < k_accents; ++k)
        for (size_t c = 0; c < accents[k].size() && c < 4; ++c)
            out.accents[k][c] = static_cast<float>(accents[k][c].as_double());
    // The buildings' five materials by name, then the palette's, then k_glass.
    static const std::vector<std::string> materials = [] {
        std::vector<std::string> names = {"facade", "trim", "roof", "iron", "frame"};
        for (int k = 0; k < k_palette; ++k) names.push_back("p" + std::to_string(k));
        names.push_back("glass");
        return names;
    }();

    const json::Value& modules = (*doc)["modules"];
    for (const BridgeType& t : types) {
        const json::Value* found = nullptr;
        for (size_t k = 0; k < modules.size(); ++k)
            if (modules[k]["name"].as_string() == t.name) found = &modules[k];
        if (!found || (*found)["lods"].size() != k_bridge_lods) {
            std::fprintf(stderr, "%s: %s has no model with %d LODs for '%s'; regenerate with "
                                 "tools/forma_%s.py\n", what, index_path.c_str(), k_bridge_lods, t.name.c_str(), what);
            return std::nullopt;
        }
        BridgeModel model;
        model.name = t.name;
        for (int l = 0; l < k_bridge_lods; ++l) {
            auto mesh = load_model_glb(dir + "/" + (*found)["lods"][static_cast<size_t>(l)]["glb"].as_string(),
                                       what, materials);
            if (!mesh) return std::nullopt;
            mesh->lod = static_cast<uint16_t>(l);
            model.lods[static_cast<size_t>(l)] = std::move(*mesh);
        }
        out.types.push_back(std::move(model));
    }
    return out;
}

} // namespace world
