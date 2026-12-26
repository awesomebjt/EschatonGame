# 0043: Riverwalks and marinas

Date: 2026-12-26
Status: decided

## Decision

Where the river crosses the skyscraper strips a walk runs along both its banks, 0.7 m over the water, with restaurants and shops against the quay's wall, as in Chicago. Beside the
strips, where the river is broad and clear of bridges, are marinas. **The river itself didn't change**: neither its course, its width nor its level.

On the first cylinder: 12 crossings, 69 km of walk, 1,249 restaurants and 831 shops, 424 stairs, 59 landing stages; 13 marinas with 590 docks and 3,500 boats.

## Is there height enough?

The question was whether water only 3 m below the street leaves room. A walk at the water and a room over it need 0.7 + 4 m, so the pavilions' roofs come out 1.7 m above the
street. Lowering the river would have meant new bridges, banks, gorges and bed. Instead that height is used: a restaurant's roof is a terrace, ten steps up from the street, and a
shop's is planted. From across the road one still looks over them at the water.

The walk is built out over the water, not cut out of the bank: a wall stands at the foot of the old slope, the street is carried on over the slope to it, and the walk goes 12 m out
from there. The quays, roads and buildings behind stay as they are. The river is 180 m wide in the middle of its range, so it can spare that. Where it is under 100 m the walk
narrows, to 4.7 m at 75 m and under, and there is nothing on it: no pavilions, stairs or ramps.

## How

- **`tools/riverwalk_shapes.py`** has the cross-section and the sizes. **`tools/forma_riverwalk.py`** (23 types) and **`tools/forma_marina.py`** (11) model them; each piece states its own
  collision, seats, people, shade and light with the same calls that draw it, as the cathedrals' do.
- **`tools/riverwalk.py`** (after the paths, before the lamps) works in the river's own sections of 20 m, so what it lays follows the bends exactly. The ground (lid, wall, walk, kerb, ramps)
  goes into the chunks as terrain, marked by vertex alpha 247 to 249, which is also how a rerun finds and removes it.
- Between two bridges a run has stairs at both ends, then pavilions, and seating steps, planted beds, ramps and a landing stage in the middle. What is under a bridge or by a pillar is left
  clear, and the walk goes through.
- **A marina** needs 200 m of river without a bridge, 160 m wide, within 500 m of a strip and not in the works or forests. Docks run out every 33 m, leaving 50 m of open water down the
  middle. A boat is moored only if its hull touches no other and stays in the water.
- `riverwalk.json` keeps what later passes stand there: lamps, trees, people looking at the water and the ways of those who walk. `walks.bin` got a height for each way (version 2).
- **Getting out of the water** (`physics::Haul`): a wall 0.7 m high would have trapped a swimmer. One who swims at an edge up to 1.1 m over the water, with room to stand on it, pulls
  themself out. It works on anything solid: quays, docks, boats, a bridge's footing.
- A new cylinder gets all this from the pipeline; `riverwalk.build`, `riverwalk.marinas` and `riverwalk.pavilions` set it. One with a narrow river has walks and no marinas (Lakeland).

## Boats under way

`tools/boats.py` (after the riverwalk; ~70 s) lays 31 closed lanes, 82 km, up and down the river through the strips and the marinas, keeping right, and puts 965 boats on them, 85 m apart
on average (`riverwalk.boats`; 0 for none): water taxis, launches, runabouts and cruisers, each with a crew. A lane is found by dynamic programming over the river's sections, so that a hull passes between a
bridge's piers and clear of docks and moored boats. A boat keeps its place on its lane at 4.2 m/s, so like the traffic it is a pure function of the clock (`game::StreetLife::boat`).

- They are the marina's models, added to its draws each frame (`move_boats` in `main.cpp`); their hulls collide, and one shoulders a swimmer aside.
- **Wash**: a strip of foam astern along the way each came, with the two arms of its bow wave (`WaterRenderer::trails`, `vs_boat_wake`/`fs_boat_wake`). `render::Wake`'s waves reach only 25 m from the
  camera, and near by they are pushed too.
- **Lights** at night: green to starboard, red to port, white at the masthead and astern (`render::BoatLights`), and lamps under the taxis' and launches' roofs.
- They don't see one another, a swimmer or the player: the lanes are laid so that they never meet, and that is checked.

## Worth knowing

- **A chunk's water reaches over its borders**, by up to 138 m along the axis. When a chunk's far water was left out for the near water, what overhung was left out with it, and one saw
  through the floor there. `WorldRenderer::add_water` cuts the water at the borders as it loads and files each piece under the chunk it lies in.

- **The river's x runs on lap after lap**, past the map's width. Whatever compares it with things on the map has to wrap it first: before that was done, only the first lap kept clear of
  the bridges.
- **Forma's `loft` takes 24 points evenly along each section**, not the points given. That tears a hull whose sections change shape, so `forma_marina.skin` writes the triangles itself.
- `physics_check world river` walks every kind of stair and pavilion, looks at the walkers, and climbs out at quays, docks and boats.

## Not done

Moored boats don't rock, and nobody sails: the boats under way all have motors. One can't ride a water taxi, and none stops at a landing stage. The harbour offices are shut. The wash isn't in
the water's mirror.
