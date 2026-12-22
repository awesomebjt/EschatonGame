"""
lifts.py  --  the freight elevator up each mast and the tram along each arm, and the gates at their
landings: models, collision boxes, doors, call buttons.

    python3 lifts.py                  writes assets/models/elevator/ and tram/ (under a second)

Both are sized for a cargo capsule of the kind a Starship carries (station_shapes.py: 7.6 m across,
12 m long). The elevator's car is 13 m square, a steel frame glazed for the view, with a door 8 m
wide in either side along the axis, two telescoping leaves to a half; the gate at a landing is
the same. The tram is a glazed cab for passengers with a flatbed coupled on, which carries a cradle
for a capsule; at a berth there is a gate at either door of the cab.

Neither runs by itself: a button at each landing calls it there and one inside sends it to the
other end (src/game/trains.h). `buttons` in a car's entry says where they are, car-local.

Everything about axes, meshes, materials and files is as in trains.py: the game runs these as
trains. A gate is modelled where it stands beside a stopped car, on its left; the engine turns it
round for the right. Dimensions: station_shapes.py.
"""

import argparse
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import station_shapes as ss  # noqa: E402
import trains  # noqa: E402
from trains import MATERIALS, Mesh, write_glb  # noqa: E402

FLOOR = ss.CAR_FLOOR
LOD_BANDS = [60.0, 250.0, 1200.0]
ACCENTS = [(0.93, 0.62, 0.08)] * 3
POST = 0.14
BUTTON_Z = FLOOR + 1.2              # a call button's height

# The tram's cab
CEILING, ROOF = 2.90, 3.12
DOOR_HALF, DOOR_TOP = 0.90, 2.40
GATE = (ss.GATE_Y, ss.GATE_Y + 0.10)

# The elevator
EW = ss.CAR_HALF                    # half its width, and its length
E_ROOF = FLOOR + ss.CAR_ROOF
E_DOOR_TOP = FLOOR + ss.CAR_DOOR_TOP
LEAF = ss.CAR_DOOR / 2              # a leaf's width: two to a half
E_GATE = (ss.GATE_X, ss.GATE_X + 0.10)
HOUSING = 0.2                       # how far a gate's pockets stand out on the landing's side


def pane(mesh, x0, y0, z0, x1, y1, z1):
    """Glass, one thin box's two faces drawn as one: it is blended, and seen from either side."""
    if abs(x1 - x0) < 1e-9:
        mesh.face("glass", [(x0, y0, z0), (x0, y1, z0), (x0, y1, z1), (x0, y0, z1)], (1.0 if x0 > 0 else -1.0, 0, 0))
    else:
        mesh.face("glass", [(x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1)], (0, 1.0 if y0 > 0 else -1.0, 0))


def button(mesh, x, y, z, facing):
    """A call button on a dark plate, on a face whose normal is +-y (`facing`)."""
    t = 0.03 * facing
    a, b = sorted((y, y + t))
    mesh.box("dark", (x - 0.12, a, z - 0.22), (x + 0.12, b, z + 0.22))
    a, b = sorted((y + t, y + 1.6 * t))
    mesh.box("lamp", (x - 0.05, a, z - 0.05), (x + 0.05, b, z + 0.05))
    return [round(x, 4), round(y + 1.6 * t, 4), round(z, 4)]


# --------------------------------------------------------------------------- #
# The tram: a cab and a flatbed
# --------------------------------------------------------------------------- #
def leaves(mesh, y, sg, lod):
    """The two halves of a sliding door in the plane y, `sg` the side it is on."""
    for way in (-1.0, 1.0):
        x0, x1 = sorted((way * 0.005, way * (DOOR_HALF + 0.03)))
        mesh.slide = (way * DOOR_HALF, sg)
        for a, b, c, d in ((x0, FLOOR + 0.01, x1, FLOOR + 0.35), (x0, DOOR_TOP - 0.12, x1, DOOR_TOP),
                           (x0, FLOOR + 0.35, x0 + 0.07, DOOR_TOP - 0.12), (x1 - 0.07, FLOOR + 0.35, x1, DOOR_TOP - 0.12)):
            mesh.box("body", (a, y - 0.02, b), (c, y + 0.02, d))
        pane(mesh, x0 + 0.07, y, FLOOR + 0.35, x1 - 0.07, y, DOOR_TOP - 0.12)
        if lod == 0:
            mesh.box("accent", (x0 + 0.07, y - 0.024, FLOOR + 0.18), (x1 - 0.07, y + 0.024, FLOOR + 0.24))
    mesh.slide = (0.0, 0.0)


