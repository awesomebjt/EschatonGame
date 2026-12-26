#include "world/pipes.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

#include "world/formats.h"

namespace world {

std::optional<std::vector<PipeBundle>> load_pipes(const std::string& world_dir, const Manifest& m)
{
    if (!m.hubs || m.hubs->pipes.bundles <= 0) return std::nullopt;
    const std::string path = world_dir + "/pipes.bin";
    std::ifstream     in(path, std::ios::binary);
    const std::vector<char> data{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    size_t at = 0;
    auto take = [&](void* to, size_t n) {
        if (data.size() - at < n) return false;
        std::memcpy(to, data.data() + at, n);
        at += n;
        return true;
    };
    auto bad = [&] {
        std::fprintf(stderr, "world: %s is missing or doesn't fit this world; rerun tools/brine_pipes.py\n", path.c_str());
        return std::nullopt;
    };
    static_assert(sizeof(PipeStation) == 20 && sizeof(PipeSupport) == 52);
    char     magic[4];
    uint32_t version = 0, ends = 0;
    if (!take(magic, 4) || std::memcmp(magic, "PIPE", 4) != 0 || !take(&version, 4) || version != 1 || !take(&ends, 4)
        || ends != m.hubs->ends.size() || m.hubs->pipes.colors.size() != k_pipe_kinds)
        return bad();
    std::vector<PipeBundle> out(ends);
    for (PipeBundle& b : out) {
        uint32_t count[2];
        if (!take(count, 8)) return bad();
        for (uint32_t k = 0; k < count[0]; ++k) {
            uint32_t head[2];
            std::array<float, 3> top;
            if (!take(head, 8) || !take(top.data(), 12) || head[0] >= k_pipe_kinds || head[1] < 2
                || (data.size() - at) / sizeof(PipeStation) < head[1])
                return bad();
            Pipe p{head[0], top, std::vector<PipeStation>(head[1])};
            take(p.stations.data(), p.stations.size() * sizeof(PipeStation));
            b.pipes.push_back(std::move(p));
        }
        if ((data.size() - at) / sizeof(PipeSupport) < count[1]) return bad();
        b.supports.resize(count[1]);
        take(b.supports.data(), b.supports.size() * sizeof(PipeSupport));
        for (const PipeSupport& s : b.supports)
            if (s.kind >= k_pipe_kinds) return bad();
    }
    return out;
}

} // namespace world
