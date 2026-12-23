# 0004: Park and forest trees

Date: 2026-12-19
Status: decided

## Decision

Five tree species are modelled in Forma: English oak, sugar maple, Japanese maple
(red), silver birch and flowering cherry in blossom. They are planted over every green
area of the world, about 2.46 million trees.

- **Models.** `tools/forma_trees.py` builds four LODs per species from one seeded plan,
  so the LOD count matches the buildings. Bands are 40 / 120 / 400 m. Triangle counts:
  - LOD0: about 6k (lofted trunk with root flare, limbs, twigs, lumpy foliage)
  - LOD1: about 1.3–2k
  - LOD2: about 200–450 (the masses on a core)
  - LOD3: about 50–110 (a few spheres on a core)

  Each foliage LOD is one watertight union. Colour, material and ambient occlusion are
  baked per vertex, in COLOR_0 (its alpha splits bark from foliage). The output is
  `assets/models/trees/`.
- **Placement.** `tools/place_trees.py` plants the trees after the export, from the
  exported chunks rather than the generator. It writes `world/trees.bin` (8 bytes a tree,
  grouped by chunk) and a `trees` block in the manifest. `export_chunks.py` reruns it
  after `--all` and `--ends`. (Since `0007-green-ends-and-hills.md`, 10 bytes: each tree
  stands on the hills, and its foot height is stored. Any expanse reaching into an end
  strip is forest too. Since `0011-factories-and-trains.md`, so are the 18 the generator lays
  out between the factories, which don't count toward the four.)
- **Density.** "About 1 tree per 50 m" is read as a mean spacing: one tree per 2,500 m²
  of ordinary green. The four largest connected green expanses get one per 25 m² (a 5 m
  mean spacing). (Since 0016, one per 31.25 m², a fifth fewer, and since 0017 one per 39 m², and none on the footpaths or in
  the clearings.)
  - The two largest are the end strips. Each has merged with the park superblocks
    against it, so they are 27 and 30 km².
  - The other two are riverside parks mid-map, of 2.0 and 1.5 km².
  - The forest total is 2.41M trees on 60.6 km²; the parks hold 40.8k trees on 101 km².
  - Trunks are thinned so their colliders (15% wider than modelled) keep 0.8 m of air,
    more than the player's 0.6 m capsule: it can never touch two at once and wedge.
    (The first planting kept 0.5 m between modelled trunks, thinned each 500 m band
    alone, and wrote the grid's overrun past x = 25,100 into column 0 at x = 502: 15.6k
    pairs were too tight to pass, some overlapping.)
- **Drawing.** Each frame the CPU picks trees from per-chunk lists into transient
  instance buffers, one draw per (species, LOD), about 20 draws:
  - Chunks are culled by the frustum only (the air is clear: `0005-clear-air-haze.md`).
  - Within the LOD2 band's reach (plus a chunk), each tree gets its own LOD and its own
    cull.
  - Beyond that, LOD3. Past 900 m only a share (900 / d)² of each chunk's trees is drawn,
    each with its crown spread up to 2.5× to cover for the rest. The lists are stored in
    a shuffled order, so the first k of a list are an even sample.
- **Shade.** Crowns shade straight down, because the column is overhead everywhere on
  the floor. Two map-space maps hold it:
  - A 2 × 2 km window around the camera at 1 m a texel. The crowns are drawn into it
    from above, blending the strongest shade and the *lowest* crown surface, so a
    fragment is shaded only if it is below a crown. The window is redrawn after 256 m of
    travel, a slice a frame into a second target, then swapped in.
  - An 8 m whole-floor coverage map, splatted at load. It takes over beyond the window,
    for surfaces near the ground.

  The terrain, buildings and trees sample both. The shade removes the direct light and
  45% of the ambient, with light flecks fixed to the ground.
- **Collision.** Each trunk is an open octagonal prism, 15% wider than the modelled
  radius, up to the crown base or the first fork.

## Why

- **Instanced geometry rather than billboards.** The player walks among these trees, and
  the forests are seen from above and from the mountains; billboards break at both.
  Tree meshes go down to ~50 triangles at LOD3, and with thinning a distant forest costs
  a few million triangles. Measured at the heaviest view, from the mountain foot at
  60 m looking over a 27 km² forest: 6.2M triangles and +3.6 ms of GPU time on an
  RX 7600.
- **Placement as a post-pass.** The green areas are known exactly only once the chunks
  are cut (roads, quays, the 2 m park seam bug). Rasterising the exported terrain
  avoids reimplementing that logic, and the trees can be replanted in a minute without
  regenerating the city.
- **CPU selection every frame, not static buffers.** The trees can't all be drawn, and a
  whole-cylinder LOD3 draw like the buildings' would be 150M triangles. Re-bucketing
  every frame (~100–200k instances) keeps the LOD decisions per tree.
- **Lowest surface in the shade window.** Storing only coverage would put every crown
  in its own shadow and darken the walls above low trees. With the underside height,
  only what is below a crown is shaded.

## Alternatives considered

- **Shadow mapping from the column.** The column is a 40 km line light along the axis,
  so its true shadow is a smear along the axis. Overhead projection matches it on the
  floor, where the shade matters, at a fraction of the cost.
- **Trees in the chunk files.** That would need a chunk format change and a re-export
  for every density tweak; a separate file keeps the chunk format stable.
- **Per-species static instance buffers with GPU culling.** A future option if the CPU
  pass gets expensive; it needs compute and indirect draws, which bgfx supports but this
  renderer doesn't use yet.