def cab(lod):
    """Glazed all round, a door in the middle of either side, benches along both ends, looking in."""
    m, L, W = Mesh(), ss.CAB_HALF, ss.TRAM_W
    buttons = []
    if lod > 1:
        m.box("skirt", (-L, -W, -0.10), (L, W, FLOOR))
        m.box("window", (-L + 0.05, -W + 0.05, FLOOR), (L - 0.05, W - 0.05, CEILING), "-z +z")
        m.box("body", (-L, -W, CEILING), (L, W, ROOF))
        if lod == 2:
            for x in (-L + 0.07, L - 0.07):
                for y in (-W + 0.07, W - 0.07):
                    m.box("body", (x - 0.07, y - 0.07, FLOOR), (x + 0.07, y + 0.07, CEILING), "-z +z")
        return m, buttons
    m.box("skirt", (-L, -W, -0.10), (L, W, 0.12), "+z")
    m.box("body", (-L, -W, 0.12), (L, W, FLOOR), "-z +z")
    m.box("accent", (-L - 0.02, -W - 0.02, 0.15), (L + 0.02, W + 0.02, 0.21))
    m.face("floor", [(-L, -W, FLOOR), (L, -W, FLOOR), (L, W, FLOOR), (-L, W, FLOOR)], (0, 0, 1))
    m.box("body", (-L, -W, CEILING + 0.02), (L, W, ROOF), "-z")
    m.box("accent", (-L - 0.02, -W - 0.02, CEILING + 0.08), (L + 0.02, W + 0.02, CEILING + 0.13))
    m.face("liner", [(-L, -W, CEILING), (L, -W, CEILING), (L, W, CEILING), (-L, W, CEILING)], (0, 0, -1))
    for y in (-2.2, 0.0, 2.2):
        m.face("lamp", [(-L + 0.5, y - 0.1, CEILING - 0.01), (L - 0.5, y - 0.1, CEILING - 0.01),
                        (L - 0.5, y + 0.1, CEILING - 0.01), (-L + 0.5, y + 0.1, CEILING - 0.01)], (0, 0, -1))
    # Posts at the corners and beside the doors, glass between.
    xs = [DOOR_HALF + 0.05]
    n = max(1, int(round((L - xs[0]) / 1.7)))
    xs = [xs[0] + (L - POST / 2 - xs[0]) * k / n for k in range(n + 1)]
    for sg in (-1.0, 1.0):
        y0, y1 = sorted((sg * (W - POST), sg * W))
        for way in (-1.0, 1.0):
            for k, x in enumerate(xs):
                h = POST / 2 if k == len(xs) - 1 else 0.05
                m.box("body", (way * x - h, y0, FLOOR), (way * x + h, y1, CEILING), "-z +z")
            for a, b in zip(xs, xs[1:]):
                x0, x1 = sorted((way * (a + 0.05), way * (b - 0.05)))
                pane(m, x0, sg * (W - 0.05), FLOOR + 0.12, x1, sg * (W - 0.05), CEILING - 0.1)
                m.box("metal", (x0, sg * (W - 0.16) - 0.02, FLOOR + 1.02), (x1, sg * (W - 0.16) + 0.02, FLOOR + 1.06))
                m.box("body", (x0, y0, FLOOR), (x1, y1, FLOOR + 0.12), "-z")
                m.box("body", (x0, y0, CEILING - 0.1), (x1, y1, CEILING), "+z")
        m.box("body", (-DOOR_HALF - 0.05, y0, DOOR_TOP), (DOOR_HALF + 0.05, y1, CEILING), "+z")
        ya, yb = sorted((sg * (W - 0.1), sg * W))
        m.box("yellow", (-DOOR_HALF, ya, FLOOR - 0.01), (DOOR_HALF, yb, FLOOR + 0.006))
        leaves(m, sg * (W - 0.06), sg, lod)
        # Beside the door, inside: the button that sends it to the other end.
        buttons.append(button(m, DOOR_HALF + 0.2, sg * (W - POST), BUTTON_Z, -sg))
    for e in (-1.0, 1.0):
        x0, x1 = sorted((e * (L - POST), e * L))
        m.box("body", (x0, -W + POST, FLOOR), (x1, W - POST, FLOOR + 0.12), "-z")
        m.box("body", (x0, -W + POST, CEILING - 0.1), (x1, W - POST, CEILING), "+z")
        for y in (-W / 2, 0.0, W / 2):
            m.box("body", (x0, y - 0.05, FLOOR), (x1, y + 0.05, CEILING), "-z +z")
        for a, b in ((-W + POST, -W / 2 - 0.05), (-W / 2 + 0.05, -0.05), (0.05, W / 2 - 0.05), (W / 2 + 0.05, W - POST)):
            pane(m, e * (L - 0.05), a, FLOOR + 0.12, e * (L - 0.05), b, CEILING - 0.1)
        # A bench, looking in.
        a, b = sorted((e * (L - 0.18), e * (L - 0.66)))
        m.box("seat", (a, -W + 0.35, FLOOR + 0.40), (b, W - 0.35, FLOOR + 0.48))
        a, b = sorted((e * (L - 0.18), e * (L - 0.25)))
        m.box("seat", (a, -W + 0.35, FLOOR + 0.48), (b, W - 0.35, FLOOR + 0.95))
        if lod == 0:
            for y in (-W + 0.6, -W / 2, 0.0, W / 2, W - 0.6):
                a, b = sorted((e * (L - 0.25), e * (L - 0.60)))
                m.box("metal", (a, y - 0.03, FLOOR), (b, y + 0.03, FLOOR + 0.40), "-z +z")
    if lod == 0:
        for x in (-1.6, 1.6):
            for y in (-1.6, 1.6):
                m.pole("metal", (x, y, FLOOR), (x, y, CEILING), 0.02, 8)
    # The coupling to the flatbed.
    m.box("skirt", (L, -0.25, 0.0), (L + ss.COUPLING / 2, 0.25, 0.2))
    return m, buttons


