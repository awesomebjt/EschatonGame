"""
trains.py  --  the maglev's trains: models, collision boxes, doors.

    python3 trains.py                 writes assets/models/trains/ (under a second)

Four cars, about 100 m, the same from either end, so a train never has to turn round: a car
with a bullet nose at each end and two plain ones between, open to one another through
gangways. Each car has two pairs of sliding doors a side, a ribbon of windows, rows of seats
across it and benches along it, and in the noses a lounge behind the windscreen.

    nose    26 m, its nose toward +x
    mid     24 m

Car-local axes, metres: x along the car, y across it (left of +x), z up from the running
surface (maglev_shapes.py), whose guide beam the skirts reach down past. Everything is built
from one cross-section: `OUT` is the skin and `IN` the lining, both listed from the bottom up,
and over the nose both shrink alike.

index.json holds what physics and the timetable need (src/world/train_shape.h): the cars'
collision boxes and doors, and how a train is made up. The glbs carry the pictures: position,
normal, metric uv, and in a second uv set how far a vertex moves when its door is fully open,
and on which side of the car (+1 left, -1 right) that door is; +-2 for the steps under it, which
move outward rather than along.
"""

import argparse
import json
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import maglev_shapes as ms  # noqa: E402

# --------------------------------------------------------------------------- #
# Dimensions
# --------------------------------------------------------------------------- #
FLOOR, SILL, HEAD, DOOR_TOP, ROOF = 0.45, 1.15, 2.10, 2.50, 3.05
OUT = [(1.24, -0.55), (1.40, -0.30), (1.47, 0.10), (1.50, FLOOR), (1.50, 0.80), (1.50, SILL),
       (1.49, 1.60), (1.445, HEAD), (1.34, DOOR_TOP), (1.14, 2.78), (0.80, 2.95), (0.40, 3.03), (0.0, ROOF)]
IN = [(1.41, FLOOR), (1.41, SILL), (1.40, 1.60), (1.355, HEAD), (1.25, DOOR_TOP), (1.02, 2.66),
      (0.62, 2.715), (0.42, 2.725), (0.0, 2.74)]
BELLY, BEAM = 0.12, 1.15            # the underside, and the slot for the guide beam (half width)
HALF_W = max(t for t, _ in OUT)
CEILING = IN[-1][1]

CARS = {"nose": 26.0, "mid": 24.0}
GAP = 0.5                           # between cars, bridged by the gangway
TRAIN = [("nose", True), ("mid", False), ("mid", False), ("nose", False)]      # (car, turned round)
DOORS = {"nose": (-7.0, 2.2), "mid": (-6.0, 6.0)}
DOOR_HALF = 0.66                    # half the opening: the capsule is 0.6 m across
POCKET = 0.80                       # blind wall beside a door, for the open leaf
# Treads that slide out under an open door: (from, to, bottom, top), from the kerb up to the
# floor in steps the player can climb. They go back in between the skirt's skins and under the floor.
STEPS = [(1.62, 1.91, -0.12, -0.05), (1.50, 1.74, 0.14, 0.20)]
GANGWAY = 0.50                      # half the passage between cars
NOSE0, NOSE_LEN = 5.2, 7.8          # where the nose begins, and its length
NOSE_Z = 0.15                       # its tip's height
SCREEN = (0.44, 0.80)               # the windscreen, as a share of the nose
DASH = NOSE0 + 0.50 * NOSE_LEN      # the lounge's end; the ceiling is at 2.35 m there
SEAT_W, SEAT_T = 0.43, 0.50         # a seat's width, and from where, off the middle
ROW = 0.86                          # between rows of seats

LOD_BANDS = [70.0, 300.0, 1300.0]

# name, colour, how fs_train shades it (the order is TrainMaterial in src/world/train_shape.h)
MATERIALS = [
    ("body", (0.93, 0.94, 0.95)), ("accent", (1.0, 1.0, 1.0)), ("dark", (0.045, 0.05, 0.06)),
    ("skirt", (0.27, 0.29, 0.32)), ("rubber", (0.05, 0.05, 0.055)),
    ("liner", (0.87, 0.86, 0.83)), ("floor", (0.33, 0.35, 0.38)), ("seat", (0.13, 0.27, 0.45)),
    ("metal", (0.74, 0.76, 0.78)), ("yellow", (0.90, 0.68, 0.10)),
    ("lamp", (1.0, 0.96, 0.88)), ("headlamp", (1.0, 1.0, 1.0)), ("window", (0.05, 0.06, 0.07)),
    ("glass", (0.05, 0.07, 0.08)),
]
# The stripe on the lines round the cylinder and on those along it.
ACCENTS = [(0.05, 0.38, 0.62), (0.80, 0.27, 0.08)]


# --------------------------------------------------------------------------- #
# Mesh
# --------------------------------------------------------------------------- #
def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def unit(a):
    n = math.sqrt(dot(a, a))
    return (a[0] / n, a[1] / n, a[2] / n) if n > 1e-12 else (0.0, 0.0, 1.0)


