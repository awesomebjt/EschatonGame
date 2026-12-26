# src/physics — Rotating-Frame Physics & Collision

Scope: centrifugal/Coriolis integration, physics LOD tiering, collision. See root
`CLAUDE.md` → "Physics" for the governing formulas (ω = sqrt(g/r) ≈ 0.049548 rad/s at
r = 3994.8 m, Coriolis = -2ω×v), the LOD distance table, and → "Collision" — the
world exporter emits no collision meshes, so buildings/ground/bridges/water colliders
are derived at load time from the exported terrain and prototype meshes (see the
notes below; the water is `CollisionWorld::water`, not a surface one stands on). This file is for
implementation-level decisions: integrator choice details, numerical stability
tricks, tuning constants that deviate from the reference formulas and why.

## Decisions & Notes

- **Water** (`docs/decisions/0042-water.md`): `StaticWorld::water(x, y)` gives the surface's level, the depth and the current, from `world::WaterGrid`.
  The water's own triangles don't collide; the bed is the floor, `k_surface_water` to whoever asks what is underfoot. `step_character` wades
  (slowed by depth), swims from `SwimParams::wade` and floats at `afloat`; `step_ball` floats, sinks and skips by density and speed. A drum,
  cabin or train has no water: the default returns none. Without `water.bin` the surface is solid, as it was.

- **Collision is flat map space, not the cylinder.** `CollisionWorld` keeps the
  exporter's terrain triangles (chunk-relative floats) and building instances, bucketed
  into a ~32 m grid that wraps in x. Queries return triangles relative to a double-
  precision origin, so all contact maths is small floats. Buildings use their type's
  collision shell from `prototypes_collision.bin`, not footprint boxes and never the
  render mesh (15–23k triangles). The shell is closed 12 cm slabs with the ground-floor
  doors, carriage passage and colonnade left open, so ground floors are walkable. Thin
  walls are safe because moves are sub-stepped at half the capsule radius. Courtyard
  types are up to ~560 triangles, so `gather` rejects each triangle against the query
  box in building-local space (precomputed xy bounds) before rotating it into place;
  step cost went 84 → 164 µs with the door shells.
- **Character controller is kinematic, not a rigid body** (`character.cpp`): velocity
  from input + pseudoforces, then move-and-slide in three passes — lift by
  `step_height`, horizontal in half-radius sub-steps, then down with a ground snap.
  Depenetration is discrete (deepest contact first, 6 rounds); sub-stepping is what
  stops tunnelling, so keep moves per pass under half the radius.
- **Ledges** within `step_height` of where the step began hold the feet up (`Mover::resolve`,
  `ledge`). The capsule's round foot meets an edge at a slant, which on its own reads as a wall:
  before this only kerbs up to ~9 cm could really be climbed. A step barred with the lift
  is tried again without it, since a doorway may be lower than capsule + step.
- **Walkable contacts push straight up** (n.z ≥ cos 45°) so standing on a ramp doesn't
  creep downhill; steep contacts push along the normal and clip velocity into them.
- **No air braking without input.** Air control only acts while steering: braking toward
  a zero wish (4 m/s²) almost exactly cancelled the Coriolis drift of a fall.
