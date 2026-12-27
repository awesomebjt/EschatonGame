# To do

The running list of what's broken, what's rough, and what isn't built yet. Add an item
when you find a problem you aren't fixing on the spot; delete it when it's fixed. Newest
knowledge wins: if an item here disagrees with the code, check the code and fix this
file.

Last reviewed: 2026-12-26.

## Broken

- [ ] **Hairline gaps in some Forma building models**: thin blue lines between stones on a wall near a corner
  diner, seen from a few metres.

## Performance

`eschaton --bench` flies a fixed route and says what its frames cost, the middle one, the hundredth worst and the worst, with
the main thread's work by part. On 2026-12-26, on an RX 7600-class GPU and a Ryzen 7 PRO 4750G at 1280 × 720, Release, in ms:

| Leg | CPU, middle / 99% / worst | GPU, middle / 99% / worst |
|---|---|---|
| End forest, 6 m up, 60 m/s | 2.1 / 3.3 / 4.2 | 2.5 / 3.1 / 3.4 |
| Skyscraper strip, on foot | 4.0 / 4.1 / 5.0 | 5.8 / 5.9 / 5.9 |
| The strip at night, 40 m up, 60 m/s | 4.4 / 4.6 / 5.9 | 5.3 / 5.3 / 6.0 |
| Old city, 30 m up, 90 m/s | 2.5 / 2.7 / 3.0 | 2.0 / 2.4 / 2.4 |
| 300 m up, 250 m/s | 3.5 / 3.7 / 5.2 | 4.1 / 4.5 / 5.0 |
| River, 1 m over it | 3.7 / 4.3 / 4.6 | 3.1 / 3.2 / 3.2 |
| River at night | 3.9 / 4.4 / 4.6 | 3.1 / 3.3 / 3.3 |
| The hub, as one starts | 2.1 / 2.3 / 2.6 | 2.5 / 2.5 / 2.6 |
| The hub, looking away from its end | 0.6 / 0.6 / 0.8 | 0.4 / 0.4 / 0.4 |

What is left over the first measurements, before the water and the riverwalks (1.95 and 2.35 in the forest, 3.7 and 5.8 in the strip), is the
riverwalks' and marinas' modules and the reflections, where they show.

### Hitches while moving

- [ ] The first frame or two after loading take up to 87 ms, probably the first use of each shader and the tablet's plate; not looked into.

### CPU per frame

- [ ] **Street life: ~1 ms in a strip**, what is left after culling by chunk, lane stretch and view: building and sorting ~5,000 figures.
- [ ] **Trees: ~0.9 ms in forest** (2.4 ms Debug). Fine for now. Caching each chunk's far bucket, or GPU culling, is next.

### Before gameplay adds load

- [ ] **Measure on GTX 1060-class hardware.** Up to 6 ms on this GPU in a strip, and 7 where the whole cylinder is in view
  (flying along the axis), suggests the 60 fps target is at risk there before any gameplay, shadows or indoor detail is added.
- [ ] **Budget NPCs and dynamic objects.** Physics runs up to 30 catch-up steps after a slow frame (`k_max_frame` 0.25 s),
  so anything added per step multiplies just when the game is already behind. Tick NPCs by the distance tiers
  in `CLAUDE.md`, as thrown objects are (0.34 ms a frame for 128 bouncing at once).
- [ ] **Memory peaks at 2.8 GB** against the 4 GB target, with one cylinder and no gameplay content.

## Rough edges

### Night lights

- [ ] A lamp's pool lights a wall whichever way it faces: inside 16 m of a kerb, a courtyard's walls
  and a building's back get lamplight too. The maps carry no direction.
- [ ] The day runs on the trains' clock, so `Trains.clock = …` and `Craft.show` jump the light with it.
- [ ] The lamps' light on the ground is a flat map without heights: a station's platform lamps light the lawn under the deck too.
- [ ] No lamps along the forests' paths; the hubs keep their own light.

### Corner diners

- [ ] All 1,594 are the same room with the same sign, and only the guests differ. A few layouts, colours and names
  picked by a hash of the place would do a lot; other shops need the same (`docs/decisions/0021-corner-diners.md`).
