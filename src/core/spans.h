#pragma once

#include <array>
#include <chrono>
#include <cstddef>

namespace core {

// How long the parts of a frame take the main thread, for --bench: lap(part) puts down what has gone by since
// the last lap, or begin(), to that part. Does nothing until `on`.
class Spans
{
public:
    enum Part { Moving, Shade, Boats, Mirror, Water, World, Trees, Modules, Vehicles, Signs, Life, Lights, Clouds, Rest, count };
    static constexpr const char* k_names[count] = {"moving", "shade", "boats", "mirror", "water", "world", "trees", "modules", "vehicles",
                                                   "signs", "life", "lights", "clouds", "rest"};

    bool on = false;

    void begin()
    {
        if (!on) return;
        ms.fill(0.0);
        m_last = Clock::now();
    }
    void lap(Part p)
    {
        if (!on) return;
        const auto now = Clock::now();
        ms[p] += std::chrono::duration<double, std::milli>(now - m_last).count();
        m_last = now;
    }

    std::array<double, count> ms{};

private:
    using Clock = std::chrono::steady_clock;
    Clock::time_point m_last{};
};

} // namespace core
