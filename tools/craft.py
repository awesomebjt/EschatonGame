"""
craft.py  --  the passenger craft between the north hub and the stations' pads: model, collision boxes,
the door, and what the timetable needs to know of them.

    python3 craft.py [--out ../assets/models/craft] [--jobs 6]     (needs the `forma` CLI; seconds)

A cabin the size of a bus, 3.5 m across. From shin height up it is one long bubble of glass, its nose and
door too: nobody flies it, so nothing is in the way of the view ahead. All that is overhead are two slim rails
and two hoops, which the harness lifts it by. Below the glass is a tub with the floor and the machinery, on four
short legs, and low on that four fat wings, two forward and two aft, each round one large rotor in a duct. Its
door is a ramp hinged at the sill that folds down to the ground, so one walks straight in from the gates' glass
in the hangar, and straight out onto a station's concourse. Inside, rows of seats two and two either side of an
aisle, and standing room behind the door.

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
R = 1.75                            # the cabin's radius
AXIS = 2.45                         # its axis over the feet: the belly 0.7 m up
SHELL = 0.10                        # the tub's thickness, and the glass's
PANE = 0.03
FACE = LENGTH / 2                   # the flat front, where the door is
TAIL = -LENGTH / 2
OUTSIDE = [(0.0, TAIL), (0.45, TAIL + 0.1), (0.90, -6.9), (1.33, -6.1), (1.61, -5.1), (R, -4.0), (R, 4.6),
           (1.71, 5.6), (1.62, 6.5), (1.52, 7.2), (1.45, FACE), (0.0, FACE)]      # (radius, y), tail to nose
CAP_Y = -6.9                        # the tail's end aft of here is metal: its lamp is on it
CABIN_Y = (-4.3, FACE - SHELL)      # the inside
FLOOR, CEILING = 1.20, 3.90
SILL = FLOOR + 0.40                 # the glass, from here up: about one's shins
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
# The wings: a fat ring round each rotor, faired into the tub. Their tops are under the glass, so that one
# looks out over them.
WINGS = (3.9, -3.9)                 # the rotors' middles along it: fore, aft
WING_Z = (0.78, 1.46)
ROTOR_R, WING_RIM = 1.60, 0.25      # and how much wing there is round it
ROTOR_X = SPAN / 2 - ROTOR_R - WING_RIM
WING_ROOT = 2.25                    # half its chord at the tub
BLADES = 5
LEGS = [(sx * 1.25, y) for sx in (-1.0, 1.0) for y in (-3.9, 4.8)]
LUG = hs.CLAMP_AT
RAIL_Z = AXIS + math.sqrt(R * R - LUG[0] ** 2)      # the rails the lugs stand on, over the glass there
HOOPS = (-LUG[1], LUG[1])
BEACON_Y = -LUG[1]                  # the beacon on its back, on the aft hoop between the lugs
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


def inside(t):
    """The skin's profile, t further in."""
    pts = [(max(r - t, 0.0), min(max(y, TAIL + t), FACE - t)) for r, y in OUTSIDE]
    return [(0.0, pts[0][1])] + [q for q in pts[1:-1]] + [(0.0, pts[-1][1])]


def rotors():
    """Every rotor's middle (x, y)."""
    return [(sx * ROTOR_X, y) for y in WINGS for sx in (-1.0, 1.0)]


def revolve(profile, segs):
    """A solid of revolution about the craft's axis: profile [(radius, y)]."""
    pts = [(r, y) for r, y in profile]
    return f"revolve({plist(pts)}, segs={segs}) | rot(-90,0,0) | move(0,0,{f(AXIS)})"


def cyl(r, z0, z1, segs):
    return f"cyl({f(r)}, {f(z1 - z0)}, segs={segs}, z0={f(z0)})"


