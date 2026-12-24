# 0021: Corner diners, the first shopfront interiors

Date: 2026-12-24
Status: decided

## Decision

A diner is built into the ground floor of the old city's Court65, at its front left corner, wherever that
corner stands on a junction with a boulevard or avenue: 1,594 of the 7,856 Court65s on the default seed. It has
a room one can walk into (booths, tables, a counter with stools, a kitchen hatch), a terrace under parasols
round the corner, tables along the front, awnings and neon, with guests and two staff.

- **A variant type, not a changed one.** `Court65Diner` (index 60, after every other type, so no index moves) is
  Court65 with shopfronts cut in its two corner walls and no inner walls behind them. `tools/diners.py` changes
  only the type of the instances it picks; no building moves. Its catalogue entry has `made_from`.
- **The room is a module set** (`diners.bin`, three modules a diner: `diner_room`, `diner_front`,
  `diner_terrace`), drawn by a `BridgeRenderer` as the stations and benches are, not part of the building's mesh.
- **The LODs follow what can be seen** (bands 30 / 90 / 280 m): everything; plain blocks; what shows through a
  window, with no glass; and no room at all, only lit panes just in front of the wall, with the signs and awnings as
  slabs. The panes also hide the arched windows that the building's own LOD2 and 3 draw there.
- **Light of its own.** A palette colour may have a fourth number, the share of it that shines whatever the
  hour. The room's colours use it, so it needs no lights: warmer and stronger at night. Its light on the pavement is
  two pools in the street lamps' map.
- **No indoor/outdoor switch.** The street is in view through the windows, so there is nothing to turn off.

Dimensions: `tools/diner_shapes.py`, which the models, collision, guests and the building's openings share.

## Why

- Court65 has one corner that lies on a junction more often than any other common type's (21.7% of them).
- Shopfronts in every Court65 would put most of them in the middle of a block.
- As a module set, the room gets culling, LODs, collision, shade and lamp pools from code that was there. It
  costs one more type of building and three of module, whatever the number of diners.

Measured (Release, 1280 × 720, vsync off, median of 80 frames, the same camera before and after; "before" is the
last commit with this session's culling, "after" the diners and the figures' lamplight):

| Camera | Frame by day | Frame at night | Draws |
|---|---|---|---|
| At the window | 4.04 → 4.10 ms | 4.14 → 4.29 ms | +12 |
| Across the junction | 3.93 → 3.95 | 4.21 → 4.25 | +12 |
| Inside | 3.08 → 3.05 | 3.20 → 3.18 | +11 |
| 330 m up the street | 3.50 → 3.52 | not timed | +9 |
| 420 m over the city | 3.20 → 3.42 | not timed | +6 |

## Alternatives considered

- **The room in the building's LOD0 mesh.** It would be drawn to 120 m at full detail or not at all, and every
  variation in furniture would need another 120k-triangle building.
- **Rooms loaded as one comes near.** Not needed: a diner's three modules are 96 bytes, and the meshes are shared.
- **A separate interior scene behind the door.** It would need a transition, and the windows would be painted.

## For the next shops

`prototypes.shopfronts` and `walk_ins` take any type's openings from a table, and `diners.find` picks corners by the
road beside them. A shop in mid-block needs a type whose room fits between the door and the carriage passage, and
several layouts to choose among by a hash, or a street of them will look stamped.
