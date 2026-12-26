"""
craft.py  --  the passenger craft between the north hub and the stations' pads: model, collision boxes,
the door, and what the timetable needs to know of them.

    python3 craft.py [--out ../assets/models/craft] [--jobs 6]     (needs the `forma` CLI; seconds)

A fuselage the size of a bus, 3.5 m across, with a blunt front and a tail cone, standing on four short
legs; four flat wings high on it, two forward and two aft, each with three ducted fans through it that
lift and push it. Its door is its front: a ramp hinged at the sill that folds down to the ground, so one
walks straight in from the gates' glass in the hangar, and straight out onto a station's concourse. Inside,
rows of seats two and two either side of an aisle, and standing room behind the door.

hub_shapes.CRAFT is the envelope it is built to (15 x 11 x 5 m: the stations' 19 m pads, the hangar's
24 m opening); the lugs on its back, where the harness takes it, are hub_shapes.CRAFT_LUGS over its feet,
at hub_shapes.CLAMP_AT.

Craft-local axes, metres: x to its right, y forward (its nose), z up from its feet; the origin is
between its feet, in its middle. They are laid out as map space's are (x round, y along, z up), so a
rider is simulated in them as anyone is on the map.

Output, under --out:

    index.json              what physics and the timetable read (src/world/craft_shape.h): size, the
                            cabin, the door and its hinge, collision boxes outside and in, materials,
                            LOD bands, part -> glbs
    NN_<part>/lod<k>.glb    the body and the door, four LODs each, as forma_bridges.py writes them,
                            with the trains' materials (fs_train draws them)
"""

import argparse
import json
import math
import os
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma_bridges as fbr  # noqa: E402
import forma_buildings as fb  # noqa: E402
import hub_shapes as hs  # noqa: E402
import station_shapes as ss  # noqa: E402
from forma_bridges import box, upright  # noqa: E402
from forma_buildings import f, plist  # noqa: E402

# --------------------------------------------------------------------------- #
# Dimensions
# --------------------------------------------------------------------------- #
LENGTH, SPAN, HEIGHT = hs.CRAFT
LUGS = hs.CRAFT_LUGS
R = 1.75                            # the fuselage's radius
AXIS = 2.45                         # its axis over the feet: the belly 0.7 m up
SHELL = 0.10
FACE = LENGTH / 2                   # the flat front, where the door is
TAIL = -LENGTH / 2
OUTSIDE = [(0.0, TAIL), (0.45, TAIL), (0.85, -7.0), (1.35, -6.0), (1.65, -5.0), (R, -4.4), (R, 6.6),
           (1.72, 7.3), (1.66, 7.42), (1.5, FACE), (0.0, FACE)]      # (radius, y), tail to nose
CABIN_Y = (-4.3, FACE - SHELL)      # the inside
INSIDE = [(0.0, CABIN_Y[0]), (R - SHELL, CABIN_Y[0]), (R - SHELL, 6.6), (1.62, 7.25), (1.45, CABIN_Y[1]),
          (0.0, CABIN_Y[1])]
FLOOR, CEILING = 1.20, 3.30
AISLE = 0.38                        # half the aisle: the capsule is 0.6 m across
SEAT = (AISLE, 1.30)                # a row's two seats, from the aisle to the wall
ROW = 0.85
ROWS = [round(-3.6 + ROW * k, 3) for k in range(11)]     # each row's middle, facing forward
VESTIBULE = ROWS[-1] + 0.3          # standing room from here to the door
DOOR_HALF, DOOR_TOP, DOOR_T = 0.55, 3.10, 0.08
# The door is a ramp hinged at its outer face's foot: open, its inner face is the slope, and meets the
# floor at the sill. Its far end rests on the ground (a deck or a trap door), 4 cm up.
HINGE = (FACE, FLOOR - DOOR_T * math.sin(math.radians(60.0)))
DOOR_LEN = DOOR_TOP - HINGE[1]
DOOR_OPEN = -math.degrees(math.acos((0.04 - HINGE[1]) / DOOR_LEN))   # about +x; closed is 0
DOOR_TIME = 3.0                     # s to open or close
WING_Z = (3.70, 3.98)
WING_ROOT = 0.6
WINGS = [(3.5, 2.4, 1.6), (-3.6, 2.4, 1.6)]     # (y of the root's middle, root chord, tip chord): fore, aft
SWEEP = 0.3                         # the tip's middle, behind the root's
DUCT_R, DUCT_RIM = 0.50, 0.07
DUCT_Z = (3.55, 4.13)
DUCTS_X = (2.15, 3.30, 4.45)
LEGS = [(sx * 1.25, y) for sx in (-1.0, 1.0) for y in (-3.9, 4.8)]
LUG = hs.CLAMP_AT
BEACON_Y = 1.0                      # the beacons, between the wings and clear of the lugs
MIDDLE = LUGS / 2                   # the middle of its height: what flies along the hub's axis