class Craft(fbr.Module):
    def body(self):
        lod, n = self.lod, SEGS[self.lod]
        below, above = box(-3.0, 3.0, TAIL - 1.0, FACE + 1.0, -1.0, SILL), box(-3.0, 3.0, TAIL - 1.0, FACE + 1.0, SILL, 6.0)
        doorway = box(-DOOR_HALF, DOOR_HALF, FACE - 0.4, FACE + 0.1, FLOOR, DOOR_TOP)
        tub = self.solid("tub", revolve(OUTSIDE, n), mat="body").cut(above)
        # A band in its service's colour round the tub, under the glass.
        band = self.solid("band", revolve([(r + (0.012 if r else 0.0), y) for r, y in OUTSIDE], n), mat="accent")
        band.cut(box(-3.0, 3.0, TAIL - 1.0, FACE + 1.0, SILL - 0.04, 6.0)).cut(box(-3.0, 3.0, TAIL - 1.0, FACE + 1.0, -1.0, SILL - 0.16))
        band.cut(revolve(inside(0.02), n))
        if lod < 3:
            glass = self.solid("bubble", revolve(OUTSIDE, n), mat="glass").cut(revolve(inside(PANE), n)).cut(below)
            glass.cut(box(-3.0, 3.0, TAIL - 1.0, CAP_Y, 0.0, 6.0))
            self.solid("tail", revolve(OUTSIDE, n), mat="body").cut(below).cut(box(-3.0, 3.0, CAP_Y, FACE + 1.0, 0.0, 6.0))
        else:
            self.solid("bubble", revolve(OUTSIDE, n), mat="window").cut(below)
        if lod < 2:
            for part in (tub, band, glass):
                part.cut(doorway)
            tub.cut(revolve(inside(SHELL), n))
            for key, x0, x1 in (("l", -DOOR_HALF - 0.03, -DOOR_HALF), ("r", DOOR_HALF, DOOR_HALF + 0.03)):
                self.solid(f"door_frame_{key}", box(x0, x1, FACE - 0.06, FACE + 0.01, FLOOR - 0.05, DOOR_TOP + 0.03), mat="metal")
            self.solid("door_frame_t", box(-DOOR_HALF - 0.03, DOOR_HALF + 0.03, FACE - 0.06, FACE + 0.01, DOOR_TOP,
                                           DOOR_TOP + 0.03), mat="metal")
            self.interior()
        elif lod == 2:
            for sx in (-1.0, 1.0):
                x0, x1 = sorted((sx * SEAT[0], sx * SEAT[1]))
                self.solid("seats_r" if sx > 0 else "seats_l", box(x0, x1, ROWS[0] - 0.36, ROWS[-1] + 0.24, SILL - 0.02, FLOOR + 1.0), mat="seat")
        # What it hangs by: a rail either side of the top, on two hoops over the glass.
        if lod < 3:
            for k, y in enumerate(HOOPS):
                self.solid(f"hoop{k}", revolve([(0.0, y - 0.05), (R + 0.035, y - 0.05), (R + 0.035, y + 0.05), (0.0, y + 0.05)], n),
                           mat="metal").cut(revolve([(0.0, y - 1.0), (R - 0.045, y - 1.0), (R - 0.045, y + 1.0), (0.0, y + 1.0)], n)).cut(below)
            rail = box(-0.04, 0.04, HOOPS[0], HOOPS[1], RAIL_Z - 0.05, RAIL_Z + 0.06)
            self.solid("rail", rail, [(sx * LUG[0], 0.0, 0.0) for sx in (-1.0, 1.0)], mat="metal")
        lug = box(-0.12, 0.12, -0.25, 0.25, RAIL_Z - 0.03, LUGS)
        self.solid("lug", lug, [(sx * LUG[0], sy * LUG[1], 0.0) for sx in (-1.0, 1.0) for sy in (-1.0, 1.0)],
                   mat="metal")
        self.wings()
        self.legs()
        if lod < 3:     # the lights' lenses (lights() below, vs_craft colours them)
            tips = [(sx * (SPAN / 2 - 0.05), y, 0.0) for y in WINGS for sx in (-1.0, 1.0)]
            z = (WING_Z[0] + WING_Z[1]) / 2
            self.solid("tip_lamp", box(-0.08, 0.08, -0.18, 0.18, z - 0.08, z + 0.08), tips, mat="headlamp")
            self.solid("tail_lamp", box(-0.14, 0.14, TAIL - 0.03, TAIL + 0.05, AXIS - 0.09, AXIS + 0.09), mat="headlamp")
            self.solid("beacon", cyl(0.11, -0.05, 0.16, SEGS[lod] // 2), [(0.0, BEACON_Y, AXIS + R)], mat="headlamp")
            self.solid("beacon_low", cyl(0.11, -0.13, 0.05, SEGS[lod] // 2), [(0.0, 1.0, AXIS - R)], mat="headlamp")
            self.solid("head_lamp", box(-0.7, 0.7, FACE - 0.03, FACE + 0.01, 1.03, 1.10), mat="headlamp")

    def wings(self):
        lod = self.lod
        sd = (56, 36, 20, 12)[lod]
        z0, z1 = WING_Z
        for j, (x, y) in enumerate(rotors()):
            sx = 1.0 if x > 0 else -1.0
            # Its edges are rounded off, as two shapes one inside the other; the root runs into the tub.
            for k, (rim, za, zb) in enumerate(((WING_RIM, z0 + 0.12, z1 - 0.12), (WING_RIM - 0.09, z0, z1)) if lod < 3
                                              else ((WING_RIM, z0, z1),)):
                r, c = ROTOR_R + rim, WING_ROOT - (WING_RIM - rim)
                pts = [(0.3, y - c), (1.6, y - c), (ROTOR_X, y - r), (ROTOR_X, y + r), (1.6, y + c), (0.3, y + c)]
                pts = [(sx * a, b) for a, b in (pts if sx > 0 else reversed(pts))]
                self.solid(f"wing{j}{k}", f"extrude2d({plist(pts)}, {f(za)}, {f(zb)})", mat="body").cut(
                    cyl(ROTOR_R + 0.02, z0 - 1.0, z1 + 1.0, sd), at=[(x, y, 0.0)]).cut(revolve(inside(0.05), SEGS[lod]))
                ring = self.solid(f"ring{j}{k}", cyl(r, za, zb, sd), [(x, y, 0.0)], mat="body")
                ring.cut(cyl(ROTOR_R + 0.02, z0 - 1.0, z1 + 1.0, sd))
        at = [(x, y, 0.0) for x, y in rotors()]
        if lod == 3:
            self.solid("rotor_top", cyl(ROTOR_R + 0.05, z1 - 0.3, z1 - 0.28, sd), at, mat="dark")
            return
        self.solid("duct", cyl(ROTOR_R + 0.06, z0 + 0.02, z1 - 0.02, sd), at, mat="skirt").cut(cyl(ROTOR_R, z0 - 1.0, z1 + 1.0, sd))
        if lod == 2:
            self.solid("rotor", cyl(ROTOR_R - 0.03, z0 + 0.36, z0 + 0.40, sd), at, mat="dark")
            return
        # Three arms under the rotor hold its motor.
        self.solid("motor", cyl(0.24, z0 + 0.06, z0 + 0.32, 20), at, mat="metal")
        for k in range(3):
            self.solid(f"arm{k}", f"box({f(ROTOR_R - 0.1)}, 0.09, 0.14, at=({f((ROTOR_R + 0.1) / 2)},0,{f(z0 + 0.15)})) | rot(0,0,{f(90 + 120.0 * k)})",
                       at, mat="skirt")
        self.solid("spinner", f"cone(0.22, 0.07, 0.2) | move(0,0,{f(z0 + 0.45)})", at, mat="metal")
        for k in range(BLADES):
            blade = (f"box({f(ROTOR_R - 0.17)}, 0.26, 0.022, at=({f((ROTOR_R + 0.13) / 2)},0,0)) | rot(16,0,0)"
                     f" | rot(0,0,{f(360.0 * k / BLADES)}) | move(0,0,{f(z0 + 0.42)})")
            self.solid(f"blade{k}", blade, at, mat="rubber")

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
        # Behind the last row the machinery's lid, under the glass, and a rail before it.
        self.solid("lid", revolve(inside(SHELL - 0.02), SEGS[lod]), mat="liner").cut(
            box(-3.0, 3.0, y0, FACE + 1.0, -1.0, 6.0)).cut(box(-3.0, 3.0, TAIL - 1.0, FACE + 1.0, SILL - 0.03, 6.0))
        self.solid("grab_back", box(-1.45, 1.45, y0 + 0.02, y0 + 0.06, FLOOR + 1.0, FLOOR + 1.04), mat="metal")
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
            # A lamp along the foot of the glass.
            r0, r1 = sorted((sx * 1.40, sx * 1.46))
            self.solid(f"lamp{k}", box(r0, r1, ROWS[0] - 0.4, 4.6, SILL - 0.12, SILL - 0.09), mat="lamp")

    def door(self):
        """The ramp-door, shut: in the front face's doorway, its inside toward -y, which is the slope
        when it is down. A pane in a frame, with treads across its inside for a footing."""
        lod = self.lod
        hy, hz = HINGE
        w, top = DOOR_HALF - 0.01, hz + DOOR_LEN
        z0 = SILL + 0.02
        frame = self.solid("frame", box(-w, w, hy - DOOR_T, hy, hz, top), mat="body")
        frame.cut(box(-w + 0.035, w - 0.035, hy - 1.0, hy + 1.0, z0, top - 0.035))
        self.solid("door_pane", box(-w + 0.03, w - 0.03, hy - DOOR_T + 0.004, hy - 0.03, z0 - 0.01, top - 0.03), mat="glass" if lod < 3 else "window")
        if lod < 2:
            self.solid("kerb", box(-w, w, hy - DOOR_T - 0.012, hy - DOOR_T + 0.01, hz, hz + 0.08), mat="yellow")
        if lod == 0:
            treads = [(0.0, 0.0, hz + 0.2 + 0.18 * k) for k in range(9)]
            self.solid("tread", box(-w + 0.05, w - 0.05, hy - DOOR_T - 0.008, hy - DOOR_T + 0.008, -0.008, 0.008), treads, mat="metal")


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
    for x, y in rotors():
        # An octagon, near enough, in two boxes.
        r, c = ROTOR_R + WING_RIM, 0.7 * (ROTOR_R + WING_RIM)
        sx = 1.0 if x > 0 else -1.0
        for tip, half in ((SPAN / 2, c), (ROTOR_X + c, r)):
            a, b = sorted((sx * 1.0, sx * tip))
            out.append((a, y - half, WING_Z[0], b, y + half, WING_Z[1]))
    for x, y in LEGS:
        out.append((x - 0.3, y - 0.3, 0.0, x + 0.3, y + 0.3, 0.08))
        out.append((x - 0.1, y - 0.1, 0.08, x + 0.1, y + 0.1, 1.35))
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            x, y = sx * LUG[0], sy * LUG[1]
            out.append((x - 0.12, y - 0.25, AXIS + R - 0.2, x + 0.12, y + 0.25, LUGS))
    return out


def lights():
    """Where its lights are, as an airplane's: red and green at the fore wings' tips, strobes at the aft ones, white
    in the tail, beacons on its back and belly, the landing light under the door. Each just clear of its lens,
    so the hull hides it from the other side."""
    z = (WING_Z[0] + WING_Z[1]) / 2
    x = SPAN / 2 + 0.08
    out = [("left", -x, WINGS[0], z), ("right", x, WINGS[0], z), ("strobe", -x, WINGS[1], z), ("strobe", x, WINGS[1], z),
           ("tail", 0.0, TAIL - 0.08, AXIS), ("beacon", 0.0, BEACON_Y, AXIS + R + 0.2),
           ("beacon", 0.0, 1.0, AXIS - R - 0.18), ("landing", 0.0, FACE + 0.06, 1.06)]
    return [dict(kind=k, at=[round(v, 4) for v in p]) for k, *p in out]


def cabin_boxes():
    """What a rider walks into: floor, ceiling, the glass roughly, the back, the front
    with its doorway, and the seats."""
    y0, y1 = CABIN_Y
    out = [(-1.6, y0, FLOOR - 0.3, 1.6, y1, FLOOR), (-1.6, y0, CEILING, 1.6, y1, CEILING + 0.3),
           (-1.8, y0 - 0.2, FLOOR, 1.8, y0, CEILING),
           (-1.8, y1, FLOOR, -DOOR_HALF, y1 + 0.2, CEILING), (DOOR_HALF, y1, FLOOR, 1.8, y1 + 0.2, CEILING),
           (-DOOR_HALF, y1, DOOR_TOP, DOOR_HALF, y1 + 0.2, CEILING)]
    for sx in (-1.0, 1.0):
        for x, z0, z1 in ((1.2, FLOOR, SILL), (1.45, SILL, 2.9), (1.3, 2.9, 3.4), (0.9, 3.4, CEILING)):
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
    reach = max(math.hypot(SPAN / 2, WING_Z[0] - MIDDLE), math.hypot(1.55, MIDDLE))
    assert reach < hs.OPENING_R - 5.0, reach
    assert math.hypot(LENGTH / 2, SPAN / 2) < ss.PAD_R + 0.5
    slope = math.degrees(math.asin((HINGE[1] - 0.04) / DOOR_LEN))
    assert slope < 40.0, slope
    # The cabin's doorway inside the flat front, with the shell round it.
    assert math.hypot(DOOR_HALF, AXIS - FLOOR) < OUTSIDE[-2][0] - 0.05
    assert WING_Z[1] < SILL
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
        lights=lights(), fans=dict(ducts=[[round(x, 4), round(y, 4)] for x, y in rotors()], radius=ROTOR_R, z=WING_Z), parts=parts)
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
