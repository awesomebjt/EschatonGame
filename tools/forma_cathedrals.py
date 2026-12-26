"""
forma_cathedrals.py  --  six neo-Gothic cathedrals, modelled in Forma at four LODs.

    python3 forma_cathedrals.py [--jobs 6] [--types meridian]        writes assets/models/cathedrals/

Each design is a method of Cathedral, put together from the same parts: walls a bay at a time with a pointed window or
arch in each, piers, buttresses plain and flying, gables with a rose, towers, spires, vaults and an apse. What is solid
(`hard`, `tris`), where one can sit (`pews`), who is there (`people`) and what keeps the daylight off the floor
(`shade`) come out of the same calls, so cathedrals.py and module_seats.py read them from here.

    meridian    twin west towers with spires, a transept, flying buttresses: the French cathedral
    beacon      one great west tower and spire over a hall church, all one height under one roof
    abbey       long and low, a square east end, a tower over the crossing: the English one
    crown       eight great ribs about an octagon, bending in to a lantern: there is no nave
    organ       a front of stepped shafts rising to its middle like an organ's pipes; Deco
    lantern     one tall room of coloured glass between thin buttresses

A module's own coordinates: x across, y along the nave from the west front's face, z up from the pavement. (West is only
where the front is.) Nothing is wider than a bay without being cut, since the engine bends it round the cylinder by the
vertex.

    LOD0   to 110 m   tracery, stained glass, mouldings, crockets; the inside
    LOD1   to 380 m   the openings, plainly; no inside but its floor and piers
    LOD2   to 1.4 km  blocks, with the windows on their faces
    LOD3   beyond
"""

import math
import os
import random
import sys
from contextlib import contextmanager
from functools import lru_cache

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma_bridges as fbr  # noqa: E402
import forma_buildings as fb  # noqa: E402
import forma_kit as kit  # noqa: E402
from forma_bridges import upright  # noqa: E402

PALETTE = [
    (0.20, 0.23, 0.29, 0.0),     # p0 slate
    (0.26, 0.47, 0.38, 0.0),     # p1 copper, gone green
    (0.80, 0.75, 0.66, 0.34),    # p2 the stone inside
    (0.60, 0.54, 0.46, 0.34),    # p3 its ribs and shafts
    (0.36, 0.20, 0.11, 0.30),    # p4 pews
    (0.74, 0.70, 0.62, 0.28),    # p5 the floor's pale stone
    (0.27, 0.23, 0.22, 0.28),    # p6 and its dark
    (0.86, 0.62, 0.20, 0.35),    # p7 gold
    (1.00, 0.84, 0.58, 1.30),    # p8 flames and lamps
    (0.07, 0.15, 0.52, 0.50),    # p9 blue glass
    (0.62, 0.07, 0.08, 0.48),    # p10 red
    (0.88, 0.62, 0.24, 0.50),    # p11 gold
    (0.10, 0.36, 0.24, 0.48),    # p12 green
    (0.17, 0.20, 0.33, 0.22),    # p13 all of it from outside, where it is dark
    (0.30, 0.14, 0.07, 0.0),     # p14 doors
    (0.15, 0.16, 0.18, 0.0),     # p15 lead
]
GLASS = ["p9", "p9", "p9", "p10", "p10", "p11", "p12"]
OUTSIDE = "p13"
NAMES = ["meridian", "beacon", "abbey", "crown", "organ", "lantern"]
HEIGHTS = dict(meridian=102.0, beacon=145.0, abbey=79.0, crown=119.0, organ=110.0, lantern=81.0)      # to the finials, about
LOD_BANDS = [110.0, 380.0, 1400.0]
DOOR_W, DOOR_H = 2.4, 4.2           # the way in, both leaves open
PEW = 1.15                          # from one pew to the next
PEW_SEAT = 0.46
SQ3 = math.sqrt(3.0)
kit.materials(PALETTE)


def arc(hw, spring, n, x0=0.0):
    """The left half of an equilateral arch, from its springing up to the point."""
    return [(x0 + hw - 2 * hw * math.cos(math.radians(60.0 * k / n)), spring + 2 * hw * math.sin(math.radians(60.0 * k / n)))
            for k in range(n + 1)]


def ccw(pts):
    area = sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(pts, pts[1:] + pts[:1]))
    return pts if area > 0 else pts[::-1]


def tidy(pts):
    out = []
    for p in pts:
        if not out or math.dist(p, out[-1]) > 1e-3:
            out.append(p)
    return out[:-1] if math.dist(out[0], out[-1]) < 1e-3 else out


