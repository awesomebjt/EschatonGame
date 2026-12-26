# 0032: The Heat Works at the South End

Date: 2026-12-25
Status: decided (replaces the south hub of 0015)

## Decision

- **No hub at the south apex.** Nothing arrives there, so there is no hatch, bay, drum or hangar, and no way out: only
  pipes pass the wall. Whatever has to be mended outside is reached from the north.
- **In its place stand the Heat Works**: the exchangers that pass the ring's heat to the radiators (`docs/CLIMATE.md`), twelve
  stacks of plates in an open frame, with ring mains round it that the warm, cold and hot pipes meet. It is fixed to the
  habitat, the hub's size, and holds the column's trusses by the same collar.
- **Room is kept for visitors beyond the machinery, toward the city**, and is empty: a glass ring 300 m round (the
  gallery), a glass sphere 40 m across on the axis (the garden), three passages between them, a tunnel through the stacks to a
  window onto space, and a dock on the ring for a cable car up the dome.
- Dimensions in `tools/hub_shapes.py` (`WORKS_*`, `GALLERY`, `GARDEN` …), the model `works` in `tools/forma_hub.py`, its
  pipes in `tools/brine_pipes.py`. An end with `works` in the manifest has no drum in `game::HubSystem`; such ends come last.

## Why

- **It says what it is for.** The north end is where people come and go, the south where the heat does, and the two now
  look different from anywhere.
- **The size is right.** ~10 km² of plate would pass 57 GW at a few degrees' difference, ~50,000 m³ of it: the stacks as
  drawn, ~280,000 m³, have ample room for headers and spares.
- **From the garden the column's cap, 32 m in radius and 385 m off, just covers the light behind it**, 30 m: a standing eclipse with
  the city lit all round.
- Cost: 0.9 ms of GPU looking at it, pipes included, against 0.73 for the empty hub without pipes.

## Alternatives considered

- **A globe of ice as a store of cold:** in the brine's way it would stop the heat, since ice conducts poorly. On a side branch, an
  hour's worth (0.6 million tonnes) spares the habitat 0.06 °C, which the air and ground already even out.
- **Only a gallery**, the machinery hidden: it would leave the pipes going nowhere.

## Still to come

The rooms don't collide and there is nothing in them; there is no way to move about without weight (1/80 g at the gallery's
floor), no cable car, and nothing drawn outside the window.
