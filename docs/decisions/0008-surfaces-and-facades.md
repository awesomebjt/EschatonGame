# 0008: Grass, water, facade colours, and room between buildings

Date: 2026-12-20
Status: decided

## Decision

- **Buildings stand inside their plots.** The generator still packs plots edge to edge.
  `prototypes.built_footprint` sets the walls `BUILDING_INSET` (1.25 m) inside the sides
  and back; the street front stays on the building line. Fronts too narrow for that keep
  enough width for their door. Every LOD, the glazing, the interior, the collision shell
  and the Forma models come from the same `BuildingPlan`, so they all moved together.
  - Before: 95.9% of buildings stood within 5 cm of a neighbour, and the models' cornices
    and balconies (up to 0.75 m out) ran into each other. After: none is within 2 m, and
    96% are within 3 m, typically 2.5 m wall to wall.
- **Four facade finishes, one per city block.** Regolith (the old beige, 30%), plaster
  white (27%), brick red (25%) and concrete grey (18%), in `paris_city.FACADES` and the
  manifest's `facades`. `world/facades.cpp` groups buildings whose plots come within 8 m
  (over the 4 m alley, under the 14 m street) and gives each group one finish by a hash
  of its position. Each finish has its own trim colour and surface pattern.
  - Wall colours may pass 1. The column is overhead, so walls get only ~0.4–0.6 of its
    light, and plaster at a true 0.93 reads as grey.
- **Grass** (`shaders/grass.sh`): one 2 m blade texture, made at startup, laid as a
  honeycomb of 1 m patches that each show it from a random offset and angle, with slow
  noise (4, 20 and 100 m) over it. It averages to the ground's own colour, so distant
  parks look as before.
- **Water** (`shaders/water.sh`): four sliding layers of one ripple texture. The
  reflected ray is followed to the hull and its colour read from the *plate*, a plan of
  the whole floor drawn once at startup. The column adds the glitter path.

## Why

- **Inset, not redistributed.** More room between plots means a full re-export: 20
  minutes, every building moved, and the trees and seam fixes redone. The inset changes
  only the prototypes and models. The plots stay as the placement contract.
- **Finish decided at load, not exported.** The chunk format doesn't change, and shares
  and colours can be retuned by editing the manifest.
- **The habitat reflected in the water.** There is no sky here: a river mirrors the far
  side of the cylinder. A ray across a cylinder has a closed form, so one plan view
  serves every reflection without a second pass over the scene.
- **Roughness from lost detail.** Averaging ripples away with distance would leave far
  water a perfect mirror. The texture carries the slopes' mean square, so what filtering
  removes comes back as blur.

Cost at 2560 × 1440 on an RX 7600 (Release): 0.05–0.3 ms a frame over the same scene with
the plain shaders. One run each, so treat it as a rough figure.

## Alternatives considered

- **Wider plots in the generator.** See above; still the way to go if the gaps should
  become real alleys.
- **A colour per building.** Reads as confetti from the far side, where whole blocks are
  a few pixels.
- **A planar reflection pass.** Would mirror the bank buildings, which the plate can't,
  but draws the whole cylinder twice.