def cab_boxes():
    L, W = ss.CAB_HALF, ss.TRAM_W
    out = [(-L, -W, -0.10, L, W, FLOOR), (-L, -W, CEILING, L, W, ROOF)]
    for e in (-1.0, 1.0):
        x0, x1 = sorted((e * (L - 0.1), e * L))
        out.append((x0, -W, FLOOR, x1, W, CEILING))
        x0, x1 = sorted((e * (L - 0.1), e * (L - 0.66)))
        out.append((x0, -W + 0.35, FLOOR, x1, W - 0.35, FLOOR + 0.48))
        for sg in (-1.0, 1.0):
            y0, y1 = sorted((sg * (W - 0.14), sg * W))
            a, b = sorted((e * DOOR_HALF, e * L))
            out.append((a, y0, FLOOR, b, y1, CEILING))
    for sg in (-1.0, 1.0):
        y0, y1 = sorted((sg * (W - 0.14), sg * W))
        out.append((-DOOR_HALF, y0, DOOR_TOP, DOOR_HALF, y1, CEILING))
    out += [(x - 0.02, y - 0.02, FLOOR, x + 0.02, y + 0.02, CEILING) for x in (-1.6, 1.6) for y in (-1.6, 1.6)]
    return [tuple(round(c, 4) for c in b) for b in out]


SADDLES = (-4.5, 0.0, 4.5)          # along the flatbed
SADDLE_HALF = 2.7                   # across


def saddle_top(y):
    """A saddle's top at y across: the bottom of a capsule lying in the cradle."""
    c = FLOOR + ss.CRADLE + ss.CAPSULE_R
    return c - math.sqrt(ss.CAPSULE_R ** 2 - y * y)


