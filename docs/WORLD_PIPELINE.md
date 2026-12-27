# World Pipeline — Byte-Level Reference & Art Contract

Full detail backing the "World Data Formats" summary in the root `CLAUDE.md`. Read
that section first for the directory layout and the high-level shape; this file is
the byte-exact reference kept out of the root file so it doesn't load into every
session's context.

## Directory Layout

```
assets/world/
├── manifest.json            map constants, palette, building catalogue, chunk table
├── prototypes.json          prototype index: LOD bands, facade tile, per-type plans
├── prototypes.bin           exterior + glazing, 61 types × LOD0–3        (format v2)
├── prototypes_interior.bin  interior rooms, LOD0 only                    (format v2)
├── prototypes_collision.bin solid massing the player collides with       (format v2)
├── chunk_III_JJJ.bin        terrain mesh + building/monument instances, chunk-local
├── hills.npz                the rolling hills' heightfield (tools/hills.py), already
│                            meshed into the chunks; read by place_trees.py
├── bridges.bin              every stone module of every bridge (tools/export_chunks.py)
├── maglev.bin               every module of the maglev lines, in the same format
├── stations.bin             ... of their stations
├── props.bin                benches, and the clearings' logs, stones and flowers (tools/paths.py), in bridges.bin's format
├── diners.bin               the corner diners' rooms, fronts and terraces (tools/diners.py), likewise
├── shops.bin, eateries.bin, lobbies.bin   the skyscrapers' ground floors (tools/ground_floors.py), likewise
├── cellars.bin                 the plant rooms under them (tools/cellars.py), likewise
├── fronts.bin               the old city's ground floors (tools/fronts.py), likewise
├── cathedrals.bin           the cathedrals (tools/cathedrals.py), likewise
├── riverwalk.bin            what stands on the walks by the river (tools/riverwalk.py), likewise
├── marina.bin               the marinas' docks and boats, likewise
├── boats.bin                the boats under way and their lanes, laid out as traffic.bin is; the manifest's `boats` has their speed and
│                            each type's marina module (`name`), `crew` (x, y, z, heading, seated, chance) and `lights`, and whether it is `lit`
├── riverwalk.json           the walks' trees, lamps, people and ways; only the tools read it
├── cathedrals.json          the buildings that stood there, and their closes' trees and benches; only the tools read it
├── landmarks.bin            the roundabouts' statues, domed halls and steps, in the same format
├── features.bin             the strips' stadium, fairs and zoo, in the same format
├── street_signs.bin         the signs on the streets' corners (tools/street_signs.py), in the same format
├── people.bin               every person standing or sitting and every parked car (tools/street_life.py)
├── traffic.bin              the traffic's lanes and cars (tools/street_life.py)
├── walks.bin                the ways of those who walk (tools/walkers.py)
├── pipes.bin                the cooling's pipes at the hubs (tools/brine_pipes.py)
├── markings.bin             the paint on the roads and the manhole covers (tools/road_markings.py)
├── paths.npz                where the footpaths, benches and clearings keep trees off (tools/paths.py)
├── trees.bin                every park and forest tree (tools/place_trees.py)
└── minimap/                 the tablet's map, PNG tiles of all of the above (tools/minimap_bake.cpp)

assets/models/bridges/
├── index.json               module → glb per LOD, LOD bands, stone colour, triangle counts
└── NN_<module>/lod0…3.glb   bridge modules (tools/forma_bridges.py), plus units.forma sources

assets/models/maglev/        the maglev lines' modules, laid out likewise (tools/forma_maglev.py)
assets/models/stations/      the stations' (tools/forma_stations.py)
assets/models/props/         the benches' (tools/forma_props.py)
assets/models/diner/         the corner diners' (tools/forma_diner.py)
assets/models/shops/, eateries/, lobbies/   the skyscrapers' ground floors' (tools/forma_shops.py and so on)

assets/models/fronts/        the old city's (tools/forma_fronts.py)
assets/models/cathedrals/    the six cathedrals (tools/forma_cathedrals.py)
assets/models/riverwalk/     the riverwalks' pavilions, stairs, railings and stages (tools/forma_riverwalk.py)
assets/models/marina/        docks and boats (tools/forma_marina.py)

assets/models/hub/
├── index.json               part → glb per LOD, LOD bands, materials (colours) in order, props
├── interior.json            the drums' furniture, walls and start (tools/hub_interior.py)
├── 00_shell/, 01_drum/, 02_spar/   lod0…3.glb, the hub's three parts (tools/forma_hub.py)
├── 08_works/                lod0…3.glb, the Heat Works
├── 09_berth_a/, 10_berth_b/ lod0…1.glb, a gallery doorway's leaves
├── 03_leaf_a/ … 07_gate_b/  lod0…1.glb, a bay's moving parts: trap-door leaves, harness, gate leaves
└── props/                   one glb per piece of furniture

assets/models/craft/
├── index.json               size, cabin, door and hinge, hull and cabin boxes, materials, LOD bands
└── 00_body/, 01_door/       lod0…3.glb, the passenger craft and its nose door (tools/craft.py)

assets/models/trains/
├── index.json               cars, their collision boxes and doors, how a train is made up
└── nose_lod0…3.glb, mid_lod0…3.glb   the two kinds of car (tools/trains.py)

assets/models/trees/
├── index.json               species → glb per LOD, LOD bands, triangle counts
└── NN_<species>/lod0…3.glb  tree models (tools/forma_trees.py), plus tree.forma sources
```

