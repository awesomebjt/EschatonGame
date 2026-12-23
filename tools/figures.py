"""
figures.py  --  low-polygon people, pigeons and cars: the life in the streets, the stations, the
vehicles and the air.

    python3 figures.py [--out ../assets/models/figures]

No Forma: every model is a handful of boxes, prisms and flat fans, written straight to glb, two LODs
each (three for standing people, cars and vans, whose last is a few blocks for far off). Model-local metres are laid out as map space is: x to the right, y forward, z up.

    person_stand    standing, origin between the feet
    person_sit      sitting upright (train, craft and park seats), origin on the seat under the hips,
                    the feet on a floor 0.46 m below
    person_drive    sitting back in a car seat, legs forward, origin as person_sit's
    pigeon          wings out, origin in the middle of the body; 0.33 m long, 0.64 m across
    car, van        on their wheels, origin on the ground under the middle

Every vertex's COLOR_0 is the colour, and its alpha says what the colour is (render/figure_renderer.h,
shaders/fs_figure.sc): 1 as it is; 0.8 and 0.6 the two colours that vary from one figure to the next (a
person's top and trousers, a car's paint and its trim); 0.4 skin and 0.2 hair, of a tone chosen likewise;
0.1 a pigeon's wing, which the vertex shader flaps about the line where it meets the body (WING_ROOT
from the middle, along y).

index.json lists the models, their LOD bands, their glbs and the cars' seats (where a person_drive
sits: x, y, z and the way they face, as the trains' and craft's seats).
"""

import argparse
import json
import math
import os
import struct

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "models", "figures")

PLAIN, TINT_A, TINT_B, SKIN, HAIR, WING = 1.0, 0.8, 0.6, 0.4, 0.2, 0.1
WING_ROOT = 0.035                    # m off a pigeon's middle where its wings hinge

SHOE = (0.10, 0.09, 0.08)
WHITE = (0.85, 0.85, 0.82)
GREY = (0.62, 0.64, 0.67)
DARK = (0.10, 0.10, 0.11)


class Mesh:
    def __init__(self):
        self.v = []             # (x, y, z, nx, ny, nz, r, g, b, a)
        self.i = []

    def poly(self, pts, rgb, code, flip=False):
        """A flat convex polygon, its normal from the winding (counter-clockwise seen from outside)."""
        if flip:
            pts = pts[::-1]
        ax, ay, az = (pts[1][k] - pts[0][k] for k in range(3))
        bx, by, bz = (pts[2][k] - pts[0][k] for k in range(3))
        n = (ay * bz - az * by, az * bx - ax * bz, ax * by - ay * bx)
        ln = math.sqrt(sum(c * c for c in n)) or 1.0
        n = tuple(c / ln for c in n)
        base = len(self.v)
        for p in pts:
            self.v.append((*p, *n, *rgb, code))
        for k in range(1, len(pts) - 1):
            self.i += [base, base + k, base + k + 1]

    def two_sided(self, pts, rgb, code):
        self.poly(pts, rgb, code)
        self.poly(pts, rgb, code, flip=True)

    def frustum(self, lo, hi, rgb, code, top=None, skip=""):
        """A box from lo to hi (x, y, z), its top face `top` = (x0, y0, x1, y1) if it tapers or leans."""
        x0, y0, z0 = lo
        x1, y1, z1 = hi
        tx0, ty0, tx1, ty1 = top if top else (x0, y0, x1, y1)
        b = [(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0)]
        t = [(tx0, ty0, z1), (tx1, ty0, z1), (tx1, ty1, z1), (tx0, ty1, z1)]
        if "b" not in skip:
            self.poly(b[::-1], rgb, code)
        if "t" not in skip:
            self.poly(t, rgb, code)
        for k in range(4):
            a, c = k, (k + 1) % 4
            self.poly([b[a], b[c], t[c], t[a]], rgb, code)

    def box(self, lo, hi, rgb, code, skip=""):
        self.frustum(lo, hi, rgb, code, skip=skip)

    def prism(self, centre, r, z0, z1, sides, rgb, code, r1=None, cap=True):
        """An upright prism (a frustum if r1) of `sides` about centre (x, y)."""
        cx, cy = centre
        r1 = r if r1 is None else r1
        ring = [(math.cos(2 * math.pi * (k + 0.5) / sides), math.sin(2 * math.pi * (k + 0.5) / sides))
                for k in range(sides)]
        b = [(cx + r * c, cy + r * s, z0) for c, s in ring]
        t = [(cx + r1 * c, cy + r1 * s, z1) for c, s in ring]
        for k in range(sides):
            n = (k + 1) % sides
            self.poly([b[k], b[n], t[n], t[k]], rgb, code)
        if cap:
            self.poly(t, rgb, code)
            self.poly(b[::-1], rgb, code)
        return t

    def wheel(self, centre, r, width, sides, rgb, hub):
        """A cylinder across x (a wheel), centre (x, y, z)."""
        cx, cy, cz = centre
        ring = [(math.cos(2 * math.pi * k / sides), math.sin(2 * math.pi * k / sides)) for k in range(sides)]
        a = [(cx - width / 2, cy + r * c, cz + r * s) for c, s in ring]
        b = [(cx + width / 2, cy + r * c, cz + r * s) for c, s in ring]
        for k in range(sides):
            n = (k + 1) % sides
            self.poly([a[k], a[n], b[n], b[k]][::-1], rgb, PLAIN)
        self.poly(b, hub, PLAIN)
        self.poly(a[::-1], hub, PLAIN)

    def tris(self):
        return len(self.i) // 3


