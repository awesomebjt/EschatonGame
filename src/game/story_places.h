#pragma once

#include <array>
#include <optional>

#include "world/world_loader.h"

namespace game {

// Where the story's addresses are, on the map. They are found in the world as it is, not written down: another cylinder's
// are elsewhere. Any may be missing.
struct StoryPlaces
{
    using Place = std::optional<std::array<double, 2>>;
    Place job;          // the first work order's lobby, near the pad the opening's craft comes down on
    Place flat;         // the player's flat, and the last technician's, on a very high floor: the lobby of a tall tower
    float flat_tower = 0;       // m: how tall
    Place diner;        // where Thad Martin is to be found, a short walk from it
};

StoryPlaces find_story_places(const world::WorldData& w, int pad);

} // namespace game