`manifest.json` is the human-readable index: map constants (map size, chunk size, wrap
width), the material colour palette, the building catalogue with exact plots
(`footprint`: what the generator packs edge to edge) and heights, how far inside them the
walls stand (`building_inset`, sides and back), the facade finishes (`facades`: name,
finish, share, colour, trim, and `use`: `factory` for the steel ones, `tower` for the skyscrapers' fins; the engine has room for 12), roundabout specs (S/M/L radii and counts), the skyscraper
strips (`strips`: axis, rectangle, station and street pitch), the factory districts (`works`:
the strip, lateral line and side each is on, and its rectangle `[x0, y0, x1, y1]`, whose x may
pass 0 or the map's width), the forests between them (`forests`: rectangles likewise, which
`place_trees.py` plants as forest), and the chunk table. In the catalogue, types 0–19 are the old city's, 20–39 the
skyscrapers' (`tower`) and 40–59 the factories' (`factory`); a type with `made_from` (60, `Court65Diner`) is a variant that
`tools/diners.py` puts in place of instances of the type named, and the generator never places; `light` marks the ones with a
light on top at night. C++ should
read map constants from here rather than hardcoding them — see the "World data" rule
under Coding Conventions in the root `CLAUDE.md`.

`cylinder`, first in the file, says which cylinder it is and what it was made with (`tools/cylinder.py`): `name`, `title`, `settings` and, for one of a pair, `twin` (the other's `name`, `title`
and `seed`, where its ferry goes). `map.spin` is 1 for a cylinder whose floor moves toward +x, −1 for one that turns the other way (Lakeland); without it, 1.

## Binary Chunk Format

```cpp
#pragma pack(push, 1)
struct ChunkHeader {                      // 40 bytes, magic "CHNK", version 1
    char magic[4]; uint32_t version;
    int32_t i, j; float centreX, centreY;
    uint32_t vertexCount, indexCount, buildingCount, monumentCount;
};
struct Vertex       { float pos[3]; float nrm[3]; uint8_t rgba[4]; };   // 28
struct BuildingInst { uint16_t type; uint16_t lodHint; float x, y, z, rot; }; // 20
struct MonumentInst { uint16_t size; uint16_t pad;     float x, y, z; };      // 16
#pragma pack(pop)
static_assert(sizeof(ChunkHeader) == 40 && sizeof(Vertex) == 28, "");
```

The vertex block maps 1:1 onto a bgfx layout and needs no conversion:

```cpp
layout.begin()
      .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
      .add(bgfx::Attrib::Normal,   3, bgfx::AttribType::Float)
      .add(bgfx::Attrib::Color0,   4, bgfx::AttribType::Uint8, true)
      .end();                                   // stride 28
```

Use `BGFX_BUFFER_INDEX32` — dense chunks exceed 65,535 vertices.

All positions in a chunk file are relative to the chunk centre. Measured sizes: ~110 KB
per chunk, ~450 MB for the full map, of which the building instances for all ~200k
buildings are about 4 MB.

**End rows.** `map.end_rows` (8) more chunk rows lie beyond each end: `j` from
−`end_rows` to −1 and from `rows` to `rows + end_rows − 1`, terrain only (no buildings or
monuments), holding the mountains under the hemispherical end caps. The manifest's `mountains`
block gives the range's foot (`depth`, 500 m in from each end), its crest line (`crest`,
800 m out from the foot), the run of its back slope (`back`, 855 m) and the median crest
height (`height`, 850 m); `end_caps` gives the cap radius. The caps themselves aren't in the chunk data.

**Normals and colours.** Terrain faces are flat-shaded (each face's own normal,
material colour in `rgba`), except the mountains (material 9), whose vertices carry
smooth normals and a per-vertex shade of the slate colour, and the hills, which do the
same with the park colour (lighter and yellower on crests, darker in hollows) and alpha
254 instead of 255. The tools and the engine both use 254 to recognise hill grass as park.
The engine draws grass on it and on anything in the exact park colour, and water on
anything in the exact water colour.

**Footpaths.** `tools/paths.py` lays its paths into the chunks after the hills: ribbons of
quads (sharing vertices along a run within a chunk) and a disc at every junction, 5 cm over the
ground or the hills' surface, flat-shaded faces like the rest. Alpha 252 marks packed earth (the
forests) and 251 paving (the parks); the `rgb` is the colour. A rerun drops every face whose
first vertex has either alpha, and the vertices only those faces used, before laying them again.
A face lies in the chunk holding its centroid and may overhang it by a few metres.

**River banks.** Vertices of the river's concrete (material 10: slopes, copings, islands,
gorge walls) have alpha 253, and their `rgb` is a pattern rather than a colour; the colour
is the manifest's `materials["10"]`. `r` runs 0 → 255 along each 20 m section of bank, which
`shaders/bank.sh` divides into four slabs, so the joints follow the river's bends; `g` is the
section's own number, for the slabs' tones; `b` is 0. Faces with no sections (walls, prows)
have (32, 0, 0), the middle of a slab, so no joint crosses them. The manifest's `river` block
gives `drop`, `bank_run`, `coping`, `water_z` and `laps`.

**Lakes.** A lake's water is the river's material at the river's level; its beach is material 11 with alpha 250, wet sand at the
water and dry above, which the loader draws as earth (`k_surface_dirt`). The manifest's `lakes` lists each one's middle, mean
`radius`, `area` in m², whether it has an `island`, and a `shore` of points about 56 m apart, relative to the middle. The first
cylinder's list is empty. The manifest's first key, `cylinder`, says which cylinder it is and its settings.

**Hills.** `tools/hills.py` raises the large green expanses after the export (and
`export_chunks.py` runs it after `--all` and `--ends`): 0–20 m of smooth noise, only
where the green is broad (a ~100 m blur of it near 1), and exactly 0 within 50 m of
anything that isn't green (roads, plots, water, islands, the mountains), so it meets
the rest of the terrain at ground level. It is a heightfield on the mountains' lattice
(columns every `CURVE_STRIP` = 23.905 m, the engine's curvature strips, rows every
12.5 m): each raised cell is two triangles split on the flatter diagonal, and the park
faces around them are re-triangulated flat, keeping every vertex the old faces had on
their outline. Rerunning it rebuilds the same chunks (it is idempotent). The manifest
gains a `hills` block: `height`, `wavelengths`, `lattice`, `area_km2`, `cells`,
`chunks`, `max_height`, `max_slope_deg`. `hills.npz` holds the field (`h`, float32,
rows × 1050 columns over rows 0 … map length, plus `strip` and `row`); a tree's foot
height is the meshed surface there (`HillField.surface_z`, the same diagonal rule).

## Prototype Format (v2)

Written by `tools/prototypes.py` (also run at the end of every `export_chunks.py`
export). Design notes, budgets and validation gates: `tools/PROTOTYPES_INTEGRATION.md`.

```cpp
#pragma pack(push, 1)
struct ProtoHeader { char magic[4]; uint32_t version, meshCount; };   // "PROT", 2
struct ProtoMesh   { uint16_t type, lod, part; uint32_t vtx, idx; };  // 14, unaligned
struct BuildVertex { float pos[3], nrm[3], tan[4], uv[2]; };          // 48
#pragma pack(pop)
```

Each mesh is a `ProtoMesh` followed by its vertices and `u32` indices. `part` is
`0` exterior, `1` window glazing, `2` interior, `3` collision, `4` door glazing; the
three files hold parts {0, 1, 4}, {2} and {3}. Door panes are separate so the engine
can drop them where the interior is drawn and the player can walk in; the courtyard
carriage passage is an open tunnel and has no pane. Everything after the 14-byte header is unaligned — copy, don't
cast. Buildings get their own bgfx layout (Position 3f, Normal 3f, Tangent 4f,
TexCoord0 2f); chunk terrain keeps the 28-byte one above.