def flatbed(lod):
    """A deck with sills, tie-down rails and a cradle of three saddles shaped to a capsule."""
    m, L, W = Mesh(), ss.FLAT_HALF, ss.TRAM_W
    m.box("skirt", (-L, -W + 0.3, -0.10), (L, W - 0.3, 0.10), "+z")
    m.box("floor", (-L, -W + 0.1, 0.10), (L, W - 0.1, FLOOR), "-z")
    for sg in (-1.0, 1.0):
        y0, y1 = sorted((sg * (W - 0.1), sg * W))
        m.box("body", (-L, y0, -0.10), (L, y1, FLOOR + 0.15))
        if lod < 2:
            ya, yb = sorted((sg * W, sg * (W + 0.015)))
            m.box("accent", (-L, ya, 0.0), (L, yb, 0.08))
    for e in (-1.0, 1.0):
        x0, x1 = sorted((e * (L - 0.1), e * L))
        m.box("yellow", (x0, -W + 0.1, FLOOR - 0.02), (x1, W - 0.1, FLOOR + 0.06))
    n = 9 if lod == 0 else 5 if lod == 1 else 2
    for x in SADDLES:
        prof = [(y, saddle_top(y)) for y in (SADDLE_HALF * (2 * k / (n - 1) - 1) for k in range(n))]
        prof += [(y, FLOOR - 0.01) for y, _ in reversed(prof)]
        m.extrude("skirt", prof, lambda a, w, z, x=x: (x + w, a, z), -0.25, 0.25)
        if lod < 2:      # rubber on top, where a capsule bears
            pad = [(y, z + 0.04) for y, z in prof[:n]] + [(y, z) for y, z in reversed(prof[:n])]
            m.extrude("rubber", pad, lambda a, w, z, x=x: (x + w, a, z), -0.26, 0.26)
    if lod < 2:
        for y in (-3.2, 3.2):
            m.box("metal", (-L + 0.2, y - 0.06, FLOOR), (L - 0.2, y + 0.06, FLOOR + 0.05), "-z")
        for x in (-L + 0.3, L - 0.3):
            for y in (-W + 0.3, W - 0.3):
                m.box("yellow", (x - 0.08, y - 0.08, FLOOR), (x + 0.08, y + 0.08, FLOOR + 0.9), "-z")
    m.box("skirt", (-L - ss.COUPLING / 2, -0.25, 0.0), (-L, 0.25, 0.2))
    return m, []


def flatbed_boxes():
    L, W = ss.FLAT_HALF, ss.TRAM_W
    out = [(-L, -W, -0.10, L, W, FLOOR)]
    for sg in (-1.0, 1.0):
        y0, y1 = sorted((sg * (W - 0.1), sg * W))
        out.append((-L, y0, FLOOR, L, y1, FLOOR + 0.15))
    for x in SADDLES:       # as high as they are a hand's breadth in from their ends
        out.append((x - 0.25, -SADDLE_HALF, FLOOR, x + 0.25, SADDLE_HALF, saddle_top(SADDLE_HALF - 0.4)))
    return [tuple(round(c, 4) for c in b) for b in out]