class Mesh:
    """Triangles by material. Faces are given with the normals they should show, and wound to
    suit, so none can come out backwards."""

    def __init__(self):
        self.v = {name: [] for name, _ in MATERIALS}
        self.slide = (0.0, 0.0)

    def face(self, mat, pts, nrm, uv=None):
        """A convex polygon; nrm is one normal or one per corner."""
        ns = nrm if isinstance(nrm, list) else [nrm] * len(pts)
        uv = uv or [(p[0], p[1] if abs(ns[0][2]) > 0.7 else p[2]) for p in pts]
        for k in range(1, len(pts) - 1):
            tri = [0, k, k + 1]
            g = cross(sub(pts[k], pts[0]), sub(pts[k + 1], pts[0]))
            if dot(g, g) < 1e-14:
                continue
            want = tuple(sum(ns[i][c] for i in tri) for c in range(3))
            if dot(g, want) < 0.0:
                tri = [0, k + 1, k]
            self.v[mat] += [(pts[i], ns[i], uv[i], self.slide) for i in tri]

    def box(self, mat, lo, hi, skip=""):
        x0, y0, z0 = lo
        x1, y1, z1 = hi
        for name, n, p in (("-x", (-1, 0, 0), [(x0, y0, z0), (x0, y1, z0), (x0, y1, z1), (x0, y0, z1)]),
                           ("+x", (1, 0, 0), [(x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1)]),
                           ("-y", (0, -1, 0), [(x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1)]),
                           ("+y", (0, 1, 0), [(x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1)]),
                           ("-z", (0, 0, -1), [(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0)]),
                           ("+z", (0, 0, 1), [(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)])):
            if name not in skip.split():
                self.face(mat, p, n)

    def pole(self, mat, a, b, r, sides=6):
        d = unit(sub(b, a))
        e = unit(cross(d, (1.0, 0.0, 0.0) if abs(d[0]) < 0.9 else (0.0, 1.0, 0.0)))
        f = cross(d, e)
        ring = [tuple(e[c] * math.cos(q) + f[c] * math.sin(q) for c in range(3))
                for q in (2 * math.pi * k / sides for k in range(sides))]
        for n0, n1 in zip(ring, ring[1:] + ring[:1]):
            p = [tuple(o[c] + r * n[c] for c in range(3)) for o, n in ((a, n0), (b, n0), (b, n1), (a, n1))]
            self.face(mat, p, [n0, n0, n1, n1])

    def extrude(self, mat, profile, place, w0, w1):
        """A closed profile [(a, z)] drawn from w0 to w1; place(a, w, z) puts it in the car."""
        n = len(profile)
        # Which way round it runs says which side of each edge is out; it need not be convex.
        ccw = sum(p[0] * q[1] - q[0] * p[1] for p, q in zip(profile, profile[1:] + profile[:1])) > 0
        o = place(0.0, 0.0, 0.0)
        for (a0, z0), (a1, z1) in zip(profile, profile[1:] + profile[:1]):
            na, nz = (z1 - z0, a0 - a1) if ccw else (z0 - z1, a1 - a0)
            nrm = unit(sub(place(na, 0.0, nz), o))
            self.face(mat, [place(a0, w0, z0), place(a1, w0, z1), place(a1, w1, z1), place(a0, w1, z0)], nrm)
        # The profile is a bent strip, not convex: its ends are quads between its two sides.
        half = n // 2
        for w, sg in ((w0, -1.0), (w1, 1.0)):
            nrm = unit(sub(place(0.0, sg, 0.0), o))
            for k in range(half - 1):
                q = [profile[k], profile[k + 1], profile[n - 2 - k], profile[n - 1 - k]]
                self.face(mat, [place(a, w, z) for a, z in q], nrm)

    @property
    def tris(self):
        return sum(len(v) for v in self.v.values()) // 3


def clip(poly, axis, at, keep_above):
    """Sutherland-Hodgman against one line of the (y, z) plane."""
    out = []
    for p, q in zip(poly, poly[1:] + poly[:1]):
        a, b = p[axis] - at, q[axis] - at
        if not keep_above:
            a, b = -a, -b
        if a >= 0:
            out.append(p)
        if (a > 0) != (b > 0) and abs(a - b) > 1e-12:
            t = a / (a - b)
            out.append((p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t))
    return out


def wall(mesh, mat, x, poly, holes, nx):
    """A convex polygon in the plane x with rectangular holes (y0, z0, y1, z1), facing nx."""
    ys = sorted({-9.0, 9.0} | {h[k] for h in holes for k in (0, 2)})
    zs = sorted({-9.0, 9.0} | {h[k] for h in holes for k in (1, 3)})
    for y0, y1 in zip(ys, ys[1:]):
        for z0, z1 in zip(zs, zs[1:]):
            if any(h[0] <= y0 and y1 <= h[2] and h[1] <= z0 and z1 <= h[3] for h in holes):
                continue
            c = poly
            for axis, at, above in ((0, y0, True), (0, y1, False), (1, z0, True), (1, z1, False)):
                c = clip(c, axis, at, above) if c else c
            if len(c) >= 3:
                mesh.face(mat, [(x, y, z) for y, z in c], (nx, 0.0, 0.0), c)


# --------------------------------------------------------------------------- #
# The cross-section
# --------------------------------------------------------------------------- #
def taper(x):
    """How the section shrinks over the nose: (width, height above NOSE_Z, depth below it)."""
    u = min(max((x - NOSE0) / NOSE_LEN, 0.0), 1.0)
    return (1.0 - u ** 2.6) ** 0.55, (1.0 - u ** 1.9) ** 0.75, (1.0 - u ** 4.0) ** 0.5


def ring(half, x, nose):
    """The half-section at x: [(y, z)] on the left, from the bottom up."""
    if not nose or x <= NOSE0:
        return list(half)
    w, h, d = taper(x)
    return [(y * w, NOSE_Z + (z - NOSE_Z) * (h if z > NOSE_Z else d)) for y, z in half]


def section_normals(half):
    out = []
    for k in range(len(half)):
        a, b = half[max(k - 1, 0)], half[min(k + 1, len(half) - 1)]
        out.append((b[1] - a[1], a[0] - b[0]))
    out[-1] = (0.0, 1.0)
    return out


