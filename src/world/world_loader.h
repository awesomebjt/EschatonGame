#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "world/formats.h"
#include "world/water.h"

namespace world {

// Several chunks' terrain merged into one mesh, so the whole cylinder draws in a
// few hundred calls instead of 3,200. Vertices are relative to the group centre;
// groups are a few km across at most, which float32 holds to well under a mm.
struct TerrainGroup
{
    double                centre_x = 0, centre_y = 0;   // map space
    std::vector<Vertex>   vertices;
    std::vector<uint32_t> indices;
    std::vector<uint32_t> chunk_ends;                   // where each chunk's run of indices ends, in order
};

// GPU instance record (two vec4s). Position stays chunk-relative and carries the
// chunk index, so the shader can rebuild a camera-relative offset without ever
// holding an absolute 25 km coordinate in float.
struct BuildingInstance
{
    float x, y, z, rot;           // relative to the owning chunk's centre
    float col, row, shade;        // chunk indices; per-instance tint seed in [0, 1)
    float facade;                 // index into Manifest::facades; 0 until assign_facades
};
static_assert(sizeof(BuildingInstance) == 32);

// GPU instance record for a tree (two vec4s), laid out like BuildingInstance.
// `spread` widens the crown of distant trees drawn for thinned-out neighbours
// (1 = as modelled); the renderer sets it per frame.
struct TreeInstance
{
    float x, y, z, rot;             // relative to the owning chunk's centre
    float col, row, scale, spread;  // chunk indices; uniform scale
};
static_assert(sizeof(TreeInstance) == 32);

// GPU instance record for a module of a bridge, a maglev line or a station (two vec4s): see BridgeRecord.
struct BridgeInstance
{
    float x, y, z, rot;                // relative to the owning chunk's centre
    float col, row, stretch, slope;    // chunk indices
};
static_assert(sizeof(BridgeInstance) == 32);

// Every tree of the cylinder (trees.bin), grouped for the renderer's per-frame
// selection: by chunk, then species, then a shuffled rank, so the first k of any
// (chunk, species) range are an even random sample of it. start[(j * columns + i)
// * species + s] is the first tree of species s in chunk (i, j).
struct TreeSet
{
    std::vector<TreeSpecies>  species;
    std::vector<TreeInstance> instances;
    std::vector<uint32_t>     start;     // columns * rows * species + 1
    int                       columns = 0, rows = 0;

    bool   empty() const { return instances.empty(); }
    size_t species_count() const { return species.size(); }
    uint32_t first(int i, int j, size_t s) const
    {
        return start[(static_cast<size_t>(j) * columns + i) * species.size() + s];
    }
    uint32_t end(int i, int j, size_t s) const { return first(i, j, s) + count(i, j, s); }
    uint32_t count(int i, int j, size_t s) const
    {
        const size_t k = (static_cast<size_t>(j) * columns + i) * species.size() + s;
        return start[k + 1] - start[k];
    }
};

// A chunk's terrain as the exporter wrote it, before the render-side cuts: flat
// map space is what collision runs in, so the curvature subdivision isn't needed.
struct CollisionChunk
{
    int                i = 0, j = 0;
    std::vector<float>   triangles;   // 9 floats per triangle, relative to the chunk centre
    std::vector<uint8_t> surfaces;    // per triangle: its TerrainSurface (world/formats.h), for footsteps
};

// One building type's meshes. Exterior exists at every LOD; glazing and door
// glazing only in bands with openings; interior at LOD0 only. The collision slot
// of each LOD stays empty; collision has its own member.
struct BuildingPrototype
{
    std::vector<std::array<PrototypeMesh, k_part_count>> lods;   // [lod][part]
    PrototypeMesh                                            collision;
};

// A monument, in absolute map metres: the base at (x, y, z), size 0 = S, 1 = M, 2 = L.
// The geometry is baked into the terrain; this is for what needs to know where they
// are (their lights at night).
struct Monument
{
    double  x = 0, y = 0;
    float   z = 0;
    uint8_t size = 0;
};

struct WorldData
{
    Manifest                                   manifest;
    PrototypeIndex                             proto_index;
    std::vector<TerrainGroup>                  groups;
    std::vector<std::vector<BuildingInstance>> buildings;    // indexed by building type
    std::vector<BuildingPrototype>             prototypes;   // indexed by building type
    std::vector<CollisionChunk>                collision;    // one per manifest chunk, same order
    size_t                                     monument_count = 0;
    std::vector<Monument>                      monuments;
    TreeSet                                    trees;        // empty if the world has none
    std::shared_ptr<const WaterGrid>           water;        // the river's and lakes' bed and current; may be null
    std::vector<std::vector<BridgeInstance>>   bridges;      // by Manifest::bridges->types; may be empty
    std::vector<std::vector<BridgeInstance>>   maglev;       // by Manifest::maglev->types, likewise
    std::vector<std::vector<BridgeInstance>>   platforms;    // and so on
    std::vector<std::vector<BridgeInstance>>   props;        // the benches
    std::vector<std::vector<BridgeInstance>>   diners;       // the corner diners' rooms, fronts and terraces
    std::vector<std::vector<BridgeInstance>>   cellars;
    std::vector<std::vector<BridgeInstance>>   shops, eateries, lobbies, fronts;   // the skyscrapers' ground floors, the old city's
    std::vector<std::vector<BridgeInstance>>   cathedrals;
    std::vector<std::vector<BridgeInstance>>   riverwalk, marina;
    std::vector<std::vector<BridgeInstance>>   landmarks;    // the statues and domed halls
    std::vector<std::vector<BridgeInstance>>   features;     // the strips' stadiums, park, fairs and zoos
    std::vector<std::vector<BridgeInstance>>   lamps;        // the street and park lamps
    std::vector<std::vector<BridgeInstance>>   street_signs; // on the streets' corners
    std::vector<std::vector<uint16_t>>         sign_names;   // of each of those, which of Manifest::sign_names it says
    // Building colour by BuildingMaterial. load_world sets every entry to the
    // manifest's building material; load_building_models sets the detail materials.
    std::array<std::array<float, 3>, k_mat_count> material_rgb{};
};

// Loads every chunk listed in `dir`/manifest.json, subdivides terrain for the
// cylindrical projection, and merges it into render groups. Multithreaded.
std::optional<WorldData> load_world(const std::string& dir);

// How far apart those lines are (metres of map x, a whole number to a chunk, from x = 0).
double terrain_facet(double chunk_x);

// Cuts every terrain polygon along lines of constant map X spaced `step` apart
// (`cut_origin` is any one line, in the same coordinates as the vertices), so no
// flat face spans more than `step` of arc once wrapped onto the cylinder. Lines
// are shared by every chunk, so neighbouring faces split at identical points and
// stacked layers stay parallel within each strip. Output positions are shifted by
// (ox, oy) and appended to `vout` / `iout`.
void cut_circumferential(const ChunkData& chunk, double cut_origin, double step, float ox, float oy,
                         std::vector<Vertex>& vout, std::vector<uint32_t>& iout);

} // namespace world