UVs are metric: `u` runs along the wall, `v` up from the base. Each wall's `u` is
phased so its window bay centres fall at `u = bay/2 (mod bay)` with `bay` = 5 m, so
`frac(uv / bay)` addresses the bay on every wall. LOD2/3 walls have no openings; the
run of bays carries real UVs and the corner piers a constant `(0, 0)` (plain
masonry), and the facade material redraws the windows from `facade_tile` in
`prototypes.json`. Tangent is the wall direction, `w = +1`.

The collision part is built from the building plan: the outer walls as closed
`WALL_T` slabs with gaps at the ground-floor doors (full door height, so only the
arch spandrels are lost), the carriage passage as a walled and roofed tunnel to the
courtyard, the colonnade as square pillars, and the roof. Windows are solid.

### Skyscrapers

Types 20–39 come from `tools/towers.py`, by the same rules but for these:

- **Materials.** The tangent's `w` is 1 + `world::BuildingMaterial` on these meshes too, not
  always 1: facade, trim, roof, iron, and `k_mat_strip` (5) for the glass between the fins
  (and the glass crowns).
- **Walls.** A strip is one quad to the top of its tier; `fs_building` draws the storeys on it
  from `tower_facade` in `prototypes.json` (bay 4 m, pier (fin) 0.6 m, storey 4 m, ground storey
  8 m, sills, heads, relief 0.35 m): tinted glass by the tower's seed, glass spandrels, and every
  twelfth pair of storeys a double storey of lancets. `u` is a whole number of bays at the middle of every pier, `v`
  the height above the ground. LOD0 and 1 have modelled piers in front of the strips; LOD2
  and 3 are flat and the shader draws the piers as well.
- **Parts.** No window glazing (the shader does it), no door panes and no interior: at LOD0–1 the ground
  storey's bays are open, for the modules of "Skyscraper Ground Floors". The collision part is the tiers, less the
  ground storey's bays up to 7.2 m.
- `plans` gives `tiers` (rectangle, foot, roof, `round`) and `top` instead of floors and bays.
  A round tier is a drum inscribed in its rectangle: a regular polygon of facets a bay wide at
  LOD0–1, fewer at LOD2–3. Its `u` runs on round the drum and is scaled so every facet is a
  whole bay at the near LODs. Its collision is its LOD3 polygon. The first tier is always square.
- **Tops:** `box`, `pyramid` and `spire` on the stepped towers; `wedge` and `gable` on the slabs;
  `dome` and `coronet` on the round ones.

### Factories

Types 40–59 come from `tools/factories.py`, by the skyscrapers' rules but for these:

- **Materials.** The cladding is `facade`, and always gets a steel finish; windows are
  `k_mat_glass` (6), at every LOD; shut doors are `roof`, whose seams read as slats.
- **UVs** are metres: `u` across the ribs of the corrugations, `v` along them, up a wall and
  down a roof's slope. `fs_building` draws ribs, laps, rust and the rooflights from them.
- **Interior** is one hall: the frame, the liner and machines. The collision part has the
  walls, the machines and the roof, and is open at the doors that are.

## Prototype Local Space

Origin at the midpoint of the street-facing edge at ground level, +X along the
street, +Y into the block, +Z up. An instance is placed with
`translate(x,y,z) · rotateZ(rot)`. No scaling, ever — every type has fixed dimensions.
Round-trip from placed footprint to instance and back is exact (verified to
0.000000 m).

## Replacing Placeholder Art

The instance table is the durable data; the prototypes are a reference that currently
resolves to the greybox detail models from `prototypes.py`. To upgrade:

1. Author models against the footprint quads in `manifest.json` (importable into
   Blender as guides).
2. Replace the `files` block in `prototypes.json` with glTF paths per
   `(type, lod, part)`, keeping type IDs stable. The `plans` block (walls, bay
   centres, doors, floor heights) is the precise art contract; keep the bay grid
   and UV phasing so the coarse-LOD facade material still lines up.
3. Load with cgltf into the same buffers. Streamer, instancing and chunk files are
   untouched.
4. Add **variants**: pick among several models per type from a hash of the instance
   position — deterministic, stable across sessions, zero bytes on disk. Rows of
   identical buildings will give the placeholder away faster than low polycount will.
   Instances must be sorted by `(type, variant)`, which is the same load-time pass
   that already sorts by type.

**Art contract, non-negotiable parts:** stay inside the plot's `footprint` quad, walls at
`prototypes.built_footprint`, match the
catalogue height, model at true metres, keep the 2 × 3 m passage and ~10 m wings on
courtyard types. Ornament may overhang by about a metre — there is 3 m of curb and 4 m
of alley — but plots are packed edge to edge and the walls stand only 1.25 m inside them
at the sides and back, so anything more intersects a neighbour.

## Bridges

`paris_city.plan_bridges` lays out every bridge. Its roadway is terrain, in the chunks; its
stonework is instances of five modules, listed in one file for the whole map.

### `bridges.bin`

```
0    4   magic "BRDG"
4    4   u32 version (1)
8    4   u32 count
then count × 32 bytes:
    u16 module   into the manifest's bridges.types
    u16 bridge   which bridge it belongs to
    i16 i, j     the chunk x, y are relative to
    f32 x, y, z  on the road's centreline, at the roadway's height
    f32 rot      about z: the road's direction
    f32 stretch  along the road, to fill the length between two pillars (0.5 … 1.3)
    f32 slope    the ramp's grade along the module's own x
```

A module-local point (x along the road, y across it, z up from the roadway) goes to
translate(x, y, z) · rotateZ(rot) of (stretch · x, y, z + slope · stretch · x): sheared, so
pillars stay upright on a ramp.

The manifest's `bridges` block has `file`, `bridges`, `modules`, `deck_height`,
`width` (the roadway's) and `types`: `name` and `collision`, the module-local boxes
`[x0, y0, z0, x1, y1, z1]` the player meets. A world without the block has bare roadways.

### Bridge models

`assets/models/bridges/index.json`: `lod_bands` (120, 400, 1200 m), `color` (the stone) and,
per module, a glb for each LOD, matched to the manifest by `name`. The glb conventions are
the buildings' (one primitive, material `trim`). Dimensions the models and the collision
boxes share are in `tools/bridge_shapes.py`; change them there and rerun
`forma_bridges.py`, then rewrite the manifest (any export does).

## Footpaths, Clearings and Benches

`tools/paths.py` (`export_chunks.py` runs it after the hills, before the trees). The paths
themselves are terrain (above, "Footpaths"); besides them it writes:

- **`props.bin`**: every bench, in `bridges.bin`'s format and module transform (stretch 1,
  slope 0). The `bridge` field is 0 throughout. The module-local frame puts the seat's
  front edge on y = 0, the bench facing −y. The manifest's `props` block has `file`, `modules`,
  `width` (0) and `types` (`bench`, with two collision boxes, seat and back). Models:
  `assets/models/props/`, laid out as the bridges' (`tools/forma_props.py`, shapes
  `tools/prop_shapes.py`).
