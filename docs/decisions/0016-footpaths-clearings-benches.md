# 0016: Footpaths, clearings and benches; thinner forests; concrete pavements

Date: 2026-12-22
Status: decided

## Decision

- **The forests are a fifth thinner**: one tree per 31.25 m² (`FOREST_SPACING = 5 / √0.8` in
  `tools/place_trees.py`) rather than one per 25 m², 3.59M forest trees rather than 4.49M. The
  parks keep one per 2,500 m². (Since 0017, a fifth thinner again: one per 39 m², 2.88M.)
- **Footpaths through all the green**, laid by `tools/paths.py`, a pass on the exported chunks
  between the hills and the trees (`export_chunks.py` runs it after `--all` and `--ends`):
  - **forest**: packed earth, 1.8 m wide, sweeping (≈290 km);
  - **park**: paving, 3 m wide, gently winding (≈420 km).
  - Each green expanse gets a network. Nodes are scattered through it, and entrances sit on its edge
    wherever a road is close outside. The links are a spanning tree plus about a third more for loops,
    each entrance joined to its nearest node, and each link checked to stay inside the green. The
    paths wind by domain warping, so the same noise field moves every path and they still meet.
  - The paths are triangles in the chunks, 5 cm over the ground or the hills. Vertex alpha 252 marks
    earth and 251 paving, so the engine knows the surface (footsteps, later a texture) and a rerun
    can find and replace them.
- **Clearings** in the forests: 372 on the default seed, 10–20 m across, scattered at random, never
  closer than 500 m edge to edge. No trunk stands within 2.5 m of a clearing's edge, so the crowns
  round it don't close over it. Paths don't seek them out; some lie on a path, most don't. (Since 0017:
  20–30 m across, as many as fit, 477, and 4 m clear of trunks.)
- **Benches** every 30 m along the park paths, on alternate sides, facing the path (13,967). Each
  is a prop module, in the bridges' module format (`props.bin`, the manifest's `props` block,
  `tools/prop_shapes.py` and `tools/forma_props.py`). They are drawn by a third `BridgeRenderer`
  cut off at 600 m and collide as two boxes, the seat and the back. The forest paths get none.
- **Trees keep off the paths and benches.** `paths.py` writes `paths.npz` (the 1.25 m cells a path
  or bench covers, with 0.9 m of margin, plus the clearings), and `place_trees.py` drops any
  candidate there before thinning. The density is still aimed at the whole green, so a forest with
  paths has slightly fewer trees, not denser ones beside them.
- **The pavements and plots are light concrete**: palette material 0 (`COL_GROUND` in
  `paris_city.py`) is (0.71, 0.70, 0.67) rather than the brown (0.60, 0.52, 0.39). It is the
  ground of the old city and the skyscraper strips alike, so both change. It stays distinct from
  the curb (0.58, 0.57, 0.54), the platforms (0.78, 0.76, 0.72) and the banks (0.62, 0.62, 0.60).

## Why

- **A pass on the exported chunks, not in the generator.** The green the paths need is the
  green that ends up in the chunks: after the exporter, the overlap fixes and the hills, and split
  into forest and park as `place_trees.py` splits it (its `classify`, shared). Generating them
  in `paris_city.py` would have meant reproducing all that per tile, and the networks cross tile
  borders. As a pass it reruns on its own in a minute and a half.
- **Geometry, not a decal or a shader mask.** Paths need a surface the player's feet can tell
  (footsteps), have to follow the hills exactly, and come for free to everything that reads the
  chunks: collision, the minimap bake, the server. A ribbon a few cm over the ground costs 448k
  triangles, 8% of the terrain's 5.3M, in the chunks the green already fills.
- **A network shape, not random walks.** A spanning tree with a few loops, opening to the
  nearest streets, is how real park paths are laid out: every path leads somewhere and there
  are no dead ends in the middle of the grass.
- **Benches as modules.** The module path (records, instance LOD, culling, box collision) already
  existed for bridges and the maglev. 14k benches at 24–216 triangles cost nothing within the
  600 m cut-off, and beyond that a bench is under a pixel.

## Alternatives considered

- **Shortest paths on a cost raster (A\*)**: natural curves around obstacles, but parks are mostly
  empty grass, where a cost raster gives straight lines anyway, and it is far slower at 189 km².
  Warping straight links gave the winding the request asked for with exact control.
- **Clearings placed on paths**: more legible, but the request was for clearings distributed at
  random, and finding one off the path is part of the forest.
- **Thinning the existing trees.bin by 20%**: quicker, but planting at the new spacing keeps the
  thinning-for-passability guarantee (0.8 m between trunk colliders) and the species stands
  coherent.
