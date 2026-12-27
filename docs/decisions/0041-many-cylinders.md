# 0041: One pipeline, many cylinders

Date: 2026-12-26
Status: decided

## Decision

A cylinder is a file, `tools/cylinders/<name>.toml`, and one command, `python3 generate.py --cylinder <name>`, makes its whole world. The file says only what
sets it apart: whatever it leaves out is as in the first cylinder, whose file has nothing in it but the seed. A setting that doesn't exist, or a value out of its range, stops
the run before anything is written.

What a cylinder can set (`generate.py --cylinder NAME --settings` lists them with their values, each module's `setting()` has the range):

| | |
|---|---|
| `cylinder` | `title`, `seed`, `spin` (1, or −1 for one that turns the other way), `twin` (the one its ferry goes to) |
| `river` | `laps` (either way round), `meander`, `width_min`, `width_max`, `islands`, `drift`, `start_x` (−1: a place is found) |
| `lakes` | `count`, `radius` (least and most), `islands` (the share of the large ones that have one) |
| `green` | `share` mid-map, `end_ramp`, `forests` (how many of the largest parks are forest), `park_spacing` of trees |
| `hills` | `height`, `breadth` |
| `works` | `length` of the factories beside each strip, `rows` of sheds; the forest between takes what is left |
| `skyline` | `height`, `rugged` |
| `city` | `tall` (the old city's mix of heights), `facades` (shares of the four finishes) |
| `features` | `kinds`: what stands at the six places in the strips |
| `cathedrals` | `columns`: how close together they are |
| `riverwalk` | `build`, `marinas` (whether there are any), `pavilions` (how much of a walk they take), `boats` (metres between those under way, 0 for none) |
| `names` | `strips`, `shuffle` (deals the themes to other districts), `list` (another file of names) |

**What can't be set** is what the models, the routes and the timetable are built to: the three strips and where they stand, the stations, the maglev, the hubs, the Heat
Works, the craft's flights, the streets' and bridges' widths, the end mountains, and all of the cooling. So every cylinder shares one set of models and one engine.

## How

- **`tools/cylinder.py`** knows which cylinder is meant: `--cylinder` on any tool, or the environment (which is how worker processes get it), or the world a tool is
  pointed at, whose manifest begins with a `cylinder` block (name, title, every setting). A tool refuses to run on one cylinder's world with another's settings, and its
  `--world` is its own cylinder's by default: `world/` for the first, `worlds/<name>/` for others.
- **`tools/generate.py`** has the steps in one table, `STEPS`, in order. Before this, the order was in `export_chunks.py`, and three steps (street life, seats, the
  tablet's map) were run by hand. **A new pass goes into that table**, or the next cylinder won't have it. `--from` and `--only` rerun a part.
- **`tools/preview.py`** draws a cylinder's plan in a minute, from the network alone. Do that before generating.
- **The river finds its place.** The strips stay put, so a new river has to miss 18 station plots and cross the avenues at a fair angle. Moving the river round the
  cylinder is the same as moving the strips, so `grid_city.place_river` tries every 10 m of start, and up to 60 shapes, and takes the first that crosses every avenue at 25° or
  more, or failing that the best at 18° or more. It also turns down a river that a bend would take past an end of the map, which happens to rivers of many laps.
- **Lakes** (`tools/lakes.py`) are placed after the strips and before the roundabouts, clear of river, strips, belts and each other. The network leaves them room, and the
  superblock round one is always parkland, so trees, paths, benches and hills come to it as to any park. The water is at the river's level under a beach of 1 in 4.

## Does it reproduce the first cylinder?

Yes. The whole pipeline was run from an empty directory with the tools as they were at `fed5a06a`, and every one of the 4,000 chunks and every table came out byte for
byte as shipped. The manifest has the same contents in another order, `hills.npz` the same arrays, and `cathedrals.json`, the generator's own notes, names 11 cleared
buildings by the type they had before the diners.

Two things were then changed on purpose, so a world generated since differs from that one in its lamps, signs and people: no lamp or
sign stands under a bridge or in its ramps any more (1,117 lamps came up through the roadways), and street numbers count from the
strip that reaches furthest north, which changes nothing in the first. The shipped world has had both since (its `water.bin` too).

## The trial cylinders

Their seeds, tentative names and characters are in `docs/CYLINDERS.md`.

`lakeland`, `foundry` and `highland` were made to try the ranges. Lakeland has since become the second cylinder; the others are there to be changed or thrown away. Each was generated whole (12–14 min), loaded, and put
through `physics_check`, which found faults no single world could: a river of seven laps ran along the map's end and used up the quays' names, a road cut
straight across a bend of the river, a strip longer at the north put the street numbers out of line. The checks no longer count on the first cylinder's places.

## Consequences

- Only one river, always between 1 and 9 laps. No river at all isn't possible.
- Lakes can be swum in, as the river can (`docs/decisions/0042-water.md`).
- Worlds other than the first aren't in the repository (`worlds/` is ignored): each is ~900 MB, and its file regenerates it.
- The game loads one with `--world worlds/<name>`. The ferry goes to its twin (`0053-crossing-to-the-other-cylinder.md`).
