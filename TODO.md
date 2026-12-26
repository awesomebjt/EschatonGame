# To do

The running list of what's broken, what's rough, and what isn't built yet. Add an item
when you find a problem you aren't fixing on the spot; delete it when it's fixed. Newest
knowledge wins: if an item here disagrees with the code, check the code and fix this
file.

Last reviewed: 2026-12-24.

## Broken

Nothing known. Add it here when you find it.

## Performance

Measured 2026-12-23 and 24 on an RX 7600-class GPU and a Ryzen 7 PRO 4750G at 1280 × 720, vsync off, with a
timing copy of the game. Release unless it says Debug. In the order worth doing. Items marked *(from the
code)* were read, not timed. The table is with terrain and buildings culled to the frustum (2026-12-24), and
what the frame took before.

| View | Frame | GPU | Triangles | Frame before |
|---|---|---|---|---|
| End forest, 6 m up | 2.4 ms | 2.3 ms | 5.1M | 6.7 ms |
| Old city street | 3.2 ms | 2.4 ms | 2.4M | 6.3 ms |
| The same street, looking straight down, trees off | 2.7 ms | 0.6 ms | 0.9M | 5.7 ms |
| Over the old city at 300 m, looking 45° up | 3.5 ms | 3.4 ms | 6.7M | 6.4 ms |
| North hub, where the player starts | 7.3 ms | 7.3 ms | 16.1M | 7.4 ms |
| Skyscraper strip on foot, **Debug** | 16.9 ms | 8.3 ms | ~10M | 17.6 ms |

### Do first

- [ ] **Play in an optimized build.** In a strip, Debug takes 16.9 ms, just over a 60 Hz frame, so with vsync it
  drops to 30 fps or judders. That is all CPU now (5.7 ms gathering street life, 3.5 ms terrain and buildings,
  2.9 ms bridges, maglev and stations); Release takes 5.2 ms. Make `build.sh` default to RelWithDebInfo, or keep Debug and compile the hot files
  (`render/`, `physics/`, `street_life.cpp`) with `-O2`. Still run Debug now and then for bgfx's checks.
- [ ] **Give the renderer a notion of where the player is (outdoors, building, hub, vehicle) before building
  indoor scenes.** Today an interior pays for whatever habitat lies in the frustum behind its walls. The hub
  is the clearest case: it looks down the axis at the whole cylinder, 16.1M triangles, which culling can't help,
  though little of it shows from inside. Each kind of place should say which passes run (terrain, far
  buildings, trees, clouds, figures, lamps, shade window), with portals or a simple visible set for doors and
  windows. Culling alone won't do it: what is behind a wall but inside the frustum is still drawn.

### Hitches while moving

- [ ] **The shade window's redraw costs ~2 ms in one frame, every 256 m** (Debug, without the freeze: ~6.5 ms). About
  1 ms is `draw_lamps` scanning all 386k lamps, 0.5 ms gathering trees, and the GPU draws ~6M extra triangles.
  Index the lamps by chunk, do the scan and the gathering in different frames, lower `shadow_slice` (60,000), and
  use LOD3 crowns throughout when moving fast.
- [ ] **The shade window redraws ~4 times a second in the hub, for nothing.** Near the axis the drum's spin sweeps
  the camera round the map at over 1 km of map x a second. Skip the redraw in hubs and above ~1 km, and let the
  far map serve there.
- [ ] **Loading blocks the main thread:** 3.8 s in Release, 16 s in Debug, then frames of ~200 and ~160 ms. Move file
  reading, collision and cloud generation to a worker behind a loading screen. `build_far_shadow` (0.37 s; 1.8 s
  Debug) depends only on the world, so bake it offline like the minimap. Cylinder transitions will need this too.
- [ ] **Pipelines aren't cached on disk by the game** (`BgfxCallback::cacheRead` and `cacheWrite` in `main.cpp` are
  stubs). With Mesa's own cache off, the first world frame took 450 ms instead of 207; no later hitches were seen.
  Matters most for a player's first run on other drivers.

### CPU per frame