def skin(mesh, half, stations, nose, choose, inward=False, sides=(1.0, -1.0)):
    """The surface of a half-section and its mirror image between the x stations.
    choose(x0, x1, k, side) gives segment k's material there, or None for a hole."""
    rings = [ring(half, x, nose) for x in stations]
    flat = [section_normals(r) for r in rings]
    norms = []
    for i, x in enumerate(stations):
        i0, i1 = max(i - 1, 0), min(i + 1, len(stations) - 1)
        row = []
        for k, (ny, nz) in enumerate(flat[i]):
            # Lean the normal by how fast the section shrinks here.
            dx = stations[i1] - stations[i0]
            dy, dz = ((rings[i1][k][c] - rings[i0][k][c]) / dx if dx else 0.0 for c in range(2))
            l = math.hypot(ny, nz) or 1.0
            row.append(unit((-(dy * ny + dz * nz) / l, ny / l, nz / l)))
        norms.append(row)
    turn = -1.0 if inward else 1.0
    for sg in sides:
        for i in range(len(stations) - 1):
            for k in range(len(half) - 1):
                mat = choose(stations[i], stations[i + 1], k, sg)
                if not mat:
                    continue
                pts, ns = [], []
                for a, b in ((i, k), (i + 1, k), (i + 1, k + 1), (i, k + 1)):
                    y, z = rings[a][b]
                    n = norms[a][b]
                    pts.append((stations[a], sg * y, z))
                    ns.append((n[0] * turn, sg * n[1] * turn, n[2] * turn))
                mesh.face(mat, pts, ns, [(p[0], p[2]) for p in pts])


def at(half, z):
    return next(k for k, p in enumerate(half) if p[1] == z)


OUT_K = {z: at(OUT, z) for z in (FLOOR, SILL, HEAD, DOOR_TOP)}
IN_K = {z: at(IN, z) for z in (FLOOR, SILL, HEAD, DOOR_TOP)}


