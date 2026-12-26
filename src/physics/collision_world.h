#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace world { struct WorldData; struct WaterGrid; }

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

// What a character collides with, as step_character asks for it: every triangle near a point, in
// local metres. The habitat's CollisionWorld is one, a hub's drum (DrumCollision) another.
struct Water
{
    double level = 0;               // the altitude of its surface
    float  depth = 0;               // m from there to its bed
    float  flow[2] = {0, 0};        // its current along x and y, m/s
};

class StaticWorld;
// How low a camera flies at (x, y): eye height over the floor, or in water to just off the bed.
double flight_floor(const StaticWorld& world, double x, double y);

class StaticWorld
{
public:
    // The water over or under map point (x, y), if there is any.
    virtual std::optional<Water> water(double, double) const { return std::nullopt; }

    // Appends every triangle whose cell overlaps the box [x ± half, y ± half] to `out`, relative to
    // (ox, oy, oz) in metres as they are at that altitude: along the tangent, the axis and up. The box
    // is in those too; x wraps.
    virtual void gather(double ox, double oy, double oz, float half, std::vector<Tri>& out) const = 0;

protected:
    ~StaticWorld() = default;
};

struct RayHit
{
    double  alt      = 0;       // map altitude of the hit
    bool    building = false;   // hit a building rather than terrain
    uint8_t surface  = 0;       // a terrain hit's world::TerrainSurface (grass, …); 0, plain, for a building; k_surface_water
                                // for the bed under the water
};

// Static collision geometry for a whole cylinder, in flat map space: the
// exporter's terrain triangles (roads, platforms, bridge decks, monuments),
// every building instance tested against its prototype's collision massing (a
// few dozen triangles, not the detail shell), so courtyards and passages stay
// open, and every tree's trunk as an open octagonal prism up to its crown. Flat
// space is close enough: next to a wall the rendered (curved, rigid-building)
// world differs from it by about a millimetre.
//
// Not near the axis, where a metre round the cylinder is many on the map: the hubs at the apexes
// have their own frame and collision (world/hub.h).
//
// A uniform grid over the map, wrapping in x, lists which terrain triangles and
// building instances overlap each cell. It runs past both ends over the end rows
// (the mountains in the caps' bowls).
class CollisionWorld : public StaticWorld
{
public:
    bool build(const world::WorldData& world);
    bool empty() const { return m_cells.empty(); }

    void gather(double ox, double oy, double oz, float half, std::vector<Tri>& out) const override;

    // The river and the lakes. Their surface isn't solid but the bed under it is, and a ray meets that. In worlds from
    // before water.bin it is the other way round.
    std::optional<Water> water(double x, double y) const override;

    // Highest surface at or below `from_alt` under map point (x, y).
    std::optional<RayHit> raycast_down(double x, double y, double from_alt) const;

    // How many trees stand within `radius` m of map point (x, y): how far into a wood that is.
    int trees_near(double x, double y, double radius) const;

private:
    // A building, or a module of a bridge, a maglev line or a station: an instance of one of
    // m_proto's shells.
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

    double m_radius = 0;
    double m_map_w = 0, m_map_h = 0, m_chunk_x = 0, m_chunk_y = 0;
    double m_y0 = 0;   // the grid's first row: the far edge of the terrain beyond y = 0
    int    m_columns = 0;

    // Terrain: 9 floats per triangle relative to its chunk centre, plus the chunk.
    std::vector<float>   m_terrain;
    std::vector<int32_t> m_terrain_chunk;   // packed col | row << 16
    std::vector<uint8_t> m_terrain_surface; // world::TerrainSurface

    std::vector<Building>           m_buildings;   // and bridge modules
    size_t                          m_building_types = 0;   // types from here on are bridges'
    std::vector<std::vector<float>> m_proto;       // per type: 9 floats per triangle, local
    std::vector<std::vector<float>> m_proto_box;   // per type: local xy bounds per triangle,
                                                   // (x0, y0, x1, y1), to reject before rotating

    std::vector<Tree> m_trees;

    std::shared_ptr<const world::WaterGrid> m_water;    // may be null

    // Grid: CSR lists of item ids, numbered terrain, then buildings, then trees.
    double                m_cell_w = 0, m_cell_h = 0;
    int                   m_cells_x = 0, m_cells_y = 0;
    std::vector<uint32_t> m_cell_start;   // m_cells_x * m_cells_y + 1
    std::vector<uint32_t> m_cells;

    mutable std::vector<uint32_t> m_stamp;   // per item: last query that visited it
    mutable uint32_t              m_query = 0;
};

} // namespace physics