- **`paths.npz`**: `keys` (int64, sorted), the cells of `key_cell` m (1.25) that a path or
  a bench covers with 0.9 m to spare, numbered `row × key_nx + column` from map (0, 0); and
  `clearings` (N × 3: x, y, and the radius no trunk may stand within, the clearing's own
  plus 2.5 m). `place_trees.KeepOut` reads it.
- The manifest's **`paths`** block: `file`, `lift` (0.05), `alphas` (`dirt`, `paved`), per
  setting (`forest`, `park`) its `width` and network figures (`nodes`, `entrances`, `links`,
  `tree`, `length_km`), `triangles`, `benches`, `bench_pitch` (30) and `clearings`
  ([x, y, diameter] each).

## Statues, Domed Halls and the Strips' Features

`export_chunks.py` writes both with the manifest (any export; `--maglev` too), in
`bridges.bin`'s format and module transform. The module-local frame puts a building's or
statue's front toward −y.

- **`landmarks.bin`**: one module on every roundabout's platform (`z` 1.5), from
  `tools/landmark_shapes.py` (`plan`). The S and M sizes are `<who>_s` and `<who>_m`, with who
  being goddard, edison, einstein, astronaut or engineer; L is `dome_hall`. The `bridge` field
  is the roundabout's index. The manifest's `landmarks` block has `file`, `modules` and `types`
  (collision boxes; the hall also has `triangles` for its drum and dome).
- **`features.bin`**: the stadium, fair and zoo modules (`tools/feature_shapes.py`, `plan`).
  The `bridge` field is the site's index in the block's `sites`.
- The manifest's **`features`** block has `file`, `modules` and `types` (collision boxes), and
  `sites`. Each site has `kind` (`stadium`, `park`, `fair`, `zoo`), `zone`, `side` and `rect`
  (`[x0, y0, x1, y1]`, building line to building line). A stadium's site also has `stadium`
  and `parking`, its two columns.
  - A type that turns has `spin`: `axis` (`z`: about its own up, through the instance's
    heading; `x`: about its x axis at height `z`, through `u_spin`), `rate` (rad/s) and, for a
    wheel's car, `orbit`, the radius it goes round at; a car record's `slope` is its starting
    angle round the wheel.
  - `place_trees.clear_mask` keeps hills, paths and trees off every site but a park's. The
    park's ground is green and is planted as `grove`.
- **Models**: `assets/models/landmarks/` and `assets/models/features/`, laid out as the
  bridges' (`tools/forma_landmarks.py`, `tools/forma_features.py`). Their `index.json` adds
  `palette`: up to 18 colours, the materials `p0`–`p17` (`world::BridgeModels::palette`).

## Maglev Lines and Stations

`grid_city.plan_lines` lays the lines out: one along the axis of each skyscraper strip, 22 m
up, and one round the circumference in three legs through each row of stations, 17 m up. A
leg is a row of spans between pillars.