# --------------------------------------------------------------------------- #
# A car
# --------------------------------------------------------------------------- #
class Car:
    def __init__(self, name):
        self.name, self.nose = name, name == "nose"
        self.x0, self.x1 = -CARS[name] / 2.0, CARS[name] / 2.0
        self.body1 = NOSE0 if self.nose else self.x1        # the end of the constant section
        self.doors = DOORS[name]
        self.ends = (-1.0,) if self.nose else (-1.0, 1.0)   # the ends with a gangway
        self.windows = self._windows(2.0)
        self.ribbons = self._windows(99.0)                  # the same unbroken, for the far LODs

    def _windows(self, pane):
        """The side windows, [(x0, x1)]: panes of up to `pane` metres between the doors' pockets."""
        clear = DOOR_HALF + POCKET
        edges = [self.x0 + 0.55]
        for d in self.doors:
            edges += [d - clear, d + clear]
        edges.append(NOSE0 + SCREEN[0] * NOSE_LEN if self.nose else self.x1 - 0.55)
        out = []
        for a, b in zip(edges[::2], edges[1::2]):
            n = max(1, math.ceil((b - a) / pane))
            out += [(a + (b - a) * k / n + 0.05, a + (b - a) * (k + 1) / n - 0.05) for k in range(n)]
        return out

    def seats(self):
        """(rows, benches): rows [(x, facing)], benches [(x0, x1)] against both walls."""
        if self.nose:
            a, b = self.doors[0] + 1.75, self.doors[1] - 1.75
            benches = [(self.x0 + 0.5, self.doors[0] - 1.45), (self.doors[1] + 1.45, DASH - 1.6)]
        else:
            a, b = self.doors[0] + 1.75, self.doors[1] - 1.75
            benches = [(self.x0 + 0.5, self.doors[0] - 1.45), (self.doors[1] + 1.45, self.x1 - 0.5)]
        n = int((b - a) / ROW) + 1
        first = (a + b) / 2.0 - (n - 1) * ROW / 2.0
        # Facing the middle of the car from either half.
        rows = [(first + ROW * k, 1.0 if k < n / 2 else -1.0) for k in range(n)]
        return rows, benches

    def poles(self):
        return [(d + sx * 1.02, sy * 0.52) for d in self.doors for sx in (-1.0, 1.0) for sy in (-1.0, 1.0)]

    # ------------------------------------------------------------------ mesh
    def stations(self, lod):
        """The x's the skin is cut at: every edge of a window or door, and the nose's rings."""
        xs = {self.x0, self.body1}
        for a, b in self.windows if lod < 2 else self.ribbons:
            xs |= {a, b}
        for d in self.doors:
            xs |= {d - DOOR_HALF, d + DOOR_HALF}
        if self.nose:
            n = (22, 13, 9, 5)[lod]
            for k in range(1, n + 1):       # closer together toward the tip
                xs.add(NOSE0 + NOSE_LEN * (1.0 - (1.0 - k / n) ** 1.6))
            for u in SCREEN:
                xs.add(NOSE0 + u * NOSE_LEN)
        out = []
        for x in sorted(xs):
            if not out or x - out[-1] > 1e-4:
                out.append(x)
        return out

    def _kind(self, x0, x1):
        m = (x0 + x1) / 2.0
        if any(abs(m - d) < DOOR_HALF for d in self.doors):
            return "door"
        if any(a - 1e-6 <= x0 and x1 <= b + 1e-6 for a, b in self.windows + self.ribbons):
            return "window"
        return "wall"

    def _screen(self, x0, x1):
        a, b = (NOSE0 + u * NOSE_LEN for u in SCREEN)
        return self.nose and a - 1e-6 <= x0 and x1 <= b + 1e-6

    def exterior(self, mesh, lod):
        k_floor, k_sill, k_head, k_top = (OUT_K[z] for z in (FLOOR, SILL, HEAD, DOOR_TOP))
        see = lod < 2                       # real windows, with the inside behind them
        ribbon = [(a - 0.05, b + 0.05) for a, b in self.windows]

        def choose(x0, x1, k, _side):
            kind, m = self._kind(x0, x1), (x0 + x1) / 2.0
            if kind == "door" and k_floor <= k < k_top:
                if lod == 0 or see:
                    return None
                return "window" if k_sill <= k < k_head else "body"
            if self._screen(x0, x1) and k >= k_top:
                return None if see else "window"
            if k_sill <= k < k_head:
                if kind == "window":
                    return None if see else "window"
                if any(a < m < b for a, b in ribbon) or (self.nose and NOSE0 < m < NOSE0 + 0.62 * NOSE_LEN):
                    return "dark"
            if self.nose and m > NOSE0 + 0.2 * NOSE_LEN and k_head <= k < k_top and m < NOSE0 + SCREEN[1] * NOSE_LEN:
                return "dark"               # the screen's surround
            if self.nose and m > NOSE0 + 0.955 * NOSE_LEN:
                return "dark"
            if k == k_floor:
                return "accent"             # the stripe under the windows
            return "skirt" if k < 2 else "body"

        half = OUT if lod < 2 else [OUT[k] for k in ((0, 2, 3, 4, 5, 7, 8, 10, 12) if lod == 2 else (0, 3, 4, 5, 7, 8, 12))]
        if lod >= 2:
            keep = {z: at(half, z) for z in (FLOOR, SILL, HEAD, DOOR_TOP)}
            full = choose

            def choose(x0, x1, k, side):   # noqa: F811 -- the coarse section's segments, by height
                z = (half[k][1] + half[k + 1][1]) / 2.0
                j = next(q for q in range(len(OUT) - 1) if OUT[q][1] <= z < OUT[q + 1][1])
                return full(x0, x1, j, side)
            assert keep
        skin(mesh, half, self.stations(lod), self.nose, choose)

        # The underside, and the slot the guide beam runs in.
        end = NOSE0 + 0.82 * NOSE_LEN if self.nose else self.x1
        mesh.face("skirt", [(self.x0, -BEAM, BELLY), (end, -BEAM, BELLY), (end, BEAM, BELLY), (self.x0, BEAM, BELLY)], (0, 0, -1))
        if lod < 3:
            body = self.body1
            for sg in (-1.0, 1.0):
                y0, y1 = sg * BEAM, sg * OUT[0][0]
                mesh.face("skirt", [(self.x0, y0, BELLY), (body, y0, BELLY), (body, y0, OUT[0][1]), (self.x0, y0, OUT[0][1])], (0, -sg, 0))
                mesh.face("skirt", [(self.x0, y0, OUT[0][1]), (body, y0, OUT[0][1]), (body, y1, OUT[0][1]), (self.x0, y1, OUT[0][1])], (0, 0, -1))

        for e in self.ends:
            self._end(mesh, e, lod)
        if self.nose:
            self._lamps(mesh, lod)
        if see:
            self._panes(mesh, lod)
            self._door_leaves(mesh, lod)

    def _end(self, mesh, e, lod):
        """An end wall with its gangway and a window either side of it."""
        x = self.x0 if e < 0 else self.x1
        poly = [(y, z) for y, z in OUT] + [(-y, z) for y, z in OUT[-2::-1]]
        # Down to the slot for the beam: the part below the belly is two flaps.
        body = clip(poly, 1, BELLY, True)
        holes = [(-GANGWAY, FLOOR, GANGWAY, DOOR_TOP)] if lod < 2 else []
        panes = [(sg * 0.95 - 0.27, SILL, sg * 0.95 + 0.27, HEAD) for sg in (-1.0, 1.0)]
        wall(mesh, "body" if lod < 3 else "dark", x, body, holes + (panes if lod < 2 else []), e)
        if lod >= 2:
            if lod == 2:
                mesh.box("rubber", (min(x, x + e * GAP / 2), -0.62, 0.2), (max(x, x + e * GAP / 2), 0.62, 2.66))
            return
        for y0, z0, y1, z1 in panes:
            mesh.face("glass", [(x, y0, z0), (x, y1, z0), (x, y1, z1), (x, y0, z1)], (e, 0, 0))
        for sg in (-1.0, 1.0):
            flap = clip(clip(poly, 1, BELLY, False), 0, sg * BEAM, sg > 0)
            if len(flap) >= 3:
                mesh.face("skirt", [(x, y, z) for y, z in flap], (e, 0, 0))
        # The bellows: half of it is this car's.
        a, b = sorted((x, x + e * GAP / 2.0))
        folds = 3 if lod == 0 else 1
        for k in range(folds):
            p, q = a + (b - a) * k / folds, a + (b - a) * (k + 1) / folds
            m, r = (p + q) / 2.0, 0.05 if lod == 0 else 0.0
            for (xa, ra), (xb, rb) in (((p, 0.0), (m, r)), ((m, r), (q, 0.0))):
                w0, w1, z0, z1 = 0.62 + ra, 0.62 + rb, 2.62 + ra, 2.62 + rb
                for sg in (-1.0, 1.0):
                    mesh.face("rubber", [(xa, sg * w0, 0.2), (xb, sg * w1, 0.2), (xb, sg * w1, z1), (xa, sg * w0, z0)], (0, sg, 0))
                mesh.face("rubber", [(xa, -w0, z0), (xb, -w1, z1), (xb, w1, z1), (xa, w0, z0)], (0, 0, 1))
        inner = x - e * 0.09
        a, b = sorted((inner, x + e * GAP / 2.0))
        for sg in (-1.0, 1.0):
            mesh.face("liner", [(a, sg * GANGWAY, FLOOR), (b, sg * GANGWAY, FLOOR), (b, sg * GANGWAY, DOOR_TOP), (a, sg * GANGWAY, DOOR_TOP)], (0, -sg, 0))
        mesh.face("liner", [(a, -GANGWAY, DOOR_TOP), (b, -GANGWAY, DOOR_TOP), (b, GANGWAY, DOOR_TOP), (a, GANGWAY, DOOR_TOP)], (0, 0, -1))
        mesh.face("metal", [(a, -GANGWAY, FLOOR), (b, -GANGWAY, FLOOR), (b, GANGWAY, FLOOR), (a, GANGWAY, FLOOR)], (0, 0, 1))
        lining = [(y, z) for y, z in IN] + [(-y, z) for y, z in IN[-2::-1]]
        wall(mesh, "liner", inner, lining, holes + panes, -e)
        if lod == 0:
            for y0, z0, y1, z1 in panes:
                self._reveal(mesh, sorted((inner, x)), y0, z0, y1, z1)

    @staticmethod
    def _reveal(mesh, xs, y0, z0, y1, z1):
        a, b = xs
        mesh.face("dark", [(a, y0, z0), (b, y0, z0), (b, y1, z0), (a, y1, z0)], (0, 0, 1))
        mesh.face("dark", [(a, y0, z1), (b, y0, z1), (b, y1, z1), (a, y1, z1)], (0, 0, -1))
        mesh.face("dark", [(a, y0, z0), (b, y0, z0), (b, y0, z1), (a, y0, z1)], (0, 1, 0))
        mesh.face("dark", [(a, y1, z0), (b, y1, z0), (b, y1, z1), (a, y1, z1)], (0, -1, 0))

    def _lamps(self, mesh, lod):
        """A slanting pair of headlamps, just proud of the nose."""
        xa, xb = (NOSE0 + u * NOSE_LEN for u in (0.80, 0.935))
        k = OUT_K[SILL]
        for sg in (-1.0, 1.0):
            pts = []
            for x, f0, f1 in ((xa, 0.35, 0.60), (xb, 0.0, 0.45)):
                r = ring(OUT, x, True)
                for f in (f0, f1):
                    a, b = r[k - 1], r[k + 1]
                    pts.append((x + 0.02, sg * (a[0] + (b[0] - a[0]) * f + 0.015), a[1] + (b[1] - a[1]) * f + 0.01))
            n = unit((0.45, sg, 0.35))
            mesh.face("headlamp", [pts[0], pts[2], pts[3], pts[1]], n)

    def _panes(self, mesh, lod):
        """The glass, a finger's width inside the skin."""
        inset = [(y - 0.02 if z < 2.9 else y, z - (0.02 if z > DOOR_TOP else 0.0)) for y, z in OUT]
        k_sill, k_head, k_top = (OUT_K[z] for z in (SILL, HEAD, DOOR_TOP))
        xs = self.stations(lod)
        skin(mesh, inset, xs, self.nose, lambda a, b, k, s: "glass" if (
            (self._kind(a, b) == "window" and k_sill <= k < k_head) or (self._screen(a, b) and k >= k_top)) else None)
        if lod:
            return
        # The windows' reveals, from the skin to the lining.
        for x0, x1 in self.windows:
            inside = [x for x in xs if x0 - 1e-6 <= x <= x1 + 1e-6]
            for z, up in ((SILL, 1.0), (HEAD, -1.0)):
                for a, b in zip(inside, inside[1:]):
                    q = []
                    for x in (a, b):
                        q.append((x, ring(OUT, x, self.nose)[OUT_K[z]], ring(IN, x, self.nose)[IN_K[z]]))
                    for sg in (-1.0, 1.0):
                        (xa, oa, ia), (xb, ob, ib) = q
                        mesh.face("dark", [(xa, sg * oa[0], oa[1]), (xb, sg * ob[0], ob[1]), (xb, sg * ib[0], ib[1]), (xa, sg * ia[0], ia[1])], (0, 0, up))
            for x, nx in ((x0, 1.0), (x1, -1.0)):
                self._jamb(mesh, "dark", x, nx, SILL, HEAD)

    def _jamb(self, mesh, mat, x, nx, z0, z1):
        o, i = ring(OUT, x, self.nose), ring(IN, x, self.nose)
        outer = [p for p in o[OUT_K[z0]:OUT_K[z1] + 1]]
        inner = [p for p in i[IN_K[z0]:IN_K[z1] + 1]]
        for sg in (-1.0, 1.0):
            n = max(len(outer), len(inner))
            for k in range(n - 1):
                pick = lambda r, q: r[min(q, len(r) - 1)]   # noqa: E731 -- the two sides have different counts
                quad = [pick(outer, k), pick(outer, k + 1), pick(inner, k + 1), pick(inner, k)]
                mesh.face(mat, [(x, sg * y, z) for y, z in quad], (nx, 0, 0))

    def _door_leaves(self, mesh, lod):
        """Two leaves a door, running in the wall between skin and lining."""
        zs = [FLOOR, SILL, 1.60, HEAD, DOOR_TOP]
        mid = {}
        for z in zs:
            mid[z] = (next(p[0] for p in OUT if p[1] == z) + next(p[0] for p in IN if p[1] == z)) / 2.0
        for d in self.doors:
            for sg in (-1.0, 1.0):
                for way in (-1.0, 1.0):
                    x0, x1 = sorted((d + way * (DOOR_HALF + 0.04), d + way * 0.004))
                    mesh.slide = (way * DOOR_HALF, sg)
                    g0, g1 = x0 + 0.13, x1 - 0.13
                    for za, zb in zip(zs, zs[1:]):
                        glazed = SILL <= za and zb <= HEAD
                        for off, face in ((0.022, sg), (-0.022, -sg)):
                            ya, yb = mid[za] + off, mid[zb] + off
                            n = unit((0.0, face, (ya - yb) / (zb - za) * (1 if face == sg else -1)))
                            for xa, xb in ((x0, g0), (g0, g1), (g1, x1)) if glazed else ((x0, x1),):
                                pane = glazed and (xa, xb) == (g0, g1)
                                if pane and off < 0:
                                    continue
                                mat = "glass" if pane else ("body" if face == sg else "liner")
                                mesh.face(mat, [(xa, sg * ya, za), (xb, sg * ya, za), (xb, sg * yb, zb), (xa, sg * yb, zb)], n)
                    if lod == 0:            # the rubber edges that meet
                        x = d + way * 0.004
                        for za, zb in zip(zs, zs[1:]):
                            mesh.face("rubber", [(x, sg * (mid[za] - 0.022), za), (x, sg * (mid[za] + 0.022), za), (x, sg * (mid[zb] + 0.022), zb), (x, sg * (mid[zb] - 0.022), zb)], (-way, 0, 0))
                    mesh.slide = (0.0, 0.0)
                for a, b, z0, z1 in STEPS:
                    out = 0.0 if b < HALF_W else b - 1.44       # how far it comes
                    mesh.slide = (sg * out, 2.0 * sg)
                    y0, y1 = sorted((sg * (a - out), sg * (b - out)))
                    mesh.box("metal", (d - DOOR_HALF + 0.03, y0, z0), (d + DOOR_HALF - 0.03, y1, z1))
                    y0, y1 = sorted((sg * (b - out - 0.04), sg * (b - out)))
                    mesh.box("yellow", (d - DOOR_HALF + 0.03, y0, z1 - 0.01), (d + DOOR_HALF - 0.03, y1, z1 + 0.003), "-z")
                    mesh.slide = (0.0, 0.0)
                y0, y1 = sorted((sg * 1.25, sg * 1.50))
                mesh.face("yellow" if lod == 0 else "metal",    # the threshold
                          [(d - DOOR_HALF, y0, FLOOR + 0.004), (d + DOOR_HALF, y0, FLOOR + 0.004), (d + DOOR_HALF, y1, FLOOR + 0.004), (d - DOOR_HALF, y1, FLOOR + 0.004)], (0, 0, 1))
                o, i = next(p for p in OUT if p[1] == DOOR_TOP)[0], next(p for p in IN if p[1] == DOOR_TOP)[0]
                mesh.face("dark", [(d - DOOR_HALF, sg * i, DOOR_TOP), (d + DOOR_HALF, sg * i, DOOR_TOP), (d + DOOR_HALF, sg * o, DOOR_TOP), (d - DOOR_HALF, sg * o, DOOR_TOP)], (0, 0, -1))
            for x, nx in ((d - DOOR_HALF, 1.0), (d + DOOR_HALF, -1.0)):
                self._jamb(mesh, "dark", x, nx, FLOOR, DOOR_TOP)

    def interior(self, mesh, lod):
        k_sill, k_head, k_top = (IN_K[z] for z in (SILL, HEAD, DOOR_TOP))
        a = self.x0 + 0.09
        b = NOSE0 + 0.90 * NOSE_LEN if self.nose else self.x1 - 0.09
        xs = [a] + [x for x in self.stations(lod) if a + 1e-4 < x < b - 1e-4] + [b]

        def choose(x0, x1, k, _side):
            kind = self._kind(x0, x1)
            if kind == "door" and k < k_top:
                return None
            if kind == "window" and k_sill <= k < k_head:
                return None
            if self._screen(x0, x1) and k >= k_top:
                return None
            lamp = k == next(q for q in range(len(IN)) if IN[q][0] == 0.62)
            return "lamp" if lamp and x1 < NOSE0 + 0.3 * NOSE_LEN + 1e-6 else "liner"
        skin(mesh, IN, xs, self.nose, choose, inward=True)

        end = DASH if self.nose else b
        fx = [x for x in xs if x < end] + [end]
        for x0, x1 in zip(fx, fx[1:]):
            w0, w1 = (ring(IN, x, self.nose)[0][0] for x in (x0, x1))
            mesh.face("floor", [(x0, -w0, FLOOR), (x1, -w1, FLOOR), (x1, w1, FLOOR), (x0, w0, FLOOR)], (0, 0, 1))
        if self.nose:                       # a shelf under the windscreen
            w = ring(IN, DASH, True)[1][0]
            mesh.face("liner", [(DASH, -w, FLOOR), (DASH, w, FLOOR), (DASH, w, SILL), (DASH, -w, SILL)], (-1, 0, 0))
            dx = [DASH] + [x for x in xs if x > DASH + 1e-4]
            for x0, x1 in zip(dx, dx[1:]):
                w0, w1 = (ring(IN, x, True)[1][0] + 0.03 for x in (x0, x1))
                mesh.face("dark", [(x0, -w0, SILL), (x1, -w1, SILL), (x1, w1, SILL), (x0, w0, SILL)], (0, 0, 1))
        rows, benches = self.seats()
        for x, way in rows:
            for sg in (-1.0, 1.0):
                self._seats(mesh, lod, lambda p, w, z, x=x, way=way, sg=sg: (x + way * p, sg * w, z), SEAT_T, 2)
        for x0, x1 in benches:
            n = int((x1 - x0) / SEAT_W)
            m = (x0 + x1 - n * SEAT_W) / 2.0
            for sg in (-1.0, 1.0):          # along the wall, facing the aisle
                self._seats(mesh, lod, lambda p, w, z, m=m, sg=sg: (m + w, sg * (1.02 - p), z), 0.0, n)
        if lod:
            return
        for x, y in self.poles():
            mesh.pole("metal", (x, y, FLOOR), (x, y, CEILING), 0.019)
        # Handrails over the aisle, with straps.
        for d0, d1 in [(self.x0 + 0.6, self.doors[0] - 1.02), (self.doors[0] + 1.02, self.doors[1] - 1.02),
                       (self.doors[1] + 1.02, DASH - 1.4 if self.nose else self.x1 - 0.6)]:
            for y in (-0.52, 0.52):
                mesh.pole("metal", (d0, y, 2.42), (d1, y, 2.42), 0.016)
                n = max(2, int((d1 - d0) / 0.75))
                for k in range(n):
                    x = d0 + (d1 - d0) * (k + 0.5) / n
                    mesh.box("dark", (x - 0.012, y - 0.004, 2.22), (x + 0.012, y + 0.004, 2.42), "+z -z")
                    mesh.box("yellow", (x - 0.055, y - 0.011, 2.19), (x + 0.055, y + 0.011, 2.22))
                for x in (d0, d1):
                    mesh.pole("metal", (x, y, 2.42), (x, y, CEILING), 0.012, 4)

    @staticmethod
    def _seats(mesh, lod, place, w0, count):
        """Seats side by side from w0 on. In their profile p is forward, z up."""
        f = FLOOR
        if lod:
            for p0, z0, p1, z1 in ((-0.24, 0.36, 0.24, 0.47), (-0.36, 0.47, -0.27, 1.15)):
                prof = [(p0, f + z0), (p1, f + z0), (p1, f + z1), (p0, f + z1)]
                mesh.extrude("seat", prof, place, w0, w0 + count * SEAT_W)
            return
        shell = [(0.21, f + 0.35), (0.25, f + 0.40), (0.22, f + 0.465), (0.05, f + 0.455), (-0.17, f + 0.43), (-0.235, f + 0.47),
                 (-0.275, f + 0.72), (-0.315, f + 1.02), (-0.335, f + 1.16),
                 (-0.385, f + 1.15), (-0.375, f + 1.00), (-0.345, f + 0.70), (-0.315, f + 0.42), (-0.22, f + 0.35),
                 (0.05, f + 0.355), (0.12, f + 0.35), (0.17, f + 0.345), (0.19, f + 0.345)]
        for k in range(count):
            mesh.extrude("seat", shell, place, w0 + k * SEAT_W + 0.008, w0 + (k + 1) * SEAT_W - 0.008)
        for w in (w0 + 0.12, w0 + count * SEAT_W - 0.12):
            mesh.extrude("metal", [(-0.20, f), (0.12, f), (0.10, f + 0.36), (-0.18, f + 0.36)], place, w - 0.02, w + 0.02)
        if count == 2:                      # a handle on the aisle seat's corner
            mesh.extrude("yellow", [(-0.40, f + 0.98), (-0.375, f + 0.98), (-0.39, f + 1.19), (-0.415, f + 1.19)], place, w0 + 0.01, w0 + 0.05)

    # ------------------------------------------------------------- collision
    def boxes(self):
        """What the player collides with, [(x0, y0, z0, x1, y1, z1)], but for the doors."""
        out = []
        reach = GAP / 2.0
        f1 = DASH if self.nose else self.x1
        lo, hi = self.x0 - reach, f1 + (0.0 if self.nose else reach)
        out.append((lo, -HALF_W, BELLY, hi, HALF_W, FLOOR))
        steps = [(NOSE0 + (DASH - NOSE0) * k / 4, NOSE0 + (DASH - NOSE0) * (k + 1) / 4) for k in range(4)] if self.nose else []
        for sg in (-1.0, 1.0):
            def side(x0, y0, z0, x1, y1, z1, sg=sg):
                a, b = sorted((sg * y0, sg * y1))
                out.append((x0, a, z0, x1, b, z1))
            side(self.x0, BEAM, OUT[0][1], self.body1, HALF_W - 0.03, BELLY)
            x = self.x0
            for d in self.doors:
                side(x, 1.38, FLOOR, d - DOOR_HALF, HALF_W, 2.75)
                side(d - DOOR_HALF, 1.25, DOOR_TOP, d + DOOR_HALF, HALF_W, 2.75)
                x = d + DOOR_HALF
            side(x, 1.38, FLOOR, self.body1, HALF_W, 2.75)
            for x0, x1 in steps:
                w = taper(x1)[0]
                side(x0, 1.38 * w, FLOOR, x1, HALF_W * w, 2.5)
            for e in self.ends:
                a, b = sorted((e * abs(self.x0), e * (abs(self.x0) - 0.09)))
                side(a, GANGWAY, FLOOR, b, 1.40, 2.75)
                a, b = sorted((e * abs(self.x0), e * (abs(self.x0) + reach)))
                side(a, GANGWAY, FLOOR, b, 0.62, 2.62)
        for e in self.ends:
            a, b = sorted((e * (abs(self.x0) - 0.09), e * (abs(self.x0) + reach)))
            out.append((a, -0.62, DOOR_TOP, b, 0.62, 2.68))
        out.append((self.x0, -1.42, 2.72, self.body1, 1.42, 2.86))
        out.append((self.x0, -1.05, 2.86, self.body1, 1.05, ROOF - 0.03))
        top = lambda x: ring(OUT, x, True)[-1][1]       # noqa: E731
        for x0, x1 in steps:                # the nose's roof, coming down over the lounge
            out.append((x0, -1.35, top(x1) - 0.10, x1, 1.35, top((x0 + x1) / 2)))
        if self.nose:
            n = 6
            for k in range(n):
                x0, x1 = (DASH + (self.x1 - DASH) * q / n for q in (k, k + 1))
                w = HALF_W * taper(x0)[0]
                out.append((x0, -w, OUT[0][1] * taper(x0)[2], x1, w, top((x0 + x1) / 2)))
        rows, benches = self.seats()
        for x, way in rows:
            for sg in (-1.0, 1.0):
                y0, y1 = sorted((sg * SEAT_T, sg * (SEAT_T + 2 * SEAT_W)))
                for p0, p1, z in ((-0.24, 0.24, 0.46), (-0.38, -0.24, 1.16)):
                    a, b = sorted((x + way * p0, x + way * p1))
                    out.append((a, y0, FLOOR, b, y1, FLOOR + z))
        for x0, x1 in benches:
            n = int((x1 - x0) / SEAT_W)
            m = (x0 + x1) / 2.0
            for sg in (-1.0, 1.0):
                for ya, yb, z in ((0.78, 1.26, 0.46), (1.26, 1.40, 1.16)):
                    y0, y1 = sorted((sg * ya, sg * yb))
                    out.append((m - n * SEAT_W / 2, y0, FLOOR, m + n * SEAT_W / 2, y1, FLOOR + z))
        out += [(x - 0.017, y - 0.017, FLOOR, x + 0.017, y + 0.017, CEILING) for x, y in self.poles()]
        return [tuple(round(c, 4) for c in b) for b in out]