# --------------------------------------------------------------------------- #
# People
# --------------------------------------------------------------------------- #
def head(m, cx, cy, z0, lod, lean=0.0):
    """Neck, head and hair from z0 up: 0.30 m in all."""
    m.box((cx - 0.05, cy - 0.05, z0), (cx + 0.05, cy + 0.05, z0 + 0.07), (0, 0, 0), SKIN)
    hz = z0 + 0.07
    if lod == 0:
        m.prism((cx, cy + lean), 0.095, hz, hz + 0.17, 8, (0, 0, 0), SKIN, r1=0.09, cap=False)
        m.poly([(cx + 0.095 * math.cos(2 * math.pi * (k + 0.5) / 8), cy + lean + 0.095 * math.sin(2 * math.pi * (k + 0.5) / 8), hz)
                for k in range(8)][::-1], (0, 0, 0), SKIN)
        # Hair: a cap over the top and down the back.
        top = m.prism((cx, cy + lean - 0.01), 0.10, hz + 0.12, hz + 0.20, 8, (0, 0, 0), HAIR, r1=0.07, cap=False)
        m.poly(top, (0, 0, 0), HAIR)
        m.box((cx - 0.09, cy + lean - 0.105, hz + 0.03), (cx + 0.09, cy + lean - 0.06, hz + 0.13), (0, 0, 0), HAIR, skip="b")
    else:
        m.box((cx - 0.09, cy + lean - 0.09, hz), (cx + 0.09, cy + lean + 0.09, hz + 0.14), (0, 0, 0), SKIN, skip="t")
        m.box((cx - 0.095, cy + lean - 0.095, hz + 0.14), (cx + 0.095, cy + lean + 0.095, hz + 0.21), (0, 0, 0), HAIR, skip="b")


