#pragma once

#include <cstdint>
#include <vector>

#include "physics/collision_world.h"

namespace world { struct HubInterior; struct HubEndInterior; }

namespace physics {

// What one walks into in a hub's drum, in the drum's own map (world::DrumMap: x round its floor,
// wrapping, y along the axis, z up from the floor): its floor, ceiling and walls, and its
// furniture's boxes (world/hub_interior.h).
//
// Boxes become triangles at build, big ones (the floor, the bulkhead between its doorways) in pieces
// no longer than a grid cell, cut only across their own faces, so no seam inside them has a face to
// catch on. A uniform grid over the floor lists them, wrapping in x; a triangle near the seam keeps
// its own x, and gather wraps it whole, by its first corner.
class DrumCollision final : public StaticWorld
{
public:
    void build(const world::HubInterior& interior, const world::HubEndInterior& end);
    bool empty() const { return m_tris.empty(); }
    size_t triangles() const { return m_tris.size() / 9; }

    void gather(double ox, double oy, double oz, float half, std::vector<Tri>& out) const override;

private:
    void add_box(const double c[8][3], bool split, double lo, double hi);
    void add_quad(const double* a, const double* b, const double* c, const double* d);
    void index();

    double m_radius = 0, m_wrap = 0;
    double m_y0 = 0;
    double m_cell_w = 0, m_cell_h = 0;
    int    m_cells_x = 0, m_cells_y = 0;

    std::vector<float>    m_tris;           // 9 per triangle, the drum's map
    std::vector<uint32_t> m_cell_start;     // CSR over the grid
    std::vector<uint32_t> m_cells;

    mutable std::vector<uint32_t> m_stamp;  // per triangle: the last query that took it
    mutable uint32_t              m_query = 0;
};

} // namespace physics