`maglev.bin` has the format of `bridges.bin`: the second field is the line's number, `z` the
running surface's height, `slope` always 0 and `stretch` 0.5 to 1.8. The modules are, of the
lateral lines, `span` (33.3 m), `long` (66.7 m, hung from arches, where a road is too wide for a
span) and `pillar`; and of the axis lines, with their three tracks, `trio`, `triolong` and `bent`;
past the end stations, where only the locals go on to the transfer tables, `duo` and `duolong`, with
`stop_mid` (the express's buffers, between them). `tools/maglev_shapes.py` has the dimensions
the models and the collision boxes share; `assets/models/maglev/index.json` is a bridge index
with one more colour, `iron`.

The manifest's `maglev` block has `file`, `modules`, `width`, `types` as the bridges' does, and:

- `lines`: `name`, `kind` (`axis` or `lateral`), `z`, where each starts and ends, and its `tracks`:
  how far each is off the middle (`offset`, left of the line's direction) and what runs on it
  (`service`: `loop`, `local` or `express`).
- `stations`: the plots kept for stations, one for each strip and row: `zone` (strip), `index`
  (row, from y = 0), the crossing of the two lines (`x`, `y`), and `half_x`, `half_y`. Each is
  224 × 178 m of lawn with a paved rim and a street all round it.
- `clear`: rectangles `[x0, y0, x1, y1]` (`x1` may pass the map's width) under the lines and
  on the plots, where `hills.py` raises nothing and `place_trees.py` plants nothing.
- `pads`: the landing pads in the end stations' concourses, where the passenger craft land
  (`station_shapes.pads`), the north end's three first: `x`, `y`, `alt` (the pad's top), `radius` and `end` (+1 north,
  −1 south).
- `tables`: the transfer tables, two to a strip (`station_shapes.tables`): `zone`, `end` (+1 north,
  −1 south), where a train stands on the deck (`x`, `y`; `x` the track it waits on, the one trains
  come in on), `to_x` (the other track) and the deck's `length`.

A module's `shade`, beside its `collision`, lists the rectangles that keep the light off what is
below: `[x0, y0, x1, y1, z0, z1]`, the underside's height at either end of x. Its `screens` are the faces of a
board that the game writes on (`game::SignSystem`; the stations' `sign_*`): `[x, y, z, width, height, facing]`, the
middle, and which way it faces in degrees from the module's +x toward +y.

### Stations

`station_shapes.plan` places them, in one more file of the same format, with a manifest block
(`file`, `modules`, `types`). `export_chunks.py --maglev` rewrites the lines and this in an
existing world.

- `stations`: platforms by the bay, roofs, legs, stairs, ramps, and the end stations' island
  platforms and concourse over the tracks' ends (`hall_pad`, with
  a landing pad in its far end) with the stairs up to it (`hall_stair`), and past it the transfer
  table's frame (`table_frame`) and deck (`table_deck`, which the engine moves, and which has no
  collision). They are laid on the cylinder vertex by vertex, as the lines are, so anything
  wide across the circumference is cut into strips, or its middle bows above the curve (4 cm over
  the concourse's 34 m).
Their `index.json` is a bridge index with the colours `iron`, `frame` (painted edges and rails) and
`floor` (paving: material `roof`).

### Hubs

The manifest's `hubs` block carries the dimensions of the hubs at the apexes (`tools/hub_shapes.py`;
`docs/decisions/0015-hubs-at-the-apexes.md`), in metres, z along the axis inward from the apex:

- `column`: the light column's `radius` and the `gap` it stops short of each apex by.
- `hatch_radius`; `shell` (`radius`, `length`, `thickness`): the fixed shell, which ends where the
  hangar begins, so the hub's whole length is `drum.z[1]`; `bay`, the docking bay's length, where the
  steel `wall` (its thickness) stands.
- `ferry`, the shuttle to the other cylinder (`docs/decisions/0052-the-ferry.md`; without the block there is none): the axis's height over its floor (`middle`), the radius of that floor at the lounge (`rest`), which
  `sector` of the drum's its doorway is in, its middle's `z` on its way in, on the rails and at the lounge, `lock` where it waits outside, `hatch_slide`, and the doorway's `gate`.
- `drum`, the Control Can: its `radius` and `floor` (the walking surface's radius), `spin` (rad/s, inertial,
  the same way as the habitat's: relative to the shell it turns at `spin` − ω), `z` (its two ends), `bulkhead` (where the hangar begins),
  `bulkhead_glass` (the radius inside which the bulkhead is glass) and `door` (its doorways' width and height).
- `opening`, the radius of the hole in the hangar's glass end; `axis_clear`, the radius kept clear
  round the axis; `container` (`radius`, `length`), the cargo containers'.
- `trusses`, holding the column's cap: `count`, `at` (the first one's angle about z, degrees, 120°
  apart), `foot` and `head` (`[radius, z]` at the collar and at the cap) and `reach` (from a truss's
  line to the farthest of it, conduits included). `cap`: the column's dark cap, `radius` and `z`.
- `hangar`: `bays` and their `middle` (z); `trapdoor` (`z`, `half` its half-width round the floor,
  `leaf` the leaves' inner and outer radii, `slide` how far each slides open); the gates' `gate` (`z`,
  `width`, `height`, `leaf` thickness); `end`, the glass end's inner face; the harness beam's radii
  `beam`, its `travel` (radial, from where it holds a craft at rest) and `harness`, where its clamps
  are; `craft`, the envelope a craft is built to; `lugs`, the clamps' height over a craft's feet; and
  `rest`, the radius a docked craft's feet stand at.
- `ends`, one per hub: `name`, `inward` (the sign of map y going into the habitat), `apex_y` (map y
  of the apex), `hatch` (its colour) and `cargo` (whether its bay holds the containers and arms; the
  hub with cargo also has the craft); `works`, true where the Heat Works stand in place of a hub, without a drum.
  Those ends come last.
- `works`: the Heat Works' rooms: `gallery` (its ceiling and floor from the axis, and its two ends along it) and
  `garden` (its middle on the axis, and its radius); `berths`, where craft stand at the gallery (`hub_shapes.BERTH_*`): `at`
  (their angles about z, in degrees in the south end's frame; the direct flights' last), `rest` (the radius their feet stand
  at), `middle` (z of their middles), and the doorways' `half` width, `top` (radius), `hood` (z of its lip) and `leaf`.
- `flights` (`tools/craft_routes.py`): the craft's routes, in the north hub's frame, for the first
  pad, turned about z for the others: `out` (from the drop's end to the pad), `back` (from the pad to
  the axis) and `axis` (along it into the hangar), each a list of knots `[t, x, y, z, vx, vy, vz,
  ax, ay, az]` of the craft's middle, the engine joining each two by the quintic that meets both;
  `pad_phi` (the first pad's angle about z), `drop` (s of free fall), `lift` (m the harness lifts a
  craft off its doors before they open), `release` (the bay's angle past `pad_phi` when it lets go)
  and `queue` (z on the axis where a craft starts in). `gallery` has the routes to the Heat Works, in the same frame: `bay` (the
  one whose craft fly there), `pad` (the one they flew to, whose release they keep), `direct` and `shuttle` (from and to the
  first south pad), each with `out` and `back`; a shuttle's `out` is down from the gallery.
- `pipes` (`tools/brine_pipes.py`): the cooling's pipes, whose `file` is `pipes.bin`: `bundles` round each hub, alike;
  `saddle_every`, metres between a pipe's flanges and saddles; `kinds`, each a `name` and `color`, in the order of
  `world::PipeKind` (cold, warm, hot, steel, concrete).

`pipes.bin`: `"PIPE"`, u32 version 1, u32 ends (as `hubs.ends`); each end u32 pipes, u32 supports, then the pipes of the
first strut's bundle: u32 kind, u32 stations, f32 × 3 the direction of its top at the first one, and the stations, the way
it flows: f32 x, y, z of the middle line in the hub's frame, f32 outside radius, f32 metres along. Then the supports, each
u32 kind and f32 × 12, a box: its middle and three half axes (along the pipe, across, up).

`tools/forma_hub.py` models both hubs from the same numbers as three parts in hub-local metres (x, y
across the axis, z along it from the apex inward; glTF's (x, −z, y)): `shell`, fixed to the habitat,
from the apex to the bulkhead (hull, hoops, apex wall and outer hatch, the bay's lining and lamps,
the avenue's beam in the bay, the ring closing the gap at the shell's end and the collar round it);
`drum`, which turns about z (the steel wall with its hatch and portholes, the floor, the bulkhead with
its doorways and glass, the ceiling over the Control Can and the gates (a glass ring at radius 40 m on
steel ribs), the gates' glass wall, and in the hangar its skin, the trap doors in its floor, the
harness beams on their rails and the glass end round the opening); and `spar`, fixed to the habitat
(the column's dark cap and the three trusses and their conduits from it to the collar). `index.json` is a bridge index (`modules`, `lod_bands`: 300, 1,500, 6,000 m) plus
`materials`, in the order the engine expects (`world::HubMaterial`): hull, plate, deck, steel, frame,
hatch (coloured per end from the manifest), lamp, dark, wood, fabric, paint, accent, screen, plant, amber,
glass. Glass is last, so the loader can put its triangles at the end of the index list for the
blended pass. `props` lists the furniture, name → `props/<name>.glb`, one LOD each, in prop-local
metres (x across, the front toward −y, z up from the floor).

The bays' moving parts (`leaf_a`, `leaf_b`, `harness`, `gate_a`, `gate_b`) are in the same index,
after the three, two LODs each, modelled in the drum's frame for the first bay: the engine turns them
to each bay and moves them by the craft's timetable (the leaves round the floor, the harness along the
radius, the gates apart).

`tools/craft.py` writes `assets/models/craft/`: craft-local metres, x to its right, y forward, z up
from its feet (laid out as map space is, so a rider is simulated in them as on the map; glTF's (x,
−z, y)). `index.json` has the `length`, `span`, `height`, `middle`, `floor`, `ceiling`, the `cabin`
and `aisle`; `door` (its `hinge` `[y, z]`, `open` angle in degrees, `time` and its `box` shut);
`hull`, the boxes others collide with outside, and `boxes`, what a rider collides with inside
(`[x0, y0, z0, x1, y1, z1]`); `lod_bands` (70, 300, 1,300 m); `materials` in the order of the
engine's and `accents`, one stripe colour a pad; and `parts` (`body`, `door`), glbs per LOD.

`interior.json` (version 1) is the drums' layout, which the engine bakes into one mesh a hub and
collides with (`world::load_hub_interior`). It is in **drum-map** metres (`world::DrumMap`): x round
the floor in the spin direction from the first doorway's middle line, wrapping at `wrap` (2π ×
`floor_radius`), y as the habitat's map y less the apex's (negative at the north end), alt up from the
floor toward the axis.

- `floor_radius`, `wrap`, `ceiling` (its height over the floor), `depth` (the walkable span's two
  ends, metres in from the apex), `light_from` (where the column's light starts: the cap's far face).
- `props`: `name`, `boxes` (collision, `[x0, x1, y0, y1, z0, z1]` prop-local), `screens` (as a module's in the manifest) and `curve` (bent round
  the floor vertex by vertex, for paint; otherwise placed rigid. None is, for now).
- `ends`, one per hub by name: `lit`, `walls` (boxes in drum-map metres: floor, ceiling over the
  Control Can and the gates, steel wall, bulkhead between the doorways, the gates' glass wall, glass
  end), `props` (`[name, x, y, heading]`; heading 0 faces −y)
  and `spawn` (`[x, y, yaw]`, the north end's only).

## Trains

`tools/trains.py` writes `assets/models/trains/`, which depends on nothing in the world but the
guideway's section (`tools/maglev_shapes.py`). The lines and stations they run between are the
manifest's.

Car-local metres: x along the car, y to the left of it, z up from the running surface.
`index.json` has `length`, `half_width`, `floor`, `roof`, `underside` and `track` (a guide beam's
distance from its line's middle); `cars`, each with a `length`, collision `boxes`
`[x0, y0, z0, x1, y1, z1]`, `doors` and `lods` (the glbs); `train`, the cars of a train from back to
front, with `turned` for one that faces the other way; `materials` in the order of `world::TrainMaterial`; and
`accents`, the stripe's colour on the lateral lines, on the locals and on the expresses. Each car
has `seats` too, `[x, y, z, fx, fy]`: the cushion's middle and the way one faces sitting there.

The glbs are Y-up like the rest. TEXCOORD_0 is metric; TEXCOORD_1 is how far the vertex moves
when its door is open and on which side of the car that is: ±1 for the leaves, which move along
the car.

## Street Lamps

`tools/street_lamps.py` (`export_chunks.py` runs it after the paths; ~1 min) writes **`lamps.bin`**,
in `bridges.bin`'s format and module transform (stretch 1, slope 0, `bridge` 0): a `street_lamp` every
34 m along every kerb of the old city and the skyscraper strips (none in the factory belts and the
forests between them, none on a bridge, none within 4 m of a corner or in front of a door), 0.45 m
back from the kerb's top edge with its arm (module −y) out over the road; and a `park_lamp` at the end
of every second bench along the parks' paved paths. The manifest's `lamps` block has `file`, `modules`,
`width` (0), `street`, `park` and `types`: each with its collision (base and column) and its light,
`glow` (the lantern's middle, module-local metres), `reach` (the pool's radius, m) and `power` (its
brightness at the middle, 0..1). Shapes `tools/lamp_shapes.py`; models `assets/models/lamps/`
(`tools/forma_lamps.py`, four LODs; `iron` and the lanterns' glass `p0`).

## Street Names and Signs

`tools/street_signs.py` (`export_chunks.py` runs it after the street lamps; ~47 s) names every street from `tools/street_names.toml`, as
`tools/street_names.py` shares the names out. The skyscraper strips' go into the manifest's `strips`: `name`; `theme`; `avenues`, `[{x, name}]`
from the strip's west edge to its east, x the middle in map metres; and `streets`, `{y, pitch, count}`: street n is at `y + (n - 1) * pitch`,
1st Street the northmost, so `pitch` is negative.

**`street_signs.bin`** has the signs, in `bridges.bin`'s format, and the manifest's `street_signs` block their collision and `screens`, the faces
the engine writes on. The types: `corner`, a post with both its blades, for the strips (heading 0, says the avenue and street nearest to it; its
faces along x are the avenue's); `post`, a post alone, for the old city, its heading away from both roads; and `avenue`, `street`,
`boulevard`, `road`, a blade alone, at its post's x and y, z its foot (3.42 m the broader way's, 2.70 the other's), its heading the way's. A
blade's owner number is an index into the block's `names` (UTF-8). Shapes `tools/sign_shapes.py`; models `assets/models/street_signs/`
(`tools/forma_signs.py`). Why: `docs/decisions/0037-street-names.md`.

## Water

`water.bin` (`tools/water.py`, the manifest's `water`: `file`, `cell`, `tile`, `tiles`, `level`, `deepest`, `area`) is the bed under the river
and the lakes, and the current. The chunks hold only the surface and the banks.

```
char magic[4] = "WATR"
u32  version = 1, tile = 25, tiles_x = 251, tiles_y = 321, count
u32  index[tiles_y][tiles_x]          which tile, 0xFFFFFFFF for none
count x tile x tile x {
    i16 depth                         cm from the surface (level, -3 m) down to the bed; below 0 on the bank; -32768: no water near
    i8  u, v                          the current along x and y, 1/50 m/s
}
```

Nodes are `cell` (4) m apart, node (i, j) at map (4i, 4j), wrapping in x; between them everything is bilinear. Nodes are given to 10 m past
the water's edge, so that every cell with water in it has four.

## Road Markings

`tools/road_markings.py` (`export_chunks.py` runs it after the street lamps, before `street_life.py`, which parks
nobody on a crossing) writes **`markings.bin`** and the manifest's `markings` block (`file`, `count`, `kinds`).
Little-endian, no padding:

| Field | Type | |
|---|---|---|
| magic, version | `"MARK"`, u32 | version 1 |
| columns, rows, count | u32 × 3 | the chunk grid, and how many records |
| offsets | u32 × (columns × rows + 1) | chunk (i, j)'s records start at `offsets[j * columns + i]` |
| records | 16 bytes × count | below |

A record is a rectangle lying on the road:

| Field | Type | |
|---|---|---|
| x, y | u16 × 2 | its middle in the chunk, 0..65535 across it |
| z | i16 | mm over the map's floor, at its middle |
| yaw | u16 | 0..65535 a full turn: its length's direction, anticlockwise from +x |
| length, width | u16 × 2 | cm, mm |
| rise | i16 | mm from the start of its length to the end |
| kind | u8 | 0 line, 1 dash, 2 double line, 3 zebra, 4 manhole cover |
| seed | u8 | its wear |

The loader (`world/markings.*`) lifts each onto the chords that the terrain is cut into (`terrain_facet`).
Rationale: `docs/decisions/0024-road-markings-and-wall-textures.md`.

## Corner Diners

`tools/diners.py` (`export_chunks.py` runs it after `resolve_overlaps.py`; ~17 s) sets the type of the
`Court65` instances it picks to `Court65Diner` in their chunks' tables, changing nothing else there, and turns
back any it no longer picks. It writes **`diners.bin`**, in `bridges.bin`'s format and module transform
(stretch 1, slope 0): for every diner a `diner_room`, a `diner_front` and a `diner_terrace`, all at the
building-local point `diner_shapes.AT`, with the building's heading. The manifest's `diners` block has
`file`, `modules`, `width` (0), `diners` (how many) and `types`: collision boxes, what they shade (`shade`), and,
for the front and terrace, their light on the pavement as the lamps' (`glow`, `reach`, `power`).

Models: `assets/models/diner/`, laid out as the bridges'. A `palette` entry may have a fourth number, the
colour's own light: 0 none, under 1 a lit room's surface, 1 and over a neon tube or a lamp. The material
`glass`, last in the index buffer, is drawn blended.

## Skyscraper Ground Floors

`tools/ground_floors.py` (`export_chunks.py` runs it after `diners.py`; ~6 s) writes **`shops.bin`**,
**`eateries.bin`** and **`lobbies.bin`**, in `bridges.bin`'s format and module transform (stretch 1, slope 0), and a
manifest block for each: `file`, `modules`, `width` (0) and `types` with their collision boxes and, for
restaurants and lobbies, the light they throw on the pavement (`glow`, `reach`, `power`). A unit's origin is the middle of its bays in
the face of the piers, x along the wall as seen from the street, y into the building; a `hall_<tower>`'s is the
middle of the tower's floor.

A module in `shops.bin` has 0 to 7 whole turns added to its heading, which runs from -0.3: turns = floor((heading +
0.3) / 2π) is its colour, one of the 8 `accents` in `assets/models/shops/index.json`, which replaces the
palette's `p0` and `p1` (their own light stays). Anything that only takes the heading's sine and cosine can ignore it.

## Cellars

`tools/cellars.py` (after `ground_floors.py`; a second) writes **`cellars.bin`**, in the same format, with two types: `cellar`, one under every module of `lobbies.bin`,
its origin the middle of that lobby's first lift's doors at the lobby's floor, y into the wall they are in, the room toward -y; and `needle`, its supply
thermometer's, whose slope is its angle about its own x axis (radians). The manifest's `cellars` block is as the others', and `cellar` has besides:

| | |
|---|---|
| `room` | x0, y0, z0, x1, y1, z1, module-local: being in it is being in the cellar |
| `points` | by name, `[x, y, z, r]`: what can be looked at closely, a look passing within r of it; r 0 is only a place (`lobby`, `car`, `lamp_1` … `lamp_3`) |

## Old City Ground Floors and Cathedrals

**`fronts.bin`** (`tools/fronts.py`) is laid out as `shops.bin` is, whole turns for a colour included; a unit's origin is the middle of its bay in the street front, y into the
building. **`cathedrals.bin`** (`tools/cathedrals.py`) has one module a cathedral, its origin the middle of the west front, y along the nave. The manifest's blocks `fronts` and
`cathedrals` are as the others'. In the buildings' LOD2 and LOD3 the street front's ground floor is a strip of its own whose u has 5,000 added (`prototypes.FAR_UV`), which
`fs_building` reads as the fronts to draw there.

## Riverwalks and Marinas

**`riverwalk.bin`** and **`marina.bin`** (`tools/riverwalk.py`) are laid out as `shops.bin` is, whole turns for a colour included. Axes: `tools/riverwalk_shapes.py`. The manifest's
`riverwalk` and `marina` blocks are as the others'; `marina.places` has each marina's middle (`at`), its `strip` and `length`. The ground they stand on is terrain in the chunks, marked by
vertex alpha: 249 the quay over the bank (its colour is the ground's), 248 the walk (paved), 247 its walls and kerb, whose colour is the banks' slab pattern.

**Seats.** Any module type may have `seats` (`tools/module_seats.py`): `[x, y, z of the cushion, the way one faces in degrees from x]`, module-local. They are what
`game::GroundSeats` offers to E.

## Street Life

`tools/street_life.py` writes two files and three manifest blocks, and `tools/walkers.py`, which it
runs, a third and the `walks` block; `tools/figures.py` the models, `assets/models/figures/` (`person_stand`,
`person_sit`, `person_drive`, `person_walk`, `pigeon`, `car`, `van`).
`index.json` (version 2) gives each model its `variants`, each with `lods` (`glb`, `triangles`, and
for cars a `glass` glb of their windows, drawn blended), and its `lod_bands`; for the car and van also
their `length`, `width`, `height` and `seats` (`[x, y, z, fx, fy]`, the driver's first). A seated
person's origin is the seat under the hips.

A vertex's colour is `rgb` times what its alpha says (`tools/figure_kit.py`, `shaders/vs_figure.sc`):
1.0 as it is, 0.9 alight (a car's lamps, the tube in its dash), 0.8 and 0.6 the two tints (clothes and
trousers; a car's paint), 0.7 polished, 0.5 glass, 0.4 skin, 0.3 a third tint (scarf, shirt), 0.2 hair,
0.1 a wing. In `person_walk` a limb's vertices have their code less 0.01 (left leg), 0.02 (right leg), 0.03 (left
arm) or 0.04 (right arm), by which `vs_figure` swings them. The figure's seed picks each tint, and `rgb` carries the shade baked into the creases.

`people.bin` (little-endian): `"LIFE"`, u32 version 2, u32 columns, rows, count; u32
offsets[columns × rows + 1] (chunk (i, j) at j × columns + i); then count records of 10 bytes:

| Field | Type | Meaning |
|---|---|---|
| x, y | u16 | across the chunk: (x / 65535 − 0.5) × chunk_x from its centre |
| z | i16 | centimetres over the floor |
| yaw | u16 | / 65536 × 2π, atan2(dx, dy) of the way it faces |
| kind | u8 | 0 standing, 1 seated, 4 car, 5 van (`world::Figure`); + 128 indoors, lit by the room's lamps |
| seed | u8 | colours, and for a car whether someone sits in it (`StreetLife::parked_rider`) |

`traffic.bin`: `"TRAF"`, u32 version 1, u32 lanes, u32 cars; each lane a u32 point count, f32 speed
and that many (f32 x, y, z) map points, a closed loop (x may pass the map's width; it wraps); then
cars × 12 bytes: u32 lane, f32 s0 (metres along the lane at time 0), u8 kind, u8 seed, u16 0. A car
is at s0 + speed × t along its lane.

`walks.bin`: `"WALK"`, u32 version 2, u32 ways, u32 points; ways × (u32 first point, u32 points, u32 people);
points × (f32 x, f32 y), each way closed (x may pass the map's width; it wraps); ways × f32 height (not in version 1). The people of a way are spread
round it, and where each is at a time is the engine's (`game::StreetLife::walkers_near`).

The manifest's `people` and `traffic` blocks name the files and give counts; `pigeons` lists the
`flocks`: each one's home (`x`, `y`), `wander` (how far its centre strays from it), `loop` (the radius
it wheels round), `alt` (the least and greatest altitude), `birds` and a `seed`. The flock's motion is the engine's
(`game::StreetLife::pigeons_near`), a pure function of time.

## Trees

Planted after the export and the hills, from the exported chunks themselves, by
`tools/place_trees.py` (`export_chunks.py` runs it after `--all` and `--ends`). Green is
every park-coloured terrain face (parks, the green strips, the hills, river islands)
minus water, rasterised at 2.5 m; its connected expanses (wrapping in x) are found, and
the four largest are forest at one tree per 31.25 m², as is any expanse reaching into an
end strip (the river cuts a piece off one) and all green inside the manifest's `forests`, the rest park at one per 2,500 m². Both are
jittered grids with too-close trunks thinned, species weighted per setting and grouped
into stands by slow noise, crowns held inside the green but for a 2 m overhang. Each
tree stands on the terrain: on the hills' surface, an island's 15 cm, or 0. None stands
where `paths.npz` (below) forbids it.

### `trees.bin`

```
0    4   magic "TREE"
4    4   u32 version (2)
8    4   u32 species        // manifest trees.species, in order
12   4   u32 columns        // chunk columns (50)
16   4   u32 rows           // chunk rows (64); trees only grow in rows 0 … rows − 1
20   4   u32 count
24   …   u32 offsets[columns * rows + 1]   // first tree of chunk (i, j) at j * columns + i
then count × 10 bytes, sorted by chunk:
    u16 x, y     across the chunk: (x / 65535 − 0.5) · chunk_x from its centre (2 mm steps)
    u8  kind     bits 0–6 species; bit 7: on a river island
    u8  scale    0.5 + scale / 255, uniform (0.78 … 1.25 in practice)
    u16 rot      about z, rot / 65536 · 2π
    u16 z        its foot above the floor, cm (the hills; an island's 15 cm)
```

Version 1 had 8-byte records without `z` (island trees at `trees.island_z`, the rest at
0); the engine still loads it.

`manifest.json` gains a `trees` block: `file`, `version`, `count`, `island_z`,
`park_spacing`, `forest_spacing`, the `forests` (area, y range; the four largest, then
the end strips' cut-off pieces, then those between the factories), per-`settings`
totals, and `species` — `name`, `label`, `height`, `crown_radius`, `crown_base`,
`trunk_radius`, `collision_height` (the trunk collider's height at scale 1, up to the
crown or the first fork), `shadow` (fraction of the column's light the crown stops) and
`count`. The engine matches models to species by `name`. A world without the block has
no trees.

### Tree models

`assets/models/trees/index.json` lists, per species, the glb for each LOD (bands in
`lod_bands`: 40, 120, 400 m, LOD3 beyond) plus `height`, `crown_radius` and
`crown_bottom` as modelled at scale 1. Each glb is glTF Y-up with tree-local
(x, y horizontal, z up, origin at the trunk's foot) = (x, −z, y) of glTF, two primitives
(`bark`, `leaf`) carrying POSITION, NORMAL and COLOR_0 as unsigned normalised bytes.
COLOR_0's rgb is the colour; its alpha is the material and ambient occlusion: below 128
bark (occlusion a / 127), from 128 foliage (occlusion (a − 128) / 127). Every LOD of a
species comes from one plan, so the coarse ones keep the fine one's silhouette, and
foliage is one watertight union per LOD (the shade pass relies on there being no
hidden faces inside a crown).

## Minimap

`tools/minimap_bake.cpp` (CMake target `minimap_bake`, needs zlib) loads the world as the game does
and draws it from straight above into `world/minimap/`: ~30 s on a quarter of the CPUs, ~150 MB.

- North (+y) at the top, x (spinward) to the right: the plan as seen from the axis, not mirrored.
  Every level is the whole circumference wide and wraps; it runs from y = −4,080 to 36,080, the floor
  and both end caps to the poles.
- Level 0 is 1.9609375 m a pixel, a chunk column (502 m) to a 256-pixel tile: 12,800 × 20,480 pixels
  in 50 × 80 tiles. Each level after halves it, averaged in linear light, to level 6 (125.5 m, one
  tile across). A level's last column and row of tiles can be narrower than 256.
- Tiles are `L<level>/<row>_<col>.png` (3 digits each), row 0 at the north; `overview.png` is level 4
  whole (800 × 1280). RGB, 8 bits, sRGB.
- `minimap.json`: `tile`, `map_w`, `map_h`, `y_top` and `y_bottom` (map y of the top and bottom
  edges), `overview`, and per level `metres_per_pixel`, `width`, `height`, `columns`, `rows`. A
  map point (x, y) is at pixel ((x mod map_w) / m, (y_top − y) / m) of a level of m metres a pixel.

What is drawn, the highest surface winning, 2 × 2 samples a pixel: the terrain in its vertex colours
(water and the river's banks in fixed ones), slopes lit from the north-west; buildings' LOD3 exteriors
in their facade's colour, darker for towers, with a shadow to the south-east of up to 7 m; tree
crowns as discs in their species' colour; the tops of the bridges', maglev's and stations'
collision boxes; past the mountains the caps' plate, and beyond the poles nothing. Not the trains,
the clouds or the light column. Rationale: `docs/decisions/0014-tablet-minimap.md`.