def person_stand(lod):
    m = Mesh()
    if lod == 2:
        # Far off, three blocks: legs, coat and head, which is what a few pixels can show.
        m.box((-0.15, -0.08, 0.0), (0.15, 0.08, 0.86), (0, 0, 0), TINT_B, skip="b")
        m.box((-0.21, -0.11, 0.86), (0.21, 0.11, 1.46), (0, 0, 0), TINT_A, skip="b")
        m.box((-0.10, -0.10, 1.46), (0.10, 0.10, 1.74), (0, 0, 0), SKIN, skip="b")
        return m
    if lod == 0:
        for sx in (-1, 1):
            x0, x1 = sorted((sx * 0.025, sx * 0.155))
            m.box((x0, -0.06, 0.0), (x1, 0.13, 0.07), SHOE, PLAIN)
            m.frustum((x0, -0.07, 0.07), (x1, 0.07, 0.88), (0, 0, 0), TINT_B, top=(x0, -0.09, x1, 0.09))
            a0, a1 = sorted((sx * 0.19, sx * 0.265))
            m.frustum((a0, -0.05, 0.82), (a1, 0.05, 1.44), (0, 0, 0), TINT_A, top=(a0, -0.06, a1, 0.06))
            m.box((a0 + 0.005, -0.04, 0.72), (a1 - 0.005, 0.04, 0.82), (0, 0, 0), SKIN, skip="t")
        m.frustum((-0.165, -0.10, 0.86), (0.165, 0.10, 1.46), (0, 0, 0), TINT_A, top=(-0.20, -0.11, 0.20, 0.11))
        head(m, 0.0, 0.0, 1.46, 0)
    else:
        m.box((-0.16, -0.08, 0.0), (0.16, 0.08, 0.86), (0, 0, 0), TINT_B, skip="b")
        m.frustum((-0.17, -0.10, 0.86), (0.17, 0.10, 1.46), (0, 0, 0), TINT_A, top=(-0.26, -0.11, 0.26, 0.11))
        head(m, 0.0, 0.0, 1.46, 1)
    return m


def person_sit(lod, drive=False):
    """Upright on a seat (drive: leaning back with the legs forward), origin on the seat under the hips."""
    m = Mesh()
    back = 0.10 if drive else 0.0            # how far the shoulders sit behind the hips
    shin_z = -0.22 if drive else -0.40       # where the feet are
    foot_y = 0.78 if drive else 0.52
    if lod == 0:
        for sx in (-1, 1):
            x0, x1 = sorted((sx * 0.025, sx * 0.155))
            m.box((x0, -0.08, 0.0), (x1, 0.44, 0.15), (0, 0, 0), TINT_B)                       # thigh
            # The shin, from the foot up to the knee: upright, or forward for a driver.
            m.frustum((x0, foot_y - 0.16, shin_z + 0.06), (x1, foot_y - 0.04, 0.12), (0, 0, 0), TINT_B,
                      top=(x0, 0.36, x1, 0.48))
            m.box((x0, foot_y - 0.18, shin_z), (x1, foot_y + 0.06, shin_z + 0.07), SHOE, PLAIN)
            a0, a1 = sorted((sx * 0.19, sx * 0.265))
            m.frustum((a0, -0.05 - back * 0.4, 0.20), (a1, 0.05 - back * 0.4, 0.62), (0, 0, 0), TINT_A,
                      top=(a0, -0.06 - back, a1, 0.06 - back))
            m.box((a0, 0.0, 0.17), (a1, 0.30, 0.25), (0, 0, 0), TINT_A)                        # forearm
            m.box((a0 + 0.005, 0.30, 0.17), (a1 - 0.005, 0.38, 0.24), (0, 0, 0), SKIN)
        m.frustum((-0.165, -0.11, 0.08), (0.165, 0.09, 0.66), (0, 0, 0), TINT_A,
                  top=(-0.20, -0.12 - back, 0.20, 0.10 - back))
        head(m, 0.0, -back - 0.01, 0.66, 0)
    else:
        m.box((-0.16, -0.08, 0.0), (0.16, 0.46, 0.15), (0, 0, 0), TINT_B)
        m.frustum((-0.16, foot_y - 0.16, shin_z), (0.16, foot_y - 0.02, 0.0), (0, 0, 0), TINT_B, top=(-0.16, 0.34, 0.16, 0.48),
                  skip="t")
        m.frustum((-0.17, -0.11, 0.08), (0.17, 0.09, 0.66), (0, 0, 0), TINT_A, top=(-0.26, -0.12 - back, 0.26, 0.10 - back))
        head(m, 0.0, -back - 0.01, 0.66, 1)
    return m


