#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "world/screen.h"

// Binary chunk formats written by tools/export_chunks.py, and the building
// prototypes written by tools/prototypes.py. Byte-level reference:
// docs/WORLD_PIPELINE.md and tools/PROTOTYPES_INTEGRATION.md.
namespace world {

#pragma pack(push, 1)
struct ChunkHeader                         // 40 bytes, magic "CHNK", version 1
{
    char     magic[4];
    uint32_t version;
    int32_t  i, j;
    float    centre_x, centre_y;
    uint32_t vertex_count, index_count, building_count, monument_count;
};

struct Vertex                              // maps 1:1 onto the bgfx terrain layout
{
    float   pos[3];
    float   nrm[3];
    uint8_t rgba[4];
};

// What a terrain vertex's surface is, for the shader (fs_world). The files carry it only
// as colour (rgba[3] is 255; 254 marks the hills' tinted grass, 253 the river's banks);
// load_world recognises the palette's park and water and puts this in rgba[3] instead.
enum TerrainSurface : uint8_t
{
    k_surface_plain = 0,
    k_surface_grass = 1,
    k_surface_water = 2,
    k_surface_bank  = 3,   // the river channel's concrete: rgb is its slab pattern (shaders/bank.sh)
    k_surface_dirt  = 4,   // the forests' footpaths (tools/paths.py; 252 in the files)
    k_surface_paved = 5,   // the parks' (251 in the files)
    // Asphalt, and the ground of the city: hexagonal paving where streets run at every angle, slabs where
    // they follow the map's axes (Manifest::strips, works). shaders/paving.sh.
    k_surface_road     = 6,
    k_surface_hexagons = 7,
    k_surface_slabs    = 8,
};

struct BuildingInst                        // chunk-local, placed as translate · rotateZ(rot)
{
    uint16_t type;
    uint16_t lod_hint;
    float    x, y, z, rot;
};

struct MonumentInst
{
    uint16_t size;                         // 0 = S, 1 = M, 2 = L
    uint16_t pad;
    float    x, y, z;
};

// A tree in trees.bin (tools/place_trees.py), chunk-local in fixed point.
struct TreeRecord
{
    uint16_t x, y;      // across the chunk: (x / 65535 - 0.5) * chunk_x from its centre
    uint8_t  kind;      // bits 0-6 species (manifest order); bit 7: stands on a river island
    uint8_t  scale;     // 0.5 + scale / 255, uniform
    uint16_t rot;       // about z, rot / 65536 * 2 pi
    uint16_t z;         // its foot above the floor, cm (version 2; on the hills)
};

// Version 1, before the hills: no z (islands at the manifest's island_z, else 0).
struct TreeRecordV1
{
    uint16_t x, y;
    uint8_t  kind;
    uint8_t  scale;
    uint16_t rot;
};

// One stone module of a bridge in bridges.bin, or one of a maglev line in maglev.bin or a station
// in stations.bin, where z is the running surface's (tools/export_chunks.py). Module-local (x along the road, y across it, z up from the roadway) goes to
// translate(x, y, z) · rotateZ(rot) of (stretch · x, y, z + slope · stretch · x).
struct BridgeRecord
{
    uint16_t type;                         // into BridgeManifest::types
    uint16_t bridge;                       // which bridge (or line) it belongs to
    int16_t  i, j;                         // the chunk whose centre x, y are relative to
    float    x, y, z, rot, stretch, slope;
};

// Building prototype vertex (prototypes.bin v2), its own bgfx layout. UVs are
// metric: u along the wall, phased so bay centres sit at u = bay/2 (mod bay), and
// v above the building base. Tangent is the wall direction; w is always +1.
struct BuildVertex
{
    float pos[3];
    float nrm[3];
    float tan[4];
    float uv[2];
};
#pragma pack(pop)

static_assert(sizeof(ChunkHeader) == 40);
static_assert(sizeof(Vertex) == 28);
static_assert(sizeof(BuildingInst) == 20);
static_assert(sizeof(MonumentInst) == 16);
static_assert(sizeof(BuildVertex) == 48);
static_assert(sizeof(TreeRecord) == 10);
static_assert(sizeof(TreeRecordV1) == 8);
static_assert(sizeof(BridgeRecord) == 32);

struct ChunkData
{
    ChunkHeader               header{};
    std::vector<Vertex>       vertices;
    std::vector<uint32_t>     indices;
    std::vector<BuildingInst> buildings;
    std::vector<MonumentInst> monuments;
};

// Which piece of a building a prototype mesh is. Collision is the solid massing
// (courtyard and passage open), in its own file; physics never sees the detail shell.
enum ProtoPart : uint16_t
{
    k_part_exterior     = 0,
    k_part_glazing      = 1,   // a pane in every window, drawn with interior mapping
    k_part_interior     = 2,   // rooms and slabs, LOD0 only, drawn near the player
    k_part_collision    = 3,
    k_part_door_glazing = 4,   // street doors only; dropped where the interior is drawn
    k_part_count
};

// Surface material of a building vertex, carried as BuildVertex::tan[3] = 1 + material
// (the tangent's handedness is unused, every tangent is a plain wall direction).
// prototypes.bin writes 1 throughout, so its meshes are all facade; the Forma-modelled
// LOD0 exteriors (building_models.h) use the rest.
enum BuildingMaterial : uint8_t
{
    k_mat_facade = 0,   // wall masonry; colour from the manifest's building material
    k_mat_trim,         // dressed stone: mouldings, surrounds, cornice, balconies
    k_mat_roof,         // zinc
    k_mat_iron,         // railings
    k_mat_frame,        // window casements
    k_mat_count,        // of the materials the glb models name
    // A skyscraper's wall between its piers (tools/towers.py): in the facade's colour, with
    // the windows of every storey drawn by fs_building from PrototypeIndex::tower.
    k_mat_strip = k_mat_count,
    k_mat_glass,        // a factory's windows and lanterns (tools/factories.py): dark from outside, bright within
};

struct PrototypeMesh
{
    uint16_t                 type = 0;
    uint16_t                 lod  = 0;
    uint16_t                 part = 0;
    std::vector<BuildVertex> vertices;
    std::vector<uint32_t>    indices;

