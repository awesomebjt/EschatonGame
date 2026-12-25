#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace core {

// A video being written (--film): frames and sound go to ffmpeg, losslessly, one after the other, however
// long each took to draw. Every frame of it is the mean of `blur` pictures drawn at moments spread through it,
// taken of the light and not of the screen's numbers, so that what moves is blurred as by a camera's open
// shutter. frame() is called from bgfx's render thread, the rest from the main one.
class Film
{
public:
    // Needs ffmpeg on the path; the file's name should end in .mkv.
    bool open(const std::string& path, uint32_t width, uint32_t height, int fps, int blur);
    bool is_open() const { return m_pipe != nullptr; }
    // One picture, 8 bits a channel, `pitch` bytes a row, blue first if `bgra`.
    void frame(const uint8_t* data, uint32_t width, uint32_t height, uint32_t pitch, bool bgra, bool yflip);
    // The sound that goes with it: interleaved stereo.
    void sound(const float* samples, size_t frames);
    // Ends the video and puts the sound to it.
    bool close(uint32_t sample_rate);
    uint32_t pictures() const { return m_pictures; }

private:
    std::string           m_path, m_silent, m_pcm;
    FILE*                 m_pipe  = nullptr;
    FILE*                 m_sound = nullptr;
    uint32_t              m_width = 0, m_height = 0, m_pictures = 0;
    int                   m_blur = 1;
    bool                  m_good = true;
    std::vector<uint32_t> m_sum;          // linear light, 0 .. 65535 a picture
    std::vector<uint8_t>  m_row;
    uint32_t              m_linear[256]{};
    std::vector<uint8_t>  m_screen;       // and back
};

} // namespace core
