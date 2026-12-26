#include "physics/axis_world.h"

#include <algorithm>
#include <cmath>

namespace physics {

namespace {

constexpr double k_cell = 4.0;   // m

} // namespace

void AxisWorld::begin(double radius, double column_radius, double column_from)
{
    *this           = {};
    m_radius        = radius;
    m_column_radius = column_radius;
    m_column_from   = column_from;
}

void AxisWorld::add(const float* t, size_t count)
{
    for (size_t k = 0; k < count; ++k, t += 9) {
        const auto out = [&](int v) { return std::hypot(double{t[v * 3]}, double{t[v * 3 + 1]}) > k_reach; };
        if (out(0) && out(1) && out(2)) continue;
        m_tris.insert(m_tris.end(), t, t + 9);
    }
}

void AxisWorld::finish()
{
    const size_t n = triangles();
    m_stamp.assign(n, 0);
    m_query = 0;
    m_cell_start.clear();
    m_cells.clear();
    if (!n) return;
    double hi[3] = {-1e30, -1e30, -1e30};
    std::fill(m_lo, m_lo + 3, 1e30);
    for (size_t k = 0; k < m_tris.size(); ++k) {
        m_lo[k % 3] = std::min(m_lo[k % 3], double{m_tris[k]});
        hi[k % 3]   = std::max(hi[k % 3], double{m_tris[k]});
    }
    for (int c = 0; c < 3; ++c) m_cells_n[c] = std::max(1, static_cast<int>(std::ceil((hi[c] - m_lo[c]) / k_cell)));

    const auto cells_of = [&](size_t k, auto&& fn) {
        const float* t = &m_tris[k * 9];
        int a[3], b[3];
        for (int c = 0; c < 3; ++c) {
            const double lo = std::min({t[c], t[c + 3], t[c + 6]}), top = std::max({t[c], t[c + 3], t[c + 6]});
            a[c] = std::clamp(static_cast<int>((lo - m_lo[c]) / k_cell), 0, m_cells_n[c] - 1);
            b[c] = std::clamp(static_cast<int>((top - m_lo[c]) / k_cell), 0, m_cells_n[c] - 1);
        }
        for (int z = a[2]; z <= b[2]; ++z)
            for (int y = a[1]; y <= b[1]; ++y)
                for (int x = a[0]; x <= b[0]; ++x)
                    fn(static_cast<size_t>(x) + static_cast<size_t>(m_cells_n[0]) * (static_cast<size_t>(y) + static_cast<size_t>(m_cells_n[1]) * static_cast<size_t>(z)));
    };
    m_cell_start.assign(static_cast<size_t>(m_cells_n[0]) * m_cells_n[1] * m_cells_n[2] + 1, 0);
    for (size_t k = 0; k < n; ++k) cells_of(k, [&](size_t cell) { ++m_cell_start[cell + 1]; });
    for (size_t c = 1; c < m_cell_start.size(); ++c) m_cell_start[c] += m_cell_start[c - 1];
    m_cells.resize(m_cell_start.back());
    std::vector<uint32_t> fill(m_cell_start.begin(), m_cell_start.end() - 1);
    for (size_t k = 0; k < n; ++k) cells_of(k, [&](size_t cell) { m_cells[fill[cell]++] = static_cast<uint32_t>(k); });
}

// Two triangles in the plane through `at` with normal n, `half` metres each way from `at` and not past z_from,
// relative to o.
void AxisWorld::add_flat(const double at[3], const double n[3], double half, double z_from, const double o[3],
                         std::vector<Tri>& out) const
{
    // One edge round the axis, the other as near along it as the plane goes.
    double u[3] = {-n[1], n[0], 0.0};
    const double len = std::hypot(u[0], u[1]);
    if (len > 1e-9) u[0] /= len, u[1] /= len;
    else u[0] = 1.0, u[1] = 0.0;
    const double w[3] = {n[1] * u[2] - n[2] * u[1], n[2] * u[0] - n[0] * u[2], n[0] * u[1] - n[1] * u[0]};
    float p[4][3];
    static const int k_sign[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    for (int v = 0; v < 4; ++v) {
        double q[3];
        for (int c = 0; c < 3; ++c) q[c] = at[c] + half * (k_sign[v][0] * u[c] + k_sign[v][1] * w[c]);
        q[2] = std::max(q[2], z_from);
        for (int c = 0; c < 3; ++c) p[v][c] = static_cast<float>(q[c] - o[c]);
    }
    const auto tri = [&](int a, int b, int c) {
        Tri t;
        std::copy(p[a], p[a] + 3, t.a);
        std::copy(p[b], p[b] + 3, t.b);
        std::copy(p[c], p[c] + 3, t.c);
        out.push_back(t);
    };
    tri(0, 1, 2);
    tri(0, 2, 3);
}

void AxisWorld::gather(double x, double y, double z, float half, std::vector<Tri>& out) const
{
    const double o[3] = {x, y, z};
    // The dome, a sphere of the habitat's radius about the point as far in on the axis.
    const double d[3] = {x, y, z - m_radius}, far = std::hypot(d[0], d[1], d[2]);
    if (z < m_radius && far > m_radius - half) {
        const double n[3]  = {-d[0] / far, -d[1] / far, -d[2] / far};
        const double at[3] = {-n[0] * m_radius, -n[1] * m_radius, m_radius - n[2] * m_radius};
        add_flat(at, n, half + 2.0, -1e9, o, out);
    }
    // The light column.
    const double rho = std::hypot(x, y);
    if (m_column_radius > 0 && z > m_column_from - half && rho < m_column_radius + half && rho > 1e-6) {
        const double n[3]  = {x / rho, y / rho, 0.0};
        const double at[3] = {n[0] * m_column_radius, n[1] * m_column_radius, z};
        add_flat(at, n, half + 2.0, m_column_from, o, out);
    }
    if (m_cell_start.empty()) return;

    if (++m_query == 0) {
        std::fill(m_stamp.begin(), m_stamp.end(), 0u);
        m_query = 1;
    }
    int a[3], b[3];
    for (int c = 0; c < 3; ++c) {
        a[c] = std::max(0, static_cast<int>(std::floor((o[c] - half - m_lo[c]) / k_cell)));
        b[c] = std::min(m_cells_n[c] - 1, static_cast<int>(std::floor((o[c] + half - m_lo[c]) / k_cell)));
    }
    for (int k = a[2]; k <= b[2]; ++k)
        for (int j = a[1]; j <= b[1]; ++j)
            for (int i = a[0]; i <= b[0]; ++i) {
                const size_t cell = static_cast<size_t>(i) + static_cast<size_t>(m_cells_n[0]) * (static_cast<size_t>(j) + static_cast<size_t>(m_cells_n[1]) * static_cast<size_t>(k));
                for (uint32_t s = m_cell_start[cell]; s < m_cell_start[cell + 1]; ++s) {
                    const uint32_t id = m_cells[s];
                    if (m_stamp[id] == m_query) continue;
                    m_stamp[id] = m_query;
                    const float* t = &m_tris[size_t{id} * 9];
                    bool near = true;
                    for (int c = 0; c < 3 && near; ++c)
                        near = std::max({t[c], t[c + 3], t[c + 6]}) >= o[c] - half && std::min({t[c], t[c + 3], t[c + 6]}) <= o[c] + half;
                    if (!near) continue;
                    Tri r;
                    float* dst[3] = {r.a, r.b, r.c};
                    for (int v = 0; v < 3; ++v)
                        for (int c = 0; c < 3; ++c) dst[v][c] = static_cast<float>(t[v * 3 + c] - o[c]);
                    out.push_back(r);
                }
            }
}

} // namespace physics
