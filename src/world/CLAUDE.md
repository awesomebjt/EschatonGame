# src/world — Chunk Loading, Origin Rebasing, Transitions

Scope: chunk streaming (`chunk_III_JJJ.bin` load/evict), the wrap/rebase math, and
cylinder transition + persistent-state snapshotting. See root `CLAUDE.md` →
"Coordinate Systems" (map / cylindrical / camera-relative spaces, and the `wrap_dx`/
`wrap_x` helpers — X wraps at 25,100 m, chunk columns wrap `mod 50`), "Terrain
System" → "Chunk Streaming", and "Cylinder Transition & Persistent State" for the
design. This file is for implementation notes: snapshot format versioning, chunk
worker-thread/render-thread split, rebase trigger tuning (fires on 502 m column
crossing — remember the backdrop shell rotates on rebase, it does not translate).

## Decisions & Notes

- **Everything loads at once** (`world_loader.cpp`): all 3,200 chunks plus the
  `end_rows` (8) terrain-only rows beyond each end, worker threads per terrain group,
  ~0.2 s on 16 cores. No streaming/eviction yet. Rows run from −`end_rows`; groups are
  counted from there (`row0`), so `j` may be negative anywhere a chunk row is handled.
  Buildings only ever sit in rows 0 … rows − 1.
- **`hull.h`** holds the gas-tank hull: `clamp_to_hull` (beyond an end, within R of the
  cap's centre on the axis) and `cap_altitude`. The player controller, free-fly and the
  console's `Camera.y` all use it; the caps themselves are drawn by `WorldRenderer`.
- **Terrain subdivision happens at load, not in the exporter or on the GPU.** Each
  exported face is regrouped from its fan and clipped at map-X lines every
  `chunk_x / ceil(chunk_x / 25)` ≈ 23.9 m, measured from a chunk edge. Because the lines
  are global, neighbouring faces split at identical points (no T-junction cracks) and
  stacked layers (water over ground) stay parallel within every strip, so chord sag
  can't reorder them. Only X is cut: the cylinder is straight along Y. The exporter now
  pre-cuts ground, park and road areas on the same lines before triangulating them
  (roads are holes cut 12 cm into the ground, so their areas are general polygons), so
  those faces arrive already inside one strip; curbs and bridge decks are still cut here.
- **Surface tags** (`tag_surfaces`): the exported vertex alpha (255; 254 on hill grass, 253 on
  the river's banks, 252 on earth footpaths and 251 on paved ones, from `tools/paths.py`, 250 on the lakes' beaches, 247 to 249 on the riverwalks' walls, walks and lids) is
  replaced at load by a `TerrainSurface`: grass where the colour is the palette's park or the
  alpha 254, water where it is the palette's water, bank where the alpha is 253, dirt at 252,
  paved at 251, road where it is the palette's road, and where it is the palette's ground slabs
  inside the manifest's `strips` and `works` (streets along the map's axes) and hexagons elsewhere;
  else plain. Collision copies the tag per face after it is set (`col.surfaces`),
  which is what the footsteps go by: earth sounds as grass, paving as concrete. A pass that tints park or water vertices must mark them, or they
  lose their texture. Bank vertices carry a slab pattern in rgb, so `lerp_at_x` interpolates
  it across the cuts.
- **Water** (`water.*`, `WaterGrid`): `water.bin`'s tiles, bilinear between nodes 4 m apart; `at` is false where there is none. Shared by the collision and the renderer.
- **Bridges, maglev lines, stations and props** (`load_modules`, `bridge_models.cpp`): optional,
  like the trees. They share a record, a manifest block type and a loader; `WorldData::maglev` and
  `Manifest::maglev` are the lines', `platforms` the stations', `props` the parks' benches
  (`props.bin`, `assets/models/props/`), `landmarks` the roundabouts' statues and halls and
  `features` the strips' stadium, fairs and zoo. A module type may carry `spin` (`BridgeType::spin`,
  `axle`, `axle_z`, `orbit`): how a ride turns. `bridge_models.cpp` reads the glbs' materials by name,
  the five building materials then `p0`–`p15`, and the `palette` from `index.json`.
  `Manifest::stations` has the plots and `lines` where the lines run and what goes on each of their
  tracks; `game::TrainSystem` goes by both.
  `WorldData::bridges` has one instance list per module type, in the manifest's order;
  `main.cpp` moves it into `BridgeRenderer` after collision has copied it. The glbs go through
  the buildings' reader (`load_stone_glb`).