LOD_BANDS = [70.0, 300.0, 1300.0]
SEGS = (40, 24, 16, 10)

# The trains' materials, in their order (src/world/train_shape.h), so fs_train draws the craft too.
MATERIALS = [
    ("body", (0.92, 0.93, 0.94), 0.35), ("accent", (1.0, 1.0, 1.0), 0.4), ("dark", (0.05, 0.055, 0.06), 0.5),
    ("skirt", (0.30, 0.32, 0.35), 0.5), ("rubber", (0.05, 0.05, 0.055), 0.9),
    ("liner", (0.86, 0.85, 0.82), 0.7), ("floor", (0.30, 0.32, 0.35), 0.8), ("seat", (0.16, 0.22, 0.38), 0.9),
    ("metal", (0.70, 0.72, 0.75), 0.3), ("yellow", (0.90, 0.68, 0.10), 0.5),
    ("lamp", (1.0, 0.96, 0.88), 0.3), ("headlamp", (1.0, 1.0, 1.0), 0.3), ("window", (0.05, 0.06, 0.07), 0.2),
    ("glass", (0.05, 0.07, 0.08), 0.05),
]
# A craft's stripe: the colour of the strip whose pad it flies to.
ACCENTS = [(0.05, 0.38, 0.62), (0.80, 0.27, 0.08), (0.88, 0.66, 0.12),    # the north pads' craft
           (0.30, 0.16, 0.60)]                                              # those to the gallery


def chord(x):
    """The wing's leading and trailing edge at x out from the middle, about the root's middle."""
    t = (abs(x) - WING_ROOT) / (SPAN / 2 - WING_ROOT)
    c = WINGS[0][1] + (WINGS[0][2] - WINGS[0][1]) * t
    m = -SWEEP * t
    return m + c / 2, m - c / 2


def ducts():
    """Every duct's middle (x, y)."""
    out = []
    for yc, _, _ in WINGS:
        for x in DUCTS_X:
            le, te = chord(x)
            out += [(sx * x, yc + (le + te) / 2) for sx in (-1.0, 1.0)]
    return out


def revolve(profile, segs):
    """A solid of revolution about the craft's axis: profile [(radius, y)]."""
    pts = [(r, y) for r, y in profile]
    return f"revolve({plist(pts)}, segs={segs}) | rot(-90,0,0) | move(0,0,{f(AXIS)})"


def cyl(r, z0, z1, segs):
    return f"cyl({f(r)}, {f(z1 - z0)}, segs={segs}, z0={f(z0)})"


def side_band(a0, a1, r0, r1, y0, y1, n=4):
    """A band round the fuselage from a0 to a1 degrees counter-clockwise from its right in the (x, z)
    plane (0 at its right, 180 at its left), run along y."""
    a = [math.radians(a0 + (a1 - a0) * k / n) for k in range(n + 1)]
    pts = [(r1 * math.cos(t), AXIS + r1 * math.sin(t)) for t in a] + \
          [(r0 * math.cos(t), AXIS + r0 * math.sin(t)) for t in reversed(a)]
    return upright(pts, y0, y1)


