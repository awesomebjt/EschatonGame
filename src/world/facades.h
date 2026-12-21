#pragma once

#include <cstddef>

namespace world {

struct WorldData;

// Gives every building a finish (BuildingInstance::facade, an index into
// Manifest::facades), one per city block, so a colour covers whole blocks.
//
// A block is every building reachable through gaps too narrow for a street: neighbours
// share a plot edge and the rows of a block back onto a 4 m alley, while the narrowest
// street puts 14 m between its fronts. The finish is drawn by the facades' shares from
// a hash of where the block is, so it only changes if the block does. A skyscraper is a
// block of its own, and so is a factory, whose finishes are the ones kept for factories.
//
// Returns the number of blocks (0 if the manifest has fewer than two facades).
size_t assign_facades(WorldData& world);

} // namespace world
