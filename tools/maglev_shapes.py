"""
maglev_shapes.py  --  the maglev guideway modules' dimensions, for the models and the collision.

grid_city.plan_lines lays a line out as a row of modules; forma_maglev.py models them;
export_chunks.py writes the collision boxes below into the manifest. Module-local axes: x
along the line, y across it, z up from the running surface (the top of the guide beams), so
the ground is LATERAL_Z or AXIS_Z below. The engine stretches a span along x.

    span      deck, girder and a guide beam for either direction, pillar to pillar
    long      twice as far: the same deck hung from a pair of bowstring arches
    pillar    a pillar of the lateral lines
    trio      the lines along the strips: three slim guideways side by side, daylight between
    triolong  twice as far, hung from two arches that stand in the gaps
    bent      their pillar: a pair of shafts under a beam that carries all three
    stop      where they end: the last few metres, with buffers
    duo, duolong  as trio and triolong with the locals' two guideways only: past the express's end
    stop_mid  the express's end, with buffers, the locals going on either side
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
FOOT = 8.6                          # pillars go this far into the ground: the river's bed is 8.5 m down at the deepest
PLINTH = [(1.55, 2.15, 0.9), (1.25, 1.85, 1.6)]     # half sizes, height over the ground

# The strips' guideways: one track each.
TRIO_Y = [y for y, _ in gc.AXIS_TRACKS]
DUO_Y = [y for y, k in gc.AXIS_TRACKS if k == "local"]
SLIM = 1.9                          # half the deck's width
SLIM_BOTTOM = -1.2
SLIM_GIRDER = 0.95
SLIM_MID, SLIM_END = -1.5, -2.5     # the girder's underside in mid-span and over a pillar
TRIO_ARCH_Y = (3.65, 4.55)          # in the gap between two trains
BENT_SHAFT = (0.95, 1.2)            # half a shaft, along and across
BENT_BEAM = (1.1, 10.1, -3.9)       # half length, half width, underside at the shafts
BENT_TIP = -3.1                     # ... and at its ends
STOP = 4.0                          # the end's length
BUFFER = (3.3, 3.8, 0.9, 1.2)       # from, to, half width, top


def girder_z(x, half, mid=GIRDER_MID, end=GIRDER_END):
    """The girder's underside x from mid-span."""
    return mid + (end - mid) * (x / half) ** 2


def shade():
    """Module name -> [(x0, y0, x1, y1, z0, z1)]: what keeps the light off the ground, as
    rectangles whose undersides are at z0 at x0 and z1 at x1."""
    out = {}
    for name, half in (("span", SPAN / 2), ("long", LONG / 2)):
        out[name] = [(-half, -DECK, half, DECK, DECK_BOTTOM, DECK_BOTTOM)]
    for name, half in (("trio", SPAN / 2), ("triolong", LONG / 2), ("duo", SPAN / 2), ("duolong", LONG / 2)):
        out[name] = [(-half, y - SLIM, half, y + SLIM, SLIM_BOTTOM, SLIM_BOTTOM) for y in guideways(name)]
    return out


def guideways(name):
    """The tracks a strip's module carries, off its middle."""
    return {"duo": DUO_Y, "duolong": DUO_Y, "stop_mid": [0.0]}.get(name, TRIO_Y)


def collision():
    """Module name -> [(x0, y0, z0, x1, y1, z1)]."""
    out = {}
    for name, half in (("span", SPAN / 2), ("long", LONG / 2)):
        out[name] = [(-half, -DECK, DECK_BOTTOM, half, DECK, DECK_TOP),
                     (-half, -GIRDER, (GIRDER_MID + GIRDER_END) / 2, half, GIRDER, DECK_BOTTOM)]
        out[name] += [(-half, sg * TRACK_Y - TRACK, DECK_TOP, half, sg * TRACK_Y + TRACK, 0.0) for sg in (-1, 1)]
        # The kerbs: what the steps under a train's door come down to (trains.py STEPS).
        out[name] += [(-half, min(sg * KERB[0], sg * DECK), DECK_TOP, half, max(sg * KERB[0], sg * DECK), KERB[2]) for sg in (-1, 1)]
    g = -gc.LATERAL_Z
    out["pillar"] = [(-SHAFT_X, -SHAFT_Y, g - FOOT, SHAFT_X, SHAFT_Y, SHAFT_TOP),
                     (-1.15, -2.6, -5.6, 1.15, 2.6, GIRDER_END)]
    out["pillar"] += [(-hx, -hy, g - FOOT, hx, hy, g + h) for hx, hy, h in PLINTH]
    for name, x0, x1 in (("trio", -SPAN / 2, SPAN / 2), ("triolong", -LONG / 2, LONG / 2), ("stop", 0.0, STOP),
                         ("duo", -SPAN / 2, SPAN / 2), ("duolong", -LONG / 2, LONG / 2), ("stop_mid", 0.0, STOP)):
        out[name] = []
        for y in guideways(name):
            out[name] += [(x0, y - SLIM, SLIM_BOTTOM, x1, y + SLIM, DECK_TOP), (x0, y - TRACK, DECK_TOP, x1, y + TRACK, 0.0)]
            # The girder in steps along its arch: at a crossing a train's roof is 40 cm under the middle.
            half = max(-x0, x1)
            for a, b in ((-1.0, -0.7), (-0.7, -0.35), (-0.35, 0.35), (0.35, 0.7), (0.7, 1.0)):
                if b * half > x0 + 1e-6:
                    out[name].append((max(a * half, x0), y - SLIM_GIRDER, girder_z(max(abs(a), abs(b)) * half, half, SLIM_MID, SLIM_END),
                                      b * half, y + SLIM_GIRDER, SLIM_BOTTOM))
    b0, b1, hy, top = BUFFER
    out["stop"] += [(b0, y - hy, 0.0, b1, y + hy, top) for y in TRIO_Y]
    out["stop_mid"].append((b0, -hy, 0.0, b1, hy, top))
    g = -gc.AXIS_Z
    sx, sy = BENT_SHAFT
    out["bent"] = [(-BENT_BEAM[0], -BENT_BEAM[1], (BENT_BEAM[2] + BENT_TIP) / 2, BENT_BEAM[0], BENT_BEAM[1], SLIM_END)]
    for y in (-gc.BENT_X, gc.BENT_X):
        out["bent"].append((-sx, y - sy, g - FOOT, sx, y + sy, BENT_BEAM[2]))
        out["bent"] += [(-hx, y - hy + 0.35, g - FOOT, hx, y + hy - 0.35, g + h) for hx, hy, h in PLINTH]
    assert GIRDER_END > BENT_TIP and gc.AXIS_Z + SLIM_MID > gc.LATERAL_Z + 3.05 + 0.4      # over a train's roof
    return {name: out[name] for name in gc.LINE_MODULES}
