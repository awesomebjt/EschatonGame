# 0038: The tablet's map

Date: 2026-12-25
Status: a first pass; see Next

## Decision

- **TAB shows where one is.** The tablet's screen is the baked map (0014) round the player, 800 m across to start with. The wheel (or - and =)
  zooms from 250 m to 24 km, evenly.
- **The way one looks is up**, the player low on the screen, so that what is ahead is ahead on it and there is more of it. **N** puts north up instead.
  A compass shows north either way; the arrow and its fan show the look.
- **Along the top, where one is in words**: the crossing, as the signs and `Streets.here` have it, and the strip, or from 60 m up the height.
  **Along the bottom**, a scale, and the nearest station with its distance and the way there.
- **Streets are named on the map itself**, on plates in the colours of their signs' blades (0037), so that a name on the map is the plate one
  looks for on the corner. Roads and streets up to 1.8 km across, boulevards and avenues up to 7, the strips' own names from 5. Stations are
  squares in their strip's colour, as on the boards; the parks, fairs, zoo and stadium are written in green; others in a session are dots of
  their colour.
- **In the hubs**, where no place on the floor is nearer than another, it shows the whole habitat, north to the right, and which end one is at.
- **Held nearer than before**, 29 cm from the eye: at 720 lines the smallest names can be read. While it is up, what E would do is written over its top
  edge instead of on it.

- **One can look about it** (2026-12-26): the arrows move it, half its width a second, with cross-hairs in the middle and that place's address along the top; lowering
  the tablet takes it back. **M** marks the place in the middle: a red dot, and the way to it along the bottom in place of the nearest station's. M there again takes it away.
- **What moves is on it**: every train (round the cylinder green, locals blue, expresses gold) and craft (red), where it is now; and the cathedrals' names.

## How

- `render::MapTiles` keeps up to 200 tiles as textures (50 MB); a thread of its own reads the PNGs. The queue is what the latest frame wants, so
  flying on drops what is behind. Until a tile comes, a level eight times coarser is drawn, of which one tile covers 64. At 950 m/s nothing was
  missing. Pictures and films wait for all of it.
- `render::TabletRenderer` lays the picture on the glass in the tablet's own metres, in order, at the screen's own resolution, not by way of a texture: so
  text and lines are as sharp as the display. The shader cuts off what runs over the edge; the thumb is in front by depth.
- A name goes where it lies over no other, the first asked for first: broad ways before narrow, nearer before further by rings, and in a ring by a
  hash of the place, so that names don't hop about as one walks. One of a name shows within 8.5 cm.
- `game::SignSystem::map_names` works out where from the signs' posts (a street's middle is a known distance from its post, the way its blade
  lies), so the map needs no street graph; `physics_check world signs` holds the names against the road's surface.

## Cost

None that can be measured: with the tablet up a frame takes 10.7 ms of GPU at any zoom, against 11.5 without, since the eyes go down to it and see less.

## Next

Directions along the streets; the time and the next train; a map of the inside of a hub.
Craft and trains on it as they move. The hand is still boxes.