def build(name, lod):
    car, mesh = Car(name), Mesh()
    car.exterior(mesh, lod)
    if lod < 2:
        car.interior(mesh, lod)
    return mesh


# --------------------------------------------------------------------------- #
# Files
# --------------------------------------------------------------------------- #
def write_glb(path, mesh, name):
    """glTF is Y-up: local (x, y, z) is written (x, z, -y), as the other models."""
    chunks, views, accessors, prims, mats, at_byte = [], [], [], [], [], 0

    def add(data, target, count, ctype, kind, lo=None, hi=None):
        nonlocal at_byte
        pad = b"\0" * (-len(data) % 4)
        views.append(dict(buffer=0, byteOffset=at_byte, byteLength=len(data), target=target))
        chunks.append(data + pad)
        at_byte += len(data) + len(pad)
        a = dict(bufferView=len(views) - 1, componentType=ctype, count=count, type=kind)
        if lo:
            a.update(min=lo, max=hi)
        accessors.append(a)
        return len(accessors) - 1

    for mat, color in MATERIALS:
        corners = mesh.v[mat]
        if not corners:
            continue
        index, verts, ids = {}, [], []
        for p, n, uv, slide in corners:
            key = tuple(round(c, 5) for c in (p[0], p[2], -p[1], n[0], n[2], -n[1], uv[0], uv[1], *slide))
            if key not in index:
                index[key] = len(verts)
                verts.append(key)
            ids.append(index[key])
        pos = [v[0:3] for v in verts]
        attrs = dict(
            POSITION=add(b"".join(struct.pack("<3f", *p) for p in pos), 34962, len(verts), 5126, "VEC3",
                         [min(p[c] for p in pos) for c in range(3)], [max(p[c] for p in pos) for c in range(3)]),
            NORMAL=add(b"".join(struct.pack("<3f", *v[3:6]) for v in verts), 34962, len(verts), 5126, "VEC3"),
            TEXCOORD_0=add(b"".join(struct.pack("<2f", *v[6:8]) for v in verts), 34962, len(verts), 5126, "VEC2"),
            TEXCOORD_1=add(b"".join(struct.pack("<2f", *v[8:10]) for v in verts), 34962, len(verts), 5126, "VEC2"))
        idx = add(struct.pack(f"<{len(ids)}I", *ids), 34963, len(ids), 5125, "SCALAR")
        # min/max must be exact for the stored floats.
        a = accessors[attrs["POSITION"]]
        a["min"], a["max"] = ([struct.unpack("<f", struct.pack("<f", c))[0] for c in a[k]] for k in ("min", "max"))
        m = dict(name=mat, pbrMetallicRoughness=dict(baseColorFactor=[*color, 0.3 if mat == "glass" else 1.0], metallicFactor=0.0, roughnessFactor=0.5))
        if mat == "glass":
            m["alphaMode"] = "BLEND"
        if mat in ("lamp", "headlamp"):
            m["emissiveFactor"] = list(color)
        mats.append(m)
        prims.append(dict(attributes=attrs, indices=idx, material=len(mats) - 1))
    doc = dict(asset=dict(version="2.0", generator="Eschaton tools/trains.py"), scene=0, scenes=[dict(nodes=[0])],
               nodes=[dict(mesh=0, name=name)], meshes=[dict(name=name, primitives=prims)], materials=mats,
               accessors=accessors, bufferViews=views, buffers=[dict(byteLength=at_byte)])
    js = json.dumps(doc, separators=(",", ":")).encode()
    js += b" " * (-len(js) % 4)
    blob = b"".join(chunks)
    with open(path, "wb") as f:
        f.write(struct.pack("<4sII", b"glTF", 2, 12 + 8 + len(js) + 8 + len(blob)))
        f.write(struct.pack("<I4s", len(js), b"JSON") + js + struct.pack("<I4s", len(blob), b"BIN\0") + blob)