class Cathedral(kit.Kit):
    def __init__(self, name, lod):
        super().__init__(lod)
        self.rng = random.Random(name)
        self.hard, self.tris, self.pews, self.shade = [], [], [], []
        self.stone, self.roofs = "trim", "p0"
        self.glass = GLASS
        getattr(self, name)()

    # -- bookkeeping -------------------------------------------------------------------------------------
    @contextmanager
    def frame(self, x, y, h):
        """Local axes at (x, y), x turned h degrees: a wall's, its outside toward -y."""
        old = self.where
        self.where = (*kit.turn((x, y), old[2], old[:2]), old[2] + h)
        yield
        self.where = old

    def up(self, mat, pts, y0, y1, at=(0.0, 0.0, 0.0), h=0.0):
        """An upright polygon in (x, z), y0 to y1 thick."""
        pts = ccw(tidy(pts))
        self.put(f"u_{mat}_{abs(hash((tuple((round(a, 4), round(b, 4)) for a, b in pts), round(y0, 4), round(y1, 4)))):x}", upright(pts, y0, y1), mat, at, h)

    def solid(self, x0, x1, y0, y1, z0, z1):
        """Something that can't be walked through, in the present frame."""
        h = self.where[2] % 90.0
        p = [kit.turn(q, self.where[2], self.where[:2]) for q in ((x0, y0), (x1, y0), (x1, y1), (x0, y1))]
        if min(h, 90.0 - h) < 0.01:
            xs, ys = [q[0] for q in p], [q[1] for q in p]
            self.hard.append((min(xs), min(ys), z0, max(xs), max(ys), z1))
            return
        for a, b in zip(p, p[1:] + p[:1]):
            self.tris += [((*a, z0), (*b, z0), (*b, z1)), ((*a, z0), (*b, z1), (*a, z1))]
        self.tris += [((*p[0], z1), (*p[1], z1), (*p[2], z1)), ((*p[0], z1), (*p[2], z1), (*p[3], z1))]

    def wall_(self, mat, x0, x1, y0, y1, z0, z1):
        self.bx(mat, x0, x1, y0, y1, z0, z1)
        self.solid(x0, x1, y0, y1, z0, z1)

    def spike(self, mat, r, x, y, z0, z1, segs=4, r1=0.0, turn=None):
        """A cone or pyramid with a flat side to -y."""
        turn = 180.0 / segs + (0.0 if segs % 4 == 0 else 90.0) if turn is None else turn
        self.put(f"s_{mat}_{kit._n(r)}_{kit._n(r1)}_{kit._n(z1 - z0)}_{segs}",
                 f"cone({fb.f(r)}, {fb.f(max(r1, 0.01))}, {fb.f(z1 - z0)}, segs={segs}, z0=0)", mat, (x, y, z0), turn)

    def ring(self, mat, ro, ri, y0, y1, z, x=0.0):
        """A ring standing in the wall."""
        segs = (24, 12, 8, 6)[self.lod]
        self.put(f"r_{mat}_{kit._n(ro)}_{kit._n(ri)}_{kit._n(y1 - y0)}_{segs}",
                 f"pipe({fb.f(ro)}, {fb.f(ri)}, {fb.f(y1 - y0)}, segs={segs}) | rot(90,0,0)", mat, (x, (y0 + y1) / 2, z))

    def disc(self, mat, r, y0, y1, z, x=0.0, segs=None):
        segs = segs or (24, 12, 8, 6)[self.lod]
        self.put(f"d_{mat}_{kit._n(r)}_{kit._n(y1 - y0)}_{segs}", f"cyl({fb.f(r)}, {fb.f(y1 - y0)}, segs={segs}, axis=y, at=(0,0,0))",
                 mat, (x, (y0 + y1) / 2, z))

    # -- a bay of wall --------------------------------------------------------------------------------------
    def bay(self, w, z0, z1, hw, sill, spring, t=0.9, glazed=True, lights=2, inside=True, blind=False, within=False):
        """A wall w wide from z0 to z1 with a pointed opening in it, 2 hw wide, from `sill` up to `spring` and the arch over
        it. Its outer face is at y = 0. Without a sill it is an arch to walk through, `within` the church if both its faces are."""
        lod, o = self.lod, w / 2
        apex = spring + SQ3 * hw
        assert apex < z1 - 0.05 and hw < o, (w, z0, z1, hw, spring, apex)
        through = sill <= z0 + 0.01 and not glazed
        if through:
            self.solid(-o, -hw, 0.0, t, z0, z1)
            self.solid(hw, o, 0.0, t, z0, z1)
            self.solid(-hw, hw, 0.0, t, min(spring + hw, z1 - 0.1), z1)
        else:
            self.solid(-o, o, 0.0, t, z0, z1)
        if lod >= 2 and not through:
            self.bx(self.stone, -o, o, 0.0, t, z0, z1)
            pts = [(-hw, sill), (hw, sill), (hw, spring), (0.0, apex), (-hw, spring)] if lod == 2 else None
            m = "p15" if blind else OUTSIDE
            if pts:
                self.up(m, pts, -0.06, 0.0)
            else:
                self.bx(m, -hw, hw, -0.08, 0.0, sill, spring + hw)
            if not blind:
                self.gleam(hw, sill, spring, -0.12, 0.0)
            return
        n = 7 if lod == 0 else 3
        half = arc(hw, spring, n)
        layers = [(self.stone, 0.0, t)] if lod or not inside else [("p2" if within else self.stone, 0.0, t * 0.55), ("p2", t * 0.55, t)]
        for mat, y0, y1 in layers:
            if sill > z0 + 0.01:
                self.bx(mat, -hw, hw, y0, y1, z0, sill)
            left = [(-o, z0), (-hw, z0), *half, (0.0, z1), (-o, z1)]
            self.up(mat, left, y0, y1)
            self.up(mat, [(-x, z) for x, z in left], y0, y1)
        if lod == 0:                        # a moulding round the arch, outside and in
            r = 0.16
            outer = arc(hw + r, spring, n)
            for side, mat, y0, y1 in ((0, "p3" if within else self.stone, -0.14, 0.02), (1, "p3", t - 0.02, t + 0.12)):
                if side and not inside:
                    continue
                band = [(-hw - r, max(sill, z0)), (-hw, max(sill, z0)), *half, *reversed(outer)]
                self.up(mat, band, y0, y1)
                self.up(mat, [(-x, z) for x, z in band], y0, y1)
        if through:
            return
        g0, g1 = t * 0.42, t * 0.42 + 0.05
        if blind:
            self.up("p15", [(-hw, sill), (hw, sill), *[(-x, z) for x, z in half], *reversed(half)], t * 0.7, t * 0.7 + 0.05)
        elif lod == 1:
            self.up(OUTSIDE, [(-hw, sill), (hw, sill), *[(-x, z) for x, z in half], *reversed(half)], g0, g1)
            self.gleam(hw, sill, spring, g0 - 0.03, g1)
        else:
            self.stained(hw, sill, spring, half, g0, g1, lights)
        if lod == 0 and sill > z0 + 0.3:
            self.bx(self.stone, -hw - 0.25, hw + 0.25, -0.18, 0.05, sill - 0.22, sill)
            for k in range(1, lights):
                x = -hw + 2 * hw * k / lights
                self.bx(self.stone, x - 0.07, x + 0.07, 0.12, t - 0.14, sill, spring)
            if hw > 0.75 and not blind:
                rr = 0.42 * hw
                self.ring(self.stone, rr, rr - 0.13, 0.14, t - 0.16, spring + 0.62 * hw)

    def gleam(self, hw, sill, spring, y0, y1):
        """What is left of the medallions from further off: a panel or a few, which show the window lit at night."""
        n = {1: 3, 2: 2, 3: 1}[self.lod]
        z0, z1 = sill + 0.08 * (spring - sill), spring + 0.6 * hw
        for k in range(n):
            self.seen = getattr(self, "seen", 0) + 1
            a, b = z0 + (z1 - z0) * k / n, z0 + (z1 - z0) * (k + 0.8) / n
            self.bx(("p11", "p10", "p9", "p11", "p12")[self.seen % 5], -0.5 * hw, 0.5 * hw, y0, y1, a, b)

    def stained(self, hw, sill, spring, half, g0, g1, lights):
        """Coloured panes: a border, medallions up each light, and the arch over them."""
        rng = self.rng
        w = 2 * hw / lights
        rows = max(2, round((spring - sill) / 0.85))
        dz = (spring - sill) / rows
        a, b = ("p10", "p9") if rng.random() < 0.2 else ("p9", "p9")
        mid = [c for c in ("p10", "p10", "p11", "p12", "p9") if c != a]
        for k in range(lights):
            x0 = -hw + k * w
            for r in range(rows):
                z = sill + r * dz
                m = a if (r + k) % 2 else b
                self.bx(m, x0, x0 + w, g0, g1, z, z + dz)
                c = mid[(r + 2 * k) % len(mid)]
                self.bx(c, x0 + 0.22 * w, x0 + 0.78 * w, g0 - 0.02, g1 + 0.02, z + 0.2 * dz, z + 0.8 * dz)
                self.bx("p15", x0, x0 + w, g0 - 0.03, g1 + 0.03, z - 0.025, z + 0.025)
        self.up(a, [(-hw, spring), (hw, spring), *[(-x, z) for x, z in half[1:]], *reversed(half[1:-1])], g0, g1)
        self.up(OUTSIDE, [(-hw, sill), (hw, sill), (hw, spring), *[(-x, z) for x, z in half[1:]], *reversed(half[1:-1]), (-hw, spring)], g0 - 0.015, g0)
        self.disc("p11", 0.30 * hw, g0 - 0.02, g1 + 0.02, spring + 0.62 * hw, segs=10)

    # -- buttresses, pinnacles ---------------------------------------------------------------------------------
    def pinnacle(self, x, y, z, w, h):
        lod = self.lod
        if lod == 3:
            return
        self.bx(self.stone, x - w / 2, x + w / 2, y - w / 2, y + w / 2, z, z + 0.38 * h)
        self.spike(self.stone, w * 0.70, x, y, z + 0.36 * h, z + h)
        if lod == 0:
            for s in range(4):              # gablets, and leaves up the edges
                with self.frame(x, y, 90.0 * s):
                    self.up(self.stone, [(-w * 0.55, 0.0), (w * 0.55, 0.0), (0.0, w * 0.95)], -w * 0.58, -w * 0.45, (0.0, 0.0, z + 0.36 * h))
                for q in (0.55, 0.70, 0.84):
                    r = w * 0.55 * (1.0 - (q - 0.36) / 0.64) + 0.03
                    a = math.radians(45.0 + 90.0 * s)
                    cx, cy = x + r * math.cos(a), y + r * math.sin(a)
                    self.bx(self.stone, cx - 0.055, cx + 0.055, cy - 0.055, cy + 0.055, z + q * h, z + q * h + 0.13)
            self.cy(self.stone, 0.10, x, y, z + h - 0.12, z + h + 0.10, 6)

    def buttress(self, w, z, out, pin=0.0):
        """A stepped buttress against the present wall, about x = 0, out toward -y."""
        self.solid(-w / 2, w / 2, -out, 0.02, -0.3, z)
        if self.lod >= 2:
            self.bx(self.stone, -w / 2, w / 2, -out * 0.8, 0.02, -0.3, z)
        else:
            steps = ((1.0, -0.3, 0.42), (0.80, 0.42, 0.74), (0.58, 0.74, 1.0))
            for d, a, b in steps:
                za, zb = (a * z if a > 0 else a), b * z
                self.bx(self.stone, -w / 2, w / 2, -out * d, 0.02, za, zb)
                # The weathering over each step.
                with self.frame(0.0, 0.0, -90.0):
                    self.up(self.stone, [(0.0, zb - 0.02), (out * d, zb - 0.02), (0.0, zb + 0.8 * out * d * 0.5)], -w / 2, w / 2)
        if pin:
            self.pinnacle(0.0, -out * 0.42, z, w * 0.95, pin)

    def flyer(self, x_wall, x_pier, z_wall, z_pier, w=0.7):
        """A flying buttress in the present frame's x-z plane, from a pier (x_pier) up to the wall."""
        s = 1.0 if x_pier > x_wall else -1.0
        L = abs(x_pier - x_wall)
        n = (6, 3, 1, 1)[self.lod]
        under = [(x_wall + s * L * k / n, z_wall - 1.0 + (z_pier - 2.2 - z_wall + 1.0) * (k / n) ** 1.9) for k in range(n + 1)]
        self.up(self.stone, [(x_wall, z_wall), *under, (x_pier, z_pier)], -w / 2, w / 2)

    # -- fronts --------------------------------------------------------------------------------------------------
    def rose(self, r, z, t=0.9):
        """A rose window: its hole is `gable`'s to leave."""
        lod = self.lod
        if lod >= 2:
            self.disc(OUTSIDE, r, -0.07, 0.0, z)
            self.disc("p10", 0.62 * r, -0.10, 0.0, z)
            self.disc("p11", 0.24 * r, -0.13, 0.0, z)
            return
        g0 = t * 0.45
        self.disc("p9" if lod == 0 else OUTSIDE, r, g0, g0 + 0.05, z)
        if lod == 0:
            self.disc(OUTSIDE, r, g0 - 0.015, g0, z)
        else:
            self.disc("p10", 0.55 * r, g0 - 0.03, g0, z)
            self.disc("p11", 0.24 * r, g0 - 0.06, g0, z)
        self.ring(self.stone, r + 0.30, r - 0.04, -0.20, t * 0.5, z)
        n = 12
        if lod == 0:
            self.ring("p3", r + 0.25, r - 0.04, t * 0.5, t + 0.12, z)
            self.ring(self.stone, 0.27 * r, 0.21 * r, 0.05, t - 0.1, z)
            self.ring(self.stone, 0.66 * r, 0.62 * r, 0.05, t - 0.1, z)
            self.disc("p11", 0.21 * r, g0 - 0.02, g0 + 0.07, z, segs=12)
            for k in range(n):
                a = 2 * math.pi * k / n
                for q, rr, m in ((0.0, 0.45, "p10"), (0.5, 0.82, "p9" if k % 2 else "p12"), (0.0, 0.84, "p11")):
                    b = a + q * 2 * math.pi / n
                    self.disc(m, r * (0.10 if rr < 0.6 else 0.095), g0 - 0.02, g0 + 0.07, z + r * rr * math.sin(b), r * rr * math.cos(b), segs=8)
        for k in range(n):
            a = 360.0 * (k + 0.5) / n
            self.put(f"spoke{self.stone}{kit._n(r)}_{k}", f"box({fb.f(r * 0.74)}, {fb.f(t * 0.6)}, 0.14, at=({fb.f(r * 0.62)},{fb.f(t * 0.45)},0), z0=-0.07) | rot(0,{fb.f(a)},0)",
                     self.stone, (0.0, 0.0, z))

    def gable(self, w, z0, eaves, ridge, r=0.0, zr=0.0, t=0.9, finial=True):
        """An end wall from z0 up to a gable, with a hole for a rose of radius r at zr."""
        o = w / 2
        self.solid(-o, o, 0.0, t, z0, eaves)
        layers = [(self.stone, 0.0, t)] if self.lod else [(self.stone, 0.0, t * 0.55), ("p2", t * 0.55, t)]
        outline = [(-o, z0), (o, z0), (o, eaves), (0.0, ridge), (-o, eaves)]
        for m, y0, y1 in layers:
            if r and self.lod < 2:
                k = (24, 12)[self.lod]
                hole = [(r * math.cos(2 * math.pi * q / k), zr + r * math.sin(2 * math.pi * q / k)) for q in range(k)]
                self.put(f"g_{m}_{kit._n(w)}_{kit._n(ridge)}_{kit._n(r)}_{kit._n(y0)}",
                         f"extrude2d({fb.plist(outline)}, {fb.f(-y1)}, {fb.f(-y0)}, holes=[{fb.plist(hole)}]) | rot(90,0,0)", m)
            else:
                self.up(m, outline, y0, y1)
        if r:
            with self.frame(0.0, 0.0, 0.0):
                self.rose(r, zr, t)
        if self.lod < 2:                    # the coping, and leaves along it
            for s in (-1, 1):
                self.up(self.stone, [(0.0, ridge), (0.0, ridge + 0.55), (s * (o + 0.35), eaves + 0.25), (s * (o + 0.35), eaves - 0.30)], -0.30, t + 0.1)
            if self.lod == 0:
                n = max(3, int(math.hypot(o, ridge - eaves) / 1.3))
                for s in (-1, 1):
                    for k in range(1, n):
                        x, z = s * o * (1 - k / n), eaves + (ridge - eaves) * k / n + 0.4
                        self.bx(self.stone, x - 0.11, x + 0.11, -0.05, 0.25, z, z + 0.32)
            if finial:
                self.pinnacle(0.0, t / 2, ridge, 0.6, 2.6)

    def portal(self, z=7.2, orders=4, gabled=True, hw=DOOR_W / 2, front=None):
        """A deep doorway before an opening in the wall of half width hw: arch within arch, under a gable."""
        lod, spring = self.lod, DOOR_H - 0.6
        step, d = 0.42, 0.55
        if lod >= 2:
            self.up("p14", [(-hw - 0.5, 0.0), (hw + 0.5, 0.0), (hw + 0.5, spring), (0.0, spring + SQ3 * (hw + 0.5)), (-hw - 0.5, spring)], -0.10, 0.0)
            if gabled:
                self.up(self.stone, [(-hw - 2.0, z - 3.0), (hw + 2.0, z - 3.0), (0.0, z + 2.2)], -1.0, 0.0)
            return
        n = 6 if lod == 0 else 3
        k0 = orders if lod == 0 else 2
        for k in range(k0):
            f = orders / k0
            a, b = hw + step * f * k, hw + step * f * (k + 1)
            y0 = -d * f * (k + 1) * 0.6
            band = [(-b, -0.2), (-a, -0.2), *arc(a, spring, n), *reversed(arc(b, spring, n))]
            for s in (1, -1):
                self.up(self.stone, [(s * x, zz) for x, zz in band], y0, 0.05)
            for s in (1, -1):
                self.solid(min(s * a, s * b), max(s * a, s * b), y0, 0.0, -0.2, spring)
            if lod == 0:                    # a shaft in each step, with its capital
                for s in (1, -1):
                    self.cy(self.stone, 0.10, s * (a + 0.02), y0 - 0.02, 0.0, spring, 8)
                    self.bx(self.stone, s * (a + 0.02) - 0.15, s * (a + 0.02) + 0.15, y0 - 0.17, y0 + 0.1, spring - 0.25, spring)
        b = hw + step * orders
        top = spring + SQ3 * b
        if gabled:
            y0 = -d * orders * 0.6 - 0.15
            for s in (1, -1):
                self.up(self.stone, [(s * (b + 0.1), spring + 0.6), (s * (b + 1.0), spring + 0.6), (0.0, top + 3.0), (0.0, top + 0.12)]
                        + [(s * abs(x), zz) for x, zz in reversed(arc(b + 0.1, spring + 0.1, n)[1:-1])], y0, y0 + 0.35)
                self.bx(self.stone, min(s * b, s * (b + 1.0)), max(s * b, s * (b + 1.0)), y0, 0.0, -0.2, spring + 0.6)
                self.solid(min(s * b, s * (b + 1.0)), max(s * b, s * (b + 1.0)), y0, 0.0, -0.2, spring + 0.6)
                self.pinnacle(s * (b + 0.5), y0 / 2, spring + 0.6, 0.85, 4.2)
            if lod == 0:
                self.cy(self.stone, 0.12, 0.0, y0 + 0.17, top + 2.9, top + 3.8, 6)
                self.bx(self.stone, -0.4, 0.4, y0 + 0.08, y0 + 0.26, top + 3.35, top + 3.55)
        for s in (-1, 1):                   # the leaves, folded in against the wall
            x = s * (hw - 0.05)
            self.bx("p14", x - 0.04, x + 0.04, 0.9, 0.9 + hw, 0.0, spring + 0.3)
            self.solid(x - 0.04, x + 0.04, 0.9, 0.9 + hw, 0.0, spring + 0.3)

    # -- towers and spires -----------------------------------------------------------------------------------------
    def spire(self, x, y, z0, z1, r, segs=8, mat=None, leaves=True):
        mat = mat or self.stone
        n = {8: 8, 4: 4, 12: 12}[segs] if self.lod < 3 else 4 if segs == 4 else 6
        self.spike(mat, r, x, y, z0, z1, n)
        if self.lod == 0 and leaves:
            H = z1 - z0
            for k in range(segs):
                a = math.radians(360.0 * k / segs + (180.0 / segs))
                m = int(H / 2.4)
                for q in range(1, m):
                    rr = r * (1 - q / m) + 0.05
                    cx, cy = x + rr * math.cos(a), y + rr * math.sin(a)
                    self.bx(mat, cx - 0.13, cx + 0.13, cy - 0.13, cy + 0.13, z0 + H * q / m, z0 + H * q / m + 0.34)
        if self.lod < 2:
            self.cy("p7", 0.07, x, y, z1 - 0.4, z1 + 2.4, 6)
            self.cy("p7", 0.24, x, y, z1 + 0.9, z1 + 1.2, 8, r1=0.05)

    def tower(self, x, y, w, stages, corner=1.5, hollow=True, bays=1, pin=6.0, doors=()):
        """A square tower of stages (z0, z1, half width of its openings, sill, spring, glazed), buttressed at the corners.
        `doors`: sides (0 the front, on round against the clock) whose ground stage is an arch."""
        top = stages[-1][1]
        for s in range(4):
            with self.frame(x, y, 90.0 * s):
                for k, (z0, z1, hw, sill, spring, glazed) in enumerate(stages):
                    bw = (w - 0.02) / bays
                    for b in range(bays):
                        with self.frame(-w / 2 + bw * (b + 0.5) + 0.01, -w / 2, 0.0):
                            if k == 0 and s in doors:
                                self.bay(bw, z0, z1, hw, z0, spring, t=1.2, glazed=False, inside=True)
                            else:
                                self.bay(bw, z0, z1, hw, sill, spring, t=1.2, glazed=True, inside=k == 0, blind=not glazed)
                    if self.lod < 2 and k:
                        self.bx(self.stone, -w / 2 - 0.22, w / 2 + 0.22, -w / 2 - 0.22, -w / 2 + 0.1, z0 - 0.25, z0 + 0.25)
        for sx in (-1, 1):
            for sy in (-1, 1):
                cx, cy = x + sx * w / 2, y + sy * w / 2
                foot = stages[0][0]         # a tower over a crossing stands on its piers
                lo = foot
                sizes = (1.0, 0.85, 0.7) if self.lod < 2 else (0.9,)
                for k, q in enumerate(sizes):
                    zb = foot + (top - foot) * (k + 1) / len(sizes)
                    c = corner * q
                    self.bx(self.stone, cx - c, cx + c, cy - c, cy + c, lo, zb)
                    if k == 0:
                        with self.frame(0.0, 0.0, 0.0):
                            self.solid(cx - c, cx + c, cy - c, cy + c, foot, zb)
                    lo = zb
                if pin:
                    self.pinnacle(cx, cy, top, corner * 1.3, pin)
        self.bx("p15", x - w / 2, x + w / 2, y - w / 2, y + w / 2, top - 0.6, top - 0.1)
        if self.lod < 2:                    # a parapet, pierced
            for s in range(4):
                with self.frame(x, y, 90.0 * s):
                    self.bx(self.stone, -w / 2, w / 2, -w / 2 - 0.12, -w / 2 + 0.25, top - 0.1, top + 0.3)
                    self.bx(self.stone, -w / 2, w / 2, -w / 2 - 0.05, -w / 2 + 0.15, top + 1.1, top + 1.35)
                    n = 9 if self.lod == 0 else 4
                    for k in range(n):
                        q = -w / 2 + corner + (w - 2 * corner) * (k + 0.5) / n
                        self.bx(self.stone, q - 0.10, q + 0.10, -w / 2 - 0.03, -w / 2 + 0.13, top + 0.3, top + 1.1)

    # -- along the nave ------------------------------------------------------------------------------------------------
    def roof(self, a, eaves, ridge, y0, y1, step=7.0, over=0.45):
        """A gabled roof of half width a."""
        s = (ridge - eaves) / a
        n = max(1, round((y1 - y0) / step))
        for k in range(n):
            p, q = y0 + (y1 - y0) * k / n, y0 + (y1 - y0) * (k + 1) / n
            if self.lod:
                self.up(self.roofs, [(-a - over, eaves - s * over), (a + over, eaves - s * over), (0.0, ridge)], p, q)
                continue
            for e in (-1, 1):               # hollow, for the vaults that rise into it
                self.up(self.roofs, [(e * (a + over), eaves - s * over), (0.0, ridge), (0.0, ridge - 0.7), (e * (a + over), eaves - s * over - 0.35)], p, q)
        if self.lod == 0:
            m = int((y1 - y0) / 1.0)
            for k in range(m):              # a cresting along the ridge
                y = y0 + (y1 - y0) * (k + 0.5) / m
                self.bx("p15", -0.03, 0.03, y - 0.28, y + 0.28, ridge - 0.1, ridge + 0.25)
                self.bx("p15", -0.03, 0.03, y - 0.06, y + 0.06, ridge + 0.25, ridge + 0.6)

    def lean_to(self, side, xi, xo, hi, ho, y0, y1, step=7.0):
        n = max(1, round((y1 - y0) / step))
        for k in range(n):
            p, q = y0 + (y1 - y0) * k / n, y0 + (y1 - y0) * (k + 1) / n
            self.up(self.roofs, [(side * xi, hi), (side * (xo + 0.4), ho), (side * (xo + 0.4), ho - 0.4), (side * xi, ho - 0.4)], p, q)

    def vault(self, a, spring, y0, y1, x=0.0, ribs=True, n=None):
        """A pointed vault over a room of half width a, a bay long."""
        if self.lod > 0:
            return
        n = n or 6
        top = spring + SQ3 * a + 0.35
        L = arc(a, spring, n)
        half = [(-a, spring), *L[1:], (0.0, top), (-a, top)]
        for s in (1, -1):
            self.up("p2", [(s * u, v) for u, v in half], y0, y1, (x, 0.0))
        if ribs:
            i = [(u * (1 - 0.25 / a), v - 0.25 * (0.3 + 0.7 * k / n)) for k, (u, v) in enumerate(L)]
            for y in (y0, (y0 + y1) / 2):
                for s in (1, -1):
                    self.up("p3", [(s * u, v) for u, v in L + i[::-1]], y - 0.14, y + 0.14, (x, 0.0))
            self.bx("p3", x - 0.12, x + 0.12, y0, y1, L[-1][1] - 0.22, L[-1][1] + 0.02)
            self.cy("p7", 0.32, x, (y0 + y1) / 2, L[-1][1] - 0.36, L[-1][1] - 0.2, 8)

    def shafts(self, x, y, z, r=0.62):
        """A pier of the arcade with its shafts."""
        if self.lod > 1:
            return
        if self.lod == 1:
            self.cy("p2", r, x, y, 0.0, z, 6)
            return
        self.cy("p2", r, x, y, 0.0, z, 12)
        self.cy("p3", r * 1.35, x, y, 0.0, 0.45, 12, r1=r * 1.15)
        self.cy("p7", r * 1.02, x, y, z - 0.55, z, 12, r1=r * 1.5)
        for k in range(4):
            a = math.radians(45.0 + 90.0 * k)
            self.cy("p3", 0.14, x + r * math.cos(a), y + r * math.sin(a), 0.4, z - 0.5, 6)

    def floor(self, x0, x1, y0, y1, step=3.5):
        """Chequered stone, 2 cm over the pavement."""
        if self.lod > 1:
            return
        nx, ny = max(1, round((x1 - x0) / step)), max(1, round((y1 - y0) / step))
        dx, dy = (x1 - x0) / nx, (y1 - y0) / ny
        for i in range(nx):
            for j in range(ny):
                self.bx("p5" if self.lod else ("p5" if (i + j) % 2 else "p6"), x0 + i * dx, x0 + (i + 1) * dx, y0 + j * dy, y0 + (j + 1) * dy, -0.25, 0.02)

    def pews_(self, x0, x1, y0, y1, busy=0.12):
        """Rows of pews facing +y, either side of an aisle down x = 0."""
        n = int((y1 - y0) / PEW)
        for k in range(n):
            y = y0 + PEW * (k + 0.5)
            for s in (-1, 1):
                a, b = sorted((s * x0, s * x1))
                self.solid(a, b, y - 0.30, y + 0.24, 0.0, PEW_SEAT)
                self.solid(a, b, y - 0.36, y - 0.28, 0.0, 0.95)
                if self.lod == 0:
                    self.bx("p4", a, b, y - 0.24, y + 0.24, PEW_SEAT - 0.06, PEW_SEAT)
                    self.bx("p4", a, b, y - 0.36, y - 0.28, 0.10, 0.95)
                    for e in (a, b - 0.07):
                        self.bx("p4", e, e + 0.07, y - 0.40, y + 0.26, 0.02, 1.02)
                m = int((b - a - 0.3) / 0.62)
                for q in range(m):
                    p = (a + 0.15 + (b - a - 0.3) * (q + 0.5) / m, y + 0.02)
                    self.pews.append((round(p[0], 3), round(p[1], 3), PEW_SEAT, 90.0))
                    if self.rng.random() < busy:
                        self.person(*p, 90.0, PEW_SEAT)

    def altar(self, y, w=2.6):
        """Steps, a table with candles, and a gilded screen behind it."""
        for k in range(3):
            q = 0.6 * (2 - k)
            self.wall_("p5", -w - 0.6 - q, w + 0.6 + q, y - 1.6 - q, y + 2.6, 0.0, 0.17 * (k + 1))
        self.wall_("p3", -w / 2, w / 2, y - 0.5, y + 0.4, 0.5, 1.5)
        if self.lod:
            return
        self.bx("p2", -w / 2 - 0.12, w / 2 + 0.12, y - 0.6, y + 0.5, 1.5, 1.62)
        for k in range(6):
            x = -w / 2 + 0.2 + (w - 0.4) * k / 5
            self.cy("p7", 0.06, x, y + 0.2, 1.62, 1.8, 6)
            self.cy("p2", 0.035, x, y + 0.2, 1.8, 2.25, 6)
            self.cy("p8", 0.03, x, y + 0.2, 2.25, 2.38, 5, r1=0.0)
        for k in range(5):                  # the screen: niches rising to the middle
            x, h = (k - 2) * 1.15, 6.4 - 1.1 * abs(k - 2)
            self.up("p7", [(-0.55, 0.5), (0.55, 0.5), (0.55, h - 1.1), (0.0, h), (-0.55, h - 1.1)], y + 1.9, y + 2.1, (x, 0.0))
            self.up("p10" if k % 2 else "p9", [(-0.38, 1.9), (0.38, 1.9), (0.38, h - 1.5), (0.0, h - 0.8), (-0.38, h - 1.5)], y + 1.84, y + 1.92, (x, 0.0))
            self.spike("p7", 0.12, x + 0.57, y + 2.0, h - 1.2, h + 0.3)

    def lamp(self, x, y, z, top, r=1.5):
        """A ring of lights on a chain."""
        if self.lod:
            return
        self.cy("p15", 0.03, x, y, z, top, 4)
        n = 12
        for k in range(n):
            a = 2 * math.pi * k / n
            cx, cy = x + r * math.cos(a), y + r * math.sin(a)
            with self.frame(cx, cy, math.degrees(a) + 90.0):
                self.bx("p7", -r * 0.27, r * 0.27, -0.05, 0.05, z - 0.05, z + 0.08)
            self.cy("p8", 0.06, cx, cy, z + 0.08, z + 0.32, 6, r1=0.03)
            if k % 3 == 0:
                with self.frame(x, y, math.degrees(a)):
                    self.bx("p7", 0.0, r, -0.03, 0.03, z - 0.03, z + 0.03)

    def under(self, x0, x1, y0, y1, z):
        """A roof over the floor, for the shade map."""
        self.shade.append((x0, y0, x1, y1, z, z))

    def apse(self, a, yc, z1, ridge, sides=5, hw=None, sill=3.2, buttress=2.2, spring=None):
        """Half a regular polygon beyond y = yc, as wide as the nave (half width a), of 2 `sides` to the whole."""
        n = 2 * sides
        w = 2 * a * math.tan(math.pi / n)
        hw = hw or 0.30 * w
        spring = spring or z1 - SQ3 * hw - 1.2
        for k in range(sides):
            th = -90.0 + 180.0 * (k + 0.5) / sides
            c, s = math.cos(math.radians(th)), math.sin(math.radians(th))
            with self.frame(a * s, yc + a * c, 180.0 - th):
                self.bay(w + 0.02, -0.3, z1, hw, sill, spring)
                if self.lod < 2 and buttress and k:
                    with self.frame(w / 2, 0.0, 0.0):
                        self.buttress(1.0, z1 - 2.0, buttress, 5.0)
        r = (a + 0.5) / math.cos(math.pi / n)
        turn = 90.0 + 180.0 / n if sides % 2 else 90.0
        half = f" | rot(0,0,{fb.f(turn)}) | cut(box({fb.f(4 * r)}, {fb.f(2 * r)}, 200, at=(0,{fb.f(-r)},0)))"     # none of it in the nave
        self.put(f"apse_{kit._n(r)}", f"cone({fb.f(r)}, 0.02, {fb.f(ridge - z1)}, segs={n}, z0=0)" + (half if self.lod == 0 else ""), self.roofs, (0.0, yc, z1),
                 0.0 if self.lod == 0 else turn)
        if self.lod == 0:
            self.put(f"apsein_{kit._n(r)}", f"cone({fb.f(r - 0.9)}, 0.3, 3.4, segs={n}, z0=0)" + half, "p2", (0.0, yc, z1 - 1.9))
        if self.lod == 0:                   # what closes the nave's vault over the apse's arch
            self.up("p2", [(-a, z1 - 1.9), (a, z1 - 1.9), (a, z1), (0.0, ridge - 0.9), (-a, z1)], yc, yc + 0.2)
        for k in range(4):
            q = a * (0.95 - 0.2 * k)
            self.floor(-q, q, yc + a * 0.22 * k, yc + a * 0.22 * (k + 1), 4.0)
        self.under(-a * 0.9, a * 0.9, yc, yc + a * 0.75, z1 - 1.0)

    # -- the nave of a church with aisles ----------------------------------------------------------------------------------
    def nave(self, ys, b, wn, wa, ha, hn, ridge, skip=(), flying=5.5, clear=2.6, pin=7.0, doors=()):
        """Bays starting at each of `ys`, b long: nave half width wn, aisles wa wide and ha high, clerestory to hn. `flying`: how
        far out the buttresses' piers stand."""
        xo = wn + wa
        hiroof = ha + 0.62 * wa
        for y in ys:
            m = y + b / 2
            for s in (-1, 1):
                h = 90.0 * s
                with self.frame(s * xo, m, h):           # the aisle's wall
                    self.bay(b, -0.3, ha, 0.24 * b, 2.6, ha - SQ3 * 0.24 * b - 0.9)
                    with self.frame(-b / 2 * s, 0.0, 0.0):
                        if flying:
                            self.solid(-0.6, 0.6, -flying * 0.62, 0.0, -0.3, ha + 3.0)
                            for d, za, zb in ((0.62, -0.3, 0.5 * ha), (0.5, 0.5 * ha, ha + 3.0)) if self.lod < 2 else ((0.55, -0.3, ha + 3.0),):
                                self.bx(self.stone, -0.6, 0.6, -flying * d, 0.0, za, zb)
                            self.pinnacle(0.0, -flying * 0.36, ha + 3.0, 1.15, pin)
                        else:
                            self.buttress(1.1, ha - 0.8, 1.7, pin * 0.6)
                # The arcade, and the clerestory over it.
                with self.frame(s * wn, m, h):
                    if self.lod < 2:
                        top = hiroof + 0.4
                        self.bay(b, 0.0, top, 0.35 * b, 0.0, min(ha - 1.2, top - 0.3) - SQ3 * 0.35 * b, t=0.9, glazed=False, within=True)
                    self.bay(b, hiroof + 0.4, hn, 0.27 * b, hiroof + 1.4, hn - 0.9 - SQ3 * 0.27 * b)
                    if self.lod < 2 and not flying:
                        self.bx(self.stone, b / 2 - 0.4, b / 2 + 0.4, -0.5, 0.0, hiroof, hn + 0.3)
                self.shafts(s * (wn - 0.45), y, ha - 1.0 - SQ3 * 0.35 * b + 0.1)
                self.lean_to(s, wn, xo, hiroof, ha, y, y + b)
                self.vault(wa / 2, ha - SQ3 * wa / 2 - 0.5, y, y + b, s * (wn + wa / 2 - 0.45), ribs=False, n=4)
                if flying:
                    with self.frame(0.0, y, 0.0):
                        self.flyer(s * wn, s * (xo + flying * 0.36), hn - 2.0, ha + 3.4)
                        if self.lod < 2:
                            self.flyer(s * wn, s * (xo + flying * 0.36), hn - 7.0, ha - 0.2 + 1.0, 0.6)
                self.floor(*sorted((s * wn, s * (xo - 0.1))), y, y + b)
                if self.lod < 2:
                    self.bx(self.stone, *sorted((s * wn, s * (wn + 0.35))), y, y + b, hn - 0.35, hn + 0.25)
                self.under(*sorted((s * wn, s * (xo - 0.6))), y, y + b, ha - 0.6)
            self.vault(wn - 0.3, hn - SQ3 * (wn - 0.3) + 4.6 if hn - SQ3 * (wn - 0.3) + 4.6 < hn - 4 else hn - 6.0, y, y + b)
            self.floor(-wn, wn, y, y + b)
            self.under(-wn, wn, y, y + b, hn - 0.5)

    def crossing(self, yc, w, wn, wa, xt, ha, hn, ridge, hiroof, r=3.0):
        """Transepts w wide about yc, out to x = ±xt, as high as the nave."""
        self.floor(-xt + 0.4, xt - 0.4, yc - w / 2, yc + w / 2)
        spring = hn - SQ3 * (wn - 0.3) + 4.6
        self.vault(wn - 0.3, spring if spring < hn - 4 else hn - 6.0, yc - w / 2, yc + w / 2)
        for s in (-1, 1):
            with self.frame(s * xt, yc, 90.0 * s):
                self.gable(w, 7.0 if self.lod < 2 else -0.3, hn, ridge, r, hn - r - 0.8)
                n = 3
                bw = w / n
                for k in range(n if self.lod < 2 else 0):
                    with self.frame(-w / 2 + bw * (k + 0.5), 0.0, 0.0):
                        self.bay(bw, -0.3, 7.0, 0.30 * bw, 1.6, 4.0, lights=1)
                for e in (-1, 1):
                    with self.frame(e * (w / 2 - 0.3), 0.0, 0.0):
                        self.buttress(1.4, hn - 1.0, 2.2, 7.5)
            L = xt - wn
            for e in (-1, 1):
                m = max(1, round(L / 7.0))
                bw = L / m
                for k in range(m):
                    x = s * (wn + bw * (k + 0.5))
                    low = -0.3 if x * s > wn + 7.4 else hiroof      # over the aisle it starts at the aisle's roof
                    with self.frame(x, yc + e * w / 2, 180.0 if e > 0 else 0.0):
                        self.bay(bw, low, hn, 0.24 * bw, max(low, 0.0) + 2.6, hn - 1.0 - SQ3 * 0.24 * bw)
                    if low > 0 and self.lod < 2:        # and under it an arch into the aisle
                        with self.frame(s * (wn + wa / 2), yc + e * w / 2, 180.0 if e > 0 else 0.0):
                            self.bay(wa, 0.0, low, 0.36 * wa, 0.0, ha - 1.2 - SQ3 * 0.36 * wa, glazed=False, within=True)
                        a, b = sorted((s * (wn + wa), s * (wn + bw)))
                        ya, yb = sorted((yc + e * w / 2, yc + e * (w / 2 - 0.45)))
                        yi, yj = sorted((yc + e * (w / 2 - 0.45), yc + e * (w / 2 - 0.9)))
                        self.wall_(self.stone, a, b, ya, yb, -0.3, low)
                        self.wall_("p2", a, b, yi, yj, -0.3, low)
                if self.lod < 2:                        # the crossing's piers, over the walls' ends
                    for a, b, c, d in ((wn - 1.3, wn - 0.02, -0.7, 1.3), (wn - 1.3, wn + 0.6, 0.02, 1.3)):
                        self.wall_("p2", *sorted((s * a, s * b)), *sorted((yc + e * (w / 2 - c), yc + e * (w / 2 - d))), 0.0, hn - 0.3)
            with self.frame(0.0, 0.0, 0.0):
                n = max(1, round((xt + 0.0) / 7.0))
                with self.frame(0.0, yc, 90.0 * s):
                    # Its roof, run out from the crossing along the frame's -y.
                    if self.lod:
                        self.roof(w / 2, hn, ridge, -xt, 0.0)
                    else:                   # to the nave's roof, and on only where it is over that
                        self.roof(w / 2, hn, ridge, -xt, -wn)
                        steps = 7
                        for k in range(steps):
                            u0, u1 = wn * (k + 1) / steps, wn * k / steps
                            v = (w / 2) * u0 / wn
                            z = ridge - (ridge - hn) * u0 / wn
                            for e in (-1, 1):
                                self.up(self.roofs, [(e * v, z), (0.0, ridge), (0.0, ridge - 0.5), (e * v, z - 0.5)], -u0, -u1)
                    for k in range(n):
                        self.vault(w / 2 - 0.4, hn - 6.0 if w < 9 else hn - SQ3 * (w / 2 - 0.4) + 4.0, -xt + 0.9 + (xt - wn - 0.9) * k / n, -xt + 0.9 + (xt - wn - 0.9) * (k + 1) / n,
                                   ribs=True)
            self.under(*sorted((s * wn, s * (xt - 0.7))), yc - w / 2 + 0.5, yc + w / 2 - 0.5, hn - 0.5)
        self.under(-wn, wn, yc - w / 2, yc + w / 2, hn - 0.5)

    def fleche(self, x, y, z, h, w=2.6):
        """A small spire on the ridge."""
        self.bx("p15", x - w / 2, x + w / 2, y - w / 2, y + w / 2, z - 3.0, z + 1.5)
        if self.lod < 2:
            for s in range(8):
                a = math.radians(45.0 * s + 22.5)
                self.bx("p15", x + 0.48 * w * math.cos(a) - 0.1, x + 0.48 * w * math.cos(a) + 0.1, y + 0.48 * w * math.sin(a) - 0.1, y + 0.48 * w * math.sin(a) + 0.1, z + 1.5, z + 6.0)
        self.spike("p15", w * 0.62, x, y, z + (5.9 if self.lod < 2 else 1.4), z + h, 8 if self.lod < 3 else 4)
        if self.lod < 2:
            self.cy("p7", 0.06, x, y, z + h - 0.4, z + h + 1.8, 6)

    # -- the six ---------------------------------------------------------------------------------------------------------
    def meridian(self):
        b, wn, wa, ha, hn, ridge = 7.0, 6.5, 6.5, 12.5, 29.0, 40.0
        tw = 11.0
        for s in (-1, 1):
            self.tower(s * 9.0, tw / 2 + 0.6, tw, [(-0.3, 13.0, 1.9, 0.0, 6.0, True), (13.0, 31.0, 1.7, 16.0, 25.0, True), (31.0, 56.0, 1.5, 34.0, 50.0, False)],
                       doors=(1, 2) if s < 0 else (3, 2))
            self.spire(s * 9.0, tw / 2 + 0.6, 56.0, 96.0 if s < 0 else 99.0, 5.0)
        # Between the towers: the great door, a rose, a gallery and a gable.
        w = 7.0
        with self.frame(0.0, 0.6, 0.0):
            self.bay(w, -0.3, 13.0, DOOR_W / 2, -0.3, DOOR_H - 0.6, glazed=False)
            self.portal()
            self.gable(w, 13.0, 30.0, 38.0, 2.9, 21.5)
            if self.lod < 2:
                for k in range(7):
                    self.bx(self.stone, -3.0 + k - 0.12, -3.0 + k + 0.12, -0.45, -0.2, 13.4, 16.4)
                self.bx(self.stone, -w / 2, w / 2, -0.6, 0.0, 16.4, 16.9)
                self.bx(self.stone, -w / 2, w / 2, -0.6, 0.0, 12.9, 13.4)
        self.floor(-3.5, 3.5, 1.4, 12.2)
        for s in (-1, 1):
            self.floor(*sorted((s * 3.5, s * 13.3)), 1.8, 12.2)
        self.under(-14.0, 14.0, 1.5, 12.2, 26.0)
        y0 = 12.2
        first = [y0 + b * k for k in range(6)]
        yc = first[-1] + b + 6.5
        self.nave(first, b, wn, wa, ha, hn, ridge)
        choir = [yc + 6.5 + b * k for k in range(3)]
        self.nave(choir, b, wn, wa, ha, hn, ridge)
        hi = ha + 0.62 * wa
        self.crossing(yc, 13.0, wn, wa, 22.0, ha, hn, ridge, hi)
        ye = choir[-1] + b
        self.roof(wn, hn, ridge, 7.0, ye + 0.1)
        self.close_aisles(ye, wn, wa, ha, hi)
        self.apse(wn, ye, hn, ridge)
        self.fleche(0.0, yc, ridge, 26.0)
        self.pews_(1.3, 5.6, y0 + 2.0, first[-1] + b - 1.0)
        self.altar(ye + 0.5)
        for y in first[1::2]:
            self.lamp(0.0, y, 8.5, hn - 1.5)
        self.crowd(y0, ye, wn, wa)

    def close_aisles(self, y, wn, wa, ha, hi):
        """The aisles' ends, facing +y."""
        for s in (-1, 1):
            with self.frame(s * (wn + wa / 2), y, 180.0):
                self.bay(wa + 0.05, -0.3, ha, 0.24 * wa, 2.8, ha - SQ3 * 0.24 * wa - 1.0)
                self.up(self.stone, [(-s * wa / 2 * -1.0, ha), (s * wa / 2 * -1.0, ha), (s * wa / 2, hi)], 0.0, 0.9)

    def crowd(self, y0, y1, wn, wa):
        """Visitors in the aisles, looking up."""
        for k in range(9):
            s = -1 if k % 2 else 1
            y = y0 + (y1 - y0) * (k + 0.5) / 9 + self.rng.uniform(-1.0, 1.0)
            self.person(s * (wn + wa * 0.5 - 0.4 + self.rng.uniform(-0.6, 0.6)), y, self.rng.uniform(0.0, 360.0))

    def beacon(self):
        self.stone, self.roofs = "roof", "p1"
        b, wn, wa, hn, ridge = 7.5, 6.0, 7.5, 24.0, 47.0
        xo = wn + wa
        tw = 15.0
        self.tower(0.0, tw / 2 + 0.6, tw, [(-0.3, 22.0, 2.3, 0.0, 9.0, True), (22.0, 46.0, 2.0, 26.0, 39.0, True), (46.0, 70.0, 2.2, 49.0, 63.0, False)],
                   corner=2.0, doors=(0, 2), pin=13.0)
        with self.frame(0.0, 0.6, 0.0):
            self.portal(9.5, 5, hw=2.3)
        cy = tw / 2 + 0.6
        # The octagon, and the spire.
        r = 6.2
        for s in range(8):
            with self.frame(0.0, cy, 45.0 * s):
                w = 2 * r * math.tan(math.pi / 8)
                with self.frame(0.0, -r, 0.0):
                    self.bay(w, 70.0, 88.0, 1.1, 72.0, 82.0, t=0.7, inside=False, blind=True)
                    with self.frame(w / 2, 0.0, 22.5):
                        self.pinnacle(0.0, 0.0, 88.0, 0.9, 6.0)
        self.spire(0.0, cy, 88.0, 142.0, r / math.cos(math.pi / 8))
        self.floor(-6.3, 6.3, 1.9, 15.0)
        self.under(-6.0, 6.0, 1.9, 15.0, 19.0)
        y0 = tw + 0.6
        # Beside the tower the front goes on as the aisles' ends.
        for s in (-1, 1):
            with self.frame(s * (tw / 2 + (xo - tw / 2) / 2), y0 + 0.1, 0.0):
                self.bay(xo - tw / 2 + 0.05, -0.3, hn, 1.3, 4.0, 15.0)
        ys = [y0 + b * k for k in range(8)]
        for y in ys:
            for s in (-1, 1):
                with self.frame(s * xo, y + b / 2, 90.0 * s):
                    self.bay(b, -0.3, hn, 1.75, 3.0, 17.4, lights=3)
                    with self.frame(-b / 2 * s, 0.0, 0.0):
                        self.buttress(1.3, hn - 1.5, 2.6, 8.0)
                if self.lod < 2:
                    self.solid(s * wn - 0.7, s * wn + 0.7, y - 0.7, y + 0.7, 0.0, 12.0)
                    self.shafts(s * wn, y, 14.5, 0.75)
                self.vault(wa / 2, hn - SQ3 * wa / 2 - 1.2, y, y + b, s * (wn + wa / 2 - 0.2))
                self.floor(*sorted((s * wn, s * (xo - 0.1))), y, y + b, 3.75)
            self.vault(wn - 0.2, hn - SQ3 * wn + 0.6, y, y + b)
            self.floor(-wn, wn, y, y + b, 3.75)
            self.under(-xo + 0.6, xo - 0.6, y, y + b, hn - 0.8)
        ye = ys[-1] + b
        self.roof(xo, hn, ridge, y0, ye, 7.5)
        with self.frame(0.0, ye, 180.0):
            self.gable_end(xo, wn, hn, ridge)
        for s in (-1, 1):
            with self.frame(s * (wn + wa / 2), ye, 180.0):
                self.bay(wa + 0.05, -0.3, hn, 1.5, 3.0, 17.4)
        self.apse(wn, ye, hn - 1.0, hn + 13.0)
        self.pews_(1.4, 5.0, y0 + 3.0, ye - 8.0)
        self.altar(ye + 0.2)
        for y in ys[1::2]:
            self.lamp(0.0, y, 8.0, hn - 1.2)
        self.crowd(y0, ye, wn, wa)

    def gable_end(self, a, open_, eaves, ridge):
        """Only the triangle over the eaves (the walls below are others')."""
        self.up(self.stone, [(-a, eaves - 0.6), (a, eaves - 0.6), (a, eaves), (0.0, ridge), (-a, eaves)], 0.0, 0.8)
        if self.lod < 2:
            for s in (-1, 1):
                self.up(self.stone, [(0.0, ridge), (0.0, ridge + 0.55), (s * (a + 0.35), eaves + 0.25), (s * (a + 0.35), eaves - 0.30)], -0.30, 0.9)

    def abbey(self):
        b, wn, wa, ha, hn, ridge = 7.0, 5.8, 5.6, 10.5, 22.5, 30.5
        xo = wn + wa
        hi = ha + 0.62 * wa
        # A screen across the whole front, higher than what is behind it, with a turret at each end.
        n, W = 5, 34.0
        bw = W / n
        for k in range(n):
            x = -W / 2 + bw * (k + 0.5)
            with self.frame(x, 0.6, 0.0):
                if k == 2:
                    self.bay(bw, -0.3, 12.0, DOOR_W / 2, -0.3, DOOR_H - 0.6, glazed=False)
                    self.portal()
                else:
                    self.bay(bw, -0.3, 12.0, 1.5, 3.0, 7.0, blind=abs(k - 2) == 2)
                if k == 2:
                    self.bay(bw, 12.0, 25.0, 2.4, 13.5, 18.5, lights=4)
                else:
                    self.bay(bw, 12.0, 21.0, 1.5, 13.5, 17.0, blind=True)
                if self.lod < 2:
                    self.bx(self.stone, -bw / 2, bw / 2, -0.25, 0.05, 11.7, 12.3)
                    if self.lod == 0 and k != 2:        # a row of niches
                        for q in range(5):
                            u = -bw / 2 + bw * (q + 0.5) / 5
                            self.up(self.stone, [(u - 0.5, 9.8), (u - 0.36, 9.8), (u, 10.9), (u + 0.36, 9.8), (u + 0.5, 9.8), (u, 11.5)], -0.22, 0.02)
                if k:
                    with self.frame(-bw / 2, 0.0, 0.0):
                        self.buttress(1.1, 20.0, 1.6, 5.5)
        with self.frame(0.0, 0.6, 0.0):
            self.gable(bw, 25.0, 26.0, 33.0)
        for s in (-1, 1):
            x = s * W / 2
            self.tower(x, 3.2, 5.2, [(-0.3, 12.0, 0.9, 2.5, 8.0, False), (12.0, 23.0, 0.9, 14.0, 19.0, False), (23.0, 33.0, 0.9, 25.0, 29.5, False)], corner=0.8, pin=4.0)
            self.spire(x, 3.2, 33.0, 47.0, 2.7)
        self.floor(-xo, xo, 1.4, 4.0)
        y0 = 4.0
        first = [y0 + b * k for k in range(8)]
        w = 13.0
        yc = first[-1] + b + w / 2
        choir = [yc + w / 2 + b * k for k in range(4)]
        self.nave(first, b, wn, wa, ha, hn, ridge, flying=0)
        self.nave(choir, b, wn, wa, ha, hn, ridge, flying=0)
        self.crossing(yc, w, wn, wa, 23.0, ha, hn, ridge, hi, 2.6)
        ye = choir[-1] + b
        self.roof(wn, hn, ridge, 1.5, ye - 0.2)
        # The east end: one wall that is nearly all window.
        with self.frame(0.0, ye, 180.0):
            self.bay(2 * wn + 0.02, -0.3, hn, 4.3, 5.0, 12.5, lights=7)
            self.gable(2 * wn, hn, hn + 0.1, ridge)
            for s in (-1, 1):
                with self.frame(s * wn, 0.0, 0.0):
                    self.buttress(1.4, hn, 2.2, 7.0)
        self.close_aisles(ye, wn, wa, ha, hi)
        # The tower over the crossing.
        self.tower(0.0, yc, 2 * wn + 0.6, [(hn - 1.0, 44.0, 1.25, 33.0, 39.5, True), (44.0, 66.0, 1.3, 47.0, 60.0, False)], corner=1.3, bays=2, pin=12.0)
        self.pews_(1.3, 4.9, y0 + 3.0, first[-1] + b - 1.0)
        self.altar(ye - 7.0)
        for y in first[1::2]:
            self.lamp(0.0, y, 7.5, hn - 1.3)
        self.crowd(y0, ye, wn, wa)

    def crown(self):
        R, cy = 25.0, 32.0
        n = 8
        w = 2 * R * math.tan(math.pi / n)
        for s in range(n):
            with self.frame(0.0, cy, 45.0 * s):
                with self.frame(0.0, -R, 0.0):
                    if s == 0:
                        for k in (-1, 1):
                            with self.frame(k * w / 3, 0.0, 0.0):
                                self.bay(w / 3, -0.3, 15.0, 1.7, 2.2, 9.0)
                        self.bay(w / 3, -0.3, 15.0, DOOR_W / 2, -0.3, DOOR_H - 0.6, glazed=False)
                        self.portal(8.4, 4)
                    else:
                        for k in (-1, 0, 1):
                            with self.frame(k * w / 3, 0.0, 0.0):
                                self.bay(w / 3, -0.3, 15.0, 2.1, 2.2, 9.5)
                    if self.lod < 2:
                        for k in range(3):
                            with self.frame((k - 1) * w / 3, 0.0, 0.0):
                                self.up(self.stone, [(-w / 6, 14.9), (w / 6, 14.9), (0.0, 19.5)], -0.1, 0.7)
                # The roof's leaf between two ribs, in rings of glass and copper.
                rings = [(R, 15.0), (18.5, 27.0), (13.0, 39.0), (8.6, 50.0), (6.2, 58.0)]
                for k, ((r0, z0), (r1, z1)) in enumerate(zip(rings, rings[1:])):
                    self.leaf(r0, z0, r1, z1, "p1" if k in (0, 2) else OUTSIDE)
                    if self.lod == 0:
                        self.leaf(r0 - 0.25, z0, r1 - 0.25, z1, "p2" if k in (0, 2) else ("p9", "p10", "p9") if s % 2 else ("p10", "p9", "p10"), False)
                        self.leafribs(r0 - 0.35, z0, r1 - 0.35, z1, "p3")
            # The ribs stand at the corners, and lean in to the lantern.
            with self.frame(0.0, cy, 45.0 * s + 22.5 - 90.0):
                c = math.cos(math.pi / n)
                rim = [(R / c + 3.6, -0.3), (R / c + 3.0, 14.0), (18.5 / c + 3.4, 29.0), (13.0 / c + 2.9, 42.0), (8.6 / c + 2.3, 54.0), (6.2 / c + 1.8, 66.0), (6.2 / c + 1.2, 74.0)]
                ins = [(6.2 / c - 0.2, 74.0), (6.2 / c - 0.2, 58.0), (8.6 / c - 0.3, 50.0), (13.0 / c - 0.3, 39.0), (18.5 / c - 0.3, 27.0), (R / c - 0.3, 15.0), (R / c - 0.3, -0.3)]
                # Cut across, so that no piece is hollow-backed.
                ins = ins[::-1]
                for k in range(len(rim) - 1):
                    self.up(self.stone, [rim[k], rim[k + 1], ins[k + 1], ins[k]], -0.7, 0.7)
                self.solid(R / c - 0.3, R / c + 3.4, -0.7, 0.7, -0.3, 14.0)
                self.pinnacle(R / c + 2.2, 0.0, 14.6, 1.3, 9.0)
                self.pinnacle(6.2 / c + 0.6, 0.0, 74.0, 1.0, 9.0)
        # The lantern.
        r = 6.0
        lw = 2 * r * math.tan(math.pi / n)
        for s in range(n):
            with self.frame(0.0, cy, 45.0 * s):
                with self.frame(0.0, -r, 0.0):
                    self.bay(lw, 57.0, 76.0, 1.5, 59.0, 71.0, t=0.6, inside=False)
        self.spire(0.0, cy, 76.0, 116.0, r / math.cos(math.pi / n), 8)
        # Inside: rings of floor and pews round a middle altar.
        for k in range(-4, 5):
            q = min(R, (R * (1 + math.sqrt(0.5))) - R * 0.0 - abs((k + (0.5 if k < 0 else -0.5 if k > 0 else 0)) * 5.4)) if k else R
            half = R if abs(k * 5.4) + 2.7 <= R * math.tan(math.pi / n) else R - (abs(k * 5.4) + 2.7 - R * math.tan(math.pi / n))
            self.floor(-half, half, cy + k * 5.4 - 2.7, cy + k * 5.4 + 2.7, 5.4)
            self.under(-half + 1.0, half - 1.0, cy + k * 5.4 - 2.7, cy + k * 5.4 + 2.7, 14.0)
        for s in range(3):
            with self.frame(0.0, cy, (-90.0, 0.0, 90.0)[s]):
                self.pews_(1.3, 7.0, -19.0, -7.0)
        with self.frame(0.0, cy, 0.0):
            self.altar(1.0, 3.0)
        self.lamp(0.0, cy, 13.0, 57.0, 4.0)
        for k in range(8):
            a = math.radians(45.0 * k + 22.5)
            self.person(20.5 * math.sin(a), cy + 20.5 * math.cos(a), self.rng.uniform(0.0, 360.0))

    def leaf(self, r0, z0, r1, z1, mat, ribs=True):
        """One flat face of an octagonal cone, in the present frame's middle, from radius r0 at z0 to r1 at z1."""
        t = math.tan(math.pi / 8)
        a, b = r0 * t, r1 * t
        L = math.hypot(r0 - r1, z1 - z0)
        tilt = math.degrees(math.atan2(r0 - r1, z1 - z0))
        cut = 3 if self.lod < 2 else 1
        for k in range(cut):
            p, q = -1 + 2.0 * k / cut, -1 + 2.0 * (k + 1) / cut
            pts = ccw([(a * p, 0.0), (a * q, 0.0), (b * q, L), (b * p, L)])
            m = mat if isinstance(mat, str) else mat[k]
            self.put(f"leaf_{m}_{kit._n(r0)}_{kit._n(z0)}_{k}_{cut}", upright(pts, -0.12, 0.12) + f" | rot({fb.f(-tilt)},0,0) | move(0,{fb.f(-r0)},{fb.f(z0)})", m)
        if self.lod == 0 and ribs:
            self.leafribs(r0, z0, r1, z1, self.stone)

    def leafribs(self, r0, z0, r1, z1, mat):
        t = math.tan(math.pi / 8)
        a, b = r0 * t, r1 * t
        L, tilt = math.hypot(r0 - r1, z1 - z0), math.degrees(math.atan2(r0 - r1, z1 - z0))
        for q in (-1 / 3, 1 / 3):
            pts = ccw([(a * q - 0.12, 0.0), (a * q + 0.12, 0.0), (b * q + 0.12, L), (b * q - 0.12, L)])
            self.put(f"leafrib_{mat}_{kit._n(r0)}_{kit._n(z0)}_{kit._n(q)}", upright(pts, -0.3, 0.2) + f" | rot({fb.f(-tilt)},0,0) | move(0,{fb.f(-r0)},{fb.f(z0)})", mat)

    def organ(self):
        self.stone, self.roofs = "trim", "p15"
        b, wn, hn, ridge = 7.0, 9.0, 27.0, 38.0
        # The front: shafts stepping up to the middle.
        m = 11
        p = 2.3
        for k in range(-m, m + 1):
            q = abs(k)
            if q == 0:
                continue
            x = k * p * 0.82
            h = 90.0 * math.exp(-0.30 * q) + 8.0
            d = 7.5 - 0.5 * q
            w = p * 0.74
            if q == 1:
                self.wall_(self.stone, x - w / 2 - 0.05 * (k > 0), x + w / 2 + 0.05 * (k < 0), 1.0 - d * 0.0, 9.0, -0.3, h)
            else:
                self.wall_(self.stone, x - w / 2, x + w / 2, 1.2 + 0.32 * q, 9.0, -0.3, h)
            self.spike(self.stone, w * 0.70, x, 1.2 + 0.32 * q + w / 2, h, h + 3.4 + 0.25 * (m - q))
            if self.lod < 2:                # what stands between two of them, set back
                xb = (q - 0.5) * p * 0.82 * (1 if k > 0 else -1)
                if q > 1:
                    self.wall_("p2" if False else self.stone, xb - 0.4, xb + 0.4, 2.4 + 0.32 * q, 9.0, -0.3, h * 1.04)
                if self.lod == 0:
                    self.bx(OUTSIDE, xb - 0.16, xb + 0.16, 2.33 + 0.32 * q, 2.42 + 0.32 * q, 4.0, h * 0.92) if q > 1 else None
        # The middle: a tower as wide as the door, with a crown.
        with self.frame(0.0, 1.0, 0.0):
            self.bay(3.0, -0.3, 11.0, DOOR_W / 2, -0.3, DOOR_H - 0.6, t=1.4, glazed=False)
            self.portal(7.6, 3)
            self.bay(3.0, 11.0, 74.0, 0.75, 12.5, 70.0, t=1.4, lights=1)
        self.wall_(self.stone, -1.9, 1.9, 2.4, 9.0, 11.0, 86.0)
        for k, (hw, z0, z1) in enumerate(((1.5, 86.0, 92.0), (1.0, 92.0, 97.0))):
            self.bx(self.stone, -hw, hw, 4.2 - hw, 4.2 + hw + 1.0, z0, z1)
        self.spike("p7", 1.2, 0.0, 4.7, 97.0, 110.0)
        self.floor(-1.4, 1.4, 1.0, 9.0, 2.0)
        for s in (-1, 1):
            self.solid(min(s * 1.3, s * 1.9), max(s * 1.3, s * 1.9), 1.0, 9.0, -0.3, 11.0)
        self.under(-1.4, 1.4, 2.0, 9.0, 10.9)
        # The nave: one room, its walls all fins and tall glass.
        ys = [9.0 + b * k for k in range(9)]
        for y in ys:
            for s in (-1, 1):
                with self.frame(s * wn, y + b / 2, 90.0 * s):
                    self.bay(b, -0.3, hn, 1.55, 3.2, 21.5, lights=3)
                    for u in (-b / 2 * s,):
                        with self.frame(u, 0.0, 0.0):
                            self.wall_(self.stone, -0.55, 0.55, -2.4, 0.02, -0.3, 17.0)
                            self.bx(self.stone, -0.40, 0.40, -1.6, 0.02, 17.0, 24.0)
                            self.bx(self.stone, -0.28, 0.28, -0.9, 0.02, 24.0, hn + 3.0)
                            if self.lod < 3:
                                self.spike(self.stone, 0.42, 0.0, -0.45, hn + 3.0, hn + 6.0)
                if self.lod == 0:
                    self.bx("p3", *sorted((s * (wn - 1.3), s * (wn - 0.85))), y - 0.3, y + 0.3, 0.0, hn - 9.0)
            self.vault(wn - 0.9, hn - SQ3 * (wn - 0.9) + 5.5, y, y + b, n=8)
            self.floor(-wn, wn, y, y + b)
            self.under(-wn + 0.4, wn - 0.4, y, y + b, hn - 0.6)
        ye = ys[-1] + b
        with self.frame(0.0, 9.0, 0.0):
            for s in (-1, 1):
                with self.frame(s * (wn / 2 + 0.7), 0.0, 0.0):
                    self.wall_("p2", -wn / 2 + 0.7, wn / 2 - 0.7, 0.0, 0.3, -0.3, hn)
        if self.lod == 0:                   # and a real one inside, over the door
            for k in range(-9, 10):
                self.cy("p7" if k % 2 else "p6", 0.26, k * 0.62, 9.9, 7.0, 16.5 - 0.09 * k * k, 8)
            self.bx("p4", -6.6, 6.6, 9.3, 11.4, 5.4, 7.0)
        self.roof(wn, hn, ridge, 9.0, ye)
        self.apse(wn, ye, hn - 1.0, hn + 10.0, 5, sill=4.0)
        with self.frame(0.0, ye, 180.0):
            self.gable_end(wn, wn, hn, ridge)
        self.pews_(1.4, 7.2, 14.0, ye - 7.0)
        self.altar(ye + 1.0, 3.2)
        for y in ys[2::2]:
            for s in (-1, 1):
                self.lamp(s * 4.4, y, 8.5, hn - 4.0, 1.1)
        for k in range(6):
            self.person((-1) ** k * 0.6, 11.8 + 1.7 * k, 90.0 + self.rng.uniform(-40.0, 40.0))

    def lantern(self):
        self.stone, self.roofs = "roof", "p0"
        b, wn, hn, ridge = 5.2, 7.6, 34.0, 48.0
        n = 10
        with self.frame(0.0, 0.8, 0.0):
            w = 2 * wn
            for k in (-1, 0, 1):
                with self.frame(k * w / 3, 0.0, 0.0):
                    if k:
                        self.bay(w / 3, -0.3, 10.5, 1.15, 2.2, 6.0)
                    else:
                        self.bay(w / 3, -0.3, 10.5, DOOR_W / 2, -0.3, DOOR_H - 0.6, glazed=False)
                        self.portal(7.6, 3)
            self.gable(w, 10.5, hn, ridge, 5.6, 21.5)
        for s in (-1, 1):                   # a slender turret at each corner of the front
            x = s * (wn + 1.0)
            self.wall_(self.stone, x - 1.6, x + 1.6, 0.0, 3.2, -0.3, 40.0)
            if self.lod < 2:
                for z in (10.5, 22.0, 33.0, 40.0):
                    self.bx(self.stone, x - 1.8, x + 1.8, -0.2, 3.4, z - 0.25, z + 0.25)
                for z0, z1 in ((13.0, 20.0), (24.5, 31.0), (34.5, 38.8)):
                    self.bx("p15", x - 0.35, x + 0.35, -0.04, 0.02, z0, z1)
            for q in range(4):
                self.pinnacle(x + (1 if q % 2 else -1) * 1.35, 1.6 + (1 if q > 1 else -1) * 1.35, 40.0, 0.7, 5.0)
            self.spire(x, 1.6, 40.0, 63.0, 1.7)
        ys = [1.6 + b * k for k in range(n)]
        for y in ys:
            for s in (-1, 1):
                with self.frame(s * wn, y + b / 2, 90.0 * s):
                    self.bay(b, -0.3, hn, 1.95, 2.4, hn - 5.0, t=0.8, lights=4)
                    with self.frame(-b / 2 * s, 0.0, 0.0):
                        self.buttress(0.95, hn - 0.5, 2.6, 8.0)
                    if self.lod < 2:        # a gable over every window
                        self.up(self.stone, [(-b / 2 + 0.3, hn - 0.2), (b / 2 - 0.3, hn - 0.2), (0.0, hn + 4.6)], -0.12, 0.35)
                if self.lod == 0:
                    self.cy("p3", 0.24, s * (wn - 0.95), y, 0.0, hn - 9.0, 8)
                    self.cy("p7", 0.24, s * (wn - 0.95), y, hn - 9.4, hn - 9.0, 8, r1=0.42)
            self.vault(wn - 0.8, hn - SQ3 * (wn - 0.8) + 3.0, y, y + b)
            self.floor(-wn, wn, y, y + b, 2.6)
            self.under(-wn + 0.4, wn - 0.4, y, y + b, hn - 0.6)
        ye = ys[-1] + b
        self.roof(wn, hn, ridge, 1.6, ye + 0.1, b)
        self.apse(wn, ye, hn, ridge, 5, hw=1.75, sill=2.4, buttress=2.4)
        self.fleche(0.0, ye - 6.0, ridge, 30.0, 3.0)
        self.pews_(1.3, 6.0, 9.0, ye - 7.0, 0.16)
        self.altar(ye + 0.5)
        for y in ys[2::2]:
            self.lamp(0.0, y, 8.5, hn - 3.0)
        for k in range(6):
            self.person((-1) ** k * 6.2, 8.0 + 6.4 * k, self.rng.uniform(0.0, 360.0))


@lru_cache(maxsize=None)
def plan(name):
    """A design as LOD0 has it, for its collision, seats and people."""
    return Cathedral(name, 0)


@lru_cache(maxsize=None)
def extent(name):
    """(x0, y0, x1, y1) of what is solid."""
    p = plan(name)
    xs = [v for b in p.hard for v in (b[0], b[3])] + [q[0] for t in p.tris for q in t]
    ys = [v for b in p.hard for v in (b[1], b[4])] + [q[1] for t in p.tris for q in t]
    return min(xs), min(ys), max(xs), max(ys)


if __name__ == "__main__":
    fbr.run(NAMES, "cathedrals", Cathedral, {},
            dict(note="Modelled in Forma. Placement is world/cathedrals.bin (cathedrals.py); modules are matched by name.",
                 axes="glTF Y-up; module-local (x, y, z up) = (x, -z, y) of glTF; origin: the middle of the west front",
                 color=[1.02, 0.99, 0.92], floor=[1.02, 0.94, 0.80], iron=[0.16, 0.16, 0.17], palette=[list(c) for c in PALETTE]),
            "tools/forma_cathedrals.py", bands=LOD_BANDS)
