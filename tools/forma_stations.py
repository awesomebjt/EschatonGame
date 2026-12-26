"""
forma_stations.py  --  the maglev's stations, modelled in Forma at four LODs.

    python3 forma_stations.py [--jobs 8]        writes assets/models/stations/

station_shapes.py says what each module is, how big, and what of it collides; the numbers here
are only finish. The stations are in the lines' own style, pale cast concrete in streamlined
bands, under cantilevered roofs.

LOD bands and glb conventions are as in forma_bridges.py. Materials: `trim` is the concrete,
`iron` the steel, `frame` the paint that marks edges, rails and the pad, `roof` the paving, which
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
ms = ss.ms
COL_CONCRETE = (0.90, 0.90, 0.88)
COL_STEEL = (0.30, 0.33, 0.36)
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

    def concourse(self, pad):
        """Over the tracks' ends (station_shapes.HALL_TOP): the trains to the tables go under it."""
        lod, z0, z1 = self.lod, ss.HALL_SLAB, ss.HALL_TOP
        # In strips across the line: the floor is laid on the cylinder corner by corner, and one slab
        # 34 m round it would bow 4 cm above the curve in the middle, over the pad and the feet.
        for k, (x0, y0, x1, y1) in enumerate(ss.hall_floors()):
            n = math.ceil((y1 - y0) / 4.0)
            for j in range(n):
                ya, yb = y0 + (y1 - y0) * j / n, y0 + (y1 - y0) * (j + 1) / n
                self.solid(f"floor{k}_{j}", box(x0, x1, ya, yb, z0, z1), mat=FLOOR)
        for k, (x0, y0, x1, y1, h) in enumerate(ss.hall_walls()):
            self.solid(f"wall{k}", box(x0, x1, y0, y1, z1 - 0.05, z1 + h))
            if lod < 2:             # copings
                self.solid(f"cope{k}", box(x0 - 0.05, x1 + 0.05, y0 - 0.05, y1 + 0.05, z1 + h - 0.14, z1 + h + 0.012))
        a, c, w = ss.TRACK_END - ss.HALL_X, ss.HALL - ss.HALL_X, ss.HALL_W
        low = -gc.AXIS_Z
        for k, (x, y) in enumerate(ss.hall_legs()):
            self.solid(f"leg{k}", box(x - 0.45, x + 0.45, y - 0.45, y + 0.45, low - 1.0, z0 + 0.05))
            if lod < 3:
                self.solid(f"foot{k}", box(x - 0.75, x + 0.75, y - 0.75, y + 0.75, low - 1.0, low + 0.8))
                self.solid(f"head{k}", box(x - 0.7, x + 0.7, y - 0.7, y + 0.7, z0 - 0.5, z0 + 0.05))
        if pad:
            self.pad()
        if lod == 3:
            return
        # Girders under its edges and across it over the legs, and speed lines along its faces.
        for k, (x0, x1, y0, y1) in enumerate(((a, c, w - 1.4, w - 0.6), (a, c, -w + 0.6, -w + 1.4), (c - 1.4, c - 0.6, -w, w),
                                              (a + 0.6, a + 1.4, -w, w))):
            self.solid(f"girder{k}", box(x0, x1, y0, y1, z0 - 0.6, z0 + 0.05))
        if lod < 2:
            for k, dz in enumerate((0.28, 0.08, -0.12)):
                z = dz + (z1 - ss.TOP)
                self.solid(f"line{k}", box(c - 0.1, c + 0.06, -w, w, z - 0.055, z + 0.055))
                self.solid(f"side{k}", box(a, c, w - 0.1, w + 0.06, z - 0.055, z + 0.055))
                self.solid(f"sidf{k}", box(a, c, -w - 0.06, -w + 0.1, z - 0.055, z + 0.055))
                self.solid(f"linf{k}", box(a - 0.06, a + 0.1, -w, w, z - 0.055, z + 0.055))

    def hall_stair(self):
        """Up from a platform to the concourse: local x up it, its foot at x = 0, the concourse's edge at the
        top."""
        lod, w, n = self.lod, ss.HS_HALF, ss.HS_RISERS
        top = ss.TOP + (n - 1) * ss.HS_RISE
        step = 1 if lod == 0 else 4 if lod == 1 else n - 1
        pts = []
        for k in range(0, n - 1, step):
            k1 = min(n - 1, k + step)
            z = ss.TOP + k1 * ss.HS_RISE
            pts += [(k * ss.HS_TREAD, z), (k1 * ss.HS_TREAD, z)]
        if lod >= 2:
            pts = [(0.0, ss.TOP + ss.HS_RISE), (ss.HS_L, top)]
        self.solid("flight", upright([(0.0, ss.SLAB), (ss.HS_L, ss.SLAB), *reversed(pts)], -w, w), mat=FLOOR)
        h = ss.RAIL[2]
        wall = [(-0.3, ss.SLAB), (ss.HS_L, ss.SLAB), (ss.HS_L, top + h), (-0.3, ss.TOP + h)]
        self.solid("wall", upright(wall, w, w + 0.15), both=False)
        self.solid("wall2", upright(wall, -w - 0.15, -w), both=False)
        if lod < 2:
            self.solid("nose", box(-0.02, 0.25, -w, w, ss.TOP - 0.05, ss.TOP + 0.014), mat="frame")
            cap = [(-0.3, ss.TOP + h - 0.03), (ss.HS_L, top + h - 0.03), (ss.HS_L, top + h + 0.06), (-0.3, ss.TOP + h + 0.06)]
            self.solid("cap", upright(cap, w - 0.05, w + 0.2), both=False, mat="frame")
            self.solid("cap2", upright(cap, -w - 0.2, -w + 0.05), both=False, mat="frame")

    def table_frame(self):
        """The transfer table's fixed part: girders across both local tracks on posts, rails along their
        tops for the deck's carriages to run on."""
        lod, r, half = self.lod, ss.TABLE_RAIL, ss.TABLE_HALF
        low = -gc.AXIS_Z
        at = [(x, 0.0, 0.0) for x in ss.TABLE_GIRDERS]
        self.solid("girder", box(-0.7, 0.7, -half, half, r - 1.6, r - 0.08), at, mat="iron")
        posts = [(x, sg * ss.TABLE_POST, 0.0) for x in ss.TABLE_GIRDERS for sg in (-1, 1)]
        self.solid("post", box(-0.45, 0.45, -0.45, 0.45, low - ms.FOOT, r - 1.6), posts)
        if lod == 3:
            return
        self.solid("foot", box(-0.8, 0.8, -0.8, 0.8, low - 1.0, low + 0.8), posts)
        self.solid("rail", box(-0.06, 0.06, -half + 0.3, half - 0.3, r - 0.08, r),
                   [(x + d, 0.0, 0.0) for x in ss.TABLE_GIRDERS for d in (-0.4, 0.4)], mat="frame")
        # Stops at the rails' ends, and braces between the posts along either side.
        self.solid("stop", box(-0.6, 0.6, -0.2, 0.2, r - 0.08, r + 0.35),
                   [(x, sg * (half - 0.15), 0.0) for x in ss.TABLE_GIRDERS for sg in (-1, 1)], mat="frame")
        if lod < 2:
            for k in range(len(ss.TABLE_GIRDERS) - 1):
                x0, x1 = ss.TABLE_GIRDERS[k] + 0.45, ss.TABLE_GIRDERS[k + 1] - 0.45
                for sg in (-1, 1):
                    y = sg * ss.TABLE_POST
                    self.solid(f"brace{k}{'lr'[sg > 0]}", box(x0, x1, y - 0.2, y + 0.2, r - 2.4, r - 1.7), mat="iron")

    def table_deck(self):
        """Its moving part, which the engine slides from one local track to the other (TrainSystem::table): a
        guideway as long as a train on a girder, a carriage over each of the frame's girders, buffers at its
        far end. Local y = 0 is the track it carries."""
        lod, half, r = self.lod, ss.TABLE_L / 2.0, ss.TABLE_RAIL
        self.solid("deck", box(-half, half, -ms.SLIM, ms.SLIM, ms.SLIM_BOTTOM, ms.DECK_TOP))
        self.solid("track", box(-half, half, -ms.TRACK, ms.TRACK, ms.DECK_TOP - 0.05, 0.0))
        self.solid("girder", box(-half, half, -ms.SLIM_GIRDER, ms.SLIM_GIRDER, r + 0.45, ms.SLIM_BOTTOM + 0.05), mat="iron")
        at = [(x, 0.0, 0.0) for x in ss.TABLE_GIRDERS]
        self.solid("carriage", box(-1.0, 1.0, -1.7, 1.7, r + 0.18, r + 0.5), at, mat="iron")
        b0, b1 = half - 0.45, half - 0.05
        self.solid("buffer", box(b0, b1, -0.9, 0.9, -0.4, 1.2))
        if lod >= 2:
            return
        self.solid("stator", box(-half, half, -0.38, 0.38, -0.05, 0.02), mat="iron")
        self.solid("wheel", box(-0.35, 0.35, -0.08, 0.08, r, r + 0.24),
                   [(x + d, y, 0.0) for x in ss.TABLE_GIRDERS for d in (-0.4, 0.4) for y in (-1.3, 1.3)], mat="iron")
        self.solid("pad", box(b0 - 0.25, b0 + 0.05, -0.55, 0.55, 0.35, 0.95), mat="frame")
        for k, z in enumerate((-1.0, -1.13)):
            self.solid(f"line{k}", box(-half, half, -0.05, 0.05, z - 0.04, z + 0.04),
                       [(0.0, sg * ms.SLIM, 0.0) for sg in (-1, 1)])

    def hall(self):
        self.concourse(False)

    def hall_pad(self):
        self.concourse(True)

    def pad(self):
        """The landing pad in the concourse's wide end: a dark deck plate in a painted ring, an H, and
        a light every 30 degrees round it. Module-local x is outward from HALL_X.

        The plate is 2 cm thick and the paint on it 1.5 cm more: laid on the cylinder by its corners,
        the plate's long triangles bow up to 1 cm above the curve, which would hide paint any
        thinner."""
        lod, r, z = self.lod, ss.PAD_R, ss.HALL_TOP
        at = [(ss.PAD_AT - ss.HALL_X, 0.0, 0.0)]
        n = (64, 48, 32, 24)[lod]
        self.solid("pad", plan(circle(r - 0.45, n), z, z + 0.02), at, mat="iron")
        self.solid("ring", plan(circle(r, n), z, z + 0.035, holes=[circle(r - 0.45, n)]), at, mat="frame")
        if lod > 1:
            return
        for k, (x0, x1, y0, y1) in enumerate(((-3.0, 3.0, -2.6, -1.7), (-3.0, 3.0, 1.7, 2.6), (-0.45, 0.45, -1.7, 1.7))):
            self.solid(f"h{k}", box(x0, x1, y0, y1, z + 0.02, z + 0.035), at, mat="frame")
        lights = [(at[0][0] + (r + 0.35) * math.cos(a), (r + 0.35) * math.sin(a), 0.0)
                  for a in (math.pi * k / 6 for k in range(12))]
        self.solid("light", box(-0.15, 0.15, -0.15, 0.15, z, z + 0.25), lights, mat="frame")

    def hung(self, sign):
        """A board under a roof, across the platform, on two rods."""
        y0, y1, z0, z1 = sign
        t = ss.SIGN_T
        self.solid("board", box(-t, t, y0, y1, z0, z1), mat="iron")
        if self.lod < 2:
            self.solid("lip", box(-t - 0.02, t + 0.02, y0 - 0.02, y1 + 0.02, z1 - 0.04, z1 + 0.02), mat="frame")
            self.solid("rod", box(-0.03, 0.03, -0.03, 0.03, z1 - 0.02, ss.ROOF[0] + 0.2), [(0, y0 + 0.7, 0), (0, y1 - 0.7, 0)], mat="iron")

    def sign_hang(self):
        self.hung(ss.SIGN_HANG)

    def sign_isle(self):
        self.hung(ss.SIGN_ISLE)

    def sign_wall(self):
        """A board on the parapet, over a bench."""
        w, y0, y1, z0, z1 = ss.SIGN_WALL
        self.solid("board", box(-w, w, y0, y1, z0, z1), mat="iron")
        if self.lod < 2:
            self.solid("lip", box(-w - 0.02, w + 0.02, y0 - 0.02, y1 + 0.02, z1 - 0.04, z1 + 0.02), mat="frame")
            self.solid("arm", box(-0.06, 0.06, y1 - 0.05, y1 + 0.1, ss.TOP + 1.0, z1 - 0.2), [(1.4 - w, 0, 0), (w - 1.4, 0, 0)], mat="iron")

    def sign_hall(self):
        w, z0, z1 = ss.SIGN_HALL
        t = ss.SIGN_T
        self.solid("board", box(-t, t, -w + 0.05, w - 0.05, z0, z1), mat="iron")
        self.solid("post", box(-0.12, 0.12, -0.1, 0.1, ss.HALL_TOP - 0.02, z1 + 0.05), [(0, w, 0), (0, -w, 0)])
        if self.lod < 2:
            self.solid("foot", box(-0.4, 0.4, -0.18, 0.18, ss.HALL_TOP - 0.02, ss.HALL_TOP + 0.1), [(0, w, 0), (0, -w, 0)])
            self.solid("lip", box(-t - 0.03, t + 0.03, -w, w, z1 - 0.04, z1 + 0.02), mat="frame")


if __name__ == "__main__":
    note = ("Modelled in Forma. Placement is world/{}.bin (station_shapes.plan); modules are matched by name.")
    axes = "glTF Y-up; module-local (x, y, z up) = (x, -z, y) of glTF; see tools/station_shapes.py"
    fbr.run(ss.STATION, "stations", Station, dict(bay=ss.BAY / 2, gap=ss.BAY / 2, roof=ss.BAY / 2, island_roof=ss.BAY / 2),
            dict(note=note.format("stations"), axes=axes, color=list(COL_CONCRETE), iron=list(COL_STEEL), frame=list(COL_MARK), floor=list(COL_FLOOR)),
            "tools/forma_stations.py")
