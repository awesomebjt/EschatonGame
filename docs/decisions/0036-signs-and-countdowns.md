# 0036: Signs and Countdowns

Date: 2026-12-25
Status: decided; how the boards look and move is 0044's (cards and number wheels, not screens)

## Decision

- **Names.** The skyscraper strips are **Xanadu, Shakari and Trantor** round the cylinder (0037; the manifest's `strips`), a strip's stations 1 to 6
  from the south (Xanadu 1 … Trantor 6), the north hub's hangar bays **pads 1 to 6** round the drum, the gallery's berths 1 to 4.
- **What a board says is worked out when it is looked at**, from the timetables, which are functions of the clock. Nothing is kept or sent, so
  boards are right after the console sets the clock and the same for everyone in a session. `TrainSystem::halts` and `call` say what
  stands at a stop or comes next; `CraftSystem::at_bay`, `at_pad` and `at_berth` likewise. A time is until what is there leaves, or, with
  nothing there, until the next arrives; the smaller one after it is until the next arrival after that.
- **In the north hub** (`tools/hub_interior.py`): a big departures board (4.4 × 2.1 m) beside the doorway in both lounges, and the smaller one
  between every two gates, list all six pads: where the craft goes (the strip and its station, or the HEAT WORKS), whether it departs or
  arrives, and when. Over each doorway and each gate a sign says the same of its own pad, with its number large; the number is on the
  gate's bay side too, and painted on the deck either side of the trap door. DOORS SHUT, in red, once the gate has shut.
- **At the 18 stations** (`tools/station_shapes.py`): boards hung across every platform name its train (LATERAL, LOCAL or EXPRESS), where it
  goes and the time; the end stations' islands list both their tracks. Over a bench on every platform, and on the end stations' concourses
  before the landing pad, a larger board lists everything that calls there, with its level: both laterals, both locals (or the local and the
  express), and the aircraft to the hub or the shuttle to the Heat Works.
- **At the gallery** a sign over each berth's doorway.
- **The boards are models, the writing is the engine's.** A module or prop lists its faces (`screens`: middle, size, the way it faces) in the
  manifest or `interior.json`; `game::SignSystem` finds them, works out from where each stands what it is about, and lays it out;
  `render::SignRenderer` draws bars and text from the menus' distance-field atlas just in front of the board, in one blended draw.
- Colours: a pad, a berth or its strip is in its craft's livery (blue A, orange B, yellow C, violet for the gallery); the lines have their own
  (lateral teal, local green, express red). Amber: coming. Green: here. (All of them the cards'.)

## Why

- The strips' order round the cylinder is the order of the pads and the liveries, so one letter and one colour serve for all of it.
- Two bays share a strip (A, B), one goes to C and one to the Heat Works, which falls out of the drum's turns; the board says where the next craft in
  each bay goes rather than a table of ours, so it stays right if the timetable changes.
- A local that has reached the end of its strip turns back over the table with its riders aboard. The platform it comes in on says TURNS BACK HERE, and the
  station's list leaves it out: one boards on the other side.

## Cost

Written only within 85 of a board's heights, where a row is 2–3 pixels tall (55 m for a hung one, 180 m for the hub's), and from in front:
under 0.1 ms of GPU at a station or in the lounge.

## Not in it

Nothing at street level points to the stations' stairs, the trains and cabins have no displays inside, and nothing is announced.
