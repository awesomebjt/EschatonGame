# 0040: The cathedrals

Date: 2026-12-26
Status: decided

## Decision

128 neo-Gothic cathedrals of six designs stand in the old city (95) and the skyscraper strips (33), each 1.9 to 2.5 km from the next. All can be walked into, up the
nave to the altar, and their pews sat in.

| | Design | Size | Height |
|---|---|---|---|
| meridian | twin west towers with spires, a transept, flying buttresses, a flèche: the French one | 48 × 98 m | 101 m |
| beacon | one great west tower and spire over a hall church under a single copper roof | 32 × 85 m | 144 m |
| abbey | long and low, a screen front, a tower over the crossing, a square east end: the English one | 50 × 104 m | 78 m |
| crown | eight great ribs about an octagon, bending in to a lantern; pews round a middle altar | 57 × 57 m | 118 m |
| organ | a Deco front of stepped shafts, rising to its middle like an organ's pipes, and a real one inside | 43 × 83 m | 110 m |
| lantern | one tall room of coloured glass between thin buttresses, after the Sainte-Chapelle | 21 × 64 m | 80 m |

Round each is a close: rows of cherries or birches on the open pavement, with benches facing the church (6,153 trees, 1,459 benches).

## How

- **`tools/forma_cathedrals.py`** builds a design from shared parts (a bay of wall with a pointed opening, piers, vaults, buttresses, towers, spires, an apse). The same calls
  gather what is solid, the pews, the people and the shade, so model and collision can't drift apart. 63–172k triangles at LOD0 (to 110 m), 6–24k, 2–5k,
  and 1.3–3.9k beyond 1.4 km; no far limit, so the spires are landmarks.
- **`tools/cathedrals.py`** places them: targets 2.5 km apart in rows set off like bricks, wrapping; for each the nearest block with room, its front toward a road, a broad
  one if it can; the designs dealt so that two of a kind are far apart. 770 buildings went. They are kept in `world/cathedrals.json` and put back before a rerun, so that it
  starts from the same city.
- It runs after `resolve_overlaps.py` and before everything that fills or furnishes buildings. `place_trees.py` and `paths.py` read the closes from the same file.
- **Glass**: coloured inside, with a light of its own; a dark skin outside (`OUTSIDE`), through which the medallions show, since stained glass is dark from
  outside by day. It is what glows at night.
- `physics_check world world` walks up every one from the street to its altar.

## Alternatives considered

- **Placing them in the generator**, before the buildings: cleaner, but the whole world would have to be generated again, and every building near one would move.
- **A cathedral on some of the roundabouts**, as the domed halls are: too few, and too near one another in places.
- **Real transparency for the glass**: needs sorting against everything outside, for a view one hardly gets through stained glass.

## Next

Bells and an organ to hear; coloured light on the floor under the windows; the towers' inside.
