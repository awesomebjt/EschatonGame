# 0045: What is seen from indoors

Date: 2026-12-26
Status: decided

## Decision

Inside something shut, only what shows through its openings is drawn. The renderer is told by a **set of views**, not one: `render::Sight`
(`src/render/culling.h`) holds up to sixteen frusta, and something is drawn if any of them sees it. Outdoors there is one, the camera's. Indoors
`render::Openings` (`openings.h`) makes one of each way out: the openings one looks through one after another are projected to the screen and
what they have in common is that view's sides. With no way out in view, the habitat isn't drawn at all.

The first place that uses it is the **Control Can**, where the player starts. `game::HubSystem::ways_out` lists what one sees out by:

- from the lounges: a doorway in the bulkhead or the glass over it, then the glass end;
- from the hangar and the gates: the glass end;
- from either, the trap doors that are open just now (`CraftSystem::bay`).

`look_out` in `main.cpp` turns those into the `Sight` that the habitat's passes are culled with (terrain, buildings, trees, modules, trains,
water, lamps, clouds). The hub, craft, boards and people in the drum go by the camera's view, as before.

## Why

At the start the camera looks down the axis at the whole cylinder: 16.1M triangles, 7 ms of GPU, the heaviest view there was, and nearly all of it
behind a steel bulkhead. Culling to the frustum can't help, because it is all in the frustum.

It takes in too much rather than too little: it goes by the openings alone, a round one by the square about it, and takes no account of the furniture
or the craft standing in the way. So it can't make anything vanish that ought to show. Compared pixel by pixel with everything drawn
(`World.culling = false`), nine views from the drum came out the same, two of them with a trap door open.

| `--bench`, ms, middle | CPU before | now | GPU before | now |
|---|---|---|---|---|
| Hub, as one starts | 2.8 | 2.1 | 6.6 | 2.5 |
| Hub, looking away from the end | | 0.6 | about 7 | 0.4 |

## Adding a place

Give `Openings::add` the corners of each opening one can see out by, in render space, and pass its `sight()` to the habitat's passes. Shops, halls
and cathedrals don't: their fronts are open or glass to the street, so nearly all that is in view shows anyway. A cellar, a tunnel or an upper
floor with windows would.

## Alternatives considered

- **Occlusion queries for the buildings behind walls**: they answer a few frames late, and what they would save here is all of it, always. They
  are used where a surface may or may not be hidden, for the water (0042).
- **Cells and portals baked with the world**: right for a warren of rooms. There is one place so far, and its openings move.