def layout():
    """The cars of a train: [(name, x of its middle, turned)], about the train's middle."""
    total = sum(CARS[c] for c, _ in TRAIN) + GAP * (len(TRAIN) - 1)
    x, out = -total / 2.0, []
    for car, turned in TRAIN:
        out.append((car, round(x + CARS[car] / 2.0, 4), turned))
        x += CARS[car] + GAP
    return total, out


def check():
    # Clear of the kerb and the arches on the outside, and of a train on the other beam.
    assert ms.TRACK_Y + HALF_W < min(ms.ARCH_Y[0], ms.KERB[0]) - 0.1
    assert HALF_W < ms.TRACK_Y - 0.5
    assert BEAM > ms.TRACK + 0.05 and OUT[0][1] > ms.DECK_TOP + 0.2 and BELLY > 0.05
    total, _ = layout()
    # From the kerb by the steps to the floor, none higher than the player's step (0.35 m), and
    # the first as far out as the kerb.
    climb = [ms.KERB[2]] + [s[3] for s in STEPS] + [FLOOR]
    assert max(b - a for a, b in zip(climb, climb[1:])) < 0.34
    assert 0.0 <= STEPS[0][1] - (ms.KERB[0] - ms.TRACK_Y) < 0.03
    assert total / 2.0 < 2.5 * ms.SPAN - 10.0       # an axis line runs on that far past its last station


