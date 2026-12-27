#include "world/hub_models.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "core/json.h"
#include "world/building_models.h"
#include "world/hub.h"
#include "world/hub_interior.h"

namespace world {

namespace {

const std::vector<std::string>& material_names()
{
    static const std::vector<std::string> k_names{"hull", "plate", "deck", "steel", "frame", "hatch", "lamp", "dark",
                                                  "wood", "fabric", "paint", "accent", "screen", "plant", "amber", "glass"};
    return k_names;
}

int material_of(const BuildVertex& v) { return static_cast<int>(std::lround(v.tan[3] - 1.0f)); }

// Glass last, as the trains' windows: the renderer draws it blended, after the rest.
HubMesh glass_last(PrototypeMesh mesh)
{
    std::vector<uint32_t> solid, glass;
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        auto& dst = material_of(mesh.vertices[mesh.indices[i]]) == k_hub_glass ? glass : solid;
        dst.insert(dst.end(), mesh.indices.begin() + static_cast<ptrdiff_t>(i),
                   mesh.indices.begin() + static_cast<ptrdiff_t>(i) + 3);
    }
    HubMesh out;
    out.solid = static_cast<uint32_t>(solid.size());
    solid.insert(solid.end(), glass.begin(), glass.end());
    mesh.indices = std::move(solid);
    out.mesh     = std::move(mesh);
    return out;
}

} // namespace

std::optional<HubModels> load_hub_models(const std::string& dir)
{
    static_assert(k_hub_materials == 16);
    const std::vector<std::string>& names = material_names();
    const std::string path = dir + "/index.json";
    std::ifstream     in(path, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "hubs: no %s; the hubs aren't drawn (tools/forma_hub.py)\n", path.c_str());
        return std::nullopt;
    }
    std::ostringstream text;
    text << in.rdbuf();
    const auto doc = json::parse(text.str());
    auto bad = [&](const char* what) {
        std::fprintf(stderr, "hubs: %s: %s; regenerate with tools/forma_hub.py\n", path.c_str(), what);
        return std::nullopt;
    };
    if (!doc || (*doc)["version"].as_int() != 1) return bad("not a version-1 index");
    const json::Value& bands = (*doc)["lod_bands"];
    const json::Value& mats  = (*doc)["materials"];
    if (bands.size() != k_hub_lods - 1 || mats.size() != k_hub_materials) return bad("wrong LOD bands or materials");

    HubModels out;
    for (size_t k = 0; k < out.bands.size(); ++k) out.bands[k] = static_cast<float>(bands[k].as_double());
    for (size_t k = 0; k < k_hub_materials; ++k) {
        if (mats[k]["name"].as_string() != names[k] || mats[k]["color"].size() != 3) return bad("materials out of order");
        for (size_t c = 0; c < 3; ++c) out.colors[k][c] = static_cast<float>(mats[k]["color"][c].as_double());
    }
    const json::Value& parts = (*doc)["modules"];
    for (const auto& [name, to] : {std::pair{"shell", &out.shell}, std::pair{"drum", &out.drum}, std::pair{"spar", &out.spar},
                                  std::pair{"works", &out.works}}) {
        const json::Value* found = nullptr;
        for (size_t k = 0; k < parts.size(); ++k)
            if (parts[k]["name"].as_string() == name) found = &parts[k];
        if (!found || (*found)["lods"].size() != k_hub_lods) return bad("a part is missing");
        for (size_t l = 0; l < k_hub_lods; ++l) {
            auto mesh = load_model_glb(dir + "/" + (*found)["lods"][l]["glb"].as_string(), "hubs", names);
            if (!mesh) return std::nullopt;
            (*to)[l] = glass_last(std::move(*mesh));
        }
    }
    // The bays' parts came later: an index without them leaves the trap doors open holes, with a word.
    static const char* const k_bay_names[k_bay_parts] = {"leaf_a", "leaf_b", "harness", "gate_a", "gate_b", "berth_a", "berth_b",
                                                          "hatch_a", "hatch_b", "lobby_a", "lobby_b"};
    for (int b = 0; b < k_bay_parts; ++b) {
        const json::Value* found = nullptr;
        for (size_t k = 0; k < parts.size(); ++k)
            if (parts[k]["name"].as_string() == k_bay_names[b]) found = &parts[k];
        if (!found || (*found)["lods"].size() != k_bay_lods) {
            std::fprintf(stderr, "hubs: %s: no %s; regenerate with tools/forma_hub.py\n", path.c_str(), k_bay_names[b]);
            continue;
        }
        for (size_t l = 0; l < k_bay_lods; ++l) {
            auto mesh = load_model_glb(dir + "/" + (*found)["lods"][l]["glb"].as_string(), "hubs", names);
            if (!mesh) return std::nullopt;
            out.bay[static_cast<size_t>(b)][l] = glass_last(std::move(*mesh));
        }
    }
    const json::Value& props = (*doc)["props"];
    for (size_t k = 0; k < props.size(); ++k) {
        if (props[k]["lods"].size() != 1) return bad("a prop hasn't one LOD");
        auto mesh = load_model_glb(dir + "/" + props[k]["lods"][0]["glb"].as_string(), "hubs", names);
        if (!mesh) return std::nullopt;
        out.prop_names.push_back(props[k]["name"].as_string());
        out.props.push_back(std::move(*mesh));
    }
    return out;
}

