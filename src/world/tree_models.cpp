#include "world/tree_models.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/json.h"

// The implementation is compiled in building_models.cpp.
#include <cgltf.h>

namespace world {

namespace {

std::optional<std::string> read_text(const std::string& path)
{
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return std::nullopt;
    std::string s;
    char        buf[65536];
    for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) s.append(buf, n);
    std::fclose(f);
    return s;
}

const cgltf_accessor* attribute(const cgltf_primitive& p, cgltf_attribute_type type)
{
    for (cgltf_size k = 0; k < p.attributes_count; ++k)
        if (p.attributes[k].type == type && p.attributes[k].index == 0) return p.attributes[k].data;
    return nullptr;
}

} // namespace

// Every primitive appended into one mesh. glTF is Y-up; tree-local is Z-up, so
// local = (x, -z, y), as for the buildings.
std::optional<TreeMesh> load_vertex_color_glb(const std::string& path)
{
    cgltf_options opt{};
    cgltf_data*   data = nullptr;
    if (cgltf_parse_file(&opt, path.c_str(), &data) != cgltf_result_success) {
        std::fprintf(stderr, "trees: cannot parse %s\n", path.c_str());
        return std::nullopt;
    }
    struct Free { cgltf_data* d; ~Free() { cgltf_free(d); } } guard{data};
    if (cgltf_load_buffers(&opt, data, path.c_str()) != cgltf_result_success
        || cgltf_validate(data) != cgltf_result_success) {
        std::fprintf(stderr, "models: %s is not a valid glb\n", path.c_str());
        return std::nullopt;
    }

    TreeMesh m;
    for (cgltf_size mi = 0; mi < data->meshes_count; ++mi) {
        const cgltf_mesh& mesh = data->meshes[mi];
        for (cgltf_size pi = 0; pi < mesh.primitives_count; ++pi) {
            const cgltf_primitive& prim = mesh.primitives[pi];
            const cgltf_accessor*  pos  = attribute(prim, cgltf_attribute_type_position);
            const cgltf_accessor*  nrm  = attribute(prim, cgltf_attribute_type_normal);
            const cgltf_accessor*  col  = attribute(prim, cgltf_attribute_type_color);
            if (prim.type != cgltf_primitive_type_triangles || !pos || !nrm || !col || !prim.indices) {
                std::fprintf(stderr, "models: %s has a primitive without positions, normals, colours "
                                     "or indices\n", path.c_str());
                return std::nullopt;
            }
            const size_t base = m.vertices.size();
            m.vertices.resize(base + pos->count);
            for (cgltf_size v = 0; v < pos->count; ++v) {
                float p[3], n[3], c[4];
                if (!cgltf_accessor_read_float(pos, v, p, 3) || !cgltf_accessor_read_float(nrm, v, n, 3)
                    || !cgltf_accessor_read_float(col, v, c, 4)) {
                    std::fprintf(stderr, "models: %s has unreadable vertex data\n", path.c_str());
                    return std::nullopt;
                }
                Vertex& out = m.vertices[base + v];
                out.pos[0] = p[0]; out.pos[1] = -p[2]; out.pos[2] = p[1];
                out.nrm[0] = n[0]; out.nrm[1] = -n[2]; out.nrm[2] = n[1];
                for (int k = 0; k < 4; ++k)
                    out.rgba[k] = static_cast<uint8_t>(std::lround(std::fmin(std::fmax(c[k], 0.0f), 1.0f) * 255.0f));
            }
            const size_t first = m.indices.size();
            m.indices.resize(first + prim.indices->count);
            for (cgltf_size k = 0; k < prim.indices->count; ++k) {
                const cgltf_size idx = cgltf_accessor_read_index(prim.indices, k);
                if (idx >= pos->count) {
                    std::fprintf(stderr, "models: %s has an out-of-range index\n", path.c_str());
                    return std::nullopt;
                }
                m.indices[first + k] = static_cast<uint32_t>(base + idx);
            }
        }
    }
    if (m.indices.empty() || m.indices.size() % 3) {
        std::fprintf(stderr, "models: %s has no triangles\n", path.c_str());
        return std::nullopt;
    }
    return m;
}

std::optional<TreeModels> load_tree_models(const std::string& dir, const std::vector<TreeSpecies>& species)
{
    const std::string index_path = dir + "/index.json";
    const auto        text       = read_text(index_path);
    if (!text) {
        std::fprintf(stderr, "trees: no %s; trees won't be drawn\n", index_path.c_str());
        return std::nullopt;
    }
    const auto doc = json::parse(*text);
    if (!doc || (*doc)["version"].as_int() != 1) {
        std::fprintf(stderr, "trees: %s is not a version-1 tree model index\n", index_path.c_str());
        return std::nullopt;
    }
    TreeModels out;
    const json::Value& bands = (*doc)["lod_bands"];
    if (bands.size() != out.lod_bands.size()) {
        std::fprintf(stderr, "trees: %s needs %zu LOD band ends\n", index_path.c_str(), out.lod_bands.size());
        return std::nullopt;
    }
    for (size_t k = 0; k < bands.size(); ++k) out.lod_bands[k] = static_cast<float>(bands[k].as_double());

    const json::Value& entries = (*doc)["species"];
    for (const TreeSpecies& sp : species) {
        const json::Value* found = nullptr;
        for (size_t k = 0; k < entries.size(); ++k)
            if (entries[k]["name"].as_string() == sp.name) found = &entries[k];
        if (!found) {
            std::fprintf(stderr, "trees: %s has no model for species '%s'; regenerate with "
                                 "tools/forma_trees.py\n", index_path.c_str(), sp.name.c_str());
            return std::nullopt;
        }
        const json::Value& e = *found;
        TreeModel model;
        model.name         = sp.name;
        model.height       = static_cast<float>(e["height"].as_double());
        model.crown_radius = static_cast<float>(e["crown_radius"].as_double());
        model.crown_bottom = static_cast<float>(e["crown_bottom"].as_double());
        const json::Value& lods = e["lods"];
        if (lods.size() != k_tree_lods) {
            std::fprintf(stderr, "trees: '%s' doesn't have %d LODs\n", sp.name.c_str(), k_tree_lods);
            return std::nullopt;
        }
        for (int l = 0; l < k_tree_lods; ++l) {
            auto mesh = load_vertex_color_glb(dir + "/" + lods[static_cast<size_t>(l)]["glb"].as_string());
            if (!mesh) return std::nullopt;
            model.lods[static_cast<size_t>(l)] = std::move(*mesh);
        }
        out.species.push_back(std::move(model));
    }
    return out;
}

} // namespace world
