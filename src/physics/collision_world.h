#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace world { struct WorldData; }

namespace physics {

// A triangle relative to some query origin, in local map axes (x around, y along,
// z up). Small numbers only: callers do all contact maths in this frame.
struct Tri
{
    float a[3], b[3], c[3];
};

// A trunk collides a little wider than its modelled radius: the model flares at the
// foot and its bark is lumpy, and an octagon's flats are inside its circle.
// tools/place_trees.py (TRUNK_MARGIN) plants with the same figure.
inline constexpr float k_trunk_margin = 1.15f;

struct RayHit
{
    double alt      = 0;       // map altitude of the hit
    bool   building = false;   // hit a building rather than terrain
};

// Static collision geometry for a whole cylinder, in flat map space: the
// exporter's terrain triangles (roads, platforms, bridge decks, monuments),
// every building instance tested against its prototype's collision massing (a
// few dozen triangles, not the detail shell), so courtyards and passages stay
// open, and every tree's trunk as an open octagonal prism up to its crown. Flat
// space is close enough: next to a wall the rendered (curved, rigid-building)
// world differs from it by about a millimetre.
//
// Not beside the axis, where a metre round the cylinder is thirty on the map. What stands there
// (the maglev's scaffolds) is held as the straight, rigid thing it is, and turned into the query's
// own frame exactly.
//
// A uniform grid over the map, wrapping in x, lists which terrain triangles and
// building instances overlap each cell. It runs past both ends over the end rows
// (the mountains in the caps' bowls).
class CollisionWorld
{
public:
    bool build(const world::WorldData& world);
    bool empty() const { return m_cells.empty(); }

    // Appends every triangle whose cell overlaps the box [x ± half, y ± half] to
    // `out`, relative to (ox, oy, oz) in metres as they are at that altitude: along the
    // tangent, the axis and up. The box is in those too; x wraps.
    void gather(double ox, double oy, double oz, float half, std::vector<Tri>& out) const;

    // Highest surface at or below `from_alt` under map point (x, y).
    std::optional<RayHit> raycast_down(double x, double y, double from_alt) const;

private:
    // A building, or a module of a bridge, a maglev line, a station or a scaffold: an instance of
    // one of m_proto's shells.
    struct Building
    {
        uint16_t type;           // buildings' types, then the bridge modules'
        int16_t  chunk_col, chunk_row;
        float    x, y, z, rot;   // relative to the chunk centre
        float    cos_r, sin_r;
        float    stretch, slope; // bridge modules: along local x (world::BridgeRecord)
    };

    struct Tree
    {
        int16_t chunk_col, chunk_row;
        float   x, y, z;   // trunk base, relative to the chunk centre
        float   r, h;      // collision radius and height
    };
    enum class Kind { Terrain, Building, Tree };

    // Calls fn(kind, index within that kind) once per item listed in the cells the
    // box touches.
    template <typename Fn> void for_each_in_box(double x, double y, double half_x, double half_y, Fn&& fn) const;

    // A rigid module's triangle k in the frame of a body at map (x, y), as (tangent, axis,
    // altitude): the first two from the body, the third from the floor.
    struct Frame { double sin = 0, cos = 1, dy = 0; };
    Frame rigid_frame(const Building& b, double x, double y) const;
    void  rigid_triangle(const Building& b, const float* tri, const Frame& f, double out[3][3]) const;

    double m_radius = 0;
    double m_map_w = 0, m_map_h = 0, m_chunk_x = 0, m_chunk_y = 0;
    double m_y0 = 0;   // the grid's first row: the far edge of the terrain beyond y = 0
    int    m_columns = 0;

    // Terrain: 9 floats per triangle relative to its chunk centre, plus the chunk.
    std::vector<float>   m_terrain;
    std::vector<int32_t> m_terrain_chunk;   // packed col | row << 16

    std::vector<Building>           m_buildings;   // and bridge modules
    size_t                          m_building_types = 0;   // types from here on are bridges'
    std::vector<std::vector<float>> m_proto;       // per type: 9 floats per triangle, local
    std::vector<std::vector<float>> m_proto_box;   // per type: local xy bounds per triangle,
                                                   // (x0, y0, x1, y1), to reject before rotating
    std::vector<std::array<float, 2>> m_proto_rise;    // per type, if rigid: its lowest and highest z;
                                                       // otherwise (0, 0)

    std::vector<Tree> m_trees;

    // Grid: CSR lists of item ids, numbered terrain, then buildings, then trees.
    double                m_cell_w = 0, m_cell_h = 0;
    int                   m_cells_x = 0, m_cells_y = 0;
    std::vector<uint32_t> m_cell_start;   // m_cells_x * m_cells_y + 1
    std::vector<uint32_t> m_cells;

    mutable std::vector<uint32_t> m_stamp;   // per item: last query that visited it
    mutable uint32_t              m_query = 0;
};

} // namespace physics
