"""
maglev_shapes.py  --  the maglev guideway modules' dimensions, for the models and the collision.

grid_city.plan_lines lays a line out as a row of modules; forma_maglev.py models them;
export_chunks.py writes the collision boxes below into the manifest. Module-local axes: x
along the line, y across it, z up from the running surface (the top of the guide beams), so
the ground is LATERAL_Z or AXIS_Z below. The engine stretches a span along x.

    span      deck, girder and a guide beam for either direction, pillar to pillar
    long      twice as far: the same deck hung from a pair of bowstring arches
    pillar    a pillar of the lateral lines
    tall      one of the lines along the strips, which pass over them
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import grid_city as gc  # noqa: E402

SPAN, LONG = gc.SPAN, gc.LONG_SPAN
DECK = 4.6                          # half the deck's width
DECK_TOP, DECK_BOTTOM = -0.95, -1.35
TRACK_Y = 2.35                      # a guide beam's middle
TRACK = 1.05                        # half its width
GIRDER = 2.0                        # half the girder's
GIRDER_MID, GIRDER_END = -2.0, -3.0     # its underside in mid-span and over a pillar
KERB = (4.25, DECK, -0.35)          # inner and outer face, top
ARCH_Y = (4.0, 4.6)
ARCH_RISE = 9.0                     # over the deck
ARCH_T = 0.9
SHAFT_X, SHAFT_Y = 0.95, 1.55       # half a pillar's shaft, along and across
HEADS = [(1.05, 2.0, -5.6, -4.8), (1.15, 2.6, -4.8, -4.0), (1.25, 3.2, -4.0, GIRDER_END + 0.04)]
SHAFT_TOP = -5.5
FOOT = 4.0                          # pillars go this far into the ground: 3 m down is the river
PLINTH = [(1.55, 2.15, 0.9), (1.25, 1.85, 1.6)]     # half sizes, height over the ground


def girder_z(x, half):
    """The girder's underside x from mid-span."""
    return GIRDER_MID + (GIRDER_END - GIRDER_MID) * (x / half) ** 2


def height(name):
    return {"pillar": gc.LATERAL_Z, "tall": gc.AXIS_Z}[name]


def collision():
    """Module name -> [(x0, y0, z0, x1, y1, z1)]."""
    out = {}
    for name, half in (("span", SPAN / 2), ("long", LONG / 2)):
        out[name] = [(-half, -DECK, DECK_BOTTOM, half, DECK, DECK_TOP),
                     (-half, -GIRDER, (GIRDER_MID + GIRDER_END) / 2, half, GIRDER, DECK_BOTTOM)]
        out[name] += [(-half, sg * TRACK_Y - TRACK, DECK_TOP, half, sg * TRACK_Y + TRACK, 0.0) for sg in (-1, 1)]
        # The kerbs: what the steps under a train's door come down to (trains.py STEPS).
        out[name] += [(-half, min(sg * KERB[0], sg * DECK), DECK_TOP, half, max(sg * KERB[0], sg * DECK), KERB[2]) for sg in (-1, 1)]
    for name in ("pillar", "tall"):
        g = -height(name)
        out[name] = [(-SHAFT_X, -SHAFT_Y, g - FOOT, SHAFT_X, SHAFT_Y, SHAFT_TOP),
                     (-1.15, -2.6, -5.6, 1.15, 2.6, GIRDER_END)]
        out[name] += [(-hx, -hy, g - FOOT, hx, hy, g + h) for hx, hy, h in PLINTH]
    assert list(out) == gc.LINE_MODULES
    return out
