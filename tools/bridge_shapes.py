"""
bridge_shapes.py  --  the bridge modules' dimensions, shared by the models and the collision.

paris_city.Bridge lays every bridge out as a row of modules; forma_bridges.py models them;
export_chunks.py writes the collision boxes below into the manifest. Module-local axes: x
along the road, y across it (to the left), z up from the roadway, origin on the road's
centreline. The engine stretches a module along x and shears it in z to the ramp's grade.

    span      an arch from pier to pier: parapets, footways, spandrels, vault
    pier      four pillars in a row across the bridge, the outer two rising past the
              parapet as stepped pylons
    abutment  the wall at the land end of the arches, with a larger pair of pylons
    wall      the solid approach: retaining walls and parapets
    pylon     the pair of pylons where the parapets start
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import paris_city as pc  # noqa: E402

SPAN, WALL = pc.BRIDGE_SPAN, pc.BRIDGE_WALL
HALF = pc.MAJOR_WIDTH / 2.0         # the roadway's edge; everything stays close to it, since
                                    # buildings stand 3 m from the road beside the ramps
WALK_IN = HALF - 2.6                # inner edge of the raised footways
WALK_TOP = 0.15
PARAPET = (HALF - 0.44, HALF - 0.06)    # the pierced panels, inner and outer face
PARAPET_H = 1.16
FACE = HALF                         # outer face of the spandrels and approach walls
CORNICE_OUT = 0.38                  # the furthest anything but a pylon reaches past FACE

PIER_X = 1.2                        # half a pillar along the road
ARCH_X = SPAN / 2.0 - PIER_X + 0.1  # half the opening (it starts just inside the pillars)
CROWN, SPRING = -0.95, -3.4         # the arch's top and bottom, below the roadway
INNER_Y = 4.7                       # the inner pillars and the ribs over them
RIB = 0.9                           # thickness of the inner ribs
SPANDREL = 0.8                      # thickness of the outer ones
SLAB = -0.7                         # underside of the roadway slab
FOOT = -15.0                        # pillars run down to here: the bed is at most 5.5 m under the water (water.py)
WATER = -(pc.BRIDGE_HEIGHT - pc.Z_WATER)    # the water, under a level deck
WALL_FOOT = -5.7                    # approach walls run down to here
ABUT_FOOT = -9.6
ABUT_TOP = -0.35                    # its wall across the road: the grade may change over it, by
                                    # up to pc.BRIDGE_GRADE_MAX, and must not lift it through

ARCH_R = (ARCH_X ** 2 + (CROWN - SPRING) ** 2) / (2.0 * (CROWN - SPRING))


def arch_z(x, offset=0.0):
    """Height of the arch's underside `x` from mid-span (offset: of a curve that far above)."""
    r = ARCH_R + offset
    return CROWN - ARCH_R + math.sqrt(max(r * r - x * x, 0.0))


def _both(y0, y1, *rest):
    """The box at y0..y1 and its image across the centreline."""
    x0, x1, z0, z1 = rest
    return [(x0, y0, z0, x1, y1, z1), (x0, -y1, z0, x1, -y0, z1)]


def collision():
    """Module name -> [(x0, y0, z0, x1, y1, z1)]: what the player meets. The roadway itself
    is terrain. Arches are stepped, so one can walk under their middle."""
    out = {}

    def edges(half):
        return (_both(WALK_IN, HALF, -half, half, SLAB, WALK_TOP)
                + _both(PARAPET[0], HALF + 0.05, -half, half, WALK_TOP - 0.05, PARAPET_H))

    span = edges(SPAN / 2) + [(-SPAN / 2, -HALF, SLAB, SPAN / 2, HALF, -0.02)]
    for y0, y1 in ((HALF - SPANDREL, HALF + 0.1), (INNER_Y - RIB / 2, INNER_Y + RIB / 2)):
        for a, b in ((5.0, 7.5), (7.5, 9.5), (9.5, SPAN / 2)):
            z = arch_z(min((a + b) / 2, ARCH_X - 0.2))
            span += _both(y0, y1, a, b, z, SLAB + 0.05) + _both(y0, y1, -b, -a, z, SLAB + 0.05)
    out["span"] = span
    out["pier"] = (_both(HALF - 2.0, HALF + 0.6, -PIER_X, PIER_X, FOOT, -0.1)
                   + _both(HALF - 0.9, HALF + 0.5, -0.95, 0.95, -0.2, 2.6)
                   + _both(INNER_Y - 1.0, INNER_Y + 1.0, -1.0, 1.0, FOOT, SLAB)
                   # the plinths standing out of the water, which one can walk up to
                   + _both(HALF - 0.7 - 1.85, HALF - 0.7 + 1.85, -1.75, 1.75, FOOT, WATER + 0.85)
                   + _both(HALF - 0.7 - 1.58, HALF - 0.7 + 1.58, -1.48, 1.48, FOOT, WATER + 1.55)
                   + _both(INNER_Y - 1.4, INNER_Y + 1.4, -1.4, 1.4, FOOT, WATER + 0.85))
    out["abutment"] = ([(-1.5, -HALF + 0.5, ABUT_FOOT, 1.0, HALF - 0.5, ABUT_TOP)]
                       + _both(HALF - 1.1, HALF + 0.9, -1.7, 1.7, ABUT_FOOT, 3.6))
    out["wall"] = edges(WALL / 2) + _both(HALF - 0.7, FACE + 0.08, -WALL / 2, WALL / 2, WALL_FOOT, 0.0)
    out["pylon"] = _both(HALF - 0.95, HALF + 0.45, -0.7, 0.7, -1.6, 2.7)
    assert list(out) == pc.BRIDGE_MODULES
    return out