- **Air control is in proportion to what one weighs** where one is, at the speed one has
  ((ωr + v_x)² / r, over the floor's). A constant 4 m/s² is twelve times one's weight beside the axis: holding a
  key against the spin kept a player weightless there, falling 20 m a minute.
- **Drag** (`world::Air`, `src/world/air.h`; `drag` in `step_character`). The air turns with the
  habitat: seen from outside it moves spinward at ωr, so in this frame it stands still, and
  drag is quadratic against the body's own velocity, by the density at its altitude.
  `CharacterParams::fall_speed` sets how much. It is no small thing:
  - In a vacuum someone who drops from beside the axis keeps that place's few m/s and circles for ten
    minutes, 4.4 laps, reaching 180 m/s across the city, where they weigh nothing. That is right,
    without air, and is what the game did.
  - In air they come down in 4 minutes and half a lap: ~60° off the vertical at first (Coriolis and
    drag against little weight), 25° at the floor, at 42 m/s.
  - Inside a train or a lift the air goes along (`Carrier::inside`). On the roof it doesn't: the feet's
    grip holds against it up to ~90 m/s.
  - `physics_check` makes the same fall from outside, with no pseudoforces and air going round at ωr, and
    compares: under a metre of height apart after 3.8 km.
- **Curvature terms.** Map space is flat, but something moving along x follows a circle about the
  axis, and `RotatingFrame::acceleration` adds what that does (v²/r outward, and its partner
  along x). At walking speed it is nothing; at a train's 45 m/s it is half of what a passenger's
  weight changes by.
- **The wingsuit** (`Suit`, `SuitParams`, `suit_acceleration`; `docs/decisions/0020-wingsuit-and-injury.md`).
  On in the air (`body.suit.on`), its lift and drag replace `drag()`, and air steering is off. The flyer
  holds an angle of attack set by the stick (`intent.pitch`), not a body pitch, so the glide is stable
  hands-off; the bank (`intent.bank`) tilts the lift. It comes off whenever the body is grounded, at the
  start or the end of a step. Heading follows the air-relative velocity once that has 5 m/s across the
  floor. Explicit integration is fine at 120 Hz: the stiffest case, stalled at 100 m/s, loses 2% of its
  speed a step.
- **Impact** (`CharacterBody::impact`): |v before the move − v after it|, the velocity the collisions took
  away, which `game::hurt_of` grades (`game/injury.h`). Snapping to the ground walking adds only the
  step's gravity, under 0.1 m/s. The hull clamp and the column ceiling aren't counted.
- **Moving floors.** `step_character` takes triangles that aren't the world's and a `Carrier`
  (velocity and acceleration of the frame they stand still in). For a passenger the step is done
  in the train's frame, with the pseudoforces of the carrier's motion; `game/player.cpp` does the
  rest.
- **Map x vs local metres:** velocity is local metres; horizontal x displacement is
  scaled by R / (R − alt) into map metres before colliding (1.0 at the floor).
- **Spin direction** is +x (see root CLAUDE.md); `RotatingFrame::spin = −1` for the
  counter-rotating cylinder. Measured with `physics_check`: a 100 m drop drifts within
  ~4% of the small-height estimate (2/3)·ω·sqrt(2h³/g), anti-spinward.
- **Cost:** ~85 µs per 120 Hz step for the player (≈ 0.2 ms per frame at 60 fps).
  `physics_check` fails above 500 µs.
- **The ends.** The collision grid runs over the end rows too (`m_y0` = −end_rows ×
  chunk_y), so the mountains collide like any terrain. The caps aren't triangles: after
  the move, `world::clamp_to_hull` pushes the feet back within R − capsule radius of the
  cap's centre and drops the outward velocity. This replaced the old axial clamp at
  y = 0 / map_h. `physics_check` sprints from the foot of the range into the near range
  and drops the player into the cap's bowl to check both.
- **Bridge stonework** reuses the buildings' item kind: `m_proto` holds the building shells,
  then one shell per bridge module, made of the manifest's boxes. `Building::stretch` and
  `slope` place them like the renderer does; types from `m_building_types` on are bridges, so
  `RayHit::building` stays false for them. The roadway is terrain. Parapets are 1 m over the
  footway, under the jump's 1.25 m, so one can jump into the river. The maglev lines' modules
  are more of the same, after the bridges', and then the stations'.
- **Near the axis** map x is no measure of distance: `CollisionWorld::gather` hands over triangles
  in the mover's local metres, x scaled by (R − alt) / R about the origin it is given, and
  `step_character` moves in those and converts at the end. The hubs at the apexes, where even that
  fails, have a frame of their own (`docs/decisions/0015-hubs-at-the-apexes.md`).
- **Beside the axis** (`AxisWorld`, `FloatBody`, `docs/decisions/0033-weightless.md`): the open air within 180 m of the axis
  is stepped in a hub's Cartesian frame, right-handed where map space is a mirror (`to_axis` in `game/thrown.cpp` turns
  spins over for that). Balls go through `step_ball` with a `Carrier` that has the frame's pull and spin, its air's
  density and which way is up. `contact.h` has the maths the capsule and the floating ball share. Models that close an
  opening with a hidden pane do so for the player too: forma's `revolve` caps a profile's open ends.
