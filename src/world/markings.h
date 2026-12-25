#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace world {

struct Manifest;

// What is painted on the roads and the manhole covers in them (tools/road_markings.py, world/markings.bin):
// rectangles lying on the road, grouped by chunk.
enum class Marking : uint8_t { Line, Dash, Double, Zebra, Manhole };

// As the GPU takes it: two vec4 of instance data.
struct MarkingInstance
{
    float x, y, z;         // the middle, from the chunk's centre; z over the map's floor
    float yaw;             // its length's direction, radians anticlockwise from +x
    float length, width;   // m
    float rise;            // m, from the start of its length to the end
    float kind;            // Marking, plus its wear in [0, 1)
};

struct Markings
{
    std::vector<uint32_t>        offsets;     // columns * rows + 1: a chunk's from offsets[row * columns + col]
    std::vector<MarkingInstance> instances;
};

// Nothing if the world has none (it predates them), or if the file doesn't fit it, which is said.
std::optional<Markings> load_markings(const std::string& world_dir, const Manifest& m);

} // namespace world