# --------------------------------------------------------------------------- #
# Pigeons
# --------------------------------------------------------------------------- #
PIGEON_GREY = (0.52, 0.55, 0.60)
PIGEON_NECK = (0.33, 0.44, 0.40)
PIGEON_WING = (0.60, 0.63, 0.67)
PIGEON_BAR = (0.20, 0.21, 0.24)
PIGEON_FOOT = (0.75, 0.30, 0.28)


def pigeon(lod):
    m = Mesh()
    sides = 6 if lod == 0 else 4
    # The body: rings along y, tail to breast, then the head.
    rings = [(-0.13, 0.018, 0.005), (-0.06, 0.050, 0.0), (0.03, 0.058, 0.0), (0.08, 0.042, 0.012)]
    if lod == 1:
        rings = [(-0.13, 0.02, 0.005), (0.0, 0.055, 0.0), (0.08, 0.04, 0.012)]

    def ring(y, r, z):
        return [(r * math.cos(2 * math.pi * (k + 0.5) / sides), y, z + r * 0.85 * math.sin(2 * math.pi * (k + 0.5) / sides))
                for k in range(sides)]
    rs = [ring(*q) for q in rings]
    for a, b, q in zip(rs, rs[1:], rings[1:]):
        col = PIGEON_NECK if q[0] > 0.06 else PIGEON_GREY
        for k in range(sides):
            n = (k + 1) % sides
            m.poly([a[k], a[n], b[n], b[k]][::-1], col, PLAIN)
    m.poly(rs[0], PIGEON_GREY, PLAIN)
    # The head: a small pyramid-capped prism on the breast, and a beak.
    hz, hy = 0.035, 0.115
    top = (0.0, hy - 0.005, hz + 0.045)
    for k in range(sides):
        n = (k + 1) % sides
        m.poly([rs[-1][k], rs[-1][n], top], PIGEON_GREY, PLAIN)
    m.poly([(-0.008, hy + 0.01, hz + 0.022), (0.008, hy + 0.01, hz + 0.022), (0.0, hy + 0.04, hz + 0.015)], (0.85, 0.80, 0.70), PLAIN)
    m.poly([(-0.008, hy + 0.01, hz + 0.022), (0.0, hy + 0.04, hz + 0.015), (0.008, hy + 0.01, hz + 0.022)], (0.85, 0.80, 0.70), PLAIN)
    # The tail: a fan behind, dark at its end.
    m.two_sided([(-0.02, -0.12, 0.004), (0.02, -0.12, 0.004), (0.045, -0.20, -0.004), (-0.045, -0.20, -0.004)], PIGEON_GREY, PLAIN)
    if lod == 0:
        m.two_sided([(-0.045, -0.20, -0.004), (0.045, -0.20, -0.004), (0.05, -0.22, -0.006), (-0.05, -0.22, -0.006)], PIGEON_BAR, PLAIN)
    # The wings, from WING_ROOT out, flapped by the shader.
    for sx in (-1, 1):
        r, t = sx * WING_ROOT, sx * 0.32
        e = sx * 0.20
        if lod == 0:
            m.two_sided([(r, 0.05, 0.01), (e, 0.03, 0.01), (e, -0.07, 0.01), (r, -0.07, 0.01)], PIGEON_WING, WING)
            m.two_sided([(e, 0.03, 0.01), (t, -0.02, 0.008), (t, -0.06, 0.008), (e, -0.07, 0.01)], PIGEON_BAR, WING)
            m.two_sided([(sx * 0.08, -0.02, 0.0105), (sx * 0.17, -0.025, 0.0105), (sx * 0.17, -0.04, 0.0105), (sx * 0.08, -0.035, 0.0105)],
                        PIGEON_BAR, WING)
        else:
            m.two_sided([(r, 0.05, 0.01), (t, -0.02, 0.008), (t, -0.06, 0.008), (r, -0.07, 0.01)], PIGEON_WING, WING)
    if lod == 0:
        for sx in (-1, 1):
            m.two_sided([(sx * 0.02, -0.03, -0.04), (sx * 0.02, -0.07, -0.04), (sx * 0.02, -0.05, -0.065)], PIGEON_FOOT, PLAIN)
    return m


