#include "world/building_models.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include <vector>

#include "core/json.h"
#include "world/world_loader.h"

// The one translation unit with cgltf's implementation.
#define CGLTF_IMPLEMENTATION
#include <cgltf.h>

namespace world {

namespace {

// Material names in the glb, by BuildingMaterial. Must match MATERIALS in
// tools/forma_buildings.py.
constexpr const char* k_material_names[k_mat_count] = {"facade", "trim", "roof", "iron", "frame"};

int material_index(const char* name)
{
    for (int k = 0; k < k_mat_count; ++k)
        if (name && !std::strcmp(name, k_material_names[k])) return k;
    return -1;
}

int index_of(const std::vector<std::string>& names, const char* name)
{
    for (size_t k = 0; k < names.size(); ++k)
        if (name && names[k] == name) return static_cast<int>(k);
    return -1;
}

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

const cgltf_accessor* attribute(const cgltf_primitive& p, cgltf_attribute_type type, int index = 0)
{
    for (cgltf_size k = 0; k < p.attributes_count; ++k)
        if (p.attributes[k].type == type && p.attributes[k].index == index) return p.attributes[k].data;
    return nullptr;
}

} // namespace

// glTF is Y-up; building-local is Z-up with Y into the block, so local = (x, -z, y).
// Node transforms are ignored: the exporter writes one untransformed node.
std::optional<PrototypeMesh> load_stone_glb(const std::string& path, const char* what)
{
    return load_model_glb(path, what, {});
}

std::optional<PrototypeMesh> load_model_glb(const std::string& path, const char* what,
                                            const std::vector<std::string>& materials)
{
    cgltf_options opt{};
    cgltf_data*   data = nullptr;
    if (cgltf_parse_file(&opt, path.c_str(), &data) != cgltf_result_success) {
        std::fprintf(stderr, "%s: cannot parse %s\n", what, path.c_str());
        return std::nullopt;
    }
    struct Free { cgltf_data* d; ~Free() { cgltf_free(d); } } guard{data};
    if (cgltf_load_buffers(&opt, data, path.c_str()) != cgltf_result_success
        || cgltf_validate(data) != cgltf_result_success) {
        std::fprintf(stderr, "%s: %s is not a valid glb\n", what, path.c_str());
        return std::nullopt;
    }

    PrototypeMesh m;
    for (cgltf_size mi = 0; mi < data->meshes_count; ++mi) {
        const cgltf_mesh& mesh = data->meshes[mi];
        for (cgltf_size pi = 0; pi < mesh.primitives_count; ++pi) {
            const cgltf_primitive& prim = mesh.primitives[pi];
            const cgltf_accessor*  pos  = attribute(prim, cgltf_attribute_type_position);
            const cgltf_accessor*  nrm  = attribute(prim, cgltf_attribute_type_normal);
            const cgltf_accessor*  uv   = attribute(prim, cgltf_attribute_type_texcoord);
            const cgltf_accessor*  uv2  = attribute(prim, cgltf_attribute_type_texcoord, 1);
            const char* const      name = prim.material ? prim.material->name : nullptr;
            const int mat = materials.empty() ? material_index(name) : index_of(materials, name);
            if (prim.type != cgltf_primitive_type_triangles || !pos || !nrm || !uv || !prim.indices
                || mat < 0) {
                std::fprintf(stderr, "%s: %s has a primitive without positions, normals, uvs, "
                                     "indices or a known material\n", what, path.c_str());
                return std::nullopt;
            }

            const size_t base = m.vertices.size();
            m.vertices.resize(base + pos->count);
            for (cgltf_size v = 0; v < pos->count; ++v) {
                float p[3], n[3], t[2];
                if (!cgltf_accessor_read_float(pos, v, p, 3) || !cgltf_accessor_read_float(nrm, v, n, 3)
                    || !cgltf_accessor_read_float(uv, v, t, 2)) {
                    std::fprintf(stderr, "%s: %s has unreadable vertex data\n", what, path.c_str());
                    return std::nullopt;
                }
                BuildVertex& out = m.vertices[base + v];
                out.pos[0] = p[0]; out.pos[1] = -p[2]; out.pos[2] = p[1];
                out.nrm[0] = n[0]; out.nrm[1] = -n[2]; out.nrm[2] = n[1];
                // Every face's tangent is its horizontal direction (+X on roofs and
                // ledges), as prototypes.py and the exporter define it; the glb omits it.
                float extra[2] = {0, 0};
                const float h = std::sqrt(out.nrm[0] * out.nrm[0] + out.nrm[1] * out.nrm[1]);
                if (std::fabs(out.nrm[2]) > 0.7f || h < 1e-6f) {
                    out.tan[0] = 1; out.tan[1] = 0;
                } else {
                    out.tan[0] = -out.nrm[1] / h; out.tan[1] = out.nrm[0] / h;
                }
                if (uv2 && cgltf_accessor_read_float(uv2, v, extra, 2)) {
                    out.tan[0] = extra[0];
                    out.tan[1] = extra[1];
                }
                out.tan[2] = 0;
                out.tan[3] = 1.0f + static_cast<float>(mat);
                out.uv[0]  = t[0];
                out.uv[1]  = t[1];
            }
            const size_t first = m.indices.size();
            m.indices.resize(first + prim.indices->count);
            for (cgltf_size k = 0; k < prim.indices->count; ++k) {
                const cgltf_size idx = cgltf_accessor_read_index(prim.indices, k);
                if (idx >= pos->count) {
                    std::fprintf(stderr, "%s: %s has an out-of-range index\n", what, path.c_str());
                    return std::nullopt;
                }
                m.indices[first + k] = static_cast<uint32_t>(base + idx);
            }
        }
    }
    if (m.indices.empty() || m.indices.size() % 3) {
        std::fprintf(stderr, "%s: %s has no triangles\n", what, path.c_str());
        return std::nullopt;
    }
    return m;
}

BuildingModelResult load_building_models(const std::string& dir, WorldData& w)
{
    BuildingModelResult r;

    const std::string index_path = dir + "/index.json";
    const auto        text       = read_text(index_path);
    if (!text) {
        std::printf("buildings: no %s, LOD0 stays the prototype greybox\n", index_path.c_str());
        return r;
    }
    const auto doc = json::parse(*text);
    if (!doc || (*doc)["version"].as_int() != 1 || (*doc)["lod"].as_int(-1) != 0) {
        std::fprintf(stderr, "buildings: %s is not a version-1 LOD0 model index\n", index_path.c_str());
        return r;
    }
    const json::Value& mats = (*doc)["materials"];
    for (size_t k = 0; k < mats.size(); ++k) {
        const int mi = material_index(mats[k]["name"].as_string().c_str());
        if (mi > k_mat_facade && mats[k]["color"].size() == 3)
            for (size_t c = 0; c < 3; ++c)
                w.material_rgb[mi][c] = static_cast<float>(mats[k]["color"][c].as_double());
    }

    const json::Value& types = (*doc)["types"];
    for (size_t k = 0; k < types.size(); ++k) {
        const json::Value& e = types[k];
        const int t = e["type"].as_int(-1);
        if (t < 0 || static_cast<size_t>(t) >= w.prototypes.size() || w.prototypes[t].lods.empty()) {
            std::fprintf(stderr, "buildings: index entry %zu names unknown type %d\n", k, t);
            continue;
        }
        // The models are cut to the catalogue's dimensions; a regenerated catalogue
        // with a model left over from the old one would stand in the wrong place.
        const BuildingType& bt = w.manifest.building_types[static_cast<size_t>(t)];
        if (e["name"].as_string() != bt.name || std::fabs(e["height"].as_double() - bt.height) > 1e-3) {
            std::fprintf(stderr, "buildings: model for type %d (%s, %.0f m) no longer matches the "
                                 "catalogue (%s, %.0f m); regenerate with tools/forma_buildings.py\n",
                         t, e["name"].as_string().c_str(), e["height"].as_double(), bt.name.c_str(),
                         bt.height);
            continue;
        }
        auto mesh = load_stone_glb(dir + "/" + e["lod0"].as_string(), "buildings");
        if (!mesh) continue;
        mesh->type = static_cast<uint16_t>(t);   // LOD0, exterior: the defaults
        r.triangles += mesh->indices.size() / 3;
        w.prototypes[t].lods[0][k_part_exterior] = std::move(*mesh);
        ++r.loaded;
    }
    return r;
}

} // namespace world