def write(out):
    check()
    os.makedirs(out, exist_ok=True)
    total, cars = layout()
    index = dict(version=1, tool="tools/trains.py", lod_bands=LOD_BANDS,
                 length=round(total, 4), half_width=HALF_W, steps=STEPS, floor=FLOOR, roof=ROOF, underside=OUT[0][1],
                 track=ms.TRACK_Y, accents=ACCENTS, materials=[dict(name=n, color=c) for n, c in MATERIALS], cars=[],
                 train=[dict(car=c, x=x, turned=t) for c, x, t in cars])
    for name, length in CARS.items():
        lods = []
        for lod in range(len(LOD_BANDS) + 1):
            mesh = build(name, lod)
            write_glb(os.path.join(out, f"{name}_lod{lod}.glb"), mesh, f"{name}_lod{lod}")
            lods.append(dict(glb=f"{name}_lod{lod}.glb", triangles=mesh.tris))
        car = Car(name)
        index["cars"].append(dict(
            name=name, length=length, lods=lods, boxes=car.boxes(),
            doors=[dict(x=d, side=int(s), half=DOOR_HALF, y=round((OUT[OUT_K[FLOOR]][0] + IN[0][0]) / 2, 3), z0=FLOOR, z1=DOOR_TOP)
                   for d in car.doors for s in (-1, 1)]))
        print(f"  {name:5s} {length:.0f} m  tris {[q['triangles'] for q in lods]}, {len(index['cars'][-1]['boxes'])} boxes, "
              f"{len(car.windows)} windows a side, {2 * len(car.seats()[0])} seats abreast rows")
    with open(os.path.join(out, "index.json"), "w") as f:
        json.dump(index, f, indent=1)
    print(f"  a train is {total:.1f} m")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "models", "trains"))
    write(os.path.normpath(ap.parse_args().out))