# --------------------------------------------------------------------------- #
# Cars
# --------------------------------------------------------------------------- #
CAR = dict(length=4.4, width=1.78, belt=0.92, roof=1.40, front=1.05, back=-1.25, wheel_y=1.38,
           seats=[(-0.37, 0.10, 0.45), (0.37, 0.10, 0.45), (-0.37, -0.80, 0.47), (0.37, -0.80, 0.47)])
VAN = dict(length=4.7, width=1.86, belt=1.00, roof=1.80, front=1.25, back=-2.25, wheel_y=1.55,
           seats=[(-0.40, 0.35, 0.55), (0.40, 0.35, 0.55), (-0.40, -0.65, 0.57), (0.40, -0.65, 0.57),
                  (-0.40, -1.55, 0.57), (0.40, -1.55, 0.57)])
GLASS_EDGE = (0.16, 0.17, 0.19)
LAMP = (0.95, 0.92, 0.80)
TAIL = (0.75, 0.10, 0.08)
SEAT_COL = (0.18, 0.18, 0.20)


def car(spec, lod):
    """The body to the belt line in paint, open windows over it between pillars, a roof, seats inside,
    four wheels. The windows are left open so whoever sits in it shows."""
    m = Mesh()
    L, W = spec["length"], spec["width"]
    hw = W / 2
    belt, roof = spec["belt"], spec["roof"]
    yf, yb = L / 2, -L / 2
    clear = 0.20
    if lod == 2:
        # Far off: the body as a box in its paint and the cabin as dark glass on it, no wheels.
        m.box((-hw, yb, 0.08), (hw, yf, belt), (0, 0, 0), TINT_A, skip="b")
        m.frustum((-hw + 0.04, spec["back"] - 0.12, belt), (hw - 0.04, spec["front"] + 0.35, roof), GLASS_EDGE, PLAIN,
                  top=(-hw + 0.10, spec["back"] + 0.15, hw - 0.10, spec["front"] - 0.35), skip="b")
        return m
    # The body's side profile (y, z), nose to tail, extruded across.
    prof = [(yf, clear + 0.12), (yf, belt - 0.18), (yf - 0.25, belt - 0.05), (spec["front"] + 0.35, belt),
            (yb + 0.25, belt), (yb, belt - 0.12), (yb, clear + 0.10), (yb + 0.2, clear), (yf - 0.2, clear)]
    sx = [(-hw, -1), (hw, 1)]
    for x, s in sx:
        m.poly([(x, y, z) for y, z in prof][:: (1 if s < 0 else -1)], (0, 0, 0), TINT_A)
    for k in range(len(prof)):
        (ya, za), (yb2, zb) = prof[k], prof[(k + 1) % len(prof)]
        m.poly([(-hw, ya, za), (-hw, yb2, zb), (hw, yb2, zb), (hw, ya, za)], (0, 0, 0), TINT_A)
    # Lamps on the nose and tail.
    for s in (-1, 1):
        m.poly([(s * (hw - 0.42), yf + 0.01, belt - 0.30), (s * (hw - 0.08), yf + 0.01, belt - 0.30),
                (s * (hw - 0.08), yf + 0.01, belt - 0.20), (s * (hw - 0.42), yf + 0.01, belt - 0.20)][:: -s], LAMP, PLAIN)
        m.poly([(s * (hw - 0.40), yb - 0.01, belt - 0.32), (s * (hw - 0.08), yb - 0.01, belt - 0.32),
                (s * (hw - 0.08), yb - 0.01, belt - 0.22), (s * (hw - 0.40), yb - 0.01, belt - 0.22)][:: s], TAIL, PLAIN)
    # The cabin: a roof on pillars, the windscreen's and back window's frames.
    rf, rb = spec["front"] - 0.35, spec["back"] + 0.15
    rw = hw - 0.10
    m.box((-rw, rb, roof - 0.06), (rw, rf, roof), (0, 0, 0), TINT_A)
    pillar = 0.07
    if lod == 0:
        for s in (-1, 1):
            x0, x1 = sorted((s * (rw - pillar), s * rw))
            xb0, xb1 = sorted((s * (hw - pillar - 0.02), s * (hw - 0.02)))
            # A: from the roof's front down to the bonnet; C: from its back to the boot; B between.
            m.frustum((xb0, spec["front"] + 0.30, belt), (xb1, spec["front"] + 0.30 + pillar, roof - 0.06), (0, 0, 0), TINT_A,
                      top=(x0, rf - pillar, x1, rf))
            m.frustum((xb0, spec["back"] - 0.12, belt), (xb1, spec["back"] - 0.12 + pillar, roof - 0.06), (0, 0, 0), TINT_A,
                      top=(x0, rb, x1, rb + pillar))
            mid = (rf + rb) / 2 if spec is CAR else rb + 0.45 * (rf - rb)
            m.box((x0, mid - 0.04, belt), (x1, mid + 0.04, roof - 0.06), (0, 0, 0), TINT_A)
            if spec is VAN:
                m.box((x0, rb + 0.2 * (rf - rb) - 0.04, belt), (x1, rb + 0.2 * (rf - rb) + 0.04, roof - 0.06), (0, 0, 0), TINT_A)
        # The windscreen's frame along the bonnet, and the dashboard under it.
        m.box((-hw + 0.02, spec["front"] + 0.30, belt), (hw - 0.02, spec["front"] + 0.38, belt + 0.05), GLASS_EDGE, PLAIN)
        m.box((-hw + 0.08, spec["front"] + 0.05, belt - 0.25), (hw - 0.08, spec["front"] + 0.30, belt - 0.02), SEAT_COL, PLAIN)
        # Seats: a cushion and a back each.
        for x, y, z in spec["seats"]:
            m.box((x - 0.24, y - 0.25, z - 0.12), (x + 0.24, y + 0.22, z), SEAT_COL, PLAIN)
            m.frustum((x - 0.24, y - 0.34, z), (x + 0.24, y - 0.22, z + 0.62), SEAT_COL, PLAIN, top=(x - 0.22, y - 0.44, x + 0.22, y - 0.34))
        m.box((-hw + 0.05, yb + 0.25, clear + 0.05), (hw - 0.05, yf - 0.3, clear + 0.25), SEAT_COL, PLAIN, skip="b")
    else:
        # Far off, the cabin is a box of dark glass.
        m.frustum((-hw + 0.04, spec["back"] - 0.12, belt), (hw - 0.04, spec["front"] + 0.35, roof - 0.06), GLASS_EDGE, PLAIN,
                  top=(-rw, rb, rw, rf), skip="b")
    sides = 10 if lod == 0 else 6
    wr = 0.32
    for s in (-1, 1):
        for y in (spec["wheel_y"], -spec["wheel_y"]):
            m.wheel((s * (hw - 0.13), y, wr), wr, 0.22, sides, DARK, GREY)
    return m


