#include "physics/drum_collision.h"

#include <algorithm>
#include <cmath>

#include "world/hub_interior.h"

namespace physics {

namespace {

constexpr double k_cell = 4.0;   // m, the grid's cells and the most a piece of a big face spans

} // namespace

void DrumCollision::add_quad(const double* a, const double* b, const double* c, const double* d)
{
    for (const double* v : {a, b, c, a, c, d})
        for (int k = 0; k < 3; ++k) m_tris.push_back(static_cast<float>(v[k]));
}

// Faces wholly below `lo` or above `hi` are left out: nothing in the drum can touch them (the floor
// slab's underside, a prop's base on the floor).
void DrumCollision::add_box(const double c[8][3], bool split, double lo, double hi)
{
    // Corner k has bit 0 for x, 1 for y, 2 for z (world::placed_box_corners). Faces counter-clockwise
    // from outside: the contact test is two-sided, but keep them as the trunks' are.
    static const int k_faces[6][4] = {{0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 2, 3, 1}, {4, 5, 7, 6}};
    const bool ring = split && c[1][0] - c[0][0] >= m_wrap - 1e-6;   // all the way round: no ends
    for (int f = 0; f < 6; ++f) {
        if (ring && f < 2) continue;
        const double* p[4] = {c[k_faces[f][0]], c[k_faces[f][1]], c[k_faces[f][2]], c[k_faces[f][3]]};
        if (std::max({p[0][2], p[1][2], p[2][2], p[3][2]}) <= lo || std::min({p[0][2], p[1][2], p[2][2], p[3][2]}) >= hi)
            continue;
        // In pieces: across p0 → p1 and p0 → p3, each no longer than a cell.
        int nu = 1, nv = 1;
        if (split) {
            const double lu = std::hypot(p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2]);
            const double lv = std::hypot(p[3][0] - p[0][0], p[3][1] - p[0][1], p[3][2] - p[0][2]);
            nu = std::max(1, static_cast<int>(std::ceil(lu / k_cell)));
            nv = std::max(1, static_cast<int>(std::ceil(lv / k_cell)));
        }
        auto at = [&](int i, int j, double* out) {
            const double u = static_cast<double>(i) / nu, v = static_cast<double>(j) / nv;
            for (int k = 0; k < 3; ++k)
                out[k] = p[0][k] + (p[1][k] - p[0][k]) * u + (p[3][k] - p[0][k]) * v;
        };
        for (int i = 0; i < nu; ++i)
            for (int j = 0; j < nv; ++j) {
                double a[3], b[3], cc[3], d[3];
                at(i, j, a);
                at(i + 1, j, b);
                at(i + 1, j + 1, cc);
                at(i, j + 1, d);
                add_quad(a, b, cc, d);
            }
    }
}

void DrumCollision::build(const world::HubInterior& interior, const world::HubEndInterior& end)
{
    m_radius = interior.floor_radius;
    m_wrap   = interior.wrap;
    m_tris.clear();
    double c[8][3];
    for (const world::HubBox& b : end.walls) {
        world::placed_box_corners({}, b, c);
        add_box(c, true, -0.01, interior.ceiling);
    }
    for (const world::HubPlaced& p : end.props)
        for (const world::HubBox& b : interior.props[static_cast<size_t>(p.prop)].boxes) {
            world::placed_box_corners(p, b, c);
            add_box(c, false, 0.001, 1e9);
        }
    index();
}

