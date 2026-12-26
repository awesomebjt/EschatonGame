# 0039: The old city's ground floors

Date: 2026-12-26
Status: decided

## Decision

- **Every street front of every old-city building is filled**, bay by bay (5 m), as the skyscrapers' are (0022): shops, offices, the lobbies of the
  flats above, receptions, windows and carriage gates. On the default seed 197,628 buildings and 979,354 units: 283,638 shops, 131,953 offices,
  43,286 receptions, 192,546 halls and 263,105 windows.
- **A building draws one use** from a hash of its place. On a wide road 74% are shops, 18% offices and 8% flats; on a minor street 40, 18 and 42%.
- **One can walk into the flats' halls and the offices' receptions.** Shops and offices are looked into, as in the strips. Stairs and lifts there lead nowhere.
- **Only the street wall.** A corner building's side and the courtyards keep their plain windows; the corner diners (0021) are left alone.

## How

- `tools/front_shapes.py` has the bays, the layout, the shares, the collision and the seats; `tools/forma_fronts.py` the 32 models; `tools/fronts.py` places them
  (`world/fronts.bin`, the manifest's `fronts`; 46 s), after `cathedrals.py`, `diners.py` and `ground_floors.py`.
- The buildings' own models leave the bays open: `prototypes.py` and `forma_buildings.py` cut them from `front_shapes.openings`. The old street doors are gone, so the
  plain rooms behind them can no longer be reached from the street; the carriage passages stay.
- Units are drawn within 620 m. From 440 m the wall is closed again and `street_front` in `fs_building.sc` draws the fronts, marked by a u past `FAR_UV`.

## Alternatives considered

- **A share of the buildings only.** Plain ground floors between the shops read as unfinished rather than as quiet streets; windows and gates do that job.
- **Each building's front as one model.** Twenty types by several uses, and no two streets would differ; bays let a hash do it.
