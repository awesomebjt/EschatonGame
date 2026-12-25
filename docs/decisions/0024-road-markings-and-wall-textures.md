# 0024: Road markings, manhole covers and wall textures

Date: 2026-12-25
Status: decided

## Decision

- **Markings are placed offline and drawn as decals.** `tools/road_markings.py` lays 908,012 pieces out from the
  kerbs in the finished chunks: centre and lane lines, cycle lanes, zebra crossings with stop lines, rings round
  the roundabouts, car-park bays, and 108,919 manhole covers. `world/markings.bin` holds them at 16 bytes each.
- **They follow the traffic.** Lane lines lie where `street_life.py`'s lanes don't run, and that tool now parks
  no car on a crossing (5,318 went).
- **The 8 m streets have no lines**, only crossings and covers: they are one lane between parked cars.
- **Drawn within 1.4 km**, one instanced draw a chunk, blended over the road.
- **Walls have five photographed layers** (stone, plaster, concrete, brick, steel; Poly Haven, CC0, pinned by
  checksum) in one BC1 array, 3.5 MB. As with the ground's (0023) they hold differences from the average, not
  colours, and fade out with distance. Joints, seams and ribs stay procedural, over them.

## Why

- **From the kerbs, not the generator's road graph:** the chunks are what is really there, after the strips,
  factories and bridges have cut the graph up, and nothing needs exporting again.
- **Decals, not terrain triangles:** the chunks don't grow, and the paint can wear and fade in the shader.
- **An array:** one sampler for every wall, so buildings of every finish still go in one draw per type.
- **Differences:** the far side overhead is made of the same walls, so no average colour may shift.

Cost at 1280 × 720 on an RX 7600 (Release), both together against the build before: +0.04 ms of GPU at a corner,
+0.05 by a tower, +0.11 over a junction, +0.23 from 430 m up; 16–18 more draws. Not measured on slower cards.

## Alternatives considered

- **Painting in `fs_world` from uvs.** The road polygons carry no direction or distance from the kerb.
- **Building textures by triplanar projection.** The walls already have metric uvs, and it costs three samples.