def tram_gate(lod):
    m = Mesh()
    y0, y1 = GATE
    H, T, W = ss.GATE_HALF, ss.GATE_TOP + FLOOR, ss.TRAM_W
    buttons = []
    for sg in (-1.0, 1.0):
        x0, x1 = sorted((sg * DOOR_HALF, sg * H))
        if lod > 1:
            m.box("body", (x0, y0, FLOOR - 0.05), (x1, y1, T), "-z")
            continue
        m.box("body", (x0, y0, FLOOR - 0.05), (x1, y1, FLOOR + 1.0), "-z")
        for a, b in ((x0, x0 + 0.1), (x1 - 0.1, x1)):
            m.box("body", (a, y0, FLOOR + 1.0), (b, y1, T - 0.35), "-z +z")
        pane(m, x0 + 0.1, (y0 + y1) / 2, FLOOR + 1.0, x1 - 0.1, (y0 + y1) / 2, T - 0.35)
    if lod > 1:
        m.box("window", (-DOOR_HALF, y0 + 0.03, FLOOR - 0.05), (DOOR_HALF, y1 - 0.03, DOOR_TOP), "-z")
        m.box("body", (-DOOR_HALF, y0, DOOR_TOP), (DOOR_HALF, y1, T))
        return m, [[round((DOOR_HALF + H) / 2, 4), round(y1 + 0.05, 4), BUTTON_Z]]
    m.box("body", (-DOOR_HALF, y0, DOOR_TOP), (DOOR_HALF, y1, T - 0.35), "+z")
    m.box("body", (-H, y0, T - 0.35), (H, y1, T))
    m.box("accent", (-H, y1 - 0.01, T - 0.24), (H, y1 + 0.02, T - 0.16))
    m.box("lamp", (-0.5, y1 - 0.01, DOOR_TOP + 0.05), (0.5, y1 + 0.025, DOOR_TOP + 0.15))
    # The sill, over the gap to the car.
    m.box("metal", (-DOOR_HALF, W + 0.01, FLOOR - 0.06), (DOOR_HALF, y1 + 0.02, FLOOR + 0.004))
    m.box("yellow", (-DOOR_HALF, y1 + 0.02, FLOOR - 0.06), (DOOR_HALF, y1 + 0.32, FLOOR + 0.008), "-z")
    leaves(m, (y0 + y1) / 2, 1.0, lod)
    buttons.append(button(m, (DOOR_HALF + H) / 2, y1, BUTTON_Z, 1.0))
    return m, buttons


def tram_gate_boxes():
    y0, y1 = GATE
    H, T, W = ss.GATE_HALF, ss.GATE_TOP + FLOOR, ss.TRAM_W
    out = [(-H, y0, FLOOR - 0.06, -DOOR_HALF, y1, T), (DOOR_HALF, y0, FLOOR - 0.06, H, y1, T),
           (-DOOR_HALF, y0, DOOR_TOP, DOOR_HALF, y1, T), (-DOOR_HALF, W + 0.01, FLOOR - 0.06, DOOR_HALF, y1 + 0.02, FLOOR)]
    return [tuple(round(c, 4) for c in b) for b in out]


# --------------------------------------------------------------------------- #
# The elevator
# --------------------------------------------------------------------------- #
def big_leaves(mesh, plane, sg, lod):
    """An 8 m door in the plane y = sg * plane: two leaves a half, the inner (nearer the middle) a
    little farther in, which telescope into pockets at the corners."""
    for way in (-1.0, 1.0):
        for k, (a, b, depth) in enumerate(((0.005, LEAF, 0.06), (LEAF, 2 * LEAF + 0.03, 0.0))):
            x0, x1 = sorted((way * a, way * b))
            y = sg * (plane - depth)
            mesh.slide = (way * (2 * LEAF if k == 0 else LEAF), sg)
            lo, hi = sorted((y - 0.02, y + 0.02))
            mesh.box("metal", (x0, lo, FLOOR + 0.01), (x1, hi, E_DOOR_TOP))
            if lod == 0:
                lo, hi = sorted((y - 0.025, y + 0.025))
                mesh.box("yellow", (x0, lo, FLOOR + 0.9), (x1, hi, FLOOR + 1.05))
                xa, xb = sorted((way * (a + 0.4), way * (b - 0.4)))
                pane(mesh, xa, y + 0.026 * sg, FLOOR + 1.6, xb, y + 0.026 * sg, FLOOR + 2.6)
    mesh.slide = (0.0, 0.0)