- **The drums** (the hubs' Control Cans) are walked on a map of their own floor (`world::DrumMap`),
  whose axes are the habitat map's, so the controller is the same one:
  - `step_character` takes a `StaticWorld` (`CollisionWorld` or `DrumCollision`) and `MapBounds`:
    `of_habitat` wraps at 25,100 m and holds the hull and the column; `of_drum` wraps at the drum's
    2π·48 m and holds nothing more, since the drum's walls and ceiling are triangles.
    `RotatingFrame{spin, 48, 1}` gives the 0.5 g and the Coriolis of the drum's spin.
  - `DrumCollision` is boxes from `interior.json`: the walls split into ≤4 m faces (so the grid stays
    fine; only a box's own six faces, no inner ones), each prop's boxes as 12 triangles, faces that
    nothing can touch (under the floor, a prop's base) left out. A 4 m grid wrapping in x; `gather`
    wraps each triangle whole to the side of the query and scales x by (R − alt)/R like the
    habitat's. 49k triangles in the north drum.
  - `hub_check` (`physics_check … hubs`) stands in the reception, jumps (2.3 m: half a g), walks
    both ways round, into the steel wall, through a doorway to the gates' glass, into the bulkhead and the
    reception desk, rises into the ceiling, crosses the map's seam, and is placed from the habitat's
    coordinates.
- **`capsule_triangle` rejects by boxes first.** Most of what a step gathers is metres off; the
  drum's desks put hundreds of triangles round it, and the box test took its step from 911 to
  125 µs in a debug build (the habitat's barely moved).
- **Skyscrapers** collide as their tiers, and one can walk into the lobby of each.
  `physics_check` enters one of every type, looks over the ground under the stations, walks into a
  maglev pillar and sprints along a guide beam.
- **Factories** collide as walls, machines and roof. `physics_check` runs through the hall of each
  type from door to door. A building's grid cells come from its shell's own box
  (`proto_extent`), not a circle round its origin: 300 m sheds filled the grid.
- **Trains** aren't in `CollisionWorld`: `game::TrainSystem::gather` hands over the boxes of
  those within reach. A rider's carrier can speed up in any direction, and its pseudoforces act
  before the floor's grip, so that nobody creeps in a braking train.
- **`physics_check [world] [part]`**: the parts are `world`, `trains` and `hubs`, all by default; run
  side by side they take under a minute in a debug build. `tests/maglev_check.cpp` has the second. Like
  `net_check` and `clouds_check` it is excluded from the default build: build it by name, or a run
  tests a stale binary. A ride skips the cruise
  in its middle (the clock jumps; nothing changes for a rider then), never its ends or doors. It checks the timetable of each service (speed, jerk, weight, stops), that the
  round trains run in unison and meet the locals, that trains keep apart and the tracks are clear;
  it boards, rides, gets off and changes trains on foot in each corner of a crossing, both ways.
- **River banks** are 27°, under the 45° limit: `physics_check` walks down to the water and
  back at several places, runs up every bridge ramp, and walks into a parapet and a pillar.
  `find_spawn` takes only ground within 0.5 m of street level, or it could pick the river.
- **Not covered by `physics_check` yet:** roundabout platforms. They are 1.5 m: above the 0.35 m
  step and the ~1.25 m jump, so they're unreachable by design for now.
- **Tree trunks** are a third item kind in the grid (ids numbered terrain, buildings,
  trees, so the old building bit is gone). Each tree is {chunk, x, y, z, r, h} with
  r = trunk radius × `k_trunk_margin` (1.15, in the header) × scale (for the flare and
  lumpy bark, and the octagon's flats) and h = `collision_height` × scale. `gather` emits
  an open 8-sided prism (16 triangles) from 0.3 m below the base; `raycast_down` ignores
  trunks.
  - Cost: 4.52M trees add ~150 MB (records, grid entries, stamps). The first 2.45M took
    the step cost from 164 to 175 µs; a denser map elsewhere doesn't change it.
  - Forests are dense (one tree per 25 m²), but `place_trees.py` keeps 0.8 m of air
    between trunk colliders (with the same 1.15), more than the 0.6 m capsule, so it
    never touches two trunks at once and can't wedge. A straight run still stops on a
    trunk it meets head-on, so the mountain climb in `physics_check` starts at the foot
    of the range (y 497), not in the forest on the green strip.
  - `physics_check` walks into a lone park tree and checks it stops at r + capsule radius,
    checks every pair of trunks for a capsule's width of air, and walks between the
    tightest pair with a clear way through, checking it crosses between them rather than
    sliding around.
- **Free bodies** (`free_body.*`, `docs/decisions/0025-thrown-objects.md`): `step_ball` is half the drag
  (exact), the pseudoforces, lift and buoyancy at the midpoint, then the other half. The path is swept against every
  triangle by conservative advancement. Three traps, each found by a check (`physics_check world thrown`):
  - A bounce must use the speed at the moment of contact, not the end of the step's, or small bounces never die.
  - A ball at rest has no speed into the surface and must still count as lying on it, or gravity leaks in every
    other step and it never sleeps.
  - Over a step the outward pull itself turns (`ω²x` in `frame_pull`); without it a 10 s throw was 0.3 m out at 10 Hz.