std::optional<HubMesh> bake_hub_interior(const HubModels& models, const HubInterior& interior, size_t end, int inward)
{
    if (end >= interior.ends.size() || interior.ends[end].props.empty()) return std::nullopt;
    // The interior's props by index, to the models'.
    std::vector<const PrototypeMesh*> by_prop(interior.props.size(), nullptr);
    for (size_t p = 0; p < interior.props.size(); ++p)
        for (size_t k = 0; k < models.prop_names.size(); ++k)
            if (models.prop_names[k] == interior.props[p].name) by_prop[p] = &models.props[k];

    const DrumMap map{interior.floor_radius, inward};
    PrototypeMesh out;
    size_t        which = 0;
    for (const HubPlaced& placed : interior.ends[end].props) {
        const PrototypeMesh* src = by_prop[static_cast<size_t>(placed.prop)];
        if (!src) {
            std::fprintf(stderr, "hubs: no model for the prop %s; regenerate with tools/forma_hub.py\n",
                         interior.props[static_cast<size_t>(placed.prop)].name.c_str());
            return std::nullopt;
        }
        const bool   curve = interior.props[static_cast<size_t>(placed.prop)].curve;
        const double c = std::cos(placed.heading), s = std::sin(placed.heading);
        // A rigid prop stands on the floor at its middle, along the drum's map axes there (as a
        // building does on the habitat's floor: a counter 4 m long sinks 4 cm at its ends).
        double ax[3], ay[3], up[3];
        map.axes(placed.x, ax, ay, up);
        const HubPoint origin = map.to_drum(placed.x, placed.y, 0.0);
        const auto base = static_cast<uint32_t>(out.vertices.size());
        for (const BuildVertex& v : src->vertices) {
            BuildVertex w = v;
            // Local x, y turned by the heading into the map's x and y; z is up.
            auto to_map = [&](const float* l, double m[3]) {
                m[0] = c * l[0] - s * l[1];
                m[1] = s * l[0] + c * l[1];
                m[2] = l[2];
            };
            double pm[3], nm[3], tm[3];
            to_map(v.pos, pm);
            to_map(v.nrm, nm);
            to_map(v.tan, tm);
            double bx[3], by[3], bu[3];
            HubPoint p;
            if (curve) {
                // Each vertex onto the floor where it is, along the axes there.
                p = map.to_drum(placed.x + pm[0], placed.y + pm[1], pm[2]);
                map.axes(placed.x + pm[0], bx, by, bu);
            } else {
                for (int k = 0; k < 3; ++k) {
                    bx[k] = ax[k];
                    by[k] = ay[k];
                    bu[k] = up[k];
                }
                p = {origin.x + pm[0] * ax[0] + pm[1] * ay[0] + pm[2] * up[0],
                     origin.y + pm[0] * ax[1] + pm[1] * ay[1] + pm[2] * up[1],
                     origin.z + pm[0] * ax[2] + pm[1] * ay[2] + pm[2] * up[2]};
            }
            w.pos[0] = static_cast<float>(p.x);
            w.pos[1] = static_cast<float>(p.y);
            w.pos[2] = static_cast<float>(p.z);
            for (int k = 0; k < 3; ++k) {
                w.nrm[k] = static_cast<float>(nm[0] * bx[k] + nm[1] * by[k] + nm[2] * bu[k]);
                w.tan[k] = static_cast<float>(tm[0] * bx[k] + tm[1] * by[k] + tm[2] * bu[k]);
            }
            // What a tube shows goes by which it is (fs_hub).
            if (const int mat = material_of(v); mat == k_hub_screen || mat == k_hub_amber) w.uv[0] += 100.0f * static_cast<float>(1 + which % 60);
            out.vertices.push_back(w);
        }
        // The drum's map is a mirror of its frame: turn every triangle round to keep it facing out.
        for (size_t i = 0; i + 2 < src->indices.size(); i += 3) {
            out.indices.push_back(base + src->indices[i]);
            out.indices.push_back(base + src->indices[i + 2]);
            out.indices.push_back(base + src->indices[i + 1]);
        }
        ++which;
    }
    return glass_last(std::move(out));
}

} // namespace world