- [ ] The staff don't move, the kitchen is a lit hatch, and the doors are fixed open.

### The old city's ground floors

- [ ] Only the street front is filled: a corner building's side wall is plain windows down to the pavement.
- [ ] The shops and offices are shut, the stairs and all but the first lift in the halls lead nowhere, and the buildings' plain interiors can't be reached from the street any more.

### Cathedrals

- [ ] No organ or echo inside; no coloured light on the floor under the windows; the towers can't be climbed.
- [ ] Stained glass is opaque, and the same few colours in panes throughout: no figures. A window's lights stand straight to the arch, without tracery between them.
- [ ] They change LOD at 110 m at a stroke, from tracery and leaves to plain openings, which shows.

### Skyscrapers' ground floors

- [ ] The shops are shut: one looks in. To open a kind, give it an open door, collision for its furniture and an
  aisle, as the restaurants have (`docs/decisions/0022-skyscraper-ground-floors.md`).
- [ ] The lifts' doors don't open: the first goes down to the cellar behind a fade, the others nowhere. Nothing above can be ridden to.
- [ ] Every shop of a kind has the same room and the same name on it (BOOKS); only the sign's colour differs.

### The wingsuit and hurts

- [ ] The suit has no model or animation: others see the player's capsule lie along the flight and bank.

### Trees

- [ ] Trees change LOD at distances of their own, spread by a quarter, so that no ring of them changes at once; each one still pops.
- [ ] Dark trunk tips poke through the canopy on far LODs, where the stems are extended
  into the crown so it joins up (`bark_pieces` in `forma_trees.py`). Most visible from
  above.
- [ ] Cherry and Japanese maple undersides look grey or muddy from below, because all the
  light comes from the column overhead. More translucency, or a lighter underside tint,
  would help.
- [ ] Beyond the shade window (~760 m), the coarse shade map only darkens surfaces within
  ~10 m of the ground, so distant walls beside trees get no shade.

### Footpaths, clearings and benches

- [ ] The paths end 1.6 m inside the green, short of the street they open toward: no dropped curb, no crossing,
  and nothing links one park's path to the next across a street.
- [ ] No path leads to the clearings on purpose, and nothing but benches and lamps (bins, signs) furnishes the parks.
- [ ] A path's ribbon follows the hills at its vertices (every 3–4 m) and is straight between, so
  where it crosses a crease of the hills' lattice it may sit a few cm high or low; none seen.

### Street life, seats and the transfer tables

- [ ] Cars don't see one another, the people or the player: each keeps its place on its lane, so cars
  pass through each other where lanes cross (at roundabout entries and the U-turns at road ends) and
  through a player standing in the road (who is thrown aside). No traffic lights, no stopping at
  crossings, no parking or leaving a bay.
- [ ] Those who walk don't collide, and those who stand never move. Those who walk stay on their own pavement: nobody
  crosses a road or goes through a door, they pass through each other and the player, and at the end of a broken
  pavement they turn on the spot. Pigeons don't land, and don't collide.
- [ ] A few still figures are off the ground: in 76,133 sampled, 5 stood over 15 cm off what is under
  them, where a curb's face misleads the placement (`physics_check world life`).
- [ ] The figures have no shadows and no LOD hysteresis; past 450 m there are none at all, so a street seen
  from a tower is empty.
- [ ] The headlights' light has no shadows: a beam goes through a car or a person ahead of it, and onto a wall whichever
  way that faces. Past ~700 m from the camera there is none, and on water none at all.
- [ ] The craft's landing light casts no shadows (only a pad's deck stops it), and their other lights light nothing.
- [ ] Nothing stops a player walking off the end of a line past the express's buffers.

### Rendering

- [ ] The OpenGL backend has no reversed-Z and z-fights at distance, which the clear air
  now leaves in view.
- [ ] The monuments' night lights are painted points: they light nothing, not even the
  statue, hall or plaza under them. A building within a light's halo reach in front of it (30 m
  for a near dome, growing with distance) doesn't hide it.
- [ ] No building shadows (box proxies are planned).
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