- [ ] **Street life: 2.0–2.4 ms in a strip** (5.6 ms Debug), the largest CPU cost. `cars_near` is 1.4–1.8 ms of it: it
  works out the place of every car on every lane whose bounding box is in reach (~7,000 cars), then drops the far
  ones. Bucket lane segments by chunk and evaluate only the cars on those.
  - 17–19k figures are gathered with no frustum test (`FigureRenderer::submit` culls them after). Cull before
    building `FigureInstance`.
  - The player's physics calls `cars_near` twice per 120 Hz step (`StreetLife::meet` and `gather`), up to 893
    cars a call by the lanes' boxes. Query once a frame with a margin and reuse it. *(from the code)*
- [ ] **Bridges, maglev, stations and features: 0.75–1.05 ms** (up to 2.9 ms Debug). `BridgeRenderer::submit` visits every
  module on the cylinder every frame unless `far` is set. It already has a per-chunk index: use it for all of
  them, rejecting whole chunks and touching LOD state only for near ones.
- [ ] **Trees: ~0.9 ms in forest** (2.4 ms Debug). Fine for now. Caching each chunk's far bucket, or GPU culling, is next.
- [ ] **Clouds: 0.3 ms** sorting all 5,070 puffs every frame. Sort every few frames, or by cloud and then by puff.

### Before gameplay adds load

- [ ] **Add a moving benchmark.** `ESCHATON_SHOT_FRAMES` averages a still view, so it can't show a hitch, which is how the
  freeze went unnoticed. Fly a fixed route (forest, strip, old city, hub) and report p50, p99 and the worst frame
  with per-system times. Also treat any bgfx assert as a failure: `BgfxCallback::fatal` prints `DebugCheck`
  and carries on.
- [ ] **Measure on GTX 1060-class hardware.** Up to 7.3 ms on this GPU, where the whole cylinder is in view (the hub,
  or flying along the axis), suggests the 60 fps target is at risk there before any gameplay, shadows or indoor detail is added.
- [ ] **Budget NPCs and dynamic objects.** Physics runs up to 30 catch-up steps after a slow frame (`k_max_frame` 0.25 s),
  so anything added per step multiplies just when the game is already behind. Tick NPCs by the distance tiers
  in `CLAUDE.md`, as thrown objects are (0.34 ms a frame for 128 bouncing at once).
- [ ] **Memory peaks at 2.8 GB** against the 4 GB target, with one cylinder and no gameplay content.

## Rough edges

### Night lights

- [ ] The street lamps don't light the river: `water.sh` takes the column's light only, so a quay at
  night has lit banks over dark water with no reflections of the lamps.
