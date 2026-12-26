#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "physics/collision_world.h"

namespace physics {

// What is solid beside the axis, from one apex to the middle of the habitat, in that end's hub frame (world/hub.h):
// Cartesian, in metres, z in from the apex along the axis. The habitat's flat map can't say it there, where a metre
// across is a kilometre on the map.
//
// The meshes given to `add` are solid as they are drawn: the Heat Works, or the hub's shell; the column's trusses and
// cap; the pipes. The dome and the light column are too big and too smooth for that, so `gather` puts a flat piece of
// each where a body comes near it.
class AxisWorld final : public StaticWorld
{
public:
    // `radius`: the habitat's, and so the dome's. The column runs from `column_from` metres in to the far end.
    void begin(double radius, double column_radius, double column_from);
    // Nine floats a triangle. Those wholly farther out than `k_reach` are left out: nobody floats there.
    void add(const float* tris, size_t count);
    void finish();

    size_t triangles() const { return m_tris.size() / 9; }

    // The triangles near (x, y, z), relative to it, along the hub frame's axes; `half` is a cube's.
    void gather(double x, double y, double z, float half, std::vector<Tri>& out) const override;

    static constexpr double k_reach = 210.0;   // m from the axis

private:
    void add_flat(const double at[3], const double n[3], double half, double z_from, const double o[3],
                  std::vector<Tri>& out) const;

    double m_radius = 0, m_column_radius = 0, m_column_from = 0;
    double m_lo[3] = {0, 0, 0};
    int    m_cells_n[3] = {0, 0, 0};

    std::vector<float>    m_tris;
    std::vector<uint32_t> m_cell_start;     // CSR over the grid
    std::vector<uint32_t> m_cells;

    mutable std::vector<uint32_t> m_stamp;  // per triangle: the last query that took it
    mutable uint32_t              m_query = 0;
};

} // namespace physics