    bool empty() const { return indices.empty(); }
};

struct LodBand
{
    float max_distance = 0;   // metres; the band runs from the previous band's max
    bool  openings     = false;   // real window openings, so glazing is drawn
};

// prototypes.json: everything about the prototypes that isn't mesh data. The
// per-type building plans (walls, bays, doors, floors) are in the file too but
// not parsed yet; nothing consumes them.
struct PrototypeIndex
{
    std::vector<LodBand> lod_bands;
    float                interior_max_distance = 0;
    // Facade tile, for the material that redraws windows on walls without openings.
    // Windows are centred in the bay, with a semicircular head of half their width.
    float bay = 0;          // tile size; UVs repeat every `bay` metres
    float window_w = 0, window_h = 0, window_sill = 0;   // height includes the arch
    float recess = 0;       // how deep the LOD0 openings are
    // The pattern on the skyscrapers' walls (tools/towers.py FACADE), metres: bay, pier width,
    // storey, ground storey; then sill and head of a window, and of the ground storey's; then
    // how far the windows lie behind the piers. Zero in worlds without towers.
    float tower[9] = {};
    std::string          shell_file, interior_file, collision_file;
};

struct BuildingType
{
    std::string name;
    float       height    = 0.0f;
    bool        courtyard = false;
    bool        tower     = false;   // a skyscraper of the grid strips
    bool        light     = false;   // one of the tallest: a light on its top at night
    bool        factory   = false;   // a steel shed of the districts along the lateral maglev lines
    // The plot, counter-clockwise, origin at the middle of its street edge: what the
    // generator packs edge to edge. The walls stand a little inside it (the manifest's
    // building_inset, already in the prototypes).
    float       plot[4][2] = {};
};

// Surface pattern of a wall, by fs_building's masonry mode.
enum FacadeFinish : uint8_t
{
    k_finish_regolith = 0,   // pale sintered-regolith brick, the original look
    k_finish_plaster,
    k_finish_concrete,
    k_finish_brick,
    k_finish_steel,          // corrugated sheet; the factories'
};

// One of the finishes city blocks come in (the manifest's facades; facades.h).
struct Facade
{
    std::string  name;
    FacadeFinish finish  = k_finish_regolith;
    float        share   = 1;             // of the blocks, relative to the others with its use
    int          use     = 0;             // whose it is: k_use_city, k_use_factory or k_use_tower
    float        rgb[3]  = {1, 1, 1};
    float        trim[3] = {1, 1, 1};     // dressed stone on the LOD0 models
};
inline constexpr size_t k_max_facades = 12;  // u_facades in vs_building.sc and vs_plate_building.sc
inline constexpr int k_use_city = 0, k_use_factory = 1, k_use_tower = 2;   // Facade::use

// One tree species as the manifest's trees block lists it. The models are matched
// by name (assets/models/trees/index.json); these numbers are what the world
// itself needs without them: collision and the coarse shadow.
struct TreeSpecies
{
    std::string name;
    float       height           = 0;   // at scale 1
    float       crown_radius     = 0;
    float       crown_base       = 0;   // lowest foliage, roughly
    float       trunk_radius     = 0;
    float       collision_height = 0;   // trunk collider, from the ground
    float       shadow           = 0;   // fraction of the column's light the crown stops
};

struct TreeManifest
{
    std::string              file;            // relative to the world directory
    float                    island_z = 0.15f;
    std::vector<TreeSpecies> species;
};

// trees.bin: every tree, sorted by chunk (offsets[j * columns + i] is chunk (i, j)'s first).
struct TreeFile
{
    uint32_t                version = 0;   // 1: no z in the records (filled in as 0)
    uint32_t                columns = 0, rows = 0, species = 0;
    std::vector<uint32_t>   offsets;   // columns * rows + 1
    std::vector<TreeRecord> trees;
};

// The manifest's bridges block, or its maglev or stations block: where the modules are listed, and
// what of each the player collides with. The models are matched by name
// (assets/models/{bridges,maglev,stations}/index.json).
struct BridgeType
{
    std::string                       name;
    std::vector<std::array<float, 6>> boxes;   // module-local (x0, y0, z0, x1, y1, z1)
    std::vector<std::array<float, 9>> tris;    // ... and what isn't square: a triangle's corners
    // What keeps the light off the ground: (x0, y0, x1, y1), its underside at x0 and at x1.
    std::vector<std::array<float, 6>> shade;
    // A ride that turns (the features' carousels and wheels), rad/s: about its own z axis, or with
    // `axle` about its x axis at height `axle_z`. 0: it stands still.
    float spin = 0;
    bool  axle = false;
    float axle_z = 0;
    // A wheel's car: it goes round with the wheel it was placed at (same origin and heading), `orbit` m out
    // from its axle at `axle_z`, at that wheel's `spin`, from the angle in its record's slope, hanging level.
    float orbit = 0;
    // A lamp (the manifest's lamps block, tools/lamp_shapes.py): where its light is, module-local, the
    // radius its pool of light reaches and how bright that is at its middle. power 0: not a light.
    std::array<float, 3> glow{};
    float reach = 0, power = 0;
    std::vector<Screen> screens;        // what the game writes on it
    std::vector<std::array<float, 4>> seats;    // where one can sit: (x, y, the cushion's z, degrees one faces from +x)
    // A cellar's (tools/cellar_shapes.py): its room (x0, y0, z0, x1, y1, z1), and by name what one can look at closely:
    // where, and how far off that a look still means it (0: only a place).
    std::array<float, 6> room{};
    std::vector<std::pair<std::string, std::array<float, 4>>> points;
};

struct BridgeManifest
{
    std::string             file;              // relative to the world directory
    float                   width = 0;         // of the roadway or the deck, metres
    std::vector<BridgeType> types;
};

// Who runs on a track of a maglev line.
enum class TrackService : uint8_t { Loop, Local, Express };

struct MaglevTrack
{
    double       offset = 0;    // off the line's middle: toward +y on the lines round the cylinder, +x on the others
    TrackService service = TrackService::Loop;
};

// A stretch of maglev line: along the axis at one x, or round the cylinder at one y.
struct MaglevLine
{
    bool   axial = false;
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;   // its middle, map metres; x1 may lie past the map's edge
    double z = 0;                            // altitude of the running surface
    std::vector<MaglevTrack> tracks;
};

// Where the maglev's lines cross, and the plot its station stands on: a rectangle in map metres.
struct StationPlot
{
    double x = 0, y = 0;
    float  half_x = 0, half_y = 0;
    int    zone = 0, index = 0;     // its strip, and its place along that, from the south
};

// The hubs at the apex of each end cap (tools/hub_shapes.py has the picture; world/hub.h the
// frame): true metres, z along the axis from the apex inward.
struct HubEnd
{
    std::string name;
    int         inward = 1;             // which way z runs along the map: +1 toward +y (the south hub)
    double      apex_y = 0;             // map y of the apex, on the axis
    float       hatch_rgb[3] = {1, 1, 1};
    bool        cargo = false;          // the docking gear: the north hub's
    bool        works = false;          // the Heat Works stand here (docs/decisions/0032), not a hub: no drum
};

// The three trusses that hold the light column's cap, in a hub's frame: the first at `at` degrees about
// z (from x toward y), the rest evenly round; each a straight girder from its foot on the collar round
// the shell's end to its head on the cap, (radius, z) of their middles; `reach` is how far its conduits
// stand off its middle line.
struct HubTrusses
{
    int   count = 0;
    float at = 0;
    float foot[2] = {0, 0}, head[2] = {0, 0};
    float reach = 0;
};

// The hangar at the drum's end, where the craft are kept: its bays, one to a doorway in the bulkhead,
// the first at the drum's angle 0 (world::DrumMap x = 0), the rest evenly round the way x runs. Radii
// from the axis, z in from the apex (tools/hub_shapes.py).
struct HubHangar
{
    int   bays = 0;
    float middle = 0;                           // z of a craft's middle in its bay
    float trap_z[2] = {0, 0}, trap_half = 0;    // the trap door: along z; round the floor each side
    float leaf[2] = {0, 0}, leaf_slide = 0;     // its leaves' radii, and how far they slide to open
    float gate_z = 0, gate_w = 0, gate_h = 0, gate_leaf = 0;
    float end = 0;                              // the inside of the glass end
    float beam[2] = {0, 0};                     // the harness beam's radii, holding a craft at rest
    float travel[2] = {0, 0};                   // how far it moves on its rails from there
    float harness = 0;                          // its spreader's radius then
    float craft[3] = {0, 0, 0};                 // the largest craft: long, across, high
    float lugs = 0;                             // a craft's lugs over its feet, where the harness takes it
    float rest = 0;                             // the radius of a craft's feet on its doors
};

// A point of a craft's route: time from the route's start, then the position, velocity and
// acceleration of its middle in the north hub's frame.
struct CraftKnot
{
    double t = 0;
    double p[3] = {0, 0, 0}, v[3] = {0, 0, 0}, a[3] = {0, 0, 0};
};

// The craft's routes (tools/craft_routes.py), for the first pad: turned about the hub's z for the
// others, which lie alike between the trusses. `release` is the hub angle of a bay as it lets its craft
// go, from the first pad's (`pad_phi`); `drop` the seconds it falls free, `lift` how far the harness
// lifts it off its doors first; `queue` the z on the axis where it stops on the way in.
//
// Two services besides go to the Heat Works' gallery (docs/decisions/0035-flights-to-the-gallery.md): from bay
// `gallery_bay`, whose craft would else have flown to pad `gallery_pad`, direct, as the routes stand; and from the
// south pads, by the routes for the first of them turned for the others. No bay (-1): neither flies.
struct HubFlights
{
    double pad_phi = 0, drop = 0, lift = 0, release = 0, queue = 0;
    std::vector<CraftKnot> out, back, axis;
    int gallery_bay = -1, gallery_pad = 0;
    std::vector<CraftKnot> direct_out, direct_back, shuttle_out, shuttle_back;
};

// The cooling's big pipes where they show (tools/brine_pipes.py; world/pipes.h has them): `bundles` alike
// round each hub, a flange and a saddle every so many metres along one, and the colours by world::PipeKind.
struct HubPipes
{
    int                               bundles = 0;      // 0 in worlds from before them
    float                             saddle_every = 0;
    std::vector<std::array<float, 3>> colors;
};

// The Heat Works' rooms (tools/hub_shapes.py), in their end's frame: the gallery's ceiling and floor from
// the axis and its ends along it; the garden's middle on the axis and its radius.
struct HubWorks
{
    float gallery[4] = {0, 0, 0, 0};
    float garden[2]  = {0, 0};
    float window[2]  = {0, 0};     // its radius, and the z where what is outside is drawn
    // The craft's berths at the gallery's city side: their angles round the axis (degrees), the shuttles' first, one
    // to a south pad, then the direct flights'; the radius of a craft's feet in one and its middle's z; and the
    // doorway in the glass: half its width, its edge nearest the axis, the hood's mouth, half its leaves' thickness.
    std::vector<float> berth_at;
    float berth_rest = 0, berth_middle = 0, berth_half = 0, berth_top = 0, berth_hood = 0, berth_leaf = 0;
    float berth_sign[4] = {0, 0, 0, 0};     // the board over it: from and to the axis, half its width, its face's z
};

// The ferry to the other cylinder, in the north hub's bay (tools/hub_shapes.py, FERRY_*): distances from the axis and in
// from the apex, of its soles and its middle.
struct HubFerry
{
    float middle = 0, rest = 0;             // what of its height runs along the axis; its soles on the rails
    int   sector = 0, sectors = 6;          // whose middle line its doorway in the steel wall is on
    float z[3] = {0, 0, 0}, lock = 0;       // its middle: off the axis, on the rails, against the wall; in the lock
    float hatch_slide = 0;                  // how far each half of the outer hatch goes
    float gate[5] = {0, 0, 0, 0, 0};        // the doorway: wide, high, the wall's two faces, half its leaves' thickness
};

struct HubManifest
{
    float hatch_radius = 0;
    float shell_radius = 0, shell_length = 0, shell_thickness = 0;
    float bay = 0, wall = 0;            // the apex to the steel wall; its thickness
    float drum_radius = 0, floor_radius = 0;
    float spin = 0;                     // the drum's, rad/s, the same way as the habitat's
    float drum_z0 = 0, drum_z1 = 0, bulkhead = 0;
    float bulkhead_glass = 0, door[2] = {0, 0};     // glass from the axis to here; its doorways, a bay's each: wide, high
    float opening = 0, axis_clear = 0;
    float container_radius = 0, container_length = 0;
    HubTrusses trusses;                 // count 0 in worlds from before them
    float      cap_radius = 0, cap_z[2] = {0, 0};   // the column's dark cap
    HubHangar  hangar;                  // bays 0 in worlds from before the craft
    std::optional<HubFlights> flights;
    std::optional<HubFerry>   ferry;    // absent in worlds from before it
    HubPipes   pipes;
    HubWorks   works;
    std::vector<HubEnd> ends;
};

// A landing pad for the craft, at an end of a strip: where a craft's feet stand on it.
struct LandingPad
{
    double x = 0, y = 0;
    float  alt = 0, radius = 0;
    int    end = 1;         // which end of the strip: +1 north (+y), -1 south
};

// A transfer table past an end of a strip (tools/station_shapes.py): a train stands on its deck at (x, y)
// and is carried to to_x, the other local track.
struct TransferTable
{
    double x = 0, to_x = 0, y = 0;
    float  length = 0;
    int    end = 1;         // which end of the strip: +1 north (+y), -1 south
};

struct ChunkEntry
{
    int         i = 0, j = 0;
    std::string file;
};

// A strip's streets (tools/street_signs.py): named avenues along it, from its west edge (-x) to its east, and
// numbered streets across it, 1st Street at street_y and each next one `pitch` on (southward, so negative). A strip that
// ends south of where another does starts at a higher number, so that a number is level in all of them.
struct StreetGrid
{
    struct Avenue
    {
        double      x = 0;      // its middle; 0 <= x < the map's width
        std::string name;       // "Turing"
    };
    std::string         name;       // the strip's own: "Xanadu"
    std::string         theme;
    std::vector<Avenue> avenues;
    double              street_y = 0, pitch = 0;
    int                 first    = 1;       // the numbers of its northmost street and its southmost
    int                 streets  = 0;
};

struct Manifest
{
    double map_w = 0, map_h = 0;
    double chunk_x = 0, chunk_y = 0;
    double radius = 0;
    int    spin   = 1;          // +1: its floor moves toward map +x; −1 toward −x, in the second of the pair
    std::string cylinder, title;    // its settings' name (tools/cylinders/), what it is called, and its seed
    int         seed = 0;
    std::string twin, twin_title;   // the cylinder beside it, that its ferry goes to; empty for none
    int         twin_seed = 0;
    int    columns = 0, rows = 0;
    // Chunk rows beyond each end (j in [-end_rows, 0) and [rows, rows + end_rows)):
    // terrain only: the end mountains, under the caps. 0 in older worlds.
    int    end_rows = 0;

