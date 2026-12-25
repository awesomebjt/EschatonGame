#include "world/markings.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

#include "world/formats.h"

namespace world {

std::optional<Markings> load_markings(const std::string& world_dir, const Manifest& m)
{
    std::ifstream in(world_dir + "/markings.bin", std::ios::binary);
    if (!in) return std::nullopt;
    const std::vector<char> b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    // "MARK", version, columns, rows, count; offsets; records.
#pragma pack(push, 1)
    struct Record
    {
        uint16_t x, y;
        int16_t  z;
        uint16_t yaw, length, width;
        int16_t  rise;
        uint8_t  kind, seed;
    };
#pragma pack(pop)
    static_assert(sizeof(Record) == 16);
    uint32_t head[4] = {};
    if (b.size() >= 20) std::memcpy(head, b.data() + 4, sizeof head);
    const size_t chunks = size_t{head[1]} * head[2], n = head[3];
    const size_t base   = 20 + 4 * (chunks + 1);
    if (b.size() < 20 || std::memcmp(b.data(), "MARK", 4) != 0 || head[0] != 1 || static_cast<int>(head[1]) != m.columns
        || static_cast<int>(head[2]) != m.rows || b.size() != base + n * sizeof(Record)) {
        std::fprintf(stderr, "world: markings.bin doesn't fit this world; rerun tools/road_markings.py\n");
        return std::nullopt;
    }
    Markings out;
    out.offsets.resize(chunks + 1);
    std::memcpy(out.offsets.data(), b.data() + 20, 4 * (chunks + 1));
    for (size_t k = 0; k < chunks; ++k) {
        if (out.offsets[k] <= out.offsets[k + 1] && out.offsets[k + 1] <= n) continue;
        std::fprintf(stderr, "world: markings.bin has malformed offsets\n");
        return std::nullopt;
    }
    out.instances.resize(n);
    for (size_t k = 0; k < n; ++k) {
        Record r;
        std::memcpy(&r, b.data() + base + k * sizeof r, sizeof r);
        out.instances[k] = {static_cast<float>((r.x / 65535.0 - 0.5) * m.chunk_x),
                            static_cast<float>((r.y / 65535.0 - 0.5) * m.chunk_y),
                            r.z * 1e-3f,
                            static_cast<float>(r.yaw * (6.283185307179586 / 65536.0)),
                            r.length * 1e-2f,
                            r.width * 1e-3f,
                            r.rise * 1e-3f,
                            static_cast<float>(r.kind) + (static_cast<float>(r.seed) + 0.5f) / 256.0f};
    }
    return out;
}

} // namespace world
