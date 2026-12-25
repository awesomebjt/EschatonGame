#include "render/surface_textures.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

namespace render {

namespace {

constexpr float k_tau = 6.28318530717958647692f;

// Uploads a square 8-bit image with its whole mip chain, each level a 2 × 2 box of the last.
bgfx::TextureHandle upload_with_mips(std::vector<uint8_t> level, int size, int channels,
                                     bgfx::TextureFormat::Enum format, uint64_t flags)
{
    std::vector<uint8_t> chain = level;
    for (int n = size; n > 1; n /= 2) {
        const int h = n / 2;
        std::vector<uint8_t> next(static_cast<size_t>(h) * h * channels);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < h; ++x) {
                for (int c = 0; c < channels; ++c) {
                    const auto at = [&](int px, int py) { return level[(static_cast<size_t>(py) * n + px) * channels + c]; };
                    next[(static_cast<size_t>(y) * h + x) * channels + c] = static_cast<uint8_t>(
                        (at(2 * x, 2 * y) + at(2 * x + 1, 2 * y) + at(2 * x, 2 * y + 1) + at(2 * x + 1, 2 * y + 1) + 2) / 4);
                }
            }
        }
        chain.insert(chain.end(), next.begin(), next.end());
        level.swap(next);
    }
    return bgfx::createTexture2D(static_cast<uint16_t>(size), static_cast<uint16_t>(size), true, 1, format, flags,
                                 bgfx::copy(chain.data(), static_cast<uint32_t>(chain.size())));
}

uint8_t unorm(float v) { return static_cast<uint8_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); }

} // namespace

bgfx::TextureHandle create_grass_texture()
{
    constexpr int   n         = 1024;
    constexpr float px_per_m  = n / k_grass_tile;
    constexpr int   grid      = 32;      // tufts a side: one near each point, so none is bare
    constexpr int   tufts     = grid * grid;
    constexpr int   blades    = 42000;   // about three deep
    std::vector<float> tone(static_cast<size_t>(n) * n, 0.30f), dry(static_cast<size_t>(n) * n, 0.35f);

    std::mt19937 rng(0x6EA55u);
    std::uniform_real_distribution<float> u01(0.0f, 1.0f);
    std::normal_distribution<float>       gauss(0.0f, 1.0f);
    struct Tuft { float x, y, tone, dry; };
    std::vector<Tuft> tuft(tufts);
    for (int k = 0; k < tufts; ++k)
        tuft[k] = {(k % grid + 1.4f * u01(rng) - 0.2f) * n / grid, (k / grid + 1.4f * u01(rng) - 0.2f) * n / grid,
                   0.92f + 0.16f * u01(rng), 0.25f + 0.3f * u01(rng)};

    // Later blades lie over earlier ones, so they are the taller, better lit ones.
    for (int b = 0; b < blades; ++b) {
        const Tuft& t = tuft[static_cast<size_t>(u01(rng) * tufts) % tufts];
        const float ox = gauss(rng) * 0.04f, oy = gauss(rng) * 0.04f;
        float x = t.x + ox * px_per_m, y = t.y + oy * px_per_m;
        // Blades lean out from the middle of their tuft, with plenty of disorder.
        float angle = std::atan2(oy, ox) + gauss(rng) * 0.7f;
        const float length = (0.05f + 0.09f * u01(rng)) * px_per_m;
        const float width  = (0.0035f + 0.0025f * u01(rng)) * px_per_m;
        const float bend   = gauss(rng) * 0.9f / length;
        const float depth  = static_cast<float>(b) / blades;
        const float level  = (0.40f + 0.38f * depth + 0.16f * u01(rng)) * t.tone;
        const float dryness = u01(rng) < 0.07f ? 0.9f : t.dry + 0.15f * u01(rng);
        for (float s = 0; s < length; s += 0.7f) {
            const float along = s / length;
            const float half  = 0.5f * width * (1.0f - along * along);
            const float lit   = level * (0.62f + 0.5f * along);   // dark at the root, light at the tip
            const int   reach = static_cast<int>(half + 1.5f);
            const int   cx = static_cast<int>(std::floor(x)), cy = static_cast<int>(std::floor(y));
            for (int dy = -reach; dy <= reach; ++dy) {
                for (int dx = -reach; dx <= reach; ++dx) {
                    const float ex = cx + dx + 0.5f - x, ey = cy + dy + 0.5f - y;
                    const float cover = std::clamp(half + 0.5f - std::sqrt(ex * ex + ey * ey), 0.0f, 1.0f);
                    if (cover <= 0) continue;
                    const size_t k = static_cast<size_t>((cy + dy) & (n - 1)) * n + ((cx + dx) & (n - 1));
                    tone[k] += (lit - tone[k]) * cover;
                    dry[k]  += (dryness - dry[k]) * cover;
                }
            }
            x += std::cos(angle) * 0.7f;
            y += std::sin(angle) * 0.7f;
            angle += bend * 0.7f;
        }
    }

    double mean_tone = 0, mean_dry = 0;
    for (size_t k = 0; k < tone.size(); ++k) {
        mean_tone += tone[k];
        mean_dry  += dry[k];
    }
    const float shift_tone = 0.5f - static_cast<float>(mean_tone / tone.size());
    const float shift_dry  = 0.5f - static_cast<float>(mean_dry / dry.size());
    std::vector<uint8_t> image(tone.size() * 2);
    for (size_t k = 0; k < tone.size(); ++k) {
        image[2 * k]     = unorm(tone[k] + shift_tone);
        image[2 * k + 1] = unorm(dry[k] + shift_dry);
    }
    // Anisotropic, because the ground is nearly always seen at a slant.
    return upload_with_mips(std::move(image), n, 2, bgfx::TextureFormat::RG8,
                            BGFX_SAMPLER_MIN_ANISOTROPIC | BGFX_SAMPLER_MAG_ANISOTROPIC);
}