# --------------------------------------------------------------------------- #
def write_glb(path, mesh, name):
    """glTF is Y-up: local (x, y, z) is written (x, z, -y), as the other models."""
    pos = b"".join(struct.pack("<3f", v[0], v[2], -v[1]) for v in mesh.v)
    nrm = b"".join(struct.pack("<3f", v[3], v[5], -v[4]) for v in mesh.v)
    col = b"".join(struct.pack("<4f", *v[6:10]) for v in mesh.v)
    idx = struct.pack(f"<{len(mesh.i)}I", *mesh.i)
    blobs, views, at = [], [], 0
    for data, target in ((pos, 34962), (nrm, 34962), (col, 34962), (idx, 34963)):
        views.append(dict(buffer=0, byteOffset=at, byteLength=len(data), target=target))
        blobs.append(data + b"\0" * (-len(data) % 4))
        at += len(blobs[-1])
    n = len(mesh.v)
    f32 = lambda x: struct.unpack("<f", struct.pack("<f", x))[0]  # noqa: E731
    lo = [f32(min(v[0] for v in mesh.v)), f32(min(v[2] for v in mesh.v)), f32(min(-v[1] for v in mesh.v))]
    hi = [f32(max(v[0] for v in mesh.v)), f32(max(v[2] for v in mesh.v)), f32(max(-v[1] for v in mesh.v))]
    doc = dict(
        asset=dict(version="2.0", generator="Eschaton tools/figures.py"), scene=0, scenes=[dict(nodes=[0])],
        nodes=[dict(mesh=0, name=name)],
        meshes=[dict(name=name, primitives=[dict(attributes=dict(POSITION=0, NORMAL=1, COLOR_0=2), indices=3, material=0)])],
        materials=[dict(name="figure", pbrMetallicRoughness=dict(baseColorFactor=[1, 1, 1, 1], metallicFactor=0.0, roughnessFactor=0.8))],
        accessors=[dict(bufferView=0, componentType=5126, count=n, type="VEC3", min=lo, max=hi),
                   dict(bufferView=1, componentType=5126, count=n, type="VEC3"),
                   dict(bufferView=2, componentType=5126, count=n, type="VEC4"),
                   dict(bufferView=3, componentType=5125, count=len(mesh.i), type="SCALAR")],
        bufferViews=views, buffers=[dict(byteLength=at)])
    js = json.dumps(doc, separators=(",", ":")).encode()
    js += b" " * (-len(js) % 4)
    body = b"".join(blobs)
    with open(path, "wb") as f:
        f.write(struct.pack("<3I", 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(body)))
        f.write(struct.pack("<2I", len(js), 0x4E4F534A) + js)
        f.write(struct.pack("<2I", len(body), 0x004E4942) + body)


