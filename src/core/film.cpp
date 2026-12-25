#include "core/film.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#ifdef _WIN32
#define popen  _popen
#define pclose _pclose
static constexpr const char* k_write = "wb";
#else
static constexpr const char* k_write = "w";
#endif

namespace core {

namespace {

// As one word of a shell's command line.
std::string quoted(const std::string& s)
{
#ifdef _WIN32
    return "\"" + s + "\"";
#else
    std::string out = "'";
    for (char c : s) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return out + "'";
#endif
}

} // namespace

bool Film::open(const std::string& path, uint32_t width, uint32_t height, int fps, int blur)
{
    m_path   = path;
    m_silent = path + ".silent.mkv";
    m_pcm    = path + ".f32";
    m_width  = width;
    m_height = height;
    m_blur   = std::max(blur, 1);
    m_sum.assign(size_t(width) * height * 3, 0);
    m_row.resize(size_t(width) * height * 3);
    for (int k = 0; k < 256; ++k) {
        const double c = k / 255.0;
        m_linear[k] = static_cast<uint32_t>(std::lround(65535.0 * (c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4))));
    }
    m_screen.resize(65536);
    for (int k = 0; k < 65536; ++k) {
        const double c = k / 65535.0;
        m_screen[size_t(k)] = static_cast<uint8_t>(std::lround(255.0 * (c <= 0.0031308 ? 12.92 * c : 1.055 * std::pow(c, 1.0 / 2.4) - 0.055)));
    }
    const std::string cmd = "ffmpeg -y -loglevel error -f rawvideo -pix_fmt rgb24 -s " + std::to_string(width) + "x"
                          + std::to_string(height) + " -r " + std::to_string(fps) + " -i - -c:v ffv1 -level 3 -slices 16 -threads 4 "
                          + quoted(m_silent);
    std::fflush(nullptr);
    m_pipe  = popen(cmd.c_str(), k_write);
    m_sound = std::fopen(m_pcm.c_str(), "wb");
    if (m_pipe && m_sound) return true;
    std::fprintf(stderr, "film: can't start ffmpeg, or can't write beside %s\n", path.c_str());
    return false;
}

void Film::frame(const uint8_t* data, uint32_t width, uint32_t height, uint32_t pitch, bool bgra, bool yflip)
{
    if (!m_pipe || !m_good) return;
    if (width != m_width || height != m_height) {
        std::fprintf(stderr, "film: the window is %ux%u, not %ux%u\n", width, height, m_width, m_height);
        m_good = false;
        return;
    }
    const int r = bgra ? 2 : 0, b = bgra ? 0 : 2;
    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* in  = data + size_t(pitch) * (yflip ? height - 1 - y : y);
        uint32_t*      sum = m_sum.data() + size_t(y) * width * 3;
        for (uint32_t x = 0; x < width; ++x, in += 4, sum += 3) {
            sum[0] += m_linear[in[r]];
            sum[1] += m_linear[in[1]];
            sum[2] += m_linear[in[b]];
        }
    }
    if (++m_pictures % static_cast<uint32_t>(m_blur)) return;
    const uint32_t n = static_cast<uint32_t>(m_blur);
    for (size_t k = 0; k < m_sum.size(); ++k) m_row[k] = m_screen[m_sum[k] / n];
    std::fill(m_sum.begin(), m_sum.end(), 0u);
    if (std::fwrite(m_row.data(), 1, m_row.size(), m_pipe) != m_row.size()) {
        std::fprintf(stderr, "film: ffmpeg stopped taking frames\n");
        m_good = false;
    }
}

void Film::sound(const float* samples, size_t frames)
{
    if (m_sound && std::fwrite(samples, 2 * sizeof(float), frames, m_sound) != frames) m_good = false;
}

bool Film::close(uint32_t sample_rate)
{
    if (!m_pipe) return false;
    const bool heard = m_sound && std::ftell(m_sound) > 0;
    if (m_sound) std::fclose(m_sound);
    m_sound = nullptr;
    if (pclose(m_pipe) != 0) m_good = false;
    m_pipe = nullptr;
    if (m_good) {
        std::string cmd = "ffmpeg -y -loglevel error -i " + quoted(m_silent);
        if (heard) cmd += " -f f32le -ar " + std::to_string(sample_rate) + " -ac 2 -i " + quoted(m_pcm) + " -c:a flac";
        cmd += " -c:v copy " + quoted(m_path);
        m_good = std::system(cmd.c_str()) == 0;
    }
    if (m_good) {      // else they are left, for what they are worth
        std::remove(m_silent.c_str());
        std::remove(m_pcm.c_str());
    }
    std::printf("film: %s %s, %u pictures\n", m_good ? "wrote" : "FAILED to write", m_path.c_str(), m_pictures);
    return m_good;
}

} // namespace core
