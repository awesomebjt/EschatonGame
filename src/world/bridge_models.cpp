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

    const json::Value& modules = (*doc)["modules"];
    for (const BridgeType& t : types) {
        const json::Value* found = nullptr;
        for (size_t k = 0; k < modules.size(); ++k)
            if (modules[k]["name"].as_string() == t.name) found = &modules[k];
        if (!found || (*found)["lods"].size() != k_bridge_lods) {
            const std::string tool = std::string(what) == "scaffold" ? "stations" : what;
            std::fprintf(stderr, "%s: %s has no model with %d LODs for '%s'; regenerate with "
                                 "tools/forma_%s.py\n", what, index_path.c_str(), k_bridge_lods, t.name.c_str(), tool.c_str());
            return std::nullopt;
        }
        BridgeModel model;
        model.name = t.name;
        for (int l = 0; l < k_bridge_lods; ++l) {
            auto mesh = load_stone_glb(dir + "/" + (*found)["lods"][static_cast<size_t>(l)]["glb"].as_string(),
                                       what);
            if (!mesh) return std::nullopt;
            mesh->lod = static_cast<uint16_t>(l);
            model.lods[static_cast<size_t>(l)] = std::move(*mesh);
        }
        const json::Value& far = (*doc)["lattice"][t.name.c_str()];
        if (far["a"].size() == 3 && far["b"].size() == 3 && far["size"].size() == 2 && far["solid"].size() == 2) {
            Lattice l;
            for (size_t k = 0; k < 3; ++k) {
                l.a[k] = static_cast<float>(far["a"][k].as_double());
                l.b[k] = static_cast<float>(far["b"][k].as_double());
            }
            for (size_t k = 0; k < 2; ++k) {
                l.size[k]  = static_cast<float>(far["size"][k].as_double());
                l.solid[k] = static_cast<float>(far["solid"][k].as_double());
            }
            model.lattice = l;
        }
        out.types.push_back(std::move(model));
    }
    return out;
}

} // namespace world