MODELS = [
    ("person_stand", person_stand, [60.0, 180.0]),
    ("person_sit", lambda lod: person_sit(lod), [60.0]),
    ("person_drive", lambda lod: person_sit(lod, drive=True), [60.0]),
    ("pigeon", pigeon, [40.0]),
    ("car", lambda lod: car(CAR, lod), [90.0, 260.0]),
    ("van", lambda lod: car(VAN, lod), [90.0, 260.0]),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[1])
    ap.add_argument("--out", default=OUT)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    index = dict(version=1, generator="tools/figures.py",
                 note="Low-polygon people, pigeons and cars; model-local x right, y forward, z up.",
                 axes="glTF Y-up; model-local (x, y, z) = (x, -z, y) of glTF",
                 codes=dict(plain=PLAIN, tint_a=TINT_A, tint_b=TINT_B, skin=SKIN, hair=HAIR, wing=WING),
                 wing_root=WING_ROOT, models=[])
    for name, build, bands in MODELS:
        lods = []
        for lod in range(len(bands) + 1):
            mesh = build(lod)
            fn = f"{name}_lod{lod}.glb"
            write_glb(os.path.join(a.out, fn), mesh, f"{name}_lod{lod}")
            lods.append(dict(glb=fn, triangles=mesh.tris()))
        entry = dict(name=name, lod_bands=bands, lods=lods)
        spec = {"car": CAR, "van": VAN}.get(name)
        if spec:
            entry.update(length=spec["length"], width=spec["width"], height=spec["roof"],
                         seats=[[x, y, z, 0.0, 1.0] for x, y, z in spec["seats"]])
        index["models"].append(entry)
        print(f"  {name:13s} {' / '.join(str(l['triangles']) for l in lods)} triangles")
    with open(os.path.join(a.out, "index.json"), "w") as f:
        json.dump(index, f, indent=1)


if __name__ == "__main__":
    main()
