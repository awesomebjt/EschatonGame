# 0022: The skyscrapers' ground floors: shops, restaurants, lobbies

Date: 2026-12-24
Status: decided

## Decision

Every bay of every skyscraper's ground storey is something: 25,281 towers have 232,968 shops, 5,593 restaurants
and 25,281 lobbies on the default seed. A tower draws what its ground floor is from a hash of its place:

- **shops round a lift lobby**, 64%: shopfronts on all four sides, which one looks into and can't enter
  (nineteen kinds, one to three bays wide, plus windows of one bay by the corners), and behind the front doors a
  lobby one can walk into, with a porter, a sofa and lifts;
- **the same with a restaurant** at a front corner, 22%: café, bar, diner, grill or bistro, open, with guests and staff;
- **offices**, 14%: the whole floor is one hall, glass all round, with a lift core, columns, a desk and sofas.

A back or side wall with another tower within 7.5 m is a blind one of loading doors and service doors.

- **Modules, not building types.** The towers' shells leave their ground storeys' bays open at LOD0 and 1
  (`towers.py`), and units stand in them: three module sets, `shops`, `eateries` and `lobbies`, each a
  `BridgeRenderer`. The chunks don't change, and nothing is per tower but the list of its units.
  Each unit brings its own glass, room, sign and collision, so the shell collides only at its corners and above the bays.
- **One plan.** `tools/ground_shapes.py` has the bays, the catalogue, who goes where (`layout`), the restaurants'
  and halls' furniture, the collision and the seats. The models, the placement and the people all read it.
- **Colours without more data.** A shop's sign and part of its wares take one of eight colours. Which one is
  the number of whole turns added to its heading (0–7): `vs_bridge` reads it back, and collision, shade and light only
  take the heading's cosine and sine, so they needn't know. The record stays 32 bytes and the models one each.
- **LODs** follow what one can see through a window: shops 25 / 70 / 200 m, restaurants 30 / 90 / 280, lobbies
  45 / 110 / 280. LOD3 is lit panes and a signboard. Past 440 m the shell itself is closed and `fs_building`
  (`tower_strip`) draws the same panes and signs flat; the units stop at 620 m.
- **People** are all figures from `street_life.py`. Shopkeepers, their customers and the lobbies' porters used to be
  boxes in the models; since [0027](0027-detailed-people-and-electric-cars.md) the models only say where they stand
  (`Kit.person`).
- **Light.** Rooms are lit by their colours' own light, as the diners are (0021). A cover the size of each tower
  goes in the trees' shade window at 7.7 m, so no sun falls through the floors above, and the restaurants, lobbies
  and halls throw some light on the pavement at night.

## Why

- Ground floors baked into the towers' prototypes would be the same in every tower of a type, or need a type per
  variation, each with its four LODs of a whole tower. As units, 51 models make all of them, in any order.
- The old lobby was a bare room as large as the whole floor, whatever the building was. It cost interior and
  collision triangles in every tower and showed only as dark glass.
- Shops one can enter would need collision for every shelf in 233,000 of them. The user asked for windows for
  now; a kind can be opened as the restaurants are, by giving it a door, a collision list and an aisle.

## Cost

Old against new, RX 7600, Release, by day, medians of 80 frames (by night the GPU's difference was at most 0.22 ms):

| View | GPU | CPU, all modules | Draws |
|---|---|---|---|
| along shop windows | 3.46 → 3.57 ms | 1.02 → 1.12 ms | 396 → 495 |
| down a street | 2.58 → 2.72 | 0.95 → 1.10 | 223 → 322 |
| over a strip, 430 m up | 2.60 → 2.60 | 1.00 → 1.03 | 252 → 276 |
| in an office hall | 3.73 → 4.01 | 1.04 → 1.09 | 429 → 499 |

Visiting every unit in the chunks near the camera first cost 0.4 ms of CPU. `BridgeRenderer` now skips the chunks
out of reach or out of view before it looks at their modules, which helps the lamps and benches as well.

The new files are 13 MB of placement and 66 MB of models; 107,000 more figures are placed.

## What to know when changing it

- After `ground_shapes.py`: rerun `prototypes.py` (if the bays change), the `forma_*` script of what changed,
  `ground_floors.py`, then `street_life.py`. `physics_check
  world` walks into every kind of lobby, hall and restaurant and against every kind of shopfront.
- A unit bends onto the cylinder vertex by vertex while its tower is rigid, up to 0.17 m apart at 37 m from
  the middle. So fronts reach 0.25 m up behind the wall over the bay and 0.25 m into the ground.
- A new shop is a method of `forma_shops.Shop` and a name in `ground_shapes.SHOPS`. Adding one deals every tower's
  shops anew, since they are drawn from the same shuffled lists.