bgfx::TextureHandle create_ripple_texture()
{
    constexpr int n     = 256;
    constexpr int waves = 56;
    std::vector<float> sx(static_cast<size_t>(n) * n, 0.0f), sy(sx);

    std::mt19937 rng(0x41FF1Eu);
    std::uniform_real_distribution<float> u01(0.0f, 1.0f);
    float table[n];
    for (int w = 0; w < waves; ++w) {
        // Whole numbers of waves across the tile, in every direction, so it wraps.
        const float k     = 3.0f * std::pow(22.0f / 3.0f, u01(rng));
        const float angle = k_tau * u01(rng);
        const int   kx = static_cast<int>(std::lround(k * std::cos(angle)));
        const int   ky = static_cast<int>(std::lround(k * std::sin(angle)));
        const float len = std::hypot(static_cast<float>(kx), static_cast<float>(ky));
        if (len < 1.0f) continue;
        const float phase = k_tau * u01(rng);
        const float slope = std::pow(len, -0.35f);   // steepness falls gently with wavenumber
        for (int i = 0; i < n; ++i) table[i] = slope * std::cos(k_tau * i / n + phase);
        for (int y = 0; y < n; ++y) {
            for (int x = 0; x < n; ++x) {
                const float d = table[(kx * x + ky * y) & (n - 1)];
                const size_t p = static_cast<size_t>(y) * n + x;
                sx[p] += d * kx / len;
                sy[p] += d * ky / len;
            }
        }
    }
    double sum2 = 0;
    for (size_t p = 0; p < sx.size(); ++p) sum2 += sx[p] * sx[p] + sy[p] * sy[p];
    const float scale = 1.0f / static_cast<float>(std::sqrt(0.5 * sum2 / sx.size()) * k_ripple_range);

    std::vector<uint8_t> image(sx.size() * 4);
    for (size_t p = 0; p < sx.size(); ++p) {
        const float x = std::clamp(sx[p] * scale, -1.0f, 1.0f), y = std::clamp(sy[p] * scale, -1.0f, 1.0f);
        image[4 * p]     = unorm(0.5f + 0.5f * x);
        image[4 * p + 1] = unorm(0.5f + 0.5f * y);
        image[4 * p + 2] = unorm(0.5f * (x * x + y * y));
        image[4 * p + 3] = 255;
    }
    return upload_with_mips(std::move(image), n, 4, bgfx::TextureFormat::RGBA8,
                            BGFX_SAMPLER_MIN_ANISOTROPIC | BGFX_SAMPLER_MAG_ANISOTROPIC);
}

bgfx::TextureHandle load_detail_texture(const std::string& path, uint16_t layers)
{
    constexpr uint64_t flags = BGFX_SAMPLER_MIN_ANISOTROPIC | BGFX_SAMPLER_MAG_ANISOTROPIC;
    if (std::FILE* f = std::fopen(path.c_str(), "rb")) {
        std::fseek(f, 0, SEEK_END);
        const long size = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        std::vector<uint8_t> bytes(size > 0 ? static_cast<size_t>(size) : 0);
        const bool ok = !bytes.empty() && std::fread(bytes.data(), 1, bytes.size(), f) == bytes.size();
        std::fclose(f);
        if (ok) {
            const bgfx::TextureHandle h = bgfx::createTexture(bgfx::copy(bytes.data(), static_cast<uint32_t>(bytes.size())), flags);
            if (bgfx::isValid(h)) return h;
        }
    }
    std::fprintf(stderr, "render: can't read %s; that surface is drawn plain\n", path.c_str());
    std::vector<uint8_t> grey(4 * size_t{layers}, 128);
    return bgfx::createTexture2D(1, 1, false, layers, bgfx::TextureFormat::RGBA8, 0, bgfx::copy(grey.data(), static_cast<uint32_t>(grey.size())));
}

} // namespace render