    std::vector<BuildingType> building_types;
    float                     building_rgb[3] = {1, 1, 1};   // the building material
    std::vector<Facade>       facades;   // empty in older worlds: all building_rgb
    // As in the chunks, for tag_surfaces. Without them (older worlds) nothing is a road or pavement.
    std::optional<std::array<uint8_t, 3>> road_rgb, ground_rgb;
    uint8_t                   park_rgb[3] = {0, 0, 0}, water_rgb[3] = {0, 0, 0};
    float                     bank_rgb[3] = {1, 1, 1};   // the river channel's concrete (its vertices carry data)
    float                     water_z = 0;               // the river's level, metres from the ground
    double                    water_cell = 0;            // between the nodes of water.bin (world/water.h); 0: there is none
    std::vector<ChunkEntry>   chunks;
    std::optional<TreeManifest> trees;   // absent in worlds planted before trees
    std::optional<BridgeManifest> bridges;   // absent in worlds from before the stone bridges
    std::optional<BridgeManifest> maglev;    // and from before the maglev lines
    std::vector<StationPlot>      stations;  // strip by strip, from y = 0
    std::vector<MaglevLine>       lines;     // where the trains run (game/trains.h)
    std::optional<BridgeManifest> platforms;     // the stations' own modules
    std::optional<BridgeManifest> props;         // the parks' benches (tools/paths.py); absent in older worlds
    std::optional<BridgeManifest> diners;        // the corner diners (tools/diners.py); likewise
    // The skyscrapers' ground floors (tools/ground_floors.py); likewise. A shop's heading is up to
    // k_accents - 1 whole turns too large, which is its colour.
    std::optional<BridgeManifest> shops, eateries, lobbies, fronts;     // fronts: the old city's ground floors
    std::optional<BridgeManifest> cellars;     // under the skyscrapers (tools/cellar_shapes.py)
    std::optional<BridgeManifest> cathedrals;
    std::optional<BridgeManifest> riverwalk, marina;    // what stands on the walks by the river; docks and boats
    struct Marina { double x = 0, y = 0; };
    std::vector<Marina>           marinas;              // the middles of theirs, on the river
    std::optional<BridgeManifest> landmarks;     // the roundabouts' statues and domed halls; likewise
    // Where those are: a stretch of a strip each, "park", "stadium", "fair" or "zoo".
    struct Site
    {
        std::string kind;
        double      x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    };
    std::vector<Site>             sites;
    std::optional<BridgeManifest> features;      // the strips' stadiums, park, fairs and zoos; likewise
    std::optional<BridgeManifest> lamps;         // the street and park lamps (tools/street_lamps.py); likewise
    std::optional<BridgeManifest> street_signs;  // on the streets' corners (tools/street_signs.py); likewise
    std::vector<std::string>      sign_names;    // what their blades say, UTF-8
    std::optional<HubManifest>    hubs;          // absent in worlds from before them
    std::vector<LandingPad>       pads;          // the strips' north ends, then their south
    std::vector<TransferTable>    tables;        // two to a strip; none in worlds from before them
    // The skyscraper strips, as map rectangles (x0, y0, x1, y1; x within the map, not wrapping). Empty in
    // worlds from before them.
    std::vector<std::array<double, 4>> strips;
    std::vector<StreetGrid>            grids;    // the same strips' streets; none in worlds from before their names
    // The factories' belts, likewise, but these may reach past the map's width.
    std::vector<std::array<double, 4>> works;
    // The light column: its radius, and how far short of each apex it stops (0 in worlds from before
    // the hubs, where it ran to the poles).
    float                         column_radius = 30, column_gap = 0;
    // Each monument size's top above the floor (S, M, L): platform plus monument, the
    // dome's apex for L. From the manifest's monuments block; 0 if it has none.
    float                     monument_top[3] = {0, 0, 0};
};

std::optional<Manifest>                   load_manifest(const std::string& path);
std::optional<ChunkData>                  load_chunk(const std::string& path);
std::optional<PrototypeIndex>             load_prototype_index(const std::string& path);
std::optional<std::vector<PrototypeMesh>> load_prototypes(const std::string& path);
std::optional<TreeFile>                   load_tree_file(const std::string& path);
std::optional<std::vector<BridgeRecord>>  load_bridge_file(const std::string& path);

} // namespace world
