# To do

The running list of what's broken, what's rough, and what isn't built yet. Add an item
when you find a problem you aren't fixing on the spot; delete it when it's fixed. Newest
knowledge wins: if an item here disagrees with the code, check the code and fix this
file.

Last reviewed: 2026-12-19.

## Broken

- [ ] **A fresh CMake configure fails** in `compile_shaders` ("Could not open include
  file 'bgfx_shader.sh'").
  - Cause: `bgfx.cmake` is fetched at `master`, which now puts bgfx in `_deps/bgfx-src`,
    but `CMakeLists.txt` forces `BGFX_SHADER_INCLUDE_PATH` to
    `${bgfx_cmake_SOURCE_DIR}/bgfx/src`.
  - `build/` only works because an older checkout left that path behind, so its shader
    headers may not match the bgfx it links.
  - Fix: point the include path at the bgfx source that `bgfx.cmake` actually uses, and
    pin `GIT_TAG` to a commit so a fresh clone builds the same thing.
- [ ] **`build-release/` doesn't build**: the mruby rake step fails ("Don't know how to
  build task …/mruby-compiler/core/y.tab.o"). Probably stale state; try deleting
  `build-release/mruby` (or the whole directory, once the configure above is fixed).
- [ ] **Parks stop 2 m short of every chunk's +X edge** (generator,
  `step = int(CHUNK_X / PARK_CELL)` truncates 200.8 cells to 200 in
  `build_chunk_meshes`). This leaves a ground-coloured seam through parks every 502 m.
  `place_trees.py` bridges it when finding green expanses; the terrain still shows it.
- [ ] **Overlapping buildings at tile seams**: regions exported separately leave about 5
  overlapping pairs per 1,000 buildings within ~100 m of a tile border. Export with a
  ~1.5 km pad and trim, or resolve overlaps in a merge pass.
- [ ] **Dense forests are hard to walk through.** Thinning keeps trunks at least 0.5 m
  apart surface to surface, less than the 0.6 m capsule, so a straight run gets caught
  between trunks. Options: a minimum gap of ~0.8 m in `place_trees.py` `thin()`,
  narrower trunk colliders, or deliberate paths through the forests.

## Rough edges

### Trees

- [ ] LOD pops at 40 / 120 / 400 m: no hysteresis or cross-fade (buildings have ±10%
  hysteresis; trees don't).
- [ ] Dark trunk tips poke through the canopy on far LODs, where the stems are extended
  into the crown so it joins up (`bark_pieces` in `forma_trees.py`). Most visible from
  above.
- [ ] Cherry and Japanese maple undersides look grey or muddy from below, because all the
  light comes from the column overhead. More translucency, or a lighter underside tint,
  would help.
- [ ] Tree selection costs ~3 ms CPU (Debug) in the densest forest. If it grows, move to
  GPU culling with indirect draws.
- [ ] Beyond the shade window (~760 m), the coarse shade map only darkens surfaces within
  ~10 m of the ground, so distant walls beside trees get no shade.

### Rendering

- [ ] No frustum culling for terrain or buildings: the whole cylinder is submitted every
  frame (~180 terrain and building draws). The trees do cull.
- [ ] The OpenGL backend has no reversed-Z and z-fights at distance.
- [ ] The light colour exists (`LightParams`, `Light.color`) but nothing animates it:
  there is no day/night cycle.
- [ ] No building shadows (box proxies are planned).

### World and physics

- [ ] The river is a flat, solid surface: no channel, no swimming, no flow.
- [ ] Roundabout platforms (1.5 m) are unreachable: above the 0.35 m step and the
  ~1.25 m jump. `physics_check` doesn't cover bridge ramps or platforms (the monument
  table isn't kept in `WorldData`).
- [ ] Monument instance tables are loaded and counted but unused (the monuments are
  baked into the terrain), so there are no scripted landmarks yet.

### Tooling

- [ ] Sustained load on nearly every core has rebooted the development machine three
  times. Exports are clamped to half the logical CPUs and the Forma tools to 3/4, but
  the root cause (thermal? power? RAM?) is unknown.

## Not built yet

Designed in `CLAUDE.md` but missing:

- [ ] **Backdrop shell**: the far side is lost in haze, and the LOD3 buildings continue
  into it.
- [ ] **Chunk streaming and eviction**: the whole cylinder loads at once.
- [ ] **Input layer**: an action map, remappable bindings from a config file, and gamepad
  support. Input is raw SDL keys in `main.cpp`.
- [ ] **Audio**: no middleware chosen; `src/audio/` is empty.
- [ ] **Physics beyond the player**: thrown, falling and projectile objects with Coriolis
  (a core mechanic), physics LOD tiers, and water flow.
- [ ] **The second cylinder**: cylinder transitions, persistent-state snapshots, save
  games.
- [ ] **Interactive buildings** (an override list turning chosen instances into
  entities), NPCs and AI, and a nav mesh from the street graph.
- [ ] **Generator passes**: lakes, industrial and science districts, agriculture and
  forest zones, density variation. Also move the generator config into a TOML seed file.
- [ ] **Vegetation and water**: grass and ground cover, and water rendering. Also choose a
  compression format for the backdrop textures.

## Housekeeping

- [ ] **Doc drift.**
  - `CLAUDE.md` refers to `tools/CityGenerator/` and `assets/world/cylinder_N/`; the
    tools are in `tools/` and the world is in `world/`.
  - `WORLD_PIPELINE.md` (root) and `tools/WORLD_PIPELINE.md` are near-duplicates that
    have drifted: the root copy still gives the old monument counts (961 / 527 / 62) and
    a "~1 hour" export.
  - Keep one copy, and keep `docs/WORLD_PIPELINE.md` as the byte-level reference.
- [ ] **Untracked files.** These predate the December work and were never committed:
  `TILE_TODO.md` (the superseded tile-library plan), `cylinder_biome*.png`,
  `src/cgltf_impl.cpp`, `src/stb_image_impl.cpp`, `src/cylinder1.glb`,
  `shaders/{vs,fs}_mesh.sc`, `tools/generate_tilemap.py`, `world/Eschaton.blend`
  (54 MB), `world/height.png`, `world/map_tiles/`, `eschaton-server-rocky9.zip` and
  `.claude/skills/`. Decide for each: commit, ignore or delete.
- [ ] **Ignore local build and IDE folders**: `build-sniper/`, `.idea/` and `.vs/` aren't
  in `.gitignore`.
- [ ] **Branches**: `forma-lod0-buildings` (Forma buildings, road cuts, end mountains and
  caps, trees) isn't merged into `master`, and `parallel-export` is a separate old
  branch.
