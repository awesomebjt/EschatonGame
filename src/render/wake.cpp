#include "render/wake.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "world/water.h"
#include "world/wrap.h"

namespace render {

namespace {

constexpr int   n       = Wake::k_side;
constexpr float k_speed = 1.6f;        // m/s: what waves a couple of metres long run at
constexpr float k_fade  = 0.45f;       // of their speed they lose a second
constexpr float k_foam_life = 3.2f;    // s

// To half precision; nothing here is near its limits but 0.
inline uint16_t half(float f)
{
    uint32_t b;
    std::memcpy(&b, &f, 4);
    const uint32_t sign = (b >> 16) & 0x8000u, mag = b & 0x7fffffffu;
    return static_cast<uint16_t>(sign | (mag < 0x38800000u ? 0u : (mag - 0x38000000u) >> 13));
}

} // namespace

void Wake::body(uint32_t id, double x, double y, float radius, float draft)
{
    if (!m_live) return;
    for (Body& b : m_bodies) {
        if (b.id != id) continue;
        // Let up where it was, down where it is: nothing at all while it stays put.
        const double moved = std::hypot(world::wrap_dx(x - b.x), y - b.y);
        if (moved < 3.0) {
            if (moved > 1e-4 || std::fabs(draft - b.draft) > 1e-4f) {
                press(b.x, b.y, b.radius, -b.draft);
                press(x, y, radius, draft);
            }
        }
        b = {id, x, y, radius, draft, true};
        return;
    }
    m_bodies.push_back({id, x, y, radius, draft, true});
}

void Wake::strike(double x, double y, float radius, float depth)
{
    if (!m_live) return;
    press(x, y, radius, depth);
    foam(x, y, radius * 1.6f, 0.9f);
}

void Wake::press(double x, double y, float radius, float depth)
{
    const float r  = std::max(radius, 1.2f * k_cell) / k_cell;     // no narrower than the grid can carry
    const float d  = depth * std::min(1.0f, (radius * radius) / (r * r * k_cell * k_cell));
    const float px = static_cast<float>(world::wrap_dx(x - m_x)) / k_cell - 0.5f, py = static_cast<float>(y - m_y) / k_cell - 0.5f;
    const int   reach = static_cast<int>(std::ceil(2.2f * r));
    const int   cx = static_cast<int>(std::lround(px)), cy = static_cast<int>(std::lround(py));
    if (cx < reach + 1 || cy < reach + 1 || cx >= n - reach - 1 || cy >= n - reach - 1) return;
    for (int j = cy - reach; j <= cy + reach; ++j)
        for (int i = cx - reach; i <= cx + reach; ++i) {
            const float q = ((i - px) * (i - px) + (j - py) * (j - py)) / (r * r);
            m_h[static_cast<size_t>(j) * n + i] -= d * std::exp(-q) * m_wet[static_cast<size_t>(j) * n + i];
        }
    m_calm = 0;
}

void Wake::foam(double x, double y, float radius, float amount)
{
    if (!m_live) return;
    const float r  = std::max(radius, 1.2f * k_cell) / k_cell;
    const float px = static_cast<float>(world::wrap_dx(x - m_x)) / k_cell - 0.5f, py = static_cast<float>(y - m_y) / k_cell - 0.5f;
    const int   reach = static_cast<int>(std::ceil(1.8f * r));
    const int   cx = static_cast<int>(std::lround(px)), cy = static_cast<int>(std::lround(py));
    if (cx < reach + 1 || cy < reach + 1 || cx >= n - reach - 1 || cy >= n - reach - 1) return;
    for (int j = cy - reach; j <= cy + reach; ++j)
        for (int i = cx - reach; i <= cx + reach; ++i) {
            float& f = m_foam[static_cast<size_t>(j) * n + i];
            f = std::max(f, amount * std::exp(-((i - px) * (i - px) + (j - py) * (j - py)) / (r * r)));
        }
    m_calm = 0;
}

float Wake::height_at(double x, double y) const
{
    if (!m_live) return 0;
    const int i = static_cast<int>(world::wrap_dx(x - m_x) / k_cell), j = static_cast<int>((y - m_y) / k_cell);
    return i < 0 || j < 0 || i >= n || j >= n ? 0.0f : m_h[static_cast<size_t>(j) * n + i];
}

void Wake::shore(int row0, int row1, int col0, int col1, const world::WaterGrid& water)
{
    for (int j = row0; j < row1; ++j)
        for (int i = col0; i < col1; ++i) {
            world::WaterGrid::Here here;
            const bool wet = water.at(world::wrap_x(m_x + (i + 0.5) * k_cell), m_y + (j + 0.5) * k_cell, here) && here.depth > 0;
            m_wet[static_cast<size_t>(j) * n + i] = wet ? 1.0f : 0.0f;
        }
}

void Wake::shift(int dx, int dy)
{
    for (std::vector<float>* a : {&m_h, &m_v, &m_wet, &m_foam}) {
        std::fill(m_next.begin(), m_next.end(), 0.0f);
        for (int j = std::max(0, -dy); j < std::min(n, n - dy); ++j) {
            const int i0 = std::max(0, -dx), i1 = std::min(n, n - dx);
            if (i1 > i0)
                std::memcpy(&m_next[static_cast<size_t>(j) * n + i0], &(*a)[static_cast<size_t>(j + dy) * n + i0 + dx],
                            static_cast<size_t>(i1 - i0) * sizeof(float));
        }
        a->swap(m_next);
    }
    m_x = world::wrap_x(m_x + dx * k_cell);
    m_y += dy * k_cell;
}

void Wake::step(double dt, double cam_x, double cam_y, const world::WaterGrid& water)
{
    const double half_side = 0.5 * n * k_cell;
    const double off_x = m_live ? world::wrap_dx(cam_x - m_x) - half_side : 1e9, off_y = m_live ? cam_y - m_y - half_side : 1e9;
    if (std::fabs(off_x) > half_side || std::fabs(off_y) > half_side) {
        const size_t cells = static_cast<size_t>(n) * n;
        for (std::vector<float>* a : {&m_h, &m_v, &m_wet, &m_foam, &m_next}) a->assign(cells, 0.0f);
        m_texels.assign(cells * 4, 0);
        m_x = world::wrap_x(cam_x - half_side);
        m_y = cam_y - half_side;
        shore(0, n, 0, n, water);
        m_live   = true;
        m_calm   = k_calm;
        m_left   = 0;
        m_bodies.clear();
        ++m_version;
        return;
    }
    std::erase_if(m_bodies, [](const Body& b) { return !b.seen; });
    for (Body& b : m_bodies) b.seen = false;

    // Eight cells of leeway, so it isn't moved over at every step taken.
    const int dx = std::fabs(off_x) > 8 * k_cell ? static_cast<int>(off_x / k_cell) : 0;
    const int dy = std::fabs(off_y) > 8 * k_cell ? static_cast<int>(off_y / k_cell) : 0;
    if (dx || dy) {
        shift(dx, dy);
        // Only what has come in at the edges.
        if (dy > 0) shore(n - dy, n, 0, n, water);
        if (dy < 0) shore(0, -dy, 0, n, water);
        const int j0 = std::max(0, -dy), j1 = n - std::max(0, dy);
        if (dx > 0) shore(j0, j1, n - dx, n, water);
        if (dx < 0) shore(j0, j1, 0, -dx, water);
        ++m_version;
    }
    if (!stirred()) {
        m_left = 0;
        return;
    }
    m_left += std::min(dt, 0.1);
    bool moved = false;
    for (; m_left >= k_step; m_left -= k_step) {
        advance(water);
        moved = true;
    }
    if (moved) write();
}

void Wake::advance(const world::WaterGrid& water)
{
    // The square goes with the current where the camera is.
    world::WaterGrid::Here here;
    const double mx = world::wrap_x(m_x + 0.5 * n * k_cell), my = m_y + 0.5 * n * k_cell;
    if (water.at(mx, my, here)) {
        m_x = world::wrap_x(m_x + here.u * k_step);
        m_y += here.v * k_step;
    }
    // And so slides over the banks: they are looked up again a few rows at a time.
    shore(m_row, m_row + 8, 0, n, water);
    m_row = (m_row + 8) % n;

    const float c2   = static_cast<float>(k_speed * k_speed * k_step / (k_cell * k_cell));
    const float keep = static_cast<float>(1.0 - k_fade * k_step);
    const float dt   = static_cast<float>(k_step);
    const float stay = static_cast<float>(1.0 - k_step / k_foam_life);
    float peak = 0;
    for (int j = 1; j + 1 < n; ++j) {
        const float* h = &m_h[static_cast<size_t>(j) * n];
        const float* w = &m_wet[static_cast<size_t>(j) * n];
        float*       v = &m_v[static_cast<size_t>(j) * n];
        float*       o = &m_next[static_cast<size_t>(j) * n];
        float row = 0;
        for (int i = 1; i + 1 < n; ++i) {
            // What lies over a bank counts as level with here, so waves come back off it.
            const float lap = w[i - 1] * (h[i - 1] - h[i]) + w[i + 1] * (h[i + 1] - h[i])
                            + w[i - n] * (h[i - n] - h[i]) + w[i + n] * (h[i + n] - h[i]);
            v[i] = (v[i] + c2 * lap) * keep * w[i];
            // A little smoothing takes out ripples as short as the cells, which the grid would carry at the wrong speed.
            o[i] = (h[i] + dt * v[i] + 0.006f * lap) * w[i];
            row  = std::max(row, std::fabs(o[i]));
        }
        peak = std::max(peak, row);
    }
    m_h.swap(m_next);
    float white = 0;
    for (float& f : m_foam) {
        f *= stay;
        white = std::max(white, f);
    }
    // They run out at the square's edge rather than come back from it.
    constexpr int k_rim = 14;
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
            const int e = std::min({i, j, n - 1 - i, n - 1 - j});
            if (e >= k_rim) {
                if (i == e) i = n - 1 - e;    // over the middle
                continue;
            }
            const float k = 1.0f - 0.10f * static_cast<float>(k_rim - e) / k_rim;
            m_h[static_cast<size_t>(j) * n + i] *= e == 0 ? 0.0f : k;
            m_v[static_cast<size_t>(j) * n + i] *= k;
        }
    m_calm = peak > 2e-4f || white > 0.02f ? 0 : m_calm + 1;
    if (m_calm >= k_calm) {
        std::fill(m_h.begin(), m_h.end(), 0.0f);
        std::fill(m_v.begin(), m_v.end(), 0.0f);
        std::fill(m_foam.begin(), m_foam.end(), 0.0f);
    }
}

void Wake::write()
{
    const float k = 0.5f / k_cell;
    for (int j = 1; j + 1 < n; ++j) {
        const float* h = &m_h[static_cast<size_t>(j) * n];
        const float* w = &m_wet[static_cast<size_t>(j) * n];
        const float* f = &m_foam[static_cast<size_t>(j) * n];
        uint16_t*    t = &m_texels[static_cast<size_t>(j) * n * 4];
        for (int i = 1; i + 1 < n; ++i) {
            const float sx = k * (w[i + 1] * (h[i + 1] - h[i]) - w[i - 1] * (h[i - 1] - h[i]));
            const float sy = k * (w[i + n] * (h[i + n] - h[i]) - w[i - n] * (h[i - n] - h[i]));
            t[4 * i]     = half(std::clamp(sx, -0.6f, 0.6f));
            t[4 * i + 1] = half(std::clamp(sy, -0.6f, 0.6f));
            t[4 * i + 2] = half(f[i]);
            t[4 * i + 3] = half(h[i]);
        }
    }
    ++m_version;
}

} // namespace render
