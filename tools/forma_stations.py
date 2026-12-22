"""
forma_stations.py  --  the maglev's stations, and the scaffolds from the end ones up to the light
column and out to the end caps, modelled in Forma at four LODs.

    python3 forma_stations.py [--jobs 8]        writes assets/models/stations/ and scaffold/

station_shapes.py says what each module is, how big, and what of it collides; the numbers here
are only finish. The stations are in the lines' own style, pale cast concrete in streamlined
bands, under cantilevered roofs; the scaffolds are a steel lattice.

LOD bands and glb conventions are as in forma_bridges.py. Materials: `trim` is the concrete,
`iron` the steel, `frame` the paint that marks edges, rails and the hatch, `roof` the paving, which
is darker or it would dazzle under a light straight overhead; index.json has a colour for each.
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma_bridges as fbr  # noqa: E402
import station_shapes as ss  # noqa: E402
from forma_bridges import box, upright  # noqa: E402
from forma_buildings import f, plist  # noqa: E402
from forma_maglev import across  # noqa: E402

gc = ss.gc
COL_CONCRETE = (0.90, 0.90, 0.88)
COL_STEEL = (0.30, 0.33, 0.36)
COL_LATTICE = (0.55, 0.58, 0.60)
COL_MARK = (0.93, 0.66, 0.12)
COL_FLOOR = (0.63, 0.61, 0.57)
FLOOR = "roof"                      # the material that is whatever one walks on


def plan(pts, z0, z1, holes=None):
    """A polygon in (x, y), counter-clockwise, from z0 to z1."""
    more = f", holes=[{', '.join(plist(h) for h in holes)}]" if holes else ""
    return f"extrude2d({plist(pts)}, {f(z0)}, {f(z1)}{more})"


def circle(r, n, z=0.0, phase=0.0):
    return [(r * math.cos(2 * math.pi * (k + phase) / n), z + r * math.sin(2 * math.pi * (k + phase) / n)) for k in range(n)]


def bar(p, q, w):
    """A bar from p to q in the plane of the polygon, w wide, counter-clockwise."""
    dx, dy = q[0] - p[0], q[1] - p[1]
    n = math.hypot(dx, dy)
    ox, oy = -dy / n * w / 2, dx / n * w / 2
    return [(p[0] - ox, p[1] - oy), (q[0] - ox, q[1] - oy), (q[0] + ox, q[1] + oy), (p[0] + ox, p[1] + oy)]


class Station(fbr.Module):
    B2 = ss.BAY / 2.0

    def parapet(self, key, x0, x1, y0, y1, h=ss.RAIL[2]):
        """A low wall between two xs with a coping and, near, a painted handrail."""
        z, lod = ss.TOP, self.lod
        self.solid(f"{key}", box(x0, x1, y0, y1, z - 0.05, z + h - (0.0 if lod > 1 else 0.12)))
        if lod > 1:
            return
        self.solid(f"{key}c", box(x0, x1, y0 - 0.05, y1 + 0.05, z + h - 0.14, z + h))

    def slab(self):
        """A platform bay: floor, the beam under it, a painted line along the edge."""
        lod, b = self.lod, self.B2
        y0, y1, low = ss.BEAM
        if lod == 3:
            self.solid("slab", box(-b, b, 0.0, ss.WIDTH, -0.6, ss.TOP), mat=FLOOR)
            return
        self.solid("slab", box(-b, b, 0.0, ss.WIDTH, ss.SLAB, ss.TOP), mat=FLOOR)
        self.solid("beam", across([(y0, ss.SLAB + 0.05), (y0 + 0.5, low), (y1 - 0.9, low), (y1, ss.SLAB + 0.05)], -b, b))
        self.solid("edge", box(-b, b, 0.42, 0.62, ss.TOP - 0.05, ss.TOP + 0.012), mat="frame")
        if lod > 1:
            return
        for k, z in enumerate((0.28, 0.08, -0.12)):
            self.solid(f"line{k}", box(-b, b, ss.WIDTH - 0.1, ss.WIDTH + 0.06, z - 0.055, z + 0.055))
        if lod == 0:
            n = 4
            self.solid("rib", box(-0.15, 0.15, y0 + 0.2, ss.WIDTH - 0.15, low - 0.05, ss.SLAB + 0.05),
                       [(-b + 2 * b * (k + 0.5) / n, 0, 0) for k in range(n)])

    def bay(self):
        self.slab()
        y0, y1, _ = ss.RAIL
        self.parapet("rail", -self.B2, self.B2, y0, y1)
        if self.lod == 0:           # a bench against it
            self.solid("seat", box(-1.6, 1.6, y0 - 0.62, y0 - 0.12, ss.TOP + 0.38, ss.TOP + 0.46), mat="iron")
            self.solid("feet", box(-0.05, 0.05, y0 - 0.5, y0 - 0.1, ss.TOP - 0.02, ss.TOP + 0.40),
                       [(x, 0, 0) for x in (-1.2, 0.0, 1.2)], mat="iron")

    def gap(self):
        self.slab()
        y0, y1, h = ss.RAIL
        self.parapet("raill", -self.B2, -ss.GAP, y0, y1)
        self.parapet("railr", ss.GAP, self.B2, y0, y1)
        if self.lod < 3:
            for sg, k in ((-1, "l"), (1, "r")):     # a stepped post either side of the way
                a, c = sorted((sg * ss.GAP, sg * (ss.GAP + 0.4)))
                self.solid(f"post{k}", box(a, c, y0 - 0.1, y1 + 0.1, ss.TOP - 0.05, ss.TOP + h + 0.35))
            if self.lod < 2:
                self.solid("mark", box(-ss.GAP, ss.GAP, y0 - 0.55, y0 - 0.3, ss.TOP - 0.05, ss.TOP + 0.014), mat="frame")

    def canopy(self, y0, y1, up, name="roof"):
        """A roof blade from y0 to y1, its edges drawn down thin."""
        lod, b = self.lod, self.B2
        z0, z1 = ss.ROOF
        if lod == 3:
            self.solid(name, box(-b, b, y0, y1, z0, z1))
            return
        mid = (y0 + y1) / 2
        self.solid(name, across([(y0, z0 + 0.12), (mid, z0), (y1, z0 + 0.12), (y1, z1 - 0.05), (mid, z1), (y0, z1 - 0.05)], -b, b))
        if lod < 2:
            for k, z in enumerate((z0 + 0.17, z0 + 0.27)):
                self.solid(f"{name}l{k}", box(-b, b, y0 - 0.05, y0 + 0.05, z - 0.03, z + 0.03), mat="frame" if k == 0 else "trim")
                self.solid(f"{name}r{k}", box(-b, b, y1 - 0.05, y1 + 0.05, z - 0.03, z + 0.03))
        for k, (x, y) in enumerate(up):
            self.solid(f"post{k}", box(x - 0.15, x + 0.15, y - 0.15, y + 0.15, ss.TOP - 0.05, z0 + 0.1))
            if lod < 2:             # it spreads into the roof in steps
                for q, w in enumerate((0.3, 0.55, 0.95)):
                    self.solid(f"cap{k}{q}", box(x - 0.17, x + 0.17, max(y0 + 0.1, y - w), min(y1 - 0.1, y + w),
                                                 z0 - 0.42 + 0.14 * q, z0 + 0.12))

    def roof(self):
        x, y = ss.ROOF_POST
        self.canopy(*ss.ROOF_Y, [(-x, y), (x, y)])

    def leg(self, ground):
        lod, y, low = self.lod, ss.LEG_Y, ss.BEAM[2]
        z0 = -ground - 1.0
        if lod == 3:
            self.solid("leg", box(-0.45, 0.45, y - 0.7, y + 0.7, z0, low + 0.05))
            return
        self.fluted("leg", y, 0.45, 0.7, z0, low + 0.05, 2, -ground + 1.6, low - 0.9, both=False)
        self.solid("foot", box(-0.75, 0.75, y - 1.0, y + 1.0, z0, -ground + 0.8))
        if lod < 2:
            self.solid("foot2", box(-0.6, 0.6, y - 0.85, y + 0.85, z0, -ground + 1.25))
            for q, w in enumerate((0.95, 1.3, 1.7)):
                self.solid(f"head{q}", box(-0.5 - 0.05 * q, 0.5 + 0.05 * q, max(1.45, y - w), min(ss.BEAM[1] - 0.6, y + w),
                                           low - 0.6 + 0.2 * q, low + 0.05))

    def leg_ring(self):
        self.leg(gc.LATERAL_Z)

    def leg_axis(self):
        self.leg(gc.AXIS_Z)

    def end(self):
        self.parapet("rail", -0.1, 0.1, 0.3, ss.WIDTH)

    def stair(self):
        lod, w = self.lod, ss.STAIR_HALF
        half, m = ss.RISERS // 2, ss.RISERS // 2 * ss.TREAD
        top, mid, low = ss.TOP, ss.TOP - half * ss.RISER, -gc.LATERAL_Z
        # The profile: treads near, a slope far, the soffit under it.
        flights = [(0.0, top), (m + ss.LANDING, mid)]
        if lod < 2:
            step = 1 if lod == 0 else 5         # LOD1 takes them five at a time
            for q, (x0, z0) in enumerate(flights):
                pts = []
                for k in range(0, half, step):
                    z = z0 - (k + step) * ss.RISER
                    pts += [(x0 + k * ss.TREAD, z), (x0 + (k + step) * ss.TREAD, z)]
                end = (x0 + m, z0 - half * ss.RISER)
                self.solid(f"flight{q}", upright([(x0, z0 - 0.75), (end[0], end[1] - 0.75), *reversed(pts)], -w, w), mat=FLOOR)
        else:
            for q, (x0, z0) in enumerate(flights):
                z1 = z0 - half * ss.RISER
                self.solid(f"flight{q}", upright([(x0, z0 - 0.75), (x0 + m, z1 - 0.75), (x0 + m, z1 - 0.05), (x0, z0 - 0.05)], -w, w), mat=FLOOR)
        self.solid("landing", box(m - 0.02, m + ss.LANDING + 0.02, -w, w, mid - 0.75, mid), mat=FLOOR)
        line = [(0.0, top), (m, mid), (m + ss.LANDING, mid), (ss.STAIR_L, low)]
        wall = [(x, z - 0.8) for x, z in line] + [(x, z + 1.12) for x, z in reversed(line)]
        self.solid("wall", upright(wall, w, w + 0.2), both=False)
        self.solid("wall2", upright(wall, -w - 0.2, -w), both=False)
        # Two fins hold it up.
        for k, x in enumerate((m * 0.55, m + ss.LANDING + m * 0.35)):
            z = (top + (mid - top) * x / m if x < m else mid + (low - mid) * (x - m - ss.LANDING) / m) - 0.7
            self.solid(f"fin{k}", box(x - 0.35, x + 0.35, -1.6, 1.6, low - 1.0, z))
        if lod < 2:
            self.solid("nose", box(-0.25, 0.02, -w, w, top - 0.05, top + 0.014), mat="frame")

    def ramp(self, flip):
        lod = self.lod
        lower, upper, s0, s1 = ss.ramp_plan()
        w, t, h = ss.RAMP_HALF + ss.RAMP_WALL, 0.4, ss.RAIL[2]

        def ccw(pts):
            return pts if flip > 0 else list(reversed([(x, -y) for x, y in pts]))
        for key, z, xs in (("foot", ss.TOP - 0.01, (lower(-w) - 0.3, s0 + 0.02, s0 + 0.02, lower(w) - 0.3)),
                           ("head", ss.TOP + ss.RISE - 0.01, (s1 - 0.02, upper(-w) + 0.3, upper(w) + 0.3, s1 - 0.02))):
            self.solid(key, plan(ccw([(x, y) for x, y in zip(xs, (-w, -w, w, w))]), z - t, z), mat=FLOOR)
        # Cut every 8 m, so it follows the cylinder.
        n = 8 if lod < 3 else 3
        xs = [s0 + (s1 - s0) * k / n for k in range(n + 1)]
        self.solid("slope", upright([(x, ss.ramp_z(x) - 0.01 - t) for x in xs] + [(x, ss.ramp_z(x) - 0.01) for x in reversed(xs)], -w, w), mat=FLOOR)
        for sg, key in ((-1, "r"), (1, "l")):
            ends = [lower(sg * w)] + [x for x in xs if lower(sg * w) + 0.05 < x < upper(sg * w) - 0.05] + [upper(sg * w)]
            y0, y1 = sorted((flip * sg * ss.RAMP_HALF, flip * sg * w))
            self.solid("wall" + key, upright([(x, ss.ramp_z(x) - t - 0.1) for x in ends] + [(x, ss.ramp_z(x) + h) for x in reversed(ends)],
                                             y0, y1))
            if lod < 2:
                self.solid("cap" + key, upright([(x, ss.ramp_z(x) + h - 0.03) for x in ends]
                                                + [(x, ss.ramp_z(x) + h + 0.06) for x in reversed(ends)], y0 - 0.05, y1 + 0.05), mat="frame")
                a, b = sorted((flip * sg * (w - 0.05), flip * sg * (w + 0.06)))
                for q, z in enumerate((0.2, 0.42)):
                    self.solid(f"line{key}{q}", upright([(x, ss.ramp_z(x) + z - 0.05) for x in ends]
                                                        + [(x, ss.ramp_z(x) + z + 0.05) for x in reversed(ends)], a, b))
        for k, x in enumerate(ss.ramp_legs()):
            z = ss.ramp_z(x) - t + 0.02
            low = -gc.LATERAL_Z
            self.solid(f"leg{k}", box(x - 0.35, x + 0.35, -0.9, 0.9, low - 1.0, z))
            if lod < 2:
                self.solid(f"legf{k}", box(x - 0.6, x + 0.6, -1.15, 1.15, low - 1.0, low + 0.9))
                self.solid(f"legh{k}", across([(-0.95, z - 1.0), (0.95, z - 1.0), (w - 0.1, z), (-w + 0.1, z)], x - 0.4, x + 0.4))

    def ramp_a(self):
        self.ramp(1)

    def ramp_b(self):
        self.ramp(-1)

    def island(self):
        lod, b, w = self.lod, self.B2, ss.ISLAND
        if lod == 3:
            self.solid("slab", box(-b, b, -w, w, -0.6, ss.TOP), mat=FLOOR)
            self.solid("leg", box(-b - 0.45, -b + 0.45, -0.7, 0.7, -gc.AXIS_Z - 1.0, -0.5))
            return
        self.solid("slab", box(-b, b, -w, w, ss.SLAB, ss.TOP), mat=FLOOR)
        self.solid("beam", across([(-1.4, ss.SLAB + 0.05), (-0.9, ss.BEAM[2]), (0.9, ss.BEAM[2]), (1.4, ss.SLAB + 0.05)], -b, b))
        self.solid("edge", box(-b, b, w - 0.62, w - 0.42, ss.TOP - 0.05, ss.TOP + 0.012), both=True, mat="frame")
        x = -b
        self.solid("leg", box(x - 0.45, x + 0.45, -0.7, 0.7, -gc.AXIS_Z - 1.0, ss.BEAM[2] + 0.05))
        self.solid("foot", box(x - 0.75, x + 0.75, -1.0, 1.0, -gc.AXIS_Z - 1.0, -gc.AXIS_Z + 0.8))
        if lod < 2:
            for q, v in enumerate((0.95, 1.25)):
                self.solid(f"cap{q}", box(x - 0.5, x + 0.5, -v, v, ss.BEAM[2] - 0.4 + 0.2 * q, ss.BEAM[2] + 0.05))

    def island_roof(self):
        self.canopy(-ss.ISLAND + 0.35, ss.ISLAND - 0.35, [(0.0, 0.0)])

    def island_end(self):
        self.parapet("rail", -0.1, 0.1, -ss.ISLAND + 0.3, ss.ISLAND - 0.3)

    def concourse(self, mast):
        lod = self.lod
        for k, (x0, y0, x1, y1) in enumerate(ss.hall_floors(mast)):
            self.solid(f"floor{k}", box(x0, x1, y0, y1, ss.SLAB, ss.TOP), mat=FLOOR)
        for k, (x0, y0, x1, y1, h) in enumerate(ss.hall_walls(mast)):
            self.solid(f"wall{k}", box(x0, x1, y0, y1, ss.TOP - 0.05, ss.TOP + h))
            if lod < 2:             # copings, painted round the shaft
                tall = h > 2
                self.solid(f"cope{k}", box(x0 - 0.05, x1 + 0.05, y0 - 0.05, y1 + 0.05, ss.TOP + h - 0.14 - 0.1 * tall, ss.TOP + h + 0.012),
                           mat="frame" if tall else "trim")
        c, w = ss.HALL - ss.HALL_X, ss.AXIS_X + ss.WIDTH
        for k, (x, y) in enumerate(ss.hall_legs(mast)):
            low = -gc.AXIS_Z
            self.solid(f"leg{k}", box(x - 0.45, x + 0.45, y - 0.7, y + 0.7, low - 1.0, ss.SLAB + 0.05))
            if lod < 3:
                self.solid(f"foot{k}", box(x - 0.75, x + 0.75, y - 1.0, y + 1.0, low - 1.0, low + 0.8))
                self.solid(f"head{k}", box(x - 0.7, x + 0.7, y - 1.1, y + 1.1, ss.SLAB - 0.5, ss.SLAB + 0.05))
        if lod == 3:
            return
        b = ss.END - ss.HALL_X
        for k, (x0, x1, y0, y1) in enumerate(((b, c, w - 1.4, w - 0.6), (b, c, -w + 0.6, -w + 1.4), (c - 1.4, c - 0.6, -w, w))):
            self.solid(f"girder{k}", box(x0, x1, y0, y1, ss.BEAM[2] - 0.1, ss.SLAB + 0.05))
        if lod < 2:
            for k, z in enumerate((0.28, 0.08, -0.12)):
                self.solid(f"line{k}", box(c - 0.1, c + 0.06, -w, w, z - 0.055, z + 0.055))
                self.solid(f"side{k}", box(b, c, w - 0.1, w + 0.06, z - 0.055, z + 0.055))
                self.solid(f"sidf{k}", box(b, c, -w - 0.06, -w + 0.1, z - 0.055, z + 0.055))

    def hall(self):
        self.concourse(False)

    def hall_mast(self):
        self.concourse(True)


class Scaffold(fbr.Module):
    """The lattice. From LATTICE_FAR on, where its bars are thinner than a pixel, the engine draws
    the mast and the arm as a ribbon as dense as they are (index.json's `lattice`); LOD3 is for
    whatever doesn't."""

    def foot(self):
        X, Y = ss.MAST_X, ss.MAST_Y
        at = [(sx * X, sy * Y, 0.0) for sx in (-1, 1) for sy in (-1, 1)]
        for k, (r, h) in enumerate(((1.6, 1.2), (1.2, 2.0), (0.85, 2.8))[:3 if self.lod < 2 else 1]):
            self.solid(f"plinth{k}", box(-r, r, -r, r, -2.0, h), at)

    def mast(self):
        lod, X, Y, B = self.lod, ss.MAST_X, ss.MAST_Y, ss.MAST_BAY
        r = (0.4, 0.4, 0.5, 0.95)[lod]
        corners = [(sx * X, sy * Y, 0.0) for sx in (-1, 1) for sy in (-1, 1)]
        self.solid("leg", box(-r, r, -r, r, 0.0, B), corners, mat="iron")
        t = 0.3 if lod < 3 else 0.6
        levels = [(0.0, 0.0, 0.0), (0.0, 0.0, B / 2)] if lod < 3 else [(0.0, 0.0, 0.0)]
        self.solid("beamx", box(-X, X, Y - t, Y + t, -t, t), levels, both=True, mat="iron")
        self.solid("beamy", box(X - t, X + t, -Y, Y, -t, t), levels, both=True, mat="iron")
        if lod == 3:
            return
        w = (0.28, 0.3, 0.42)[lod]
        g = ss.SLOT                             # the slot up the middle of either end, the way to the gate
        self.solid("post", box(X - 0.25, X + 0.25, g - 0.25, g + 0.25, 0.0, B), both=True, mat="iron")
        self.solid("post2", box(X - 0.25, X + 0.25, -g - 0.25, -g + 0.25, 0.0, B), both=True, mat="iron")
        h = B / 2
        for k in range(2):
            z = k * h
            for q, (a, b) in enumerate((((-X, z), (X, z + h)), ((X, z), (-X, z + h)))):
                self.solid(f"side{k}{q}", upright(bar(a, b, w), Y - w / 2 - 0.02 * q, Y + w / 2 + 0.02 * q), both=True, mat="iron")
            for q, sg in enumerate((-1, 1)):
                a, b = (sg * g, z), (sg * Y, z + h)
                if k:
                    a, b = (sg * Y, z), (sg * g, z + h)
                self.solid(f"end{k}{q}", across(bar(a, b, w), X - w / 2, X + w / 2), both=True, mat="iron")
        if lod == 2:
            return
        # The elevator's guide rails, either side of its car, and the plates where the bracing meets the legs.
        rails = [(sx * 3.0, sy * (ss.CAR_HALF + 0.3), 0.0) for sx in (-1, 1) for sy in (-1, 1)]
        self.solid("guide", box(-0.15, 0.15, -0.15, 0.15, 0.0, B), rails, mat="frame")
        if lod == 0:
            tie = ss.MAST_Y - ss.CAR_HALF - 0.45
            ties = [(x, y, z) for x, y, _ in rails for z in (0.0, B / 4, B / 2, 3 * B / 4)]
            self.solid("tie", box(-0.08, 0.08, -0.1, tie, -0.08, 0.08), [q for q in ties if q[1] > 0], mat="iron")
            self.solid("tie2", box(-0.08, 0.08, -tie, 0.1, -0.08, 0.08), [q for q in ties if q[1] < 0], mat="iron")
            self.solid("plate", box(-0.9, 0.9, Y - 0.12, Y + 0.44, h - 0.8, h + 0.8), [(X - 0.5, 0, 0), (-X + 0.5, 0, 0)], both=True, mat="iron")

    def screen(self, key, x0, x1, y0, y1, z0, z1, pitch=0.45):
        """Upright bars between two rails, along whichever way it is long."""
        lod = self.lod
        along = x1 - x0 > y1 - y0
        self.solid(f"{key}a", box(x0, x1, y0, y1, z0, z0 + 0.18), mat="iron")
        self.solid(f"{key}b", box(x0, x1, y0, y1, z1 - 0.18, z1), mat="iron")
        if lod > 1:
            return
        L = x1 - x0 if along else y1 - y0
        n = max(1, int(round(L / (pitch * (1 if lod == 0 else 2)))))
        r = 0.025 if lod == 0 else 0.045
        mx, my = (x0 + x1) / 2, (y0 + y1) / 2
        at = [((x0 + L * (k + 0.5) / n, my, 0.0) if along else (mx, y0 + L * (k + 0.5) / n, 0.0)) for k in range(n)]
        self.solid(f"{key}c", box(-r, r, -r, r, z0 + 0.1, z1 - 0.1), at, mat="iron")

    def head(self):
        """The top of the mast: the landing in front of the elevator's gate, under a roof over the
        whole head, with a travelling crane along the roof's middle for capsules."""
        lod, X, Y = self.lod, ss.MAST_X, ss.MAST_Y
        roof, top = ss.ROOF_UNDER, ss.DECK_H
        for k, (x0, y0, x1, y1) in enumerate(ss.head_floors()):
            self.solid(f"floor{k}", box(x0, x1, y0, y1, -0.4, 0.0), mat=FLOOR)
        self.solid("roof", box(-X - 0.4, X + 0.4, -Y - 0.4, Y + 0.4, roof, top))
        corners = [(sx * X, sy * Y, 0.0) for sx in (-1, 1) for sy in (-1, 1)]
        self.solid("leg", box(-0.45, 0.45, -0.45, 0.45, -ss.HEAD_FOOT, roof + 0.05), corners, mat="iron")
        self.solid("beamx", box(-X, X, Y - 0.35, Y + 0.35, -ss.HEAD_FOOT, -0.3), both=True, mat="iron")
        self.solid("beamy", box(X - 0.35, X + 0.35, -Y, Y, -ss.HEAD_FOOT, -0.3), both=True, mat="iron")
        # The crane's two rails under the roof, from over the shaft out over the near berth; it is
        # parked beyond the gate, clear of the car.
        reach = X + ss.DOCK
        for sg, k in ((-1, "r"), (1, "l")):
            self.solid("rail" + k, box(-ss.CAR_HALF, reach, sg * 2.6 - 0.2, sg * 2.6 + 0.2, roof - 0.5, roof), mat="iron")
        if lod == 3:
            return
        self.solid("bridge", box(X + 2.0, X + 3.6, -2.4, 2.4, roof - 0.42, roof - 0.12), mat="frame")
        self.solid("trolley", box(X + 2.1, X + 3.5, -0.7, 0.7, roof - 0.55, roof - 0.08), mat="frame")
        for k, (x0, y0, z0, x1, y1, z1) in enumerate(ss.head_walls()):
            if z0 > 1.0:                    # over the gate
                self.solid(f"over{k}", box(x0, x1, y0, y1, z0, z1))
            elif z1 < 2.0:                  # the rail across the end of the track
                self.solid(f"rail{k}", box(x0, x1, y0, y1, -0.02, z1), mat="frame")
            else:
                self.solid(f"kerb{k}", box(x0, x1, y0, y1, -0.02, 1.0))
                self.screen(f"w{k}", x0, x1, y0, y1, 0.95, z1)
        # The other three sides of the head are a lattice screen round the shaft.
        for k, (x0, x1, y0, y1) in enumerate(((-X - 0.1, -X + 0.1, -Y, Y), (-X, ss.GATE_X, Y - 0.1, Y + 0.1),
                                              (-X, ss.GATE_X, -Y - 0.1, -Y + 0.1))):
            self.screen(f"s{k}", x0, x1, y0, y1, -0.2, roof, pitch=0.9)
        if lod < 2:
            self.solid("band", box(-X - 0.46, X + 0.46, -Y - 0.46, Y + 0.46, roof + 0.12, roof + 0.24), mat="frame")

    def cage(self, x0, x1, bars):
        """The arm's box between two xs: chords, posts, bracing, and bars all round, because up
        there a jump would carry one over any rail. A walkway either side, the tram's beam between."""
        lod, Y = self.lod, ss.ARM_Y
        roof, top = ss.ROOF_UNDER, ss.DECK_H
        L = x1 - x0
        r = 0.3 if lod < 3 else 0.5
        for k, (z0, z1) in enumerate(((-0.95 - 0.3, -0.95 + 0.3), (roof - 0.2, top))):
            self.solid(f"chord{k}", box(x0, x1, Y - r, Y + r, z0, z1), mat="iron")
            self.solid(f"chore{k}", box(x0, x1, -Y - r, -Y + r, z0, z1), mat="iron")
        for sg, k in ((-1, "r"), (1, "l")):
            a, b = sorted((sg * ss.GATE_Y, sg * (Y - 0.1)))
            self.solid("walk" + k, box(x0, x1, a, b, -0.4, 0.0), mat=FLOOR)
        self.solid("beam", box(x0, x1, -1.2, 1.2, -1.0, -ss.CAR_FLOOR - 0.2))
        self.solid("roof", box(x0, x1, -Y, Y, top - 0.12, top))
        if lod == 3:
            return
        n = max(1, int(round(L / 8.0)))
        posts = [(x0 + L * k / n, 0.0, 0.0) for k in range(n)]
        d = 0.2
        self.solid("post", box(-d, d, Y - d, Y + d, -0.95, roof), posts, mat="iron")
        self.solid("posu", box(-d, d, -Y - d, -Y + d, -0.95, roof), posts, mat="iron")
        self.solid("rafter", box(-d, d, -Y, Y, roof, top - 0.12), posts, mat="iron")
        self.solid("joist", box(-d, d, -Y, Y, -1.2, -0.8), posts, mat="iron")
        w = 0.2 if lod < 2 else 0.3
        for k in range(n):
            a, b = x0 + L * k / n, x0 + L * (k + 1) / n
            p, q = ((a, -0.95), (b, roof)) if k % 2 == 0 else ((a, roof), (b, -0.95))
            self.solid(f"brace{k}", upright(bar(p, q, w), Y - w / 2, Y + w / 2), mat="iron")
            self.solid(f"brack{k}", upright(bar(p, q, w), -Y - w / 2, -Y + w / 2), mat="iron")
        if lod > 1 or not bars:
            return
        pitch = 1.0 if lod == 0 else 2.0
        m = max(1, int(round(L / pitch)))
        at = [(x0 + L * (k + 0.5) / m, 0.0, 0.0) for k in range(m)]
        self.solid("slat", box(-0.1, 0.1, -Y, Y, -0.92, -0.82), at, mat="iron")
        self.solid("over", box(-0.05, 0.05, -Y, Y, roof + 0.1, roof + 0.2), at, mat="iron")
        zs = [0.25 + 0.95 * k for k in range(10)] if lod == 0 else [0.7 + 1.9 * k for k in range(5)]
        for sg, k in ((-1, "r"), (1, "l")):
            self.solid("bar" + k, box(x0, x1, sg * Y - 0.04, sg * Y + 0.04, -0.04, 0.04), [(0.0, 0.0, z) for z in zs], mat="iron")

    def arm(self):
        lod, h = self.lod, ss.ARM_BAY / 2
        self.cage(-h, h, True)
        if lod > 2:
            return
        for sg, k in ((-1, "r"), (1, "l")):
            y = sg * (ss.GATE_Y + ss.WALK) / 2
            self.solid("hand" + k, box(-h, h, y - 0.05, y + 0.05, 1.0, 1.1), mat="frame")
            if lod < 2:
                self.solid("mid" + k, box(-h, h, y - 0.025, y + 0.025, 0.5, 0.55), mat="iron")
                n = int(round(2 * h / 2.0))
                self.solid("post" + k, box(-0.04, 0.04, y - 0.04, y + 0.04, -0.05, 1.05),
                           [(-h + 2 * h * (q + 0.5) / n, 0.0, 0.0) for q in range(n)], mat="iron")

    def dock(self):
        d = ss.DOCK / 2
        self.cage(-d, d, True)
        if self.lod > 2:
            return
        roof, g = ss.ROOF_UNDER, ss.DOCK_GATE
        for sg, k in ((-1, "r"), (1, "l")):
            a, b = sorted((sg * ss.GATE_Y, sg * ss.WALK))
            for q, (x0, x1) in enumerate(((-d, g - ss.GATE_HALF), (g + ss.GATE_HALF, d))):
                self.solid(f"kerb{k}{q}", box(x0, x1, a, b, -0.02, 1.0))
                self.screen(f"s{k}{q}", x0, x1, a, b, 0.95, roof)
            self.solid(f"over{k}", box(g - ss.GATE_HALF, g + ss.GATE_HALF, a, b, ss.GATE_TOP, ss.GATE_TOP + 0.5))
            self.screen(f"o{k}", g - ss.GATE_HALF, g + ss.GATE_HALF, a, b, ss.GATE_TOP + 0.4, roof)

    def terminal(self):
        L, Y, roof = ss.TERMINAL + 0.6, ss.ARM_Y, ss.ROOF_UNDER
        lod = self.lod
        self.solid("floor", box(0.0, L, -Y, Y, -0.95, 0.0), mat=FLOOR)
        self.solid("roof", box(0.0, L, -Y, Y, roof, ss.DECK_H))
        self.solid("buffer", box(0.0, 0.3, -ss.TRAM_W, ss.TRAM_W, -0.02, ss.BUFFER), mat="frame")
        for sg, k in ((-1, "r"), (1, "l")):
            a, b = sorted((sg * (Y - 0.1), sg * (Y + 0.1)))
            if lod > 1:
                self.solid("side" + k, box(0.0, L, a, b, -0.1, 1.0))
                self.solid("lint" + k, box(0.0, L, a, b, roof - 0.5, roof + 0.05))
            else:
                self.solid("kerb" + k, box(0.0, L, a, b, -0.1, 1.0))
                self.screen("side" + k, 0.0, L, a, b, 0.95, roof + 0.02)
        if lod < 2:
            for sg, k in ((-1, "r"), (1, "l")):         # where to stand clear of a capsule
                a, b = sorted((sg * (ss.TRAM_W + 0.1), sg * (ss.TRAM_W + 0.3)))
                self.solid("line" + k, box(0.3, ss.TERMINAL - 0.3, a, b, -0.02, 0.012), mat="frame")

    def hatch(self):
        """Against the end cap: a frame, a dished door 8 m across with eight ribs and dogs round
        its rim, a hinge, and a wheel to turn. x runs into the metal."""
        lod = self.lod
        n = (64, 40, 24, 16)[lod]
        r, fr = ss.HATCH_R, ss.HATCH_FRAME
        u = r / 2.5                         # the parts' sizes are a 5 m door's, scaled
        self.solid("door", across(circle(r, n), -0.18, 0.4))
        if lod == 3:
            self.solid("frame", across(circle(fr, n), 0.0, 0.4), mat="iron")
            return
        ring = f"extrude2d({plist(circle(fr, n))}, -0.42, 0.4, holes=[{plist(circle(r + 0.02, n))}]) | rot(90,0,90)"
        self.solid("frame", ring, mat="iron")
        self.solid("mark", f"extrude2d({plist(circle(fr - 0.06, n))}, -0.445, -0.40, holes=[{plist(circle(fr - 0.25, n))}]) | rot(90,0,90)",
                   mat="frame")
        self.solid("dish", across(circle(1.75 * u, n), -0.26, -0.1))
        self.solid("dish2", across(circle(0.8 * u, n), -0.36, -0.1), mat="iron")
        if lod == 2:
            return
        for k in range(8):
            a = math.pi * (k + 0.5) / 4
            c, s = math.cos(a), math.sin(a)
            self.solid(f"rib{k}", across(bar((0.75 * u * c, 0.75 * u * s), (2.32 * u * c, 2.32 * u * s), 0.22), -0.31, -0.1))
            self.solid(f"dog{k}", across(bar((2.22 * u * c, 2.22 * u * s), (2.66 * u * c, 2.66 * u * s), 0.34), -0.50, -0.15), mat="iron")
        m = 24 if lod == 0 else 14
        self.solid("wheel", f"extrude2d({plist(circle(0.62, m))}, -0.70, -0.62, holes=[{plist(circle(0.53, m))}]) | rot(90,0,90)", mat="frame")
        self.solid("hub", across(circle(0.12, 12), -0.74, -0.3), mat="iron")
        for k in range(3):
            a = math.pi * k / 3 + math.pi / 2
            c, s = math.cos(a), math.sin(a)
            self.solid(f"spoke{k}", across(bar((-0.56 * c, -0.56 * s), (0.56 * c, 0.56 * s), 0.07), -0.685 + 0.003 * k, -0.635 - 0.003 * k), mat="frame")
        for k, z in enumerate((-1.1 * u, 1.1 * u)):         # the hinge
            self.solid(f"arm{k}", box(-0.40, -0.12, 1.2 * u, r + 0.45, z - 0.2, z + 0.2), mat="iron")
        self.solid("pin", box(-0.52, -0.1, r + 0.12, r + 0.42, -1.5 * u, 1.5 * u), mat="iron")


LATTICE_FAR = 700.0


def lattice():
    """For each long module: the ends of its middle line, how big it is along the two axes across that
    (in the order x, y, z), and how much of that is steel, seen square on along the other."""
    top, low = ss.DECK_H, -1.25
    h, y = top - low, 2 * ss.ARM_Y + 0.6
    mid = (top + low) / 2
    # The arm from the side: its chords, the walkway's edge, posts, bracing, bars. From below: the
    # walkway, the beams, the slats.
    arm = dict(size=[y, h], solid=[0.62 * y, 0.42 * h])
    out = {k: dict(a=[-v, 0.0, mid], b=[v, 0.0, mid], **arm) for k, v in (("arm", ss.ARM_BAY / 2), ("dock", ss.DOCK / 2))}
    x, y = 2 * ss.MAST_X + 0.8, 2 * ss.MAST_Y + 0.8
    out["mast"] = dict(a=[0.0, 0.0, 0.0], b=[0.0, 0.0, ss.MAST_BAY], size=[x, y], solid=[0.36 * x, 0.36 * y])
    return out


if __name__ == "__main__":
    note = ("Modelled in Forma. Placement is world/{}.bin (station_shapes.plan); modules are matched by name.")
    axes = "glTF Y-up; module-local (x, y, z up) = (x, -z, y) of glTF; see tools/station_shapes.py"
    fbr.run(ss.STATION, "stations", Station, dict(bay=ss.BAY / 2, gap=ss.BAY / 2, roof=ss.BAY / 2, island_roof=ss.BAY / 2),
            dict(note=note.format("stations"), axes=axes, color=list(COL_CONCRETE), iron=list(COL_STEEL), frame=list(COL_MARK), floor=list(COL_FLOOR)),
            "tools/forma_stations.py")
    fbr.run(ss.SCAFFOLD, "scaffold", Scaffold, {},
            dict(note=note.format("scaffold"), axes=axes, color=list(COL_CONCRETE), iron=list(COL_LATTICE), frame=list(COL_MARK), floor=list(COL_FLOOR),
                 lattice=lattice()),
            "tools/forma_stations.py", bands=[120.0, 350.0, LATTICE_FAR])