def elevator(lod):
    """A steel frame 13 m square and 8.5 m high inside, glazed on the sides without doors, a door in
    each of the others; lamps under the roof and a panel to send it to the other end."""
    m, L, W = Mesh(), EW, EW
    buttons = []
    if lod > 1:
        m.box("skirt", (-L, -W, -0.10), (L, W, FLOOR))
        m.box("window", (-L + 0.05, -W + 0.05, FLOOR), (L - 0.05, W - 0.05, E_ROOF), "-z +z")
        m.box("body", (-L, -W, E_ROOF), (L, W, E_ROOF + 0.1))
        if lod == 2:
            for x in (-L + 0.1, L - 0.1):
                for y in (-W + 0.1, W - 0.1):
                    m.box("skirt", (x - 0.1, y - 0.1, FLOOR), (x + 0.1, y + 0.1, E_ROOF), "-z +z")
        return m, buttons
    m.box("skirt", (-L, -W, -0.10), (L, W, 0.12), "+z")
    m.box("skirt", (-L, -W, 0.12), (L, W, FLOOR), "-z +z")
    m.face("floor", [(-L, -W, FLOOR), (L, -W, FLOOR), (L, W, FLOOR), (-L, W, FLOOR)], (0, 0, 1))
    m.box("body", (-L, -W, E_ROOF + 0.02), (L, W, E_ROOF + 0.1), "-z")
    m.face("liner", [(-L, -W, E_ROOF), (L, -W, E_ROOF), (L, W, E_ROOF), (-L, W, E_ROOF)], (0, 0, -1))
    for y in (-4.0, -1.3, 1.3, 4.0):
        m.face("lamp", [(-L + 0.8, y - 0.12, E_ROOF - 0.01), (L - 0.8, y - 0.12, E_ROOF - 0.01),
                        (L - 0.8, y + 0.12, E_ROOF - 0.01), (-L + 0.8, y + 0.12, E_ROOF - 0.01)], (0, 0, -1))
    # The crosshead the ropes hang it from.
    m.box("skirt", (-L, -0.4, E_ROOF + 0.1), (L, 0.4, E_ROOF + 0.5))
    for x0, x1 in ((-L, -L + 0.3), (L - 0.3, L)):
        m.box("skirt", (x0, -W, FLOOR), (x1, -W + 0.3, E_ROOF), "-z +z")
        m.box("skirt", (x0, W - 0.3, FLOOR), (x1, W, E_ROOF), "-z +z")
    # The two sides without doors (x = +-L): posts, a kick plate, glass, a rail.
    n = 8
    for e in (-1.0, 1.0):
        x0, x1 = sorted((e * (L - 0.12), e * L))
        ys = [-W + 0.3 + (2 * W - 0.6) * k / n for k in range(n + 1)]
        for y in ys[1:-1]:
            m.box("skirt", (x0, y - 0.07, FLOOR), (x1, y + 0.07, E_ROOF), "-z +z")
        m.box("body", (x0, -W + 0.3, FLOOR), (x1, W - 0.3, FLOOR + 1.0))
        m.box("body", (x0, -W + 0.3, E_ROOF - 0.3), (x1, W - 0.3, E_ROOF))
        for a, b in zip(ys, ys[1:]):
            pane(m, e * (L - 0.06), a + 0.07, FLOOR + 1.0, e * (L - 0.06), b - 0.07, E_ROOF - 0.3)
        xa, xb = sorted((e * (L - 0.25), e * (L - 0.21)))
        m.box("metal", (xa, -W + 0.4, FLOOR + 1.02), (xb, W - 0.4, FLOOR + 1.08))
    # The door sides (y = +-W): pockets at the corners, a lintel, the leaves.
    for sg in (-1.0, 1.0):
        y0, y1 = sorted((sg * (W - 0.02), sg * W))
        yi0, yi1 = sorted((sg * (W - 0.24), sg * (W - 0.20)))
        for way in (-1.0, 1.0):
            x0, x1 = sorted((way * ss.CAR_DOOR, way * (L - 0.15)))
            m.box("body", (x0, y0, FLOOR), (x1, y1, E_ROOF), "-z")
            m.box("body", (x0, yi0, FLOOR), (x1, yi1, E_ROOF), "-z")
            xa, xb = sorted((way * (ss.CAR_DOOR - 0.05), way * ss.CAR_DOOR))
            ya, yb = sorted((sg * (W - 0.24), sg * W))
            m.box("yellow", (xa, ya, FLOOR), (xb, yb, E_DOOR_TOP), "-z +z")
        ya, yb = sorted((sg * (W - 0.24), sg * W))
        m.box("body", (-ss.CAR_DOOR, ya, E_DOOR_TOP), (ss.CAR_DOOR, yb, E_ROOF), "-z")
        ya, yb = sorted((sg * (W - 0.3), sg * W))
        m.box("yellow", (-ss.CAR_DOOR, ya, FLOOR - 0.01), (ss.CAR_DOOR, yb, FLOOR + 0.006))
        big_leaves(m, W - 0.08, sg, lod)
    # The panel, on a post in the middle of the +x side, facing in.
    m.box("dark", (L - 0.4, -0.3, FLOOR), (L - 0.12, 0.3, FLOOR + 1.6), "-z")
    m.box("dark", (L - 0.44, -0.12, BUTTON_Z - 0.22), (L - 0.4, 0.12, BUTTON_Z + 0.22))
    m.box("lamp", (L - 0.47, -0.05, BUTTON_Z - 0.05), (L - 0.44, 0.05, BUTTON_Z + 0.05))
    buttons.append([round(L - 0.47, 4), 0.0, BUTTON_Z])
    return m, buttons