- [ ] The features are sketches: the zoo's animals stand still, nobody plays in the stadium, and it has no concourse or turnstiles, only a tunnel through either long side.
- [ ] The fair's layout is a fixed 3 × 3 grid, so a shuffled big ride can land close to a
  neighbour's booths. Booths are placed without checking each other or the rides; none seen
  overlapping badly, but nothing prevents it. The coaster's track is one tube at LOD1 and
  beyond, and reads as a red line from 70 m up.
- [ ] Rides collide only where they don't turn: their bases. The wheel's cars, the swings and
  the coaster track are walk-through. Nothing can be ridden.
- [ ] A feature's empty ground is the strips' slab paving throughout: the fair and zoo walks have
  no pattern of their own, and the stadium's column has no plaza or trees.
- [ ] Tower glass reflects a guess at the world (haze colour, and the column when looking up),
  not what is really opposite. Fine at a distance; close up the curtain walls look painted.
- [ ] A slab's or drum's massing is fixed per type, and each type has one height, so two towers of
  a type are identical but for their tint and finish. More variety would mean more types (the
  catalogue's indices would move: the factories follow the towers) or shapes chosen per instance.
- [ ] The round towers' drums are polygons of up to 36 facets at LOD0 and 8 at LOD3; their domes
  and cones are 8-sided far off, which shows as a faceted silhouette from about 1 km.

### World and physics

- [ ] **Water** (`docs/decisions/0042-water.md`): nobody but the player goes in (no swimmers, no ducks), trains, cars and
  craft don't meet it, and wakes stop 25 m from the camera. Its surface is flat for the physics and the drawing: waves are only shaded.
  In the reflections of the banks there are no people, cars or signs. The current doesn't bend round a pier. Seen from the air, the bed
  goes at 430 m.
- [ ] **Riverwalks and marinas** (`docs/decisions/0043-riverwalks-and-marinas.md`): moored boats don't rock, the water taxis can't be
  ridden and stop nowhere, no sails are set, the harbour offices are shut, and the terraces' strings of lamps throw no light.
- [ ] Which name the old city's ways have is only known to `tools/street_names.py`, not written out (the tablet's map goes by the signs).
  1,096 corners of the old city have no sign, for want of pavement or of room by a lamp.
- [ ] Nothing in the streets points to the stations, the trains and craft have no displays inside, and nothing is
  announced (`docs/decisions/0036-signs-and-countdowns.md`).
- [ ] Nothing on a monitor can be read (`docs/decisions/0044-tubes-and-flaps.md`).
- [ ] The hubs' docking bays can't be entered but by riding the ferry through: no containers, harnesses or arms, and the
  steel wall's hatch is shut. The containers' rail out of the bay isn't designed. Phase 6 of
  `docs/decisions/0015-hubs-at-the-apexes.md`.
- [ ] The drums' furniture is drawn only at the hub's LOD0 (within 300 m): from outside it vanishes
  behind the glass end as one backs off.
