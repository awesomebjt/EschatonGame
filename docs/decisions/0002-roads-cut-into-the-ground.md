# 0002: Roads are cut into the ground, with curbs

Date: 2026-12-17
Status: decided

## Decision

Chunk terrain is no longer a stack of overlapping flat layers. In each chunk, ground,
parks and roads form a **partition**. The union of every road footprint touching the
chunk (street rectangles, bend discs, boulevards, roundabout roadways) is cut out of the
ground and laid at `Z_ROAD = −0.12`, 12 cm below the pavement (`Z_GROUND = 0`, where
buildings stand). Parks are at `Z_GROUND` too. Vertical curb faces (`MAT_CURB`, material
8) run along the cut and face the road. Seams with neighbouring chunks get no curb.
Water and islands are still stacked over the ground.

Bridge ramps rise out of the cut to 6 m. Over land they stand on solid side walls until
the deck reaches `EMBANKMENT_MAX` (2.5 m), where an abutment closes the embankment.
(Superseded by [0009](0009-river-channel-and-bridges.md): the walls and abutments are now
stone modules, and only the roadway is terrain.)
Beyond that the deck stays open, so quay streets 13–21 m from the bank still pass under
it.

The exporter uses shapely (≥ 2.1, for `constrained_delaunay_triangles`) for the
booleans. It cuts every area on the engine's ~23.9 m map-X strip lines before
triangulating, so the triangles arrive already inside one strip.

## Why

Roads stacked 0.20–0.30 m over the ground read as floating slabs. A recessed road with
a curb needs real holes in the ground: whatever is highest in a stack wins, so a lower
road is hidden. Making parks coplanar with the ground means every curb has the same top,
with no 10 cm lip or gap where a road meets a park.

Strip pre-cutting matters for cost. Delaunay triangles span hundreds of metres, and the
engine's load-time curvature cut turned them into ~3.1× the loaded terrain triangles of
the stacked version. Cut on the same lines first, the increase is ~1.7×, which is
inherent: every road edge now carries ground, road and curb vertices.

## Alternatives considered

- **Raise blocks instead of lowering roads.** This needs the same booleans (city-block
  polygons are the complement of the roads), so it gains nothing.
- **Rasterise roads like parks (2.5 m cells).** Rejected because diagonal roads would get
  staircase curbs.
- **Hand-written polygon clipping or trapezoid decomposition.** Rejected for robustness.
  The road union has hundreds of overlapping convex pieces per chunk, which is exactly
  what GEOS is good at.