- [ ] People and parked cars were placed before the lamps (`street_life.py` doesn't know them), so
  now and then someone stands in a lamp post. Rerun `street_life.py` with the lamps as keep-outs.
- [ ] A lamp's pool lights a wall whichever way it faces: inside 16 m of a kerb, a courtyard's walls
  and a building's back get lamplight too. The maps carry no direction.
- [ ] The day runs on the trains' clock, so `Trains.clock = …` and `Craft.show` jump the light with it.
- [ ] No lamps along the works' roads, the avenues round the factory belts, or the forests' paths; the
  stations' platforms and the hubs keep their own light (none at night on the platforms yet).

### Corner diners

- [ ] All 1,594 are the same room with the same sign, and only the guests differ. A few layouts, colours and names
  picked by a hash of the place would do a lot; other shops need the same (`docs/decisions/0021-corner-diners.md`).
- [ ] One can't sit down: E takes seats in trains and craft only (`game/seats.*`). `diner_shapes.seats()` has the places.
- [ ] No sound inside, the staff don't move, the kitchen is a lit hatch, and the doors are fixed open.

### Skyscrapers' ground floors

- [ ] The shops are shut: one looks in. To open a kind, give it an open door, collision for its furniture and an
  aisle, as the restaurants have (`docs/decisions/0022-skyscraper-ground-floors.md`).
- [ ] The lifts' doors don't open, and there is nothing to ride to.
- [ ] Every shop of a kind has the same room and the same name on it (BOOKS); only the sign's colour differs.
- [ ] One can't sit down in the restaurants or on the halls' sofas (`ground_shapes.eatery_seats`, `hall_people`),
  and there is no sound in any of them.
- [ ] The old city's shopfronts are still plain ground floors, but for the corner diners.

### The wingsuit and hurts

- [ ] **No health system:** a hurt is only a red pulse and a sound. "Fatal" lets the player get up and walk
  on. When there is health, `ecs::Injury` is where it starts (`docs/decisions/0020-wingsuit-and-injury.md`).
- [ ] Only collisions in the player's own step hurt. A car that throws the player (`StreetLife::meet`) or a
  train that throws them off its track doesn't, and neither do the hull or the column's ceiling.
- [ ] Other players don't see the suit: the network sends the capsule's place, not the heading, bank or
  stick, and the avatar is the same capsule in the air as on foot. The suit has no model or animation.
- [ ] The view's roll is about the look, which is right looking ahead; looking aside with the mouse in a
  steep bank, it tilts the wrong way a little.
- [ ] A suited flyer can't open a parachute: a landing at glide speed is fatal unless flared. One may want
  a canopy for long flights.
- [ ] The suit knows no wind: the cloud layer's spinward wind (`CloudParams::wind`) and the surface breeze
  aren't modelled in the air the physics flies through.
- [ ] The red pulse is measured by eye: an impact at the top of a level and one just over its threshold
  look the same. Scaling within a level would grade it more finely.

### Trees

- [ ] LOD pops at 40 / 120 / 400 m: no hysteresis or cross-fade (buildings have ±10%
  hysteresis; trees don't).
- [ ] Dark trunk tips poke through the canopy on far LODs, where the stems are extended
  into the crown so it joins up (`bark_pieces` in `forma_trees.py`). Most visible from
  above.
- [ ] Cherry and Japanese maple undersides look grey or muddy from below, because all the
  light comes from the column overhead. More translucency, or a lighter underside tint,
  would help.
- [ ] Beyond the shade window (~760 m), the coarse shade map only darkens surfaces within
  ~10 m of the ground, so distant walls beside trees get no shade.

### Footpaths, clearings and benches

- [ ] The paths are flat colour: `fs_world` has no branch for surfaces 4 (earth) and 5 (paving),
  so there are no ruts, gravel, joints or worn edges, and close up they read as painted ribbons.
- [ ] The paths end 1.6 m inside the green, short of the street they open toward: no dropped curb, no crossing,
  and nothing links one park's path to the next across a street.
- [ ] Clearings are bare grass: no stones, logs or flowers, and no path leads to them on purpose.
  The forest paths have no benches, and nothing else (bins, lamps, signs) furnishes the parks.
- [ ] A path's ribbon follows the hills at its vertices (every 3–4 m) and is straight between, so
  where it crosses a crease of the hills' lattice it may sit a few cm high or low; none seen.

### Street life, seats and the transfer tables

- [ ] Cars don't see one another, the people or the player: each keeps its place on its lane, so cars
  pass through each other where lanes cross (at roundabout entries and the U-turns at road ends) and
  through a player standing in the road (who is thrown aside). No traffic lights, no stopping at
  crossings, no parking or leaving a bay.
- [ ] People don't collide, and those who stand never move. Those who walk stay on their own pavement: nobody
  crosses a road or goes through a door, they pass through each other and the player, and at the end of a broken
  pavement they turn on the spot. Pigeons don't land, and don't collide.
- [ ] A few still figures are off the ground: in 52,738 sampled, 6 stood over 15 cm off what is under
  them (worst 0.60 m), where a curb's face misleads the placement (`physics_check world life`).
- [ ] The figures have no shadows and no LOD hysteresis; past 450 m there are none at all, so a street seen
  from a tower is empty.
- [ ] The headlights' light has no shadows: a beam goes through a car or a person ahead of it, and onto a wall whichever
  way that faces. Past ~700 m from the camera there is none, and on water none at all.
- [ ] The craft's landing light casts no shadows (only a pad's deck stops it), and their other lights light nothing.
- [ ] The transfer table's deck has no collision: one can fall through it to the frame. Nothing stops a
  player walking off the end of a line past the express's buffers either.

### Rendering

- [ ] The OpenGL backend has no reversed-Z and z-fights at distance, which the clear air
  now leaves in view.
- [ ] Light modes exist (dawn, day, dusk, night; the console's `Light`), but no clock
  runs a day/night cycle and the light isn't synced between players. At night only the
  monuments and the tallest towers light up: windows stay dark and streets unlit, so the near city is one dim
  silver. Window lights must stay dimmer and sparser than the monuments' or the stars
  overhead are lost among them (`docs/decisions/0006-night-sky.md`).
- [ ] The monuments' night lights are painted points: they light nothing, not even the
  statue, hall or plaza under them. A building within a light's halo reach in front of it (30 m
  for a near dome, growing with distance) doesn't hide it.
- [ ] No building shadows (box proxies are planned).
- [ ] The river doesn't reflect the buildings, trees and bridges over it: it reads a plan view
  of the floor (`docs/decisions/0008-surfaces-and-facades.md`).
- [ ] Roads have no drains or arrows. The paving runs straight up to the kerb and round corners with no edging course, the
  curb faces and the paths through parks and forests are still flat colours, and none of it has
  any relief in the light (only colour is textured, `docs/decisions/0023-road-and-pavement-textures.md`).
- [ ] The far side is in plain view now that the air is clear, but only checked in still
  frames: its 1-pixel streets and 6–10-pixel buildings may shimmer in motion. The cost
  of the whole-cylinder view on GTX 1060-class hardware is also unmeasured (draw counts
  didn't change; the far trees and all ~5k cloud puffs are new).
- [ ] Distant clouds over the far side, seen from above, still read as soft white puffs
  rather than cumulus tops; real self-shadowing (or volumetrics) would fix it.

### Strip features, statues and towers

- [ ] The features are sketches. No one is in the stadium's stands, the fair or the zoo
  (`street_life.py` peoples pavements, platforms and benches only), the animals stand still, and
  the stadium has no entrances, concourse or turnstiles: the bowl is solid to its facade.
- [ ] The fair's layout is a fixed 3 × 3 grid, so a shuffled big ride can land close to a
  neighbour's booths. Booths are placed without checking each other or the rides; none seen
  overlapping badly, but nothing prevents it. The coaster's track is one tube at LOD1 and
  beyond, and reads as a red line from 70 m up.
- [ ] Rides collide only where they don't turn: their bases. The wheel's cars, the swings and
  the coaster track are walk-through. Nothing can be ridden.
- [ ] A feature's empty ground is the strips' slab paving throughout: the fair and zoo walks have
  no pattern of their own, and the stadium's column has no plaza or trees.
- [ ] Module faces are chords (`vs_bridge` bends vertex by vertex): any future module with a
  flat face wider than ~10 m stacked on another needs `Features.flat`-style strips.
- [ ] Tower glass reflects a guess at the world (haze colour, and the column when looking up),
  not what is really opposite. Fine at a distance; close up the curtain walls look painted.
- [ ] A slab's or drum's massing is fixed per type, and each type has one height, so two towers of
  a type are identical but for their tint and finish. More variety would mean more types (the
  catalogue's indices would move: the factories follow the towers) or shapes chosen per instance.
- [ ] The round towers' drums are polygons of up to 36 facets at LOD0 and 8 at LOD3; their domes
  and cones are 8-sided far off, which shows as a faceted silhouette from about 1 km.

### World and physics

- [ ] The clouds drift spinward at 5 m/s, but the air that drags on a falling player has no wind: it
  stands still in the habitat's frame (`src/world/air.h`). Nothing hurts at 42 m/s, either: there is no fall damage.
- [ ] The river ripples and reflects the far side, but it is a flat, solid surface: one
  walks on it. No swimming, no flow.
- [ ] The stations have no lamps: at night only their boards are lit. The ground under them is bare lawn.
- [ ] The tablet's map shows no street names (`docs/decisions/0037-street-names.md`); which name the old city's ways have is only known to
  `tools/street_names.py`, not written out. 1,096 corners of the old city have no sign, for want of pavement or of room by a lamp.
- [ ] Nothing in the streets points to the stations, the trains and craft have no displays inside, and nothing is
  announced (`docs/decisions/0036-signs-and-countdowns.md`).
- [ ] The hubs' docking bays are empty and can't be entered: no containers, harnesses or arms, and the
  steel wall's hatch is shut. The containers' rail out of the bay isn't designed. Phase 6 of
  `docs/decisions/0015-hubs-at-the-apexes.md`.
- [ ] Another player walking across a drum's seam (x 0 / 301.6 m) is drawn at the nearer of the two
  samples for one interpolation step instead of moving smoothly across it (`lerp_state`).
- [ ] The drums' furniture is drawn only at the hub's LOD0 (within 300 m): from outside it vanishes
  behind the glass end as one backs off.
- [ ] Other players riding a craft are drawn upright in the habitat's frame, not tilted with the
  cabin: `AvatarRenderer` knows nothing of craft, and the craft's floor leans up to 55° in flight.
- [ ] In the first seconds after the drop, as a craft turns onto its course, its riders weigh little
  and are pushed across by up to 0.21 g (`physics_check world craft`, "a craft's riders stand
  straight"). The attitude follower lags a course planned without it; planning the route's start
  with the attitude (`tools/craft_routes.py`) would smooth it.
- [ ] A rider handed from a craft to its drum (`CraftSystem::cabin_to_drum`) is placed at the
  system's `clock`, not the step's time: up to one 120 Hz step of the drum's turn off, about 1 cm.
- [ ] A docked craft's foot pads are flat on curved trap-door leaves and sink 2.5 cm into them at
  their outer corners.
- [ ] The cooling's pipes on the struts and domes don't collide (nor do the hubs' outsides or the trusses), and
  cast no shadow on the dome they lie on. Nothing of the rest of `docs/CLIMATE.md` is built.
- [ ] The Heat Works' gallery, garden and tunnel (`docs/decisions/0032-heat-works.md`) are empty: craft
  bring visitors (`docs/decisions/0035-flights-to-the-gallery.md`), but nobody else is seen there and there is nothing to sit on.
  The window's sky (`docs/decisions/0034-the-window.md`) has no radiators in it.
- [ ] Beside the axis (`docs/decisions/0033-weightless.md`) the turning drum and hangar, and craft in flight, aren't solid from
  outside, and other players see someone who floats upright, whichever way they are turned (`net::PlayerState` has no roll).
- [ ] E does nothing: `g_target` in `main.cpp` waits for something to offer itself.
- [ ] The light column lights what is beside it no more than the ground: `column_light` treats it as
  an endless line and has no falloff, and it still lights as though it ran to the poles. Only the
  hubs see where it ends (`fs_hub`, from the far face of its cap); the caps around them are lit as
  floor.
- [ ] A tower's upper storeys collide in map metres but are drawn rigid, so 400 m up its walls are
  10% nearer its middle than they look. Nobody walks up there yet; the cure is to collide them in
  the tower's own straight frame, as the scaffold once did and the hubs will.
- [ ] The trains cast no shade, and a train hitting the player only throws them.
- [ ] Factories are empty: no lorries, stacks or pipes in the yards, and nobody at the machines.
- [ ] Nothing above the skyscrapers' ground floors can be reached, and the towers have no Forma models.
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
  use them: no scripted landmarks yet. The domed halls can't be entered (their portals
  are painted doors on a solid drum) and the statues have no plaques.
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
  support. Input is raw SDL keys in `main.cpp` (E interact, Q wingsuit, F3 telemetry, TAB tablet).
- [ ] **The tablet's map**: the tablet (TAB) is blank. The images are baked (`world/minimap/`,
  `docs/decisions/0014-tablet-minimap.md`); the screen, zoom, the player's place and points of
  interest on it are to come. The hand and tablet are boxes, a placeholder.
- [ ] **Audio** (miniaudio, `src/audio/`): the terminal's bed has no voices; it wants a real CC0 walla
  recording when one turns up. The birdsong repeats every ~3.5 s; single chirps scattered over it would
  hide that. Other players make no sound (no footsteps). No occlusion, reverb or doppler: a train's hum
  carries through buildings, and indoors the outside beds are just turned down. Nothing for the river,
  the weather's wind, crowds in the streets or the factories (the rush of a fall or glide is there). The volume settings aren't saved between runs.
- [ ] **A credits screen, before any release.** The music (`assets/audio/music/beat_one_loop.ogg`, Eric
  Matyas's "Mystical Ocean Puzzle Game") is licensed on condition that the game itself credits it:
  "Music by Eric Matyas" and "www.soundimage.org" on a credits screen (a store page doesn't count). The
  game has no credits screen yet. Details: `assets/audio/README.md` → "Music".
- [ ] **Water flow** (thrown and floating things are done: `docs/decisions/0025-thrown-objects.md`).
- [ ] **Thrown things have gaps.** They make no sound (nor does catching one), cast no shadow and don't hurt or
  startle anyone; they pass through people, pigeons and each other. Avatars have no hands, so what a player holds
  floats beside them. A balloon rises straight through the clouds' wind, which moves nothing but the clouds.
- [ ] **Hairline gaps in some Forma building models**: thin blue lines between stones on a wall near a corner
  diner, seen from a few metres.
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
- [ ] **One untracked file to decide on**: `assets/GameAudioGDCPart9.torrent` (a 7.5 GB sound-effects pack).
