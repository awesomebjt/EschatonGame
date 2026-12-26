#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace audio {

// A point or direction in render space (shaders/cylinder.sh): the camera at the origin, +x round the
// cylinder, +y toward the axis, +z along it. The listener is always at the origin, so a sound is placed
// wherever it is from the camera this frame, and re-placed every frame as the camera moves.
struct Vec3
{
    float x = 0, y = 0, z = 0;
};

// Where a voice is mixed: the world's sounds fall quiet together (in the menu), the music on its own.
enum class Bus : uint8_t { World, Music };

// How a placed sound fades with distance: full within `near` metres, then as near / distance (inverse
// distance: 6 dB a doubling), and no quieter beyond `far`.
struct Falloff
{
    float near = 1, far = 1000;
};

// A voice: a sound playing, or a loop that keeps going until it is stopped. 0 is no voice.
using Voice = uint32_t;

// The audio device and everything playing on it: miniaudio's engine behind a small interface, so that
// nothing else includes its header. Clips are loaded once by path and shared by every voice that plays
// them. Main thread only; miniaudio mixes on its own thread.
class Mixer
{
public:
    Mixer();
    ~Mixer();
    Mixer(const Mixer&)            = delete;
    Mixer& operator=(const Mixer&) = delete;

    // Opens the default output device. With `device` false it opens none, and read() pulls the mix
    // instead (the checks). False if there is no audio, and then every call does nothing.
    bool init(bool device);
    void shutdown();
    bool ready() const;
    std::string device_name() const;

    // A clip, by path: decoded whole into memory (short sounds, and loops played by several voices at
    // once), or streamed from the file (long beds and the music). −1 if it can't be read.
    int load(const std::string& path, bool stream);

    // Starts a clip on a voice. `spatial` places it (place() moves it); without, it plays unplaced,
    // straight to both ears (the player's own steps, beds, music). A loop goes round until stop().
    Voice start(int clip, Bus bus, bool loop, float gain, float pitch, const std::optional<Falloff>& spatial,
                const Vec3& at = {});
    void  set(Voice v, float gain, float pitch);
    void  place(Voice v, const Vec3& at);
    void  stop(Voice v);
    bool  playing(Voice v) const;
    // Frees the voices of one-shots that have finished. Once a frame.
    void  collect();
    size_t voices() const;

    // The listener's look and up, in render space.
    void listener(const Vec3& forward, const Vec3& up);
    // A bus's volume, reached over `fade` seconds; and everything's.
    void bus_gain(Bus bus, float gain, float fade = 0);
    void master(float gain);
    // The world heard through water: nothing above so many hertz gets through. 0: all of it does.
    void muffle(float hz);

    // With no device: the next `frames` of the mix, interleaved stereo floats. The frames read.
    size_t read(float* out, size_t frames);
    uint32_t sample_rate() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

} // namespace audio
