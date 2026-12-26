#pragma once

#include <cstdint>
#include <vector>

namespace world {
struct WaterGrid;
}

namespace render {

// The waves and the foam that things make in the water near the camera: a square of the surface as a grid of heights,
// moved by the wave equation. Whatever is in the water pushes it down where it is and lets it up where it was, and
// the rest follows: rings where something falls in or bobs, a V behind what goes faster than the waves (1.6 m/s),
// echoes off the banks. The square drifts with the current under the camera, so that they do too.
class Wake
{
public:
    static constexpr int   k_side = 256;       // cells
    static constexpr float k_cell = 0.2f;      // m

    void reset() { m_live = false; }

    // Something in the water this frame, by a number of its own: where it is, how wide (m) and how deep it sits, or
    // 0 if it is all under. Its number must stay the same from frame to frame.
    void body(uint32_t id, double x, double y, float radius, float draft);
    // Something struck the water: a hole `depth` m deep, `radius` wide, and foam.
    void strike(double x, double y, float radius, float depth);
    // Foam alone, 0 .. 1.
    void foam(double x, double y, float radius, float amount);

    // After the frame's bodies. Keeps the square round the camera and moves the water on by dt.
    void step(double dt, double cam_x, double cam_y, const world::WaterGrid& water);

    // False if it is flat and clear, with nothing to show.
    bool  stirred() const { return m_live && m_calm < k_calm; }
    // Bumped whenever the texels change.
    uint32_t version() const { return m_version; }
    // k_side² of RGBA16F: slope x, y, foam, height.
    const std::vector<uint16_t>& texels() const { return m_texels; }
    // Its low corner on the map.
    double x() const { return m_x; }
    double y() const { return m_y; }

    float height_at(double x, double y) const;   // m; 0 outside

private:
    static constexpr double k_step = 1.0 / 60.0;
    static constexpr int    k_calm = 90;         // steps with nothing over a tenth of a millimetre

    struct Body
    {
        uint32_t id;
        double   x, y;
        float    radius, draft;
        bool     seen;
    };
    void press(double x, double y, float radius, float depth);
    void shift(int dx, int dy);
    void shore(int row0, int row1, int col0, int col1, const world::WaterGrid& water);
    void advance(const world::WaterGrid& water);
    void write();

    std::vector<float>    m_h, m_v, m_wet, m_foam, m_next;   // k_side²: height, its rate, 1 on water, foam
    std::vector<uint16_t> m_texels;
    std::vector<Body>     m_bodies;
    double   m_x = 0, m_y = 0, m_left = 0;
    int      m_calm = 0, m_row = 0;
    uint32_t m_version = 0;
    bool     m_live = false;
};

} // namespace render