class Craft(fbr.Module):
    def body(self):
        lod, n = self.lod, SEGS[self.lod]
        shell = self.solid("shell", revolve(OUTSIDE, n), mat="body")
        if lod < 2:
            shell.cut(revolve(INSIDE, n))
            # Windows along both sides, one to a row, and two in the front beside the door.
            for y in ROWS[1:]:
                shell.cut(box(-2.0, 2.0, y - 0.28, y + 0.28, 2.12, 2.82))
            shell.cut(box(-DOOR_HALF, DOOR_HALF, FACE - 0.4, FACE + 0.1, FLOOR, DOOR_TOP))
            for sx in (-1.0, 1.0):
                x0, x1 = sorted((sx * 0.72, sx * 1.22))
                shell.cut(box(x0, x1, FACE - 0.4, FACE + 0.1, 2.05, 2.95))
            # Their panes, a little inside the skin.
            panes = [(sx * 1.65, y, 0.0) for y in ROWS[1:] for sx in (-1.0, 1.0)]
            self.solid("pane", box(-0.01, 0.01, -0.29, 0.29, 2.11, 2.83), panes, mat="glass")
            self.solid("front_pane", box(-0.26, 0.26, FACE - 0.07, FACE - 0.05, 2.04, 2.96),
                       [(sx * 0.97, 0.0, 0.0) for sx in (-1.0, 1.0)], mat="glass")
            self.solid("door_frame_l", box(-DOOR_HALF - 0.06, -DOOR_HALF, FACE - 0.12, FACE + 0.01, FLOOR - 0.05,
                                           DOOR_TOP + 0.06), mat="yellow")
            self.solid("door_frame_r", box(DOOR_HALF, DOOR_HALF + 0.06, FACE - 0.12, FACE + 0.01, FLOOR - 0.05,
                                           DOOR_TOP + 0.06), mat="yellow")
            self.solid("door_frame_t", box(-DOOR_HALF - 0.06, DOOR_HALF + 0.06, FACE - 0.12, FACE + 0.01, DOOR_TOP,
                                           DOOR_TOP + 0.06), mat="yellow")
            self.interior()
        else:
            # From afar the windows are a dark band.
            for k, (a0, a1) in enumerate(((-8.0, 18.0), (162.0, 188.0))):
                self.solid(f"windows{k}", side_band(a0, a1, R - 0.02, R + 0.012, ROWS[1] - 0.3, ROWS[-1] + 0.3),
                           mat="window")
        # The stripe below the windows, both sides.
        for k, (a0, a1) in enumerate(((-30.0, -21.0), (201.0, 210.0))):
            self.solid(f"stripe{k}", side_band(a0, a1, R - 0.02, R + 0.008, -4.4, 6.6), mat="accent")
        self.wings()
        self.legs()
        lug = box(-0.12, 0.12, -0.25, 0.25, AXIS + R - 0.4, LUGS)
        self.solid("lug", lug, [(sx * LUG[0], sy * LUG[1], 0.0) for sx in (-1.0, 1.0) for sy in (-1.0, 1.0)],
                   mat="metal")
        if lod < 3:     # the lights' lenses (lights() below, vs_craft colours them)
            tips = [(sx * (SPAN / 2 - 0.08), yc + chord(SPAN / 2)[0] - 0.15, 0.0)
                    for yc, _, _ in WINGS for sx in (-1.0, 1.0)]
            self.solid("tip_lamp", box(-0.08, 0.08, -0.15, 0.15, WING_Z[0] - 0.02, WING_Z[1] + 0.02), tips, mat="headlamp")
            self.solid("tail_lamp", box(-0.14, 0.14, TAIL - 0.03, TAIL + 0.05, AXIS - 0.09, AXIS + 0.09), mat="headlamp")
            self.solid("beacon", cyl(0.11, -0.05, 0.13, SEGS[lod] // 2), [(0.0, BEACON_Y, AXIS + R)], mat="headlamp")
            self.solid("beacon_low", cyl(0.11, -0.13, 0.05, SEGS[lod] // 2), [(0.0, BEACON_Y, AXIS - R)], mat="headlamp")
            self.solid("head_lamp", box(-0.9, 0.9, FACE - 0.03, FACE + 0.01, 1.0, 1.08), mat="headlamp")

    def wings(self):
        lod = self.lod
        sd = (32, 20, 12, 8)[lod]
        for j, (yc, _, _) in enumerate(WINGS):
            for sx in (-1.0, 1.0):
                le0, te0 = chord(WING_ROOT)
                le1, te1 = chord(SPAN / 2)
                pts = [(WING_ROOT, yc + te0), (SPAN / 2, yc + te1), (SPAN / 2, yc + le1), (WING_ROOT, yc + le0)]
                if sx < 0:
                    pts = [(-x, y) for x, y in reversed(pts)]
                wing = self.solid(f"wing{j}{'r' if sx > 0 else 'l'}", f"extrude2d({plist(pts)}, {f(WING_Z[0])}, {f(WING_Z[1])})",
                                  mat="body")
                if lod < 3:
                    for x, y in ducts():
                        if x * sx > 0 and abs(y - yc) < 2.0:
                            wing.cut(cyl(DUCT_R + DUCT_RIM - 0.01, DUCT_Z[0] - 1.0, DUCT_Z[1] + 1.0, sd), at=[(x, y, 0.0)])
        at = [(x, y, 0.0) for x, y in ducts()]
        if lod == 3:
            self.solid("fan_top", cyl(DUCT_R, WING_Z[1], WING_Z[1] + 0.01, sd), at, mat="dark")
            return
        self.solid("duct", cyl(DUCT_R + DUCT_RIM, *DUCT_Z, sd), at, mat="skirt").cut(
            cyl(DUCT_R, DUCT_Z[0] - 1.0, DUCT_Z[1] + 1.0, sd))
        if lod == 2:
            self.solid("fan", cyl(DUCT_R - 0.02, 3.80, 3.86, sd), at, mat="dark")
            return
        self.solid("hub", cyl(0.13, 3.70, 4.02, 12), at, mat="metal")
        self.solid("stator", box(-DUCT_R + 0.01, DUCT_R - 0.01, -0.02, 0.02, 3.62, 3.70), at, mat="skirt")
        self.solid("stator2", box(-0.02, 0.02, -DUCT_R + 0.01, DUCT_R - 0.01, 3.62, 3.70), at, mat="skirt")
        if lod == 0:
            for k in range(6):
                blade = (f"box({f(DUCT_R - 0.16)}, 0.11, 0.018, at=({f((DUCT_R + 0.1) / 2)},0,0)) | rot(28,0,0)"
                         f" | rot(0,0,{f(60.0 * k)}) | move(0,0,3.86)")
                self.solid(f"blade{k}", blade, at, mat="rubber")
        else:
            self.solid("fan", cyl(DUCT_R - 0.02, 3.83, 3.86, 24), at, mat="dark")

    def legs(self):
        lod = self.lod
        sd = (12, 8, 6, 4)[lod]
        at = [(x, y, 0.0) for x, y in LEGS]
        self.solid("leg", cyl(0.10, 0.06, 1.35, sd), at, mat="skirt")
        self.solid("pad", cyl(0.30, 0.0, 0.08, max(8, sd)), at, mat="rubber")
        if lod < 2:
            self.solid("strut", box(-0.06, 0.06, -0.6, 0.6, 0.95, 1.05), at, mat="skirt")

    def interior(self):
        """Inside (LOD 0-1): the floor, the seats, the ceiling and its lamps, the back wall."""
        lod = self.lod
        y0, y1 = CABIN_Y
        # The floor: a slab across the inside of the skin, its edges a little into it.
        r, n = R - SHELL + 0.02, 8
        a0, a1 = math.asin((AXIS - FLOOR) / r), math.asin((AXIS - FLOOR + 0.2) / r)
        rim = [a0 + (a1 - a0) * k / n for k in range(n + 1)]
        slab = [(r * math.cos(a), AXIS - r * math.sin(a)) for a in rim] + \
               [(-r * math.cos(a), AXIS - r * math.sin(a)) for a in reversed(rim)]
        self.solid("floor", upright(slab, y0, y1), mat="floor")
        self.solid("ceiling", box(-1.38, 1.38, y0, y1, CEILING, CEILING + 0.06), mat="liner")
        self.solid("lamp", box(-0.25, 0.25, y0 + 0.3, y1 - 0.4, CEILING - 0.02, CEILING), mat="lamp")
        self.solid("back", revolve([(0.0, y0 - 0.1), (R - 0.05, y0 - 0.1), (R - 0.05, y0 + 0.02), (0.0, y0 + 0.02)],
                                   SEGS[lod]), mat="liner")
        for sx in (-1.0, 1.0):
            x0, x1 = sorted((sx * SEAT[0], sx * SEAT[1]))
            at = [(0.0, y, 0.0) for y in ROWS]
            k = "r" if sx > 0 else "l"
            self.solid(f"cushion{k}", box(x0, x1, -0.24, 0.24, FLOOR + 0.32, FLOOR + 0.45), at, mat="seat")
            self.solid(f"seatback{k}", box(x0, x1, -0.36, -0.24, FLOOR + 0.35, FLOOR + 1.18), at, mat="seat")
            a0, a1 = sorted((sx * SEAT[0], sx * (SEAT[0] + 0.45)))
            self.solid(f"pedestal{k}", box(a0, a1, -0.2, 0.15, FLOOR - 0.01, FLOOR + 0.33), at, mat="metal")
            if lod == 0:
                h0, h1 = sorted((sx * (SEAT[0] - 0.02), sx * (SEAT[0] + 0.04)))
                self.solid(f"grab{k}", box(h0, h1, -0.33, -0.29, FLOOR + 1.18, FLOOR + 1.26), at, mat="metal")
            # The luggage rack over the seats, and the wall's lining under the windows.
            r0, r1 = sorted((sx * 1.0, sx * 1.48))
            self.solid(f"rack{k}", box(r0, r1, ROWS[0] - 0.4, ROWS[-1] + 0.3, 2.95, 3.0), mat="metal")

    def door(self):
        """The ramp-door, shut: in the front face's doorway, its inside toward -y, which is the slope
        when it is down. Ribs across its inside for a footing; a window."""
        lod = self.lod
        hy, hz = HINGE
        panel = self.solid("panel", box(-DOOR_HALF + 0.01, DOOR_HALF - 0.01, hy - DOOR_T, hy, hz, hz + DOOR_LEN),
                           mat="body")
        if lod < 2:
            panel.cut(box(-0.3, 0.3, hy - 1.0, hy + 1.0, hz + 1.25, hz + 1.85))
            self.solid("door_pane", box(-0.31, 0.31, hy - 0.05, hy - 0.03, hz + 1.24, hz + 1.86), mat="glass")
            self.solid("kerb", box(-DOOR_HALF + 0.01, DOOR_HALF - 0.01, hy - DOOR_T - 0.012, hy - DOOR_T + 0.01,
                                   hz + 0.0, hz + 0.08), mat="yellow")
        if lod == 0:
            ribs = [(0.0, 0.0, hz + 0.2 + 0.18 * k) for k in range(6)]
            self.solid("rib", box(-DOOR_HALF + 0.06, DOOR_HALF - 0.06, hy - DOOR_T - 0.015, hy - DOOR_T + 0.01, -0.02, 0.02),
                       ribs, mat="rubber")


# --------------------------------------------------------------------------- #
# Collision
# --------------------------------------------------------------------------- #
def hull_boxes():
    """What someone outside walks into, (x0, y0, z0, x1, y1, z1), with the doorway left open down the
    aisle: they are aboard once their feet are in the cabin."""
    out = [(-R, -4.4, 0.70, R, FACE, FLOOR),
           (DOOR_HALF, -4.4, FLOOR, R, FACE, AXIS + R - 0.05),
           (-R, -4.4, FLOOR, -DOOR_HALF, FACE, AXIS + R - 0.05),
           (-DOOR_HALF, -4.4, DOOR_TOP, DOOR_HALF, FACE, AXIS + R - 0.05),
           (-1.5, TAIL, 1.0, 1.5, -4.4, 3.9)]
    for yc, _, _ in WINGS:
        le, te = chord(WING_ROOT)
        out.append((WING_ROOT, yc + te, DUCT_Z[0], SPAN / 2, yc + le, DUCT_Z[1]))
        out.append((-SPAN / 2, yc + te, DUCT_Z[0], -WING_ROOT, yc + le, DUCT_Z[1]))
    for x, y in LEGS:
        out.append((x - 0.3, y - 0.3, 0.0, x + 0.3, y + 0.3, 0.08))
        out.append((x - 0.1, y - 0.1, 0.08, x + 0.1, y + 0.1, 1.35))
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            x, y = sx * LUG[0], sy * LUG[1]
            out.append((x - 0.12, y - 0.25, AXIS + R - 0.2, x + 0.12, y + 0.25, LUGS))
    return out


def lights():
    """Where its lights are, as an airplane's: red and green at the fore wingtips, strobes at the aft ones, white
    in the tail, beacons on its back and belly, the landing light under the door. Each just clear of its lens,
    so the hull hides it from the other side."""
    z = (WING_Z[0] + WING_Z[1]) / 2
    fore, aft = [yc + chord(SPAN / 2)[0] - 0.15 for yc, _, _ in WINGS]
    x = SPAN / 2 + 0.06
    out = [("left", -x, fore, z), ("right", x, fore, z), ("strobe", -x, aft, z), ("strobe", x, aft, z),
           ("tail", 0.0, TAIL - 0.08, AXIS), ("beacon", 0.0, BEACON_Y, AXIS + R + 0.18),
           ("beacon", 0.0, BEACON_Y, AXIS - R - 0.18), ("landing", 0.0, FACE + 0.06, 1.04)]
    return [dict(kind=k, at=[round(v, 4) for v in p]) for k, *p in out]


def cabin_boxes():
    """What a rider walks into: floor, ceiling, walls following the skin roughly, the back, the front
    with its doorway, and the seats."""
    y0, y1 = CABIN_Y
    out = [(-1.6, y0, FLOOR - 0.3, 1.6, y1, FLOOR), (-1.6, y0, CEILING, 1.6, y1, CEILING + 0.3),
           (-1.8, y0 - 0.2, FLOOR, 1.8, y0, CEILING),
           (-1.8, y1, FLOOR, -DOOR_HALF, y1 + 0.2, CEILING), (DOOR_HALF, y1, FLOOR, 1.8, y1 + 0.2, CEILING),
           (-DOOR_HALF, y1, DOOR_TOP, DOOR_HALF, y1 + 0.2, CEILING)]
    for sx in (-1.0, 1.0):
        for x, z0, z1 in ((1.2, FLOOR, 1.6), (1.45, 1.6, 2.9), (1.35, 2.9, CEILING)):
            a, b = sorted((sx * x, sx * 1.9))
            out.append((a, y0, z0, b, y1, z1))
        s0, s1 = sorted((sx * SEAT[0], sx * SEAT[1]))
        for y in ROWS:
            out.append((s0, y - 0.24, FLOOR, s1, y + 0.24, FLOOR + 0.45))
            out.append((s0, y - 0.36, FLOOR, s1, y - 0.24, FLOOR + 1.18))
    return out


def door_box():
    """The door's box shut, in craft-local metres: the engine turns it about the hinge."""
    return (-DOOR_HALF, HINGE[0] - DOOR_T, HINGE[1], DOOR_HALF, HINGE[0], HINGE[1] + DOOR_LEN)


def check():
    """Within the envelope, through the hangar's opening, onto the pads, and the ramp walkable."""
    assert SPAN / 2 <= hs.CRAFT[1] / 2 + 1e-9 and LENGTH <= hs.CRAFT[0] and LUGS <= hs.CRAFT[2]
    reach = max(math.hypot(SPAN / 2, WING_Z[1] - MIDDLE), math.hypot(DUCTS_X[-1] + DUCT_R + DUCT_RIM, DUCT_Z[1] - MIDDLE),
                math.hypot(1.55, MIDDLE))
    assert reach < hs.OPENING_R - 5.0, reach
    assert math.hypot(LENGTH / 2, SPAN / 2) < ss.PAD_R + 0.5
    slope = math.degrees(math.asin((HINGE[1] - 0.04) / DOOR_LEN))
    assert slope < 40.0, slope
    # The cabin's doorway inside the flat front, with the shell round it.
    assert math.hypot(DOOR_HALF, AXIS - FLOOR) < 1.5
    return reach, slope


def write(out, forma, jobs):
    reach, slope = check()
    fb.MATERIALS = MATERIALS
    fb.MAT_INDEX = {name: i for i, (name, _, _) in enumerate(MATERIALS)}
    fbr.LODS = 4
    parts = []
    for ti, name in enumerate(("body", "door")):
        t0 = time.time()
        e = fbr.build(ti, name, out, forma, jobs, Craft, {}, "tools/craft.py")
        parts.append(e)
        print(f"  {name:5s} {' / '.join(str(l['triangles']) for l in e['lods'])} triangles, {time.time() - t0:.1f} s")
    y0, y1 = CABIN_Y
    index = dict(
        version=1, generator="tools/craft.py",
        note="The passenger craft, modelled in Forma; craft-local x right, y forward, z up from its feet.",
        axes="glTF Y-up; craft-local (x, y, z) = (x, -z, y) of glTF",
        lod_bands=LOD_BANDS, materials=[dict(name=n, color=list(c)) for n, c, _ in MATERIALS], accents=ACCENTS,
        length=LENGTH, span=SPAN, height=LUGS, middle=MIDDLE, floor=FLOOR, ceiling=CEILING,
        cabin=[-1.45, y0, FLOOR - 0.25, 1.45, y1 - 0.04, CEILING],
        aisle=[0.0, round((VESTIBULE + y1) / 2, 3), FLOOR],
        door=dict(hinge=[round(v, 4) for v in HINGE], open=round(DOOR_OPEN, 3), time=DOOR_TIME,
                  box=[round(v, 4) for v in door_box()]),
        hull=[[round(v, 4) for v in b] for b in hull_boxes()],
        boxes=[[round(v, 4) for v in b] for b in cabin_boxes()],
        # Every seat: the middle of its cushion's top (craft-local) and the way one sitting faces.
        seats=[[round(sx * (SEAT[0] + (SEAT[1] - SEAT[0]) * q), 4), y, round(FLOOR + 0.45, 4), 0.0, 1.0]
               for y in ROWS for sx in (-1.0, 1.0) for q in (0.25, 0.75)],
        lights=lights(), fans=dict(ducts=[[round(x, 4), round(y, 4)] for x, y in ducts()], radius=DUCT_R, z=DUCT_Z), parts=parts)
    with open(os.path.join(out, "index.json"), "w") as fh:
        json.dump(index, fh, indent=1)
    print(f"  reaches {reach:.2f} m from its middle; the ramp is {slope:.1f} degrees; "
          f"{len(index['hull'])} boxes outside, {len(index['boxes'])} inside")


if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description="tools/craft.py")
    ap.add_argument("--out", default=os.path.join(here, "..", "assets", "models", "craft"))
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4) * 3 // 8))
    ap.add_argument("--forma", default=shutil.which("forma") or "forma")
    a = ap.parse_args()
    out = os.path.normpath(a.out)
    os.makedirs(out, exist_ok=True)
    write(out, a.forma, max(1, min(a.jobs, (os.cpu_count() or 4) * 3 // 4)))
