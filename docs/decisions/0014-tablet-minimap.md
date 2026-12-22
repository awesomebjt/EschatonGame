# 0014: The tablet's map, baked as a tile pyramid

Date: 2026-12-21
Status: decided. The images; the tablet's UI that shows them is still to come.

## Decision

- **Baked offline from the exported world** by `tools/minimap_bake.cpp`, which loads it as the
  game does, into `world/minimap/`. Rerun after an export that changes what is on the floor.
- **A map, not a photograph.** Overhead, flat, in the world's own colours: ground as the chunks
  colour it, water a clear blue, slopes lit from the north-west, roofs in their facade's colour with
  a short shadow, tree crowns by species, and the bridges, guideways, stations and scaffold as the
  tops of their collision boxes. No trains, clouds or light column.
- **North (+y) at the top, x to the right**, so the plan is as one sees it from the axis.
- **Level 0 at 1.96 m a pixel**, a chunk column to a 256-pixel tile, then halving to level 6 (the
  whole floor in one tile across); `overview.png` is level 4, 800 × 1280, the low-resolution image
  of the whole.
- **Crowns flat**, without a dome's shading.

## Why

- **1.96 m a pixel** puts an 8 m street at 4 pixels and the 14 m between two blocks' walls at 7,
  which is what telling one street or crossing from the next needs. At 3.9 m (level 1) the minor
  streets blur into the blocks' edges.
- **Tiles** because level 0 is 12,800 × 20,480 pixels: no GPU takes that as one texture, and a
  zoomed view needs only the few around it. A tile a chunk column wide keeps the tiles in step with
  the chunks.
- **Flat colours compress.** PNG does well on them: 150 MB for all seven levels, two thirds of it
  level 0. Shaded crowns made the forests a speckle and the set a fifth larger.
- **Lit from the north-west, 55° up**, the cartographer's convention; at 45° the north mountains'
  fronts, which face south, went one dark band.

## Alternatives considered

- **Rendering it in the engine**, from a camera over the floor: the whole cylinder in orthographic
  plan is what the river's reflection plate already does at 12 m a texel, but a 1.96 m bake of a
  40 km strip is 262 megapixels, better done once, offline, at leisure.
- **A vector map** (streets as lines, drawn at any zoom): sharper when zoomed, but the generator
  doesn't export its street graph to the engine yet, and the tablet would need a vector renderer.
- **Fewer levels, the rest scaled by the GPU**: the tablet will want to zoom smoothly from the
  whole to a street, and mipmapping a tile pyramid is what keeps that cheap.
