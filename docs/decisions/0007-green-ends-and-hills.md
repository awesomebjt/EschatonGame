# 0007: Greener toward the ends, and rolling hills on the large green

Date: 2026-12-20
Status: decided

## Decision

Parkland grows more common toward each end. The green strip in front of each end's
mountains is all forest. The large green expanses roll in hills up to 20 m high.

- **The green share ramps up toward the ends.** `paris_city.green_share(y)` sets the
  share of superblocks left as parkland. It is `GREEN_ZONE_SHARE` (7.5%) until 3 km from
  an end (`GREEN_END_RAMP`). From there a smoothstep raises it to every superblock at
  the forest strip's inner edge, 1 km from the end (`GREEN_BORDER`). Superblocks are
  still chosen by the same hash of the centroid, now compared with that share.
  - Mid-map, the same draw is compared with the same 7.5%, so nothing there changed.
  - Raising the share only adds green: a superblock green at one share stays green at
    any higher one.
  - Measured green, by distance from an end (old → new): 2.75–3 km 18% → 21%, 2.25–2.5
    km 16% → 33%, 1.75–2 km 38% → 59%, 1.25–1.5 km 82% → 84%. Within 1.25 km it was
    already 94–97%. Mid-map it stays 15%.
  - The world lost about 6,700 buildings (294k → 288k) and gained about 11 km² of green.
- **Forest for at least 500 m from the mountains.** The strip from the mountains' foot
  (500 m from the end) to the green border (1 km) was already forest. It merges with the
  superblocks against it, which touch it with no road between, and the four-largest rule
  in `place_trees.py` makes the whole expanse forest (27 and 30 km²).
  - At the far end, the river's last lap runs along the foot for about 3 km before
    leaving through its gorge. That cut a 0.65 km² piece of the strip off from the rest,
    so it was planted as park.
  - So any expanse reaching into an end strip is now forest too. Measured from the
    foot, the forest is at least 500 m deep at every point around both ends. The river
    is the one gap.
- **Park and forest in the ramp.** The extra park superblocks are cut off from the end
  forest by boulevards. They are their own expanses and get park density (one tree per
  2,500 m²), which makes them the open, grassy land of the transition.
- **Hills.** `tools/hills.py` is a post-pass over the exported chunks. `export_chunks.py`
  runs it after `resolve_overlaps` and before `place_trees`.
  - *Where.* Only on broad green. The green, minus water and islands, is blurred over
    ~100 m. The hills rise from 0 where that blur is 0.69 to full height at 0.99, so
    parks under ~200 m across stay flat. The height is also held at exactly 0 within
    50 m of anything that isn't green, reaching full by 200 m. That covers roads, plots,
    water and the mountain foot.
  - *Height.* 0–20 m: three octaves of gradient noise (1,000, 470 and 220 m), sampled on
    the cylinder so they wrap, then put through a smoothstep. Hills only rise, never
    sink.
  - *Mesh.* A heightfield on the mountains' lattice: columns every `CURVE_STRIP`
    (23.905 m, the engine's curvature strips), rows every 12.5 m, with smooth normals.
    The park faces around the hill cells are re-triangulated flat, keeping every vertex
    of their outline. The pass is idempotent.
  - *Measured on the default seed.* 82.9 km² raised in 894 chunks. Median height 4.8 m,
    90th percentile 14.6 m. Slopes: median 1.8°, 99th percentile 9.3°, steepest 13.6°.
    All are far below the 45° climb limit.
  - *Shading.* The column lights the floor from straight overhead, so a 10° slope is
    only 1.5% darker. The hill vertices are tinted instead: lighter and yellower on
    crests and high ground, darker in hollows, fading to the plain park colour at ground
    level. Their alpha is 254, which is how the tools recognise hill grass as park; the
    engine ignored terrain alpha until 0008, and now draws grass by it.
  - *Trees.* Each tree stands on the meshed surface (`hills.npz`,
    `HillField.surface_z`). `trees.bin` version 2 stores each tree's foot height in
    centimetres; the engine still loads version 1. 77% of trees stand above 0.2 m.
  - *Far shade.* The far crown-shade map gained a G channel: the ground height under the
    trees. The shader now tests "near the ground" against that height rather than the
    floor's level.
  - *Checks.* `physics_check` has two new scenarios. "trees stand on the hills": a
    sample of raised trees, each within 6 mm of the collision terrain. "walks over a
    hill": 80 m across a park hill without leaving the ground.

## Why

- **Whole superblocks, chosen by hash.** Blocks become park whole, with no half-built
  blocks. The choice stays deterministic and independent of how the map is split into
  regions, which the tile-by-tile export depends on.
- **A smoothstep from 3 km to 1 km.** Green rises gradually from the mid-map share and
  reaches the forest strip with no step. The forest edge then follows the roads, where
  the superblocks meet, rather than a straight line across the map.
- **Hills as a post-pass, not in the generator.** How large an expanse is decides its
  relief, and that is only known once the whole map exists. The generator works tile by
  tile, so hills there would seam at tile edges. The post-pass takes about a minute,
  against 20 minutes for an export, so the hills are cheap to retune. The trees are
  planted the same way, for the same reason.
- **Only rising, and flat at the edges.** Roads are cut 12 cm into the ground, and
  buildings are rigid and stand at ground level. The river is a flat surface at 5 cm.
  Hills that meet all of these at exactly ground level need no carving, no retaining
  walls and no changes to the buildings.
- **On the curvature strips.** The engine cuts terrain faces at every strip line before
  projecting them onto the cylinder (`src/world/CLAUDE.md`). Hill cells that already lie
  between strip lines are never cut again, and collision uses the exporter's triangles
  as they are, so what you see and what you walk on are the same surface.
- **Tinting, not relighting.** Under a light overhead, real slopes barely darken. The
  tint carries the relief the way grass on high, dry ground does on Earth.

## Alternatives considered

- **Raising a fraction of each superblock.** Leaving part of each superblock as park
  would scatter scraps of green and half-built blocks through the transition.
- **Hills in the generator's terrain.** Seams at tile edges, and a full export for
  every retune.
- **Displacing the terrain in the vertex shader.** Collision and tree placement would
  each need their own copy of the height function, and could drift apart from the
  picture.
- **Valleys as well as hills.** Sinking ground below 0 next to roads and the river needs
  banks, retaining walls or carving. Rolling hills that only rise read as gentle
  country just as well.
- **A hard forest line at 500 m from the foot.** It would cut straight across park
  superblocks. Choosing per expanse keeps the forest edge on roads and water.