def elevator_boxes():
    L, W = EW, EW
    out = [(-L, -W, -0.10, L, W, FLOOR), (-L, -W, E_ROOF, L, W, E_ROOF + 0.1),
           (L - 0.4, -0.3, FLOOR, L - 0.12, 0.3, FLOOR + 1.6)]
    for e in (-1.0, 1.0):
        x0, x1 = sorted((e * (L - 0.12), e * L))
        out.append((x0, -W, FLOOR, x1, W, E_ROOF))
    for sg in (-1.0, 1.0):
        y0, y1 = sorted((sg * (W - 0.24), sg * W))
        for way in (-1.0, 1.0):
            a, b = sorted((way * ss.CAR_DOOR, way * L))
            out.append((a, y0, FLOOR, b, y1, E_ROOF))
        out.append((-ss.CAR_DOOR, y0, E_DOOR_TOP, ss.CAR_DOOR, y1, E_ROOF))
    return [tuple(round(c, 4) for c in b) for b in out]


def elevator_gate(lod):
    """In front of the car's door at a landing: a frame as wide as the shaft, the leaves as the
    car's, and housings over the pockets on the landing's side, the call button on one."""
    m = Mesh()
    y0, y1 = E_GATE
    H, T = ss.E_GATE_HALF, FLOOR + ss.E_GATE_TOP
    buttons = []
    for way in (-1.0, 1.0):
        x0, x1 = sorted((way * ss.CAR_DOOR, way * H))
        m.box("body", (x0, y0, FLOOR - 0.05), (x1, y1 + HOUSING, T), "-z")
        if lod < 2:
            xa, xb = sorted((way * ss.CAR_DOOR, way * (ss.CAR_DOOR + 0.12)))
            m.box("yellow", (xa, y1 + HOUSING, FLOOR - 0.05), (xb, y1 + HOUSING + 0.02, E_DOOR_TOP))
    m.box("body", (-ss.CAR_DOOR, y0, E_DOOR_TOP), (ss.CAR_DOOR, y1 + HOUSING, T))
    if lod > 1:
        m.box("metal", (-ss.CAR_DOOR, y0 + 0.02, FLOOR - 0.05), (ss.CAR_DOOR, y1 - 0.02, E_DOOR_TOP), "-z")
        return m, [[round((ss.CAR_DOOR + H) / 2, 4), round(y1 + HOUSING + 0.05, 4), BUTTON_Z]]
    m.box("accent", (-H, y1 + HOUSING, T - 0.3), (H, y1 + HOUSING + 0.02, T - 0.2))
    m.box("lamp", (-1.0, y1 + HOUSING, E_DOOR_TOP + 0.08), (1.0, y1 + HOUSING + 0.025, E_DOOR_TOP + 0.2))
    m.box("metal", (-ss.CAR_DOOR, EW + 0.01, FLOOR - 0.06), (ss.CAR_DOOR, y1 + 0.02, FLOOR + 0.004))
    m.box("yellow", (-ss.CAR_DOOR, y1 + 0.02, FLOOR - 0.06), (ss.CAR_DOOR, y1 + 0.4, FLOOR + 0.008), "-z")
    big_leaves(m, y1 - 0.02, 1.0, lod)
    buttons.append(button(m, (ss.CAR_DOOR + H) / 2, y1 + HOUSING, BUTTON_Z, 1.0))
    return m, buttons


