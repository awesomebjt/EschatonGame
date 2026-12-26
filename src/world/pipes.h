#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace world {

struct Manifest;

// The cooling's big pipes where they show (tools/brine_pipes.py, world/pipes.bin; docs/CLIMATE.md): on the
// struts that hold the light column, along the hubs' shells and over the domes. One bundle an end, the first
// strut's, in the hub's frame (world/hub.h); the others are it turned evenly about z.
enum PipeKind : uint32_t { k_pipe_cold, k_pipe_warm, k_pipe_hot, k_pipe_steel, k_pipe_concrete, k_pipe_kinds };

// A point of a pipe's middle line, its outside radius there and the metres from its start.
struct PipeStation
{
    float x, y, z, r, along;
};

struct Pipe
{
    uint32_t                 kind = 0;
    std::array<float, 3>     top{};         // the side of it that is its top, at the first station
    std::vector<PipeStation> stations;      // the way it flows
};

// What holds them, a box: its middle and three half axes (along the pipe, across, up).
struct PipeSupport
{
    uint32_t              kind;
    std::array<float, 12> box;
};

struct PipeBundle
{
    std::vector<Pipe>        pipes;
    std::vector<PipeSupport> supports;
};

// By end, as the manifest's hubs. Nothing if the world has none, or if they are malformed (with a word).
std::optional<std::vector<PipeBundle>> load_pipes(const std::string& world_dir, const Manifest& m);

} // namespace world
