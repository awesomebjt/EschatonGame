# To do

The running list of what's broken, what's rough, and what isn't built yet. Add an item
when you find a problem you aren't fixing on the spot; delete it when it's fixed. Newest
knowledge wins: if an item here disagrees with the code, check the code and fix this
file.

Last reviewed: 2026-12-21.

## Broken

Nothing known. Add it here when you find it.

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
  frame (~180 terrain and building draws). The trees cull to the frustum.
- [ ] The OpenGL backend has no reversed-Z and z-fights at distance, which the clear air
  now leaves in view.
- [ ] Light modes exist (dawn, day, dusk, night; the console's `Light`), but no clock
  runs a day/night cycle and the light isn't synced between players. At night only the
  monuments and the tallest towers light up: windows stay dark and streets unlit, so the near city is one dim
  silver. Window lights must stay dimmer and sparser than the monuments' or the stars
  overhead are lost among them (`docs/decisions/0006-night-sky.md`).
- [ ] The monuments' night lights are painted points: they light nothing, not even the
  dome or plaza under them. A building within a light's halo reach in front of it (30 m
  for a near dome, growing with distance) doesn't hide it.
- [ ] No building shadows (box proxies are planned).
- [ ] The river doesn't reflect the buildings, trees and bridges over it: it reads a plan view
  of the floor (`docs/decisions/0008-surfaces-and-facades.md`).
- [ ] Pavements and roads are still flat colours beside the textured grass, water, river
  banks and walls.
- [ ] The far side is in plain view now that the air is clear, but only checked in still
  frames: its 1-pixel streets and 6–10-pixel buildings may shimmer in motion. The cost
  of the whole-cylinder view on GTX 1060-class hardware is also unmeasured (draw counts
  didn't change; the far trees and all ~5k cloud puffs are new).
- [ ] Distant clouds over the far side, seen from above, still read as soft white puffs
  rather than cumulus tops; real self-shadowing (or volumetrics) would fix it.

### World and physics

- [ ] The river ripples and reflects the far side, but it is a flat, solid surface: one
  walks on it. No swimming, no flow.
- [ ] The maglev lines have no stations. The trains stop over the bare plots, 17 and 27 m up, and
  only noclip and the console's `Trains.board` get one up there. The plots are kept
  (`maglev.stations` in the manifest); a platform should be level with a train's floor, 0.45 m
  over the running surface, or clear of the steps that slide out under its doors.
- [ ] The trains make no sound, cast no shade, and hitting the player only throws them.
- [ ] Factories are empty: no lorries, stacks or pipes in the yards, and nobody at the machines.
- [ ] The skyscrapers' lobbies are bare rooms with a lift core, and nothing above them can be
  reached. The towers have no Forma models.
- [ ] A few hairline cracks (under 2 cm) where a terrain face's long edge meets another's
  extra vertex, which the curvature pulls apart: at chunk edges and around roundabout
  platforms. The river's banks hide theirs with a skirt (`CHANNEL_SKIRT`).
- [ ] The hills (`tools/hills.py`) flatten 50 m before the mountain foot rather than
  running up into the range, so each end's forest has a level band along the foot.
- [ ] `export_chunks.py --region` leaves the region's hills flat and its trees stale until
  `hills.py` and then `place_trees.py` are rerun (it prints a note).
- [ ] `hills.py` isn't quite idempotent, though the docs say so. A rerun covers the same
  ground, but cuts the flat park around the hills into a few percent more triangles each
  time (~800 chunks change), and the first rerun moved 0.02% of the height field, by up to
  0.28 m. Rerun `place_trees.py` after it, and don't commit the churn for nothing.
- [ ] Roundabout platforms (1.5 m) are unreachable: above the 0.35 m step and the
  ~1.25 m jump. `physics_check` doesn't cover them
  (`WorldData::monuments` now gives their positions).
- [ ] Monument positions are loaded (`WorldData::monuments`) but only the night lights
  use them (the monuments are baked into the terrain): no scripted landmarks yet.
- [ ] Tile seams show the odd narrow gap in a frontage. `resolve_overlaps.py` drops one
  of each pair of buildings two tiles placed inside each other and refills the plot,
  but about a quarter of a dropped plot stays empty: slivers where two streets'
  frontages meet at an angle, which no catalogue type fits. Generating each seam band
  once, for both tiles, would avoid the conflicts in the first place.

### Tooling

- [ ] Sustained load on nearly every core has rebooted the development machine three
  times. Exports are clamped to half the logical CPUs and the Forma tools to 3/4, but
  the root cause (thermal? power? RAM?) is unknown.

## Not built yet

Designed in `CLAUDE.md` but missing:

- [ ] **Backdrop shell**: only needed if the whole-cylinder draw outgrows the budget
  (the air is clear and LOD3 geometry runs to the far side).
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
- [ ] **Generator passes**: lakes, science districts, agriculture and
  forest zones, density variation. Also move the generator config into a TOML seed file.
- [ ] **Vegetation**: ground cover as geometry (the grass is a texture). Also choose a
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