def elevator_gate_boxes():
    y0, y1 = E_GATE
    H, T = ss.E_GATE_HALF, FLOOR + ss.E_GATE_TOP
    out = [(-H, y0, FLOOR - 0.06, -ss.CAR_DOOR, y1 + HOUSING, T), (ss.CAR_DOOR, y0, FLOOR - 0.06, H, y1 + HOUSING, T),
           (-ss.CAR_DOOR, y0, E_DOOR_TOP, ss.CAR_DOOR, y1 + HOUSING, T),
           (-ss.CAR_DOOR, EW + 0.01, FLOOR - 0.06, ss.CAR_DOOR, y1 + 0.02, FLOOR)]
    return [tuple(round(c, 4) for c in b) for b in out]


# --------------------------------------------------------------------------- #
def entry(root, kind, name, length, make, boxes, doors):
    lods, buttons = [], []
    for lod in range(len(LOD_BANDS) + 1):
        mesh, at = make(lod)
        buttons = buttons or at
        write_glb(os.path.join(root, kind, f"{name}_lod{lod}.glb"), mesh, f"{name}_lod{lod}")
        lods.append(dict(glb=f"{name}_lod{lod}.glb", triangles=mesh.tris))
    print(f"  {kind}/{name}: tris {[q['triangles'] for q in lods]}, {len(boxes)} boxes, {len(buttons)} buttons")
    return dict(name=name, length=round(length, 4), lods=lods, boxes=boxes, buttons=buttons,
                doors=[dict(x=0.0, side=sg, half=half, y=round(y, 4), z0=FLOOR, z1=round(z1, 4)) for sg, y, half, z1 in doors])


def write(root):
    W, E = ss.TRAM_W, EW
    kinds = {
        "elevator": dict(
            cars=[entry(root, "elevator", "elevator", 2 * E, elevator, elevator_boxes(),
                        [(1, E - 0.11, ss.CAR_DOOR, E_DOOR_TOP), (-1, E - 0.11, ss.CAR_DOOR, E_DOOR_TOP)]),
                  entry(root, "elevator", "gate", 2 * ss.E_GATE_HALF, elevator_gate, elevator_gate_boxes(),
                        [(1, E_GATE[1] - 0.05, ss.CAR_DOOR, E_DOOR_TOP)])],
            train=[dict(car="elevator", x=0.0, turned=False)], gate_at=0.0,
            length=2 * E, half_width=E, roof=E_ROOF + 0.1),
        "tram": dict(
            cars=[entry(root, "tram", "cab", 2 * ss.CAB_HALF, cab, cab_boxes(),
                        [(1, W - 0.06, DOOR_HALF, DOOR_TOP), (-1, W - 0.06, DOOR_HALF, DOOR_TOP)]),
                  entry(root, "tram", "flatbed", 2 * ss.FLAT_HALF, flatbed, flatbed_boxes(), []),
                  entry(root, "tram", "gate", 2 * ss.GATE_HALF, tram_gate, tram_gate_boxes(),
                        [(1, (GATE[0] + GATE[1]) / 2, DOOR_HALF, DOOR_TOP)])],
            train=[dict(car="cab", x=round(ss.CAB_AT, 4), turned=False), dict(car="flatbed", x=round(ss.FLAT_AT, 4), turned=False)],
            gate_at=round(ss.CAB_AT, 4),     # by the cab's doors
            length=ss.TRAM_L, half_width=W, roof=ROOF),
    }
    for kind, k in kinds.items():
        index = dict(version=1, tool="tools/lifts.py", lod_bands=LOD_BANDS, length=round(k["length"], 4), half_width=k["half_width"],
                     floor=FLOOR, roof=round(k["roof"], 4), underside=-0.10, track=0.0, accents=ACCENTS,
                     materials=[dict(name=n, color=c) for n, c in MATERIALS], cars=k["cars"], train=k["train"], gate="gate",
                     gate_at=k["gate_at"])
        with open(os.path.join(root, kind, "index.json"), "w") as f:
            json.dump(index, f, indent=1)


if __name__ == "__main__":
    assert trains.FLOOR == ss.TOP
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "models"))
    root = os.path.normpath(ap.parse_args().out)
    for kind in ("elevator", "tram"):
        os.makedirs(os.path.join(root, kind), exist_ok=True)
    write(root)
