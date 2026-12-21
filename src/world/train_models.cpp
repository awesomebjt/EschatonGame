#include "world/train_models.h"

#include "world/building_models.h"

namespace world {

std::optional<TrainModels> load_train_models(const std::string& dir, const TrainShape& shape)
{
    // By TrainMaterial, as MATERIALS in tools/trains.py.
    static const std::vector<std::string> k_names{"body", "accent", "dark", "skirt", "rubber", "liner", "floor",
                                                  "seat", "metal", "yellow", "lamp", "headlamp", "window", "glass"};
    static_assert(k_train_materials == 14);
    TrainModels out;
    for (const TrainCar& car : shape.cars) {
        std::array<TrainMesh, k_train_lods> lods;
        for (size_t l = 0; l < lods.size(); ++l) {
            auto mesh = load_model_glb(dir + "/" + car.glbs[l], "trains", k_names);
            if (!mesh) return std::nullopt;
            std::vector<uint32_t> solid, glass;
            for (size_t k = 0; k + 2 < mesh->indices.size(); k += 3) {
                const float mat = mesh->vertices[mesh->indices[k]].tan[3] - 1.0f;
                auto&       to  = mat > static_cast<float>(k_train_glass) - 0.5f ? glass : solid;
                to.insert(to.end(), mesh->indices.begin() + static_cast<ptrdiff_t>(k),
                          mesh->indices.begin() + static_cast<ptrdiff_t>(k) + 3);
            }
            lods[l].solid = static_cast<uint32_t>(solid.size());
            solid.insert(solid.end(), glass.begin(), glass.end());
            mesh->indices = std::move(solid);
            lods[l].mesh  = std::move(*mesh);
        }
        out.cars.push_back(std::move(lods));
    }
    return out;
}

} // namespace world