- **Hubs** (`Manifest::hubs`, `HubManifest`; optional): the dimensions of the hubs at the apexes,
  from `tools/hub_shapes.py`, and `column_radius` and `column_gap`, how wide the light column is and
  how far short of each apex it stops (30 and 0 for a world without the block). `hub.h` has the
  hubs' frame (`HubFrame`: Cartesian, from the apex, z inward), `hub_basis` (that frame in render
  space, for a camera) and `drum_angle`; `physics_check … hubs` (`tests/hub_check.cpp`) checks them
  against map space and `cylinder.sh`. `hub_models.*` loads `assets/models/hub/` through the
  buildings' reader (`load_model_glb`), the materials matched by name and order, glass moved last.
  - **`pipes.*`** loads `pipes.bin`, the cooling's pipes at the hubs, in the hubs' frame: the first
    strut's bundle, for `render::PipeRenderer` and the craft's clearance check.
  - **`DrumMap`** (`hub.h`): a drum's floor as a flat map, x round it in the spin direction (wrapping
    at 2π × floor radius), y as the habitat's map y from the apex, alt toward the axis. Its local axes
    are the habitat map's, which is what lets the player controller and camera work there unchanged;
    `to_drum` and `axes` give positions and directions in the drum's frame (the hub frame before the
    drum's turn). A mirror of the hub frame.
  - **`hub_interior.*`** loads `interior.json` (the layout: walls, props and their collision boxes,
    the start; `docs/WORLD_PIPELINE.md` → "Hubs"); `bake_hub_interior` (`hub_models.cpp`) makes one
    mesh of a hub's furniture in the drum's frame, rigid props placed by the axes at their x and
    curved ones (the pads) vertex by vertex, winding flipped for the mirror.
- **Facades** (`facades.cpp`, after `load_building_models`): union-find over plots within
  `k_block_gap` (8 m) makes the blocks (a skyscraper is always its own), and each takes one finish by position hash and the
  manifest's shares: about 10,000 blocks of the old city on the default seed. Uses `BuildingType::plot`, the
  generator's plot, not the walls, which stand 1.25 m inside it.
  Factories take only the `use: factory` finishes, one to a shed, towers only the `use: tower` ones
  (or the city's, in a world without them), and the old city neither (`Facade::use`).
- **Trains** (`train_shape.*`, `train_models.*`): the shape (cars, collision boxes, doors)
  is separate from the glbs because physics and the timetable need nothing else. The glbs go
  through the buildings' reader (`load_model_glb`), whose second uv set carries the doors'
  motion.
- **Monument instance tables are not drawn**: what stands on the platforms is the `landmarks`
  module set (statues and domed halls, `landmarks.bin`); the tables are kept for the lights and
  scripting.
- **LOD0 building models** (`building_models.cpp`): after `load_world`, `main.cpp` calls
  `load_building_models(<assets>/models/buildings)`, which swaps each type's
  (LOD 0, exterior) prototype mesh for the Forma-modelled glb named in `index.json`.
  Everything else (glazing, door glazing, interior, collision, LOD1–3) stays from
  `prototypes.bin`, because `tools/forma_buildings.py` builds the models from the same
  `BuildingPlan`. Optional per type: missing files, or a model whose name or height no
  longer matches the manifest catalogue, keep the greybox with a message. glTF is Y-up;
  building-local = (x, −z, y). The glb has no tangents: each face's is its horizontal
  direction (+X on near-horizontal faces), rebuilt at load. Material (by glTF material
  name) rides in `BuildVertex::tan[3]` = 1 + `BuildingMaterial`; `prototypes.bin`
  writes 1, the facade, everywhere but on the skyscrapers (`tools/towers.py`), which have no
  models: theirs carry their own, with `k_mat_strip` for walls whose storeys the shader draws. `physics_check` doesn't load the models (collision
  never sees render meshes). cgltf's implementation lives in this file; don't define
  `CGLTF_IMPLEMENTATION` anywhere else.
- **Trees** (`formats.cpp` `load_tree_file`, `world_loader.cpp`, `tree_models.cpp`):
  - **Loading.** Optional: a manifest without a `trees` block has none. `trees.bin` is
    checked against the manifest's species and chunk grid, then expanded to
    `TreeInstance` (the 32-byte GPU record). Version 2 records carry each tree's foot
    height in cm (it stands on the hills); version 1 (8 bytes, no z) still loads, islands
    at the manifest's `island_z` and everything else at 0.
  - **Ordering.** Instances are re-sorted within each chunk by (species, hash of chunk and
    index), and `TreeSet::start` holds CSR offsets per (chunk, species). The renderer's
    distance thinning relies on that shuffled order.
  - **Ownership.** `main.cpp` moves the `TreeSet` into `TreeRenderer` after
    `CollisionWorld::build` has copied the trunks.
  - **Models.** `load_tree_models(<assets>/models/trees, species)` reads `index.json` and
    four glbs per species, matched by name. glTF Y-up becomes tree-local (x, −z, y), with
    COLOR_0 kept as the vertex rgba (alpha = material + occlusion). Missing models mean
    no trees are drawn; they still collide.
  - **Format.** `docs/WORLD_PIPELINE.md` → "Trees".
- **Figures** (`figure_models.*`): `load_figure_models(<assets>/models/figures)` reads `index.json` and
  the people's, pigeon's, car's and van's glbs with the trees' reader (`load_vertex_color_glb`, public
  in `tree_models.h`), indexed by `world::Figure`, which is also the `kind` in
  `people.bin`. Each model has `variants`, each with its LODs and, for cars, its glass.
- **Transfer tables** (`formats.*`, `Manifest::tables`): read from the manifest's `maglev.tables`.
- **Road markings** (`markings.*`): `load_markings` reads `markings.bin` into per-chunk ranges.
  `terrain_facet(chunk_x)` (`world_loader.*`) is the width the loader cuts the ground at, which whatever lies on
  the ground has to follow: a chord sags 2 cm, more than paint is thick.