- [ ] In the first seconds after the drop, as a craft turns onto its course, its riders weigh little
  and are pushed across by up to 0.21 g (`physics_check world craft`, "a craft's riders stand
  straight"). The attitude follower lags a course planned without it; planning the route's start
  with the attitude (`tools/craft_routes.py`) would smooth it.
- [ ] A rider handed from a craft to its drum (`CraftSystem::cabin_to_drum`) is placed at the
  system's `clock`, not the step's time: up to one 120 Hz step of the drum's turn off, about 1 cm.
- [ ] A docked craft's foot pads are flat on curved trap-door leaves and sink 2.5 cm into them at
  their outer corners.
- [ ] The cooling's pipes cast no shadow on the dome they lie on. Nothing of the rest of `docs/CLIMATE.md` is built.
- [ ] The Heat Works' gallery, garden and tunnel (`docs/decisions/0032-heat-works.md`) are empty: craft
  bring visitors (`docs/decisions/0035-flights-to-the-gallery.md`), but nobody else is seen there and there is nothing to sit on.
  The window's sky (`docs/decisions/0034-the-window.md`) has no radiators in it.
- [ ] Beside the axis (`docs/decisions/0033-weightless.md`) the turning drum and hangar, and craft in flight, aren't solid from
  outside.
- [ ] The light column lights what is beside it no more than the ground: `column_light` treats it as
  an endless line and has no falloff, and it still lights as though it ran to the poles. Only the
  hubs see where it ends (`fs_hub`, from the far face of its cap); the caps around them are lit as
  floor.
- [ ] A tower's upper storeys collide in map metres but are drawn rigid, so 400 m up its walls are
  10% nearer its middle than they look. Nobody walks up there yet; the cure is to collide them in
  the tower's own straight frame, as the hubs' drums do.
- [ ] The trains cast no shade.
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
- [ ] **The tablet's map** (`docs/decisions/0038-tablet-map.md`) has no directions along the streets, no time or next train, and
  nothing of a hub's inside. The hand and tablet are boxes, a placeholder.
- [ ] **Audio** (miniaudio, `src/audio/`): people talk only as a bed, a room's or a street's, not from
  where they stand, and the bed is the same day and night. The birdsong repeats every ~3.5 s; single chirps scattered over it would
  hide that. Other players make no sound (no footsteps). No occlusion, reverb or doppler: a train's hum
  carries through buildings, and indoors the outside beds are just turned down. Nothing for
  the weather's wind, the traffic or the factories (the rush of a fall or glide is there). What is thrown sounds like footsteps, for want of sounds of its own.
- [ ] **Thrown things have gaps.** They cast no shadow and don't hurt or
  startle anyone; they pass through people, pigeons and each other. Avatars have no hands, so what a player holds
  floats beside them.
- [ ] **The story's first slice** (`docs/STORY.md`): the arrival, the flight down, the first work order's cellar and the notebook are built
  (`docs/decisions/0050-the-arrival.md`, `0047-conversations-and-the-opening.md`, `0048-cellars-and-the-first-work-order.md`), and saving (`0049-saved-games.md`). Left: the player's flat, on a very high floor, which has an address and a lobby but no inside, nor a lift up to it;
  Thad Martin at his diner, and a telephone to ring him on; what the office says to the signed card; something to move the story's day on; named people with routines; a telescope.
- [ ] **Thad Martin** is a figure of the crowd in a black suit: no model or face of his own, and gone once nobody looks after landing. Sitting down at the window he goes through whoever has the aisle.
- [ ] **The people in the north hub** (`docs/story/00-the-arrival.md`) stand still, turn all of a piece to whoever talks to them, and are gone from one moment to the next once the player has met Thad Martin.
- [ ] **The tools** (`docs/decisions/0051-tools-from-friends.md`): nobody gives one yet, so a new story has no wingsuit but by the console; and the heat camera, the telescope and the antenna aren't built.
- [ ] `--film` and `--shot` wait for the trees' shades to settle before they start, which they don't while nothing outdoors is in view: a script must not turn to a windowless view before its time is 0.
- [ ] A first name, or a save's, can only be typed on a keyboard; a gamepad takes what is suggested.
- [ ] Nothing is saved by itself: who forgets to loses what they did.
- [ ] Seats on the ground still put the eye 1 m over the cushion, higher than the people beside one; in trains and craft it is 0.82 m.
- [ ] **The ferry** (`docs/decisions/0052-the-ferry.md`) keeps to its timetable: for the escape at the end it has to leave when the player does. The heat camera in the player's flat opens it, and the flat has no inside yet, so in the story it stays closed. It makes the
  aircraft's sound.
- [ ] **The ride in from Earth** (`docs/decisions/0055-in-from-earth.md`) can't be skipped. The guide stands still, as all figures do, in no weight too. The pouches can't be opened. Sunlight doesn't fall in at the portholes. A saved game puts the pouches back into the pockets.
- [ ] **Lakeland** (`docs/decisions/0053-crossing-to-the-other-cylinder.md`) has nobody and nothing of the story in it, and isn't in the packages. In a session the ferry goes nowhere: all in it have to be in one world.
- [ ] **Interactive buildings** (an override list turning chosen instances into
  entities), NPCs and AI, and a nav mesh from the street graph.
- [ ] **Generator passes**: science districts, agriculture and forest zones, density variation.
- [ ] **Vegetation**: ground cover as geometry (the grass is a texture). Also choose a
  compression format for the backdrop textures.
