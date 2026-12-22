#include "world/craft_models.h"

#include "world/building_models.h"

namespace world {

std::optional<CraftModels> load_craft_models(const std::string& dir, const CraftShape& shape)
{
    // By TrainMaterial: tools/craft.py writes the trains' materials, so that fs_train draws it.
    static const std::vector<std::string> k_names{"body", "accent", "dark", "skirt", "rubber", "liner", "floor",
                                                  "seat", "metal", "yellow", "lamp", "headlamp", "window", "glass"};
    static_assert(k_train_materials == 14);
    CraftModels out;
    for (const auto& [glbs, to] : {std::pair{&shape.body, &out.body}, std::pair{&shape.door_glbs, &out.door}}) {
        for (size_t l = 0; l < k_craft_lods; ++l) {
            auto mesh = load_model_glb(dir + "/" + (*glbs)[l], "craft", k_names);
            if (!mesh) return std::nullopt;
            std::vector<uint32_t> solid, glass;
            for (size_t k = 0; k + 2 < mesh->indices.size(); k += 3) {
                const float mat = mesh->vertices[mesh->indices[k]].tan[3] - 1.0f;
                auto&       dst = mat > static_cast<float>(k_train_glass) - 0.5f ? glass : solid;
                dst.insert(dst.end(), mesh->indices.begin() + static_cast<ptrdiff_t>(k),
                           mesh->indices.begin() + static_cast<ptrdiff_t>(k) + 3);
            }
            (*to)[l].solid = static_cast<uint32_t>(solid.size());
            solid.insert(solid.end(), glass.begin(), glass.end());
            mesh->indices = std::move(solid);
            (*to)[l].mesh = std::move(*mesh);
        }
    }
    return out;
}

} // namespace world