void DrumCollision::index()
{
    const size_t n = m_tris.size() / 9;
    double y0 = 1e30, y1 = -1e30;
    for (size_t k = 0; k < n; ++k)
        for (int v = 0; v < 3; ++v) {
            y0 = std::min(y0, double{m_tris[k * 9 + v * 3 + 1]});
            y1 = std::max(y1, double{m_tris[k * 9 + v * 3 + 1]});
        }
    m_cells_x = std::max(1, static_cast<int>(std::lround(m_wrap / k_cell)));
    m_cell_w  = m_wrap / m_cells_x;     // exact, so the grid closes round the floor
    m_cell_h  = k_cell;
    m_y0      = y0;
    m_cells_y = std::max(1, static_cast<int>(std::ceil((y1 - y0) / m_cell_h)));

    // Each triangle's cells, by its bounds; x wraps.
    auto cells_of = [&](size_t k, auto&& fn) {
        const float* t  = &m_tris[k * 9];
        const double xa = std::min({t[0], t[3], t[6]}), xb = std::max({t[0], t[3], t[6]});
        const double ya = std::min({t[1], t[4], t[7]}), yb = std::max({t[1], t[4], t[7]});
        const int    i0 = static_cast<int>(std::floor(xa / m_cell_w)), i1 = static_cast<int>(std::floor(xb / m_cell_w));
        const int    j0 = std::clamp(static_cast<int>(std::floor((ya - m_y0) / m_cell_h)), 0, m_cells_y - 1);
        const int    j1 = std::clamp(static_cast<int>(std::floor((yb - m_y0) / m_cell_h)), 0, m_cells_y - 1);
        for (int i = i0; i <= std::min(i1, i0 + m_cells_x - 1); ++i)
            for (int j = j0; j <= j1; ++j) fn((i % m_cells_x + m_cells_x) % m_cells_x + j * m_cells_x);
    };
    m_cell_start.assign(static_cast<size_t>(m_cells_x) * m_cells_y + 1, 0);
    for (size_t k = 0; k < n; ++k) cells_of(k, [&](int cell) { ++m_cell_start[static_cast<size_t>(cell) + 1]; });
    for (size_t c = 1; c < m_cell_start.size(); ++c) m_cell_start[c] += m_cell_start[c - 1];
    m_cells.resize(m_cell_start.back());
    std::vector<uint32_t> fill(m_cell_start.begin(), m_cell_start.end() - 1);
    for (size_t k = 0; k < n; ++k)
        cells_of(k, [&](int cell) { m_cells[fill[static_cast<size_t>(cell)]++] = static_cast<uint32_t>(k); });
    m_stamp.assign(n, 0);
    m_query = 0;
}

void DrumCollision::gather(double ox, double oy, double oz, float half_m, std::vector<Tri>& out) const
{
    if (empty()) return;
    // As CollisionWorld::gather: map metres, scaled round the drum to metres at the origin's height.
    const double narrow = std::max(1.0, m_radius - oz) / m_radius;
    const double half   = half_m / std::min(1.0, narrow);
    if (++m_query == 0) {
        std::fill(m_stamp.begin(), m_stamp.end(), 0u);
        m_query = 1;
    }
    const int i0 = static_cast<int>(std::floor((ox - half) / m_cell_w));
    const int i1 = static_cast<int>(std::floor((ox + half) / m_cell_w));
    const int j0 = std::max(0, static_cast<int>(std::floor((oy - half_m - m_y0) / m_cell_h)));
    const int j1 = std::min(m_cells_y - 1, static_cast<int>(std::floor((oy + half_m - m_y0) / m_cell_h)));
    const float k = static_cast<float>(narrow), hx = static_cast<float>(half), hy = half_m;
    for (int i = i0; i <= std::min(i1, i0 + m_cells_x - 1); ++i) {
        const int col = (i % m_cells_x + m_cells_x) % m_cells_x;
        for (int j = j0; j <= j1; ++j) {
            const size_t cell = static_cast<size_t>(col + j * m_cells_x);
            for (uint32_t n = m_cell_start[cell]; n < m_cell_start[cell + 1]; ++n) {
                const uint32_t id = m_cells[n];
                if (m_stamp[id] == m_query) continue;
                m_stamp[id] = m_query;
                const float* t = &m_tris[size_t{id} * 9];
                // The whole triangle goes round by its first corner, so one across the seam holds.
                double dx = t[0] - ox;
                dx -= m_wrap * std::round(dx / m_wrap);
                const float sx = static_cast<float>(dx) - t[0];
                Tri out_t;
                float* dst[3] = {out_t.a, out_t.b, out_t.c};
                for (int v = 0; v < 3; ++v) {
                    dst[v][0] = t[v * 3] + sx;
                    dst[v][1] = static_cast<float>(t[v * 3 + 1] - oy);
                    dst[v][2] = static_cast<float>(t[v * 3 + 2] - oz);
                }
                if (std::max({out_t.a[0], out_t.b[0], out_t.c[0]}) < -hx || std::min({out_t.a[0], out_t.b[0], out_t.c[0]}) > hx
                    || std::max({out_t.a[1], out_t.b[1], out_t.c[1]}) < -hy || std::min({out_t.a[1], out_t.b[1], out_t.c[1]}) > hy)
                    continue;
                for (float* v : dst) v[0] *= k;
                out.push_back(out_t);
            }
        }
    }
}

} // namespace physics
