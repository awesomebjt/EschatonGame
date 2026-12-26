"""
figure_cars.py  --  the cars: electric, one sweep from nose to tail, a glass canopy, a bar of light across
either end; and the pods, the taller ones that carry six.

A body is one closed surface of rings along y (Shape.ring): its outline from above, its shoulder line and
its roof line are three smooth curves, and every ring has its points at the same places round it (ROWS), so
the sill, the shoulder, the glass's lower edge and the roof rails are lines of the mesh all the way along.
What a face is made of follows from its row and its place along y. The wheel arches are clipped out of it face
by face, so that every panel stays what it is (Forma's cut joins flat neighbours, which loses the doors'
seams); Forma models the wheels and the seats and checks that every solid is watertight.

Glass is a mesh of its own, drawn blended (render/figure_renderer.*), on the two nearest LODs, so whoever is
inside shows; from further off it is dark and mirrors the sky.
"""

import math

import numpy as np
import shapely
from shapely.geometry import Polygon

import figure_kit as fk
from figure_kit import GLASS, GLOW, PLAIN, SHINY, TINT_A, block, carve, forma, sweep

TRIM = (0.045, 0.047, 0.052)
LINING = (0.10, 0.10, 0.11)
SEAT, PALE = (0.62, 0.60, 0.56), (0.42, 0.41, 0.39)
WINDOW = (0.045, 0.055, 0.065)
WHITE_LIGHT, RED_LIGHT = (0.93, 0.97, 1.0), (1.0, 0.10, 0.07)
TYRE, DISC = (0.055, 0.055, 0.06), (0.50, 0.52, 0.55)

# A ring's points from the middle of the floor up one side to the middle of the roof: their share of the half
# width, and their height: "f" up from the floor to the shoulder, "g" from the shoulder to the roof.
ROWS = [(0.00, "f", 0.00), (0.80, "f", 0.00), (0.925, "f", 0.045), (0.965, "f", 0.13), (0.985, "f", 0.26), (1.00, "f", 0.50), (0.998, "f", 0.72),
        (0.982, "f", 0.90), (0.955, "f", 1.00), (0.915, "g", 0.10), (0.850, "g", 0.42), (0.775, "g", 0.72), (0.725, "g", 0.865), (0.675, "g", 0.935),
        (0.46, "g", 0.985), (0.23, "g", 0.997), (0.00, "g", 1.00)]
SILL, BELT, RAIL0, RAIL1 = 3, 9, 12, 13             # rows: the sill's top, the glass's foot, the roof rail
FEW = [0, 2, 3, 5, 8, 9, 11, 12, 13, 14, 16]        # those kept on the second LOD


class Shape:
    def __init__(self, name, length, width, roof, shoulder, top, plan, floor, wheel, wheel_y, glass_y, side_y, pillar, doors, seats, rows=ROWS):
        self.name, self.length, self.width, self.roof = name, length, width, roof
        self.shoulder, self.top, self.plan, self.floor = shoulder, top, plan, floor      # curves (y, value), nose first
        self.wheel, self.wheel_y = wheel, wheel_y
        self.glass_y = glass_y              # the canopy's glass, from and to
        self.side_y = side_y                # the side windows
        self.pillar, self.doors = pillar, doors
        self.seats, self.rows = seats, rows

    def at(self, which, y):
        c = sorted(getattr(self, which))
        return fk.curve([p[0] for p in c], [p[1] for p in c], y)

    def ring(self, y, rows):
        w, lo = self.width / 2 * self.at("plan", y), self.at("floor", y)
        sh, top = self.at("shoulder", y), self.at("top", y)
        side = [(w * self.rows[r][0], (lo + (sh - lo) * self.rows[r][2]) if self.rows[r][1] == "f" else sh + (top - sh) * self.rows[r][2]) for r in rows]
        # Round from the floor's middle up the right side and down the left.
        pts = side + [(-x, z) for x, z in side[-2:0:-1]]
        return np.array([(x, y, z) for x, z in pts])

    def surface(self, ys, rows):
        P = np.array([self.ring(y, rows) for y in ys])
        return P[:, ::-1]                    # counter-clockwise seen from +y

    def half_width(self, y, z):
        """How far the body reaches to either side at (y, z)."""
        w, lo = self.width / 2 * float(self.at("plan", y)), float(self.at("floor", y))
        sh, top = float(self.at("shoulder", y)), float(self.at("top", y))
        h = [(lo + (sh - lo) * r[2]) if r[1] == "f" else sh + (top - sh) * r[2] for r in ROWS]
        return w * float(np.interp(z, h[1:], [r[0] for r in ROWS][1:])) if lo <= z <= top else 0.0

    def outside(self, x, z, nose):
        """The y where a line along y at (x, z) meets the body from the nose or the tail."""
        a, b = 0.0, self.length / 2 - 1e-4      # inside the body, and at its end
        sg = 1 if nose else -1
        if self.half_width(sg * b, z) >= abs(x):
            return sg * b
        for _ in range(22):
            c = (a + b) / 2
            a, b = (c, b) if self.half_width(sg * c, z) >= abs(x) else (a, c)
        return sg * a


# Curves run from the nose (+y) to the tail. The seats: x, y, and the height of the cushion.
SEDAN = Shape(
    "sedan", 4.40, 1.78, 1.40,
    shoulder=[(2.20, .56), (2.14, .625), (1.95, .70), (1.55, .775), (1.0, .82), (0.2, .845), (-0.8, .87), (-1.5, .895), (-1.95, .90), (-2.13, .87), (-2.20, .80)],
    top=[(2.20, .58), (2.14, .66), (1.95, .745), (1.62, .84), (1.30, .955), (0.95, 1.125), (0.55, 1.285), (0.10, 1.38), (-0.25, 1.40), (-0.65, 1.388), (-1.10, 1.325),
         (-1.50, 1.215), (-1.85, 1.085), (-2.06, 1.00), (-2.15, .955), (-2.20, .83)],
    plan=[(2.20, .60), (2.17, .69), (2.10, .79), (1.95, .895), (1.70, .965), (1.30, .995), (0.0, .985), (-1.2, 1.0), (-1.7, .975), (-2.0, .915), (-2.12, .86), (-2.17, .80), (-2.20, .73)],
    floor=[(2.20, .36), (2.14, .27), (1.95, .20), (1.5, .17), (-1.5, .17), (-1.9, .22), (-2.12, .33), (-2.20, .42)],
    wheel=.345, wheel_y=1.43, glass_y=(1.50, -1.93), side_y=(1.18, -1.52), pillar=(-0.36, 0.05), doors=(0.98, -0.36, -1.12),
    seats=[(-.37, .12, .40), (.37, .12, .40), (-.37, -.80, .385), (.37, -.80, .385)])
HATCH = Shape(
    "hatch", 4.40, 1.78, 1.40,
    shoulder=[(2.20, .60), (2.14, .67), (1.95, .755), (1.55, .83), (1.0, .855), (0.2, .87), (-0.8, .885), (-1.5, .90), (-1.95, .91), (-2.14, .90), (-2.20, .86)],
    top=[(2.20, .62), (2.14, .705), (1.95, .80), (1.65, .895), (1.35, 1.01), (1.00, 1.17), (0.62, 1.31), (0.22, 1.385), (-0.30, 1.40), (-0.90, 1.392), (-1.40, 1.355), (-1.78, 1.285),
         (-2.00, 1.18), (-2.12, 1.05), (-2.20, .90)],
    plan=[(2.20, .64), (2.17, .73), (2.10, .82), (1.95, .91), (1.70, .97), (1.30, 1.0), (0.0, .985), (-1.2, 1.0), (-1.7, .99), (-2.0, .95), (-2.12, .90), (-2.17, .85), (-2.20, .78)],
    floor=[(2.20, .38), (2.14, .29), (1.95, .23), (1.5, .20), (-1.5, .20), (-1.9, .25), (-2.12, .36), (-2.20, .45)],
    wheel=.355, wheel_y=1.45, glass_y=(1.52, -2.06), side_y=(1.20, -1.70), pillar=(-0.36, 0.05), doors=(1.0, -0.36, -1.14),
    seats=SEDAN.seats)
POD = Shape(
    "pod", 4.70, 1.86, 1.80,
    shoulder=[(2.35, .62), (2.30, .70), (2.12, .79), (1.7, .86), (1.0, .89), (0, .90), (-1.6, .91), (-2.1, .91), (-2.29, .88), (-2.35, .80)],
    top=[(2.35, .66), (2.30, .80), (2.15, .98), (1.95, 1.17), (1.70, 1.37), (1.40, 1.56), (1.05, 1.70), (0.60, 1.78), (0.0, 1.80), (-1.0, 1.797), (-1.6, 1.77), (-1.98, 1.69), (-2.18, 1.56), (-2.29, 1.36), (-2.35, 1.05)],
    plan=[(2.35, .66), (2.32, .75), (2.24, .85), (2.08, .93), (1.8, .98), (1.4, 1.0), (-1.5, 1.0), (-1.9, .985), (-2.15, .945), (-2.28, .89), (-2.35, .80)],
    floor=[(2.35, .36), (2.29, .27), (2.1, .21), (1.6, .18), (-1.6, .18), (-2.05, .22), (-2.27, .32), (-2.35, .42)],
    wheel=.35, wheel_y=1.60, glass_y=(2.13, -2.20), side_y=(1.78, -1.95), pillar=(0.34, 0.06), doors=(1.12, 0.34, -0.82),
    seats=[(-.40, .62, .56), (.40, .62, .56), (-.40, -.42, .56), (.40, -.42, .56), (-.40, -1.36, .56), (.40, -1.36, .56)])
SHAPES = dict(car=[SEDAN, HATCH], van=[POD])


def stations(s, lod):
    """Where the rings stand along y, nose to tail: close where the body turns, and on every line across it."""
    h = s.length / 2
    n = (15, 7, 3)[lod]
    end = h - (0.42 if lod == 0 else 0.40)
    t = np.linspace(0, 1, (8, 4, 2)[lod])
    ends = [h - (h - end) * u ** 1.7 for u in t]
    ys = set(np.round(ends + [-e for e in ends], 4)) | set(np.round(np.linspace(end, -end, n), 4))
    keep = list(s.glass_y) + list(s.side_y)
    if lod < 2:
        keep += [s.pillar[0] + s.pillar[1], s.pillar[0] - s.pillar[1]]
    if lod == 0:
        keep += [d + e for d in s.doors for e in (-.004, .004)]
    ys = [y for y in ys if min(abs(y - k) for k in keep) > (0.035 if lod == 0 else 0.10 if lod == 1 else 0.25) or abs(y) > h - 0.02] + keep
    return np.array(sorted(ys))


def arch(s, y0, lod):
    """The outline of the hole for the wheel at y0, seen from the side: points (y, z)."""
    r, n = s.wheel + 0.045, (30, 12)[lod]
    return [(y0 + r * math.cos(q), s.wheel + 0.01 + r * math.sin(q)) for q in 2 * np.pi * (np.arange(n) + 0.5) / n]


def clip(tri, hole, axes):
    """The parts of a triangle outside `hole`, looked at along the axis that isn't in `axes`: triangles of
    weights of its corners."""
    q = tri[:, axes]
    T = Polygon(q)
    if T.area < 1e-9 or not T.intersects(hole):
        return [np.eye(3)]
    left = T.difference(hole)
    M = np.linalg.inv(np.vstack([q.T, np.ones(3)]))
    out = []
    for g in getattr(left, "geoms", [left]):
        if g.geom_type != "Polygon" or g.area < 1e-8:
            continue
        for t in shapely.constrained_delaunay_triangles(g).geoms:
            c = np.array(t.exterior.coords)[:3]
            w = (M @ np.vstack([c.T, np.ones(3)])).T
            if np.linalg.det(w) < 0:
                w = w[::-1]
            if t.area > 1e-9:
                out.append(w)
    return out


def body(s, lod, out, glass):
    rows = list(range(len(ROWS))) if lod == 0 else FEW
    ys = stations(s, lod)
    P = s.surface(ys, rows)
    out.parts.append(fk.grid_solid(P))
    n, m = P.shape[:2]
    k = len(rows)
    # Normals of the surface itself, taken close about each point, so that what it mirrors runs smoothly.
    e = 0.004
    along = s.surface(np.minimum(ys + e, ys[-1]), rows) - s.surface(np.maximum(ys - e, ys[0]), rows)
    N = np.cross(np.roll(P, -1, 1) - np.roll(P, 1, 1), along)
    N /= np.maximum(np.linalg.norm(N, axis=2), 1e-9)[..., None]
    # The row a face starts from: rows run up one side and down the other, turned round by surface().
    ring_row = (list(range(k)) + list(range(k - 2, 0, -1)))[::-1]
    face_row = [rows[min(ring_row[j], ring_row[(j + 1) % m])] for j in range(m)]
    x_in = s.width / 2 - 0.265             # clear of the wheels, and of the seats behind
    holes = [(y, Polygon(arch(s, y, lod))) for y in (s.wheel_y, -s.wheel_y)] if lod < 2 else []

    faces = {}                              # what it is -> [(corners, normals)]
    def put(what, p, q):                    # noqa: E306
        faces.setdefault(what, []).append((p, q))

    for i in range(n - 1):
        y = (ys[i] + ys[i + 1]) / 2
        across = lambda span: min(span) < y < max(span)  # noqa: E731
        for j in range(m):
            r0, j1 = face_row[j], (j + 1) % m
            what = "paint"
            if r0 < SILL:
                what = "trim"
            elif BELT <= r0 < RAIL0 and across(s.side_y):
                what = "trim" if abs(y - s.pillar[0]) < s.pillar[1] and lod < 2 else "glass"
            elif r0 >= RAIL1 and across(s.glass_y):
                what = "glass"
            elif lod == 0 and SILL <= r0 < BELT and min(abs(y - d) for d in s.doors) < 0.004:
                what = "seam"
            c = [(i, j), (i, j1), (i + 1, j1), (i + 1, j)]
            for t in ((0, 1, 2), (0, 2, 3)):
                p, q = np.array([P[c[u]] for u in t]), np.array([N[c[u]] for u in t])
                hole = next((h for y0, h in holes if abs(y - y0) < 0.6), None)
                if hole is None or r0 >= BELT:
                    put(what, p, q)
                    continue
                if r0 == 0:                 # the floor, level: the hole there is a box
                    y0 = s.wheel_y if y > 0 else -s.wheel_y
                    zc = s.wheel + 0.01 - float(s.at("floor", y0))
                    half = math.sqrt((s.wheel + 0.045) ** 2 - zc ** 2)
                    cuts = [w for w in clip(p, shapely.union(shapely.box(x_in, y0 - half, 2, y0 + half), shapely.box(-2, y0 - half, -x_in, y0 + half)), [0, 1])]
                else:
                    cuts = clip(p, hole, [1, 2])
                for w in cuts:
                    put(what, w @ p, w @ q)
    # The flat of the nose and of the tail, in bands from side to side, dark at the foot.
    for i, sg in ((0, -1.0), (n - 1, 1.0)):
        R = s.ring(ys[i], rows)[:k]
        for u in range(k - 1):
            (x0, _, z0), (x1, _, z1) = R[u], R[u + 1]
            q = np.array([(-x0, ys[i], z0), (-x1, ys[i], z1), (x1, ys[i], z1), (x0, ys[i], z0)])
            q = q if sg > 0 else q[::-1]
            what = "trim" if rows[u] < SILL + 1 else "paint"
            for t in ([0, 1, 2], [0, 2, 3]):
                if np.linalg.norm(np.cross(q[t[1]] - q[t[0]], q[t[2]] - q[t[0]])) > 1e-7:
                    put(what, q[t], np.tile((0, sg, 0), (3, 1)))

    for what, rgb, code in (("paint", (1, 1, 1), TINT_A), ("trim", TRIM, SHINY), ("seam", (.02, .02, .02), PLAIN)):
        if what in faces:
            out.tris(np.array([f[0] for f in faces[what]]), np.array([f[1] for f in faces[what]]), rgb, code)
    g, h = np.array([f[0] for f in faces["glass"]]), np.array([f[1] for f in faces["glass"]])
    if lod == 2:
        out.tris(g, h, WINDOW, SHINY)
        return
    glass.tris(g, h, WINDOW, GLASS)
    # The arches' linings: round the hole from the body inward, and the wall at the back.
    for y0, _ in holes:
        # The part of the hole that is over the floor, its ends brought down (or up) to it.
        a = np.array(Polygon(arch(s, y0, lod)).intersection(shapely.box(y0 - 1, float(s.at("floor", y0 - math.copysign(.35, y0))) + .001, y0 + 1, 3)).exterior.coords)[:-1]
        if Polygon(a).exterior.is_ccw is False:
            a = a[::-1]
        for sg in (-1, 1):
            edge = [sg * s.half_width(y, max(z, float(s.at("floor", y)) + 1e-4)) for y, z in a]
            for u in range(len(a)):
                v = (u + 1) % len(a)
                if a[u][1] < .24 and a[v][1] < .24 and abs(a[u][1] - a[v][1]) < 1e-6:
                    continue                # along the floor
                p = [(edge[u], *a[u]), (edge[v], *a[v]), (sg * x_in, *a[v]), (sg * x_in, *a[u])]
                p = np.array(p if sg > 0 else p[::-1])
                w = np.array([(sg * x_in, y0, s.wheel), (sg * x_in, *a[u]), (sg * x_in, *a[v])])
                w = w if sg > 0 else w[::-1]
                nn = np.array((0, y0 - (a[u][0] + a[v][0]) / 2, s.wheel - (a[u][1] + a[v][1]) / 2))
                nn = np.tile(nn / np.linalg.norm(nn), (3, 1))
                out.tris(np.array([p[[0, 1, 2]], p[[0, 2, 3]], w]), np.array([nn, nn, np.tile((sg, 0, 0), (3, 1))]), (.03, .03, .035), PLAIN)
    # The cabin's inside: the same doors, rails and pillars seen from within, a little smaller.
    p = np.array([f[0] for w in ("paint", "trim", "seam") for f in faces.get(w, [])])
    q = np.array([f[1] for w in ("paint", "trim", "seam") for f in faces.get(w, [])])
    c = p.mean(1)
    inner = (c[:, 1] < s.glass_y[0]) & (c[:, 1] > s.glass_y[1]) & (c[:, 2] > 0.45)
    out.tris((p - q * 0.03)[inner][:, ::-1], -q[inner][:, ::-1], LINING, PLAIN)


class Out(fk.Mesh):
    def __init__(self):
        super().__init__()
        self.parts = []

    def tris(self, P, N, rgb, code):
        if len(P):
            self.P.append(P)
            self.N.append(N)
            c = np.zeros((len(P), 3, 4))
            c[..., :3], c[..., 3] = rgb, code
            self.C.append(c)
            self.G.append(np.full(len(P), code))

    def solid(self, V, F, rgb, code, crease=40.0):
        self.parts.append((V, F))
        self.add(V, F, rgb, code, crease)

    def count(self):
        return sum(len(p) for p in self.P)


def light_bar(s, lod, out, nose, z, half, thick, rgb, drop=0.0):
    """A bar of light round the nose or tail, its ends turned down by `drop`."""
    n, proud = (33, 9, 5)[lod], (0.006, 0.014, 0.035)[lod]    # clear of the coarser bodies' flats
    u = np.linspace(-1, 1, n)
    x = half * np.sin(u * math.pi / 2)
    zs = z - drop * np.clip((np.abs(x) / half - .90) / .10, 0, 1) ** 2
    sg = 1 if nose else -1
    y = np.array([s.outside(a, b, nose) for a, b in zip(x, zs)]) + sg * proud
    P = np.array([[(a, b - sg * .05, c - thick / 2), (a, b, c - thick / 2), (a, b, c + thick / 2), (a, b - sg * .05, c + thick / 2)] for a, b, c in zip(x, y, zs)])
    V, F = fk.grid_solid(P if sg < 0 else P[:, ::-1])
    if np.einsum("ij,ij->i", V[F[:, 0]], np.cross(V[F[:, 1]], V[F[:, 2]])).sum() < 0:
        F = F[:, ::-1]
    out.solid(V, F, rgb, GLOW)


_wheels = {}


def wheel(s, lod):
    """(tyre, disc, slots), about the origin, its outer face toward +x."""
    key = (s.wheel, lod)
    if key not in _wheels:
        r, segs = s.wheel, (28, 12)[lod]
        ri = r * .80
        tyre = forma(f"a = revolve([({ri * .55:.4f},-0.10),({r - .025:.4f},-0.105),({r:.4f},-0.08),({r:.4f},0.08),({r - .025:.4f},0.105),({ri:.4f},0.108),({ri:.4f},0.07),({ri * .55:.4f},0.07)], segs={segs}) | rot(0,90,0)")
        if lod == 0:
            disc = f"revolve([(0,0.06),({ri + .004:.4f},0.06),({ri + .004:.4f},0.100),({ri * .85:.4f},0.112),({ri * .32:.4f},0.094),({ri * .22:.4f},0.106),(0,0.108)], segs={segs})"
            slot = f"box({ri * .50:.4f}, {ri * .13:.4f}, 0.1, at=({ri * .60:.4f},0,0.115)) | bevel(vertical, {ri * .055:.4f}, segs=2)"
            V, F = forma("a = " + disc)
            C, G = forma("a = " + slot)
            cuts = []
            for k in range(9):
                a = 2 * math.pi * k / 9 + .13
                q = C.copy()
                # Swept back a little, as a turbine's blades.
                q[:, 1] += -0.35 * (q[:, 0] - ri * .35)
                cuts.append((np.stack([q[:, 0] * math.cos(a) - q[:, 1] * math.sin(a), q[:, 0] * math.sin(a) + q[:, 1] * math.cos(a), q[:, 2]], 1), G))
            V, F = carve((V, F), cuts)
            V = np.stack([V[:, 2], V[:, 1], -V[:, 0]], 1)
        else:
            V, F = forma(f"a = revolve([(0,0.06),({ri + .004:.4f},0.06),({ri + .004:.4f},0.100),({ri * .85:.4f},0.112),(0,0.104)], segs={segs}) | rot(0,90,0)")
        _wheels[key] = (tyre, (V, F))
    return _wheels[key]


def seat_models(lod):
    if lod:
        return [forma("a = box(0.48, 0.50, 0.14, at=(0,-0.02,-0.07))"), forma("a = box(0.46, 0.10, 0.62, at=(0,0,0.31))"), forma("a = box(0.25, 0.08, 0.16, at=(0,0,0.70))")]
    return [forma("a = box(0.49, 0.52, 0.13, at=(0,-0.02,-0.065)) | bevel(all, 0.045, segs=3)"),
            forma("a = box(0.47, 0.11, 0.63, at=(0,0,0.315)) | bevel(all, 0.045, segs=3)"),
            forma("a = box(0.26, 0.085, 0.17, at=(0,0,0.70)) | bevel(all, 0.035, segs=3)")]


def inside(s, lod, out):
    hw = s.width / 2
    front = max(q[1] for q in s.seats)
    wide = hw * 0.90
    foot = s.seats[0][2] - 0.17             # where a driver's feet come to (figure_people.DRIVE)
    out.solid(*block((-.52, s.glass_y[1] + .35, foot - .03), (.52, s.glass_y[0] - .15, foot)), (0.13, 0.13, 0.14), PLAIN)
    cushion, back, rest = seat_models(lod)
    for x, y, z in s.seats:
        out.solid(cushion[0] + (x, y, z + .005), cushion[1], SEAT, PLAIN)
        out.solid(*block((x - .19, y - .20, foot), (x + .19, y + .16, z - .10)), LINING, PLAIN)
        a = math.radians(19)
        for V, F in (back, rest):
            q = V.copy()
            q[:, 1], q[:, 2] = V[:, 1] * math.cos(a) - V[:, 2] * math.sin(a), V[:, 1] * math.sin(a) + V[:, 2] * math.cos(a)
            out.solid(q + (x, y - .215, z - .02), F, SEAT if F is back[1] else PALE, PLAIN)
    # The dash, one slab from door to door, and on it a small green tube between two dials.
    y = front + .74
    z = float(s.at("shoulder", y)) + .015
    P = np.array([[(x, y + .34, z - .10), (x, y + .30, z + .005), (x, y - .02, z), (x, y - .06, z - .05), (x, y - .02, z - .17), (x, y + .2, z - .22)] for x in np.linspace(-wide * .93, wide * .93, 3)])
    V, F = fk.grid_solid(P)
    if np.einsum("ij,ij->i", V[F[:, 0]], np.cross(V[F[:, 1]], V[F[:, 2]])).sum() < 0:
        F = F[:, ::-1]
    out.solid(V, F, (0.17, 0.17, 0.18), PLAIN)
    out.solid(*block((-.09, y - .035, z + .005), (.09, y + .14, z + .135)), TRIM, PLAIN)
    out.solid(*block((-.070, y - .0375, z + .022), (.070, y - .0355, z + .118)), (0.10, 0.50, 0.18), GLOW)
    out.solid(*block((-.58, y - .035, z + .005), (-.20, y + .06, z + .115)), TRIM, PLAIN)
    for x in (-.49, -.29):
        out.solid(*block((x - .042, y - .0375, z + .018), (x + .042, y - .0355, z + .102)), PALE, PLAIN)
        out.solid(*block((x - .004, y - .0390, z + .056), (x + .004, y - .0374, z + .096)), (0.70, 0.12, 0.08), PLAIN)
    if lod == 0:                            # a yoke for whoever is in the left seat
        x = s.seats[0][0]
        t = np.linspace(0, 2 * math.pi, 25)
        path = [(x + .165 * np.sign(math.cos(a)) * abs(math.cos(a)) ** .6, y - .17 - .035 * math.sin(a), z + .015 + .095 * np.sign(math.sin(a)) * abs(math.sin(a)) ** .6) for a in t[:-1]]
        ring = np.array(path)
        nx = np.roll(ring, -1, 0) - np.roll(ring, 1, 0)
        nx /= np.linalg.norm(nx, axis=1)[:, None]
        b = np.array([0, math.cos(.35), math.sin(.35)])
        sidev = np.cross(nx, b)
        P = np.array([[ring[i] + .013 * (math.cos(q) * sidev[i] + math.sin(q) * b) for q in np.linspace(0, 2 * math.pi, 9)[:-1]] for i in range(len(ring))])
        m, k = P.shape[:2]
        F = [f for i in range(m) for j in range(k) for f in (((i * k + j), ((i + 1) % m) * k + j, ((i + 1) % m) * k + (j + 1) % k), ((i * k + j), ((i + 1) % m) * k + (j + 1) % k, i * k + (j + 1) % k))]
        V, F = P.reshape(-1, 3), np.array(F)
        if np.einsum("ij,ij->i", V[F[:, 0]], np.cross(V[F[:, 1]], V[F[:, 2]])).sum() < 0:
            F = F[:, ::-1]
        out.solid(V, F, LINING, PLAIN)
        out.solid(*sweep([(x, y - .17, z + .01), (x, y - .02, z - .05)], .028, 8), LINING, PLAIN)


def car(s, lod):
    """(what is solid, its glass or None, parts to check). LOD 3 is a wedge of paint and a wedge of glass."""
    out, glass = Out(), Out()
    hw = s.width / 2
    if lod == 3:
        h = s.length / 2
        prof = [(h, .45), (h, .62), (h * .55, .86), (-h * .9, .92), (-h, .86), (-h, .45)]
        P = np.array([[(x, y, z - (.27 if z < .5 else 0)) for y, z in prof] for x in (-hw, hw)])
        V, F = fk.grid_solid(P)
        if np.einsum("ij,ij->i", V[F[:, 0]], np.cross(V[F[:, 1]], V[F[:, 2]])).sum() < 0:
            F = F[:, ::-1]
        out.solid(V, F, (1, 1, 1), TINT_A)
        g0, g1 = s.glass_y[0] - .3, s.glass_y[1] + .1
        V, F = block((-hw * .92, g1, .84), (hw * .92, g0, s.roof))
        y1 = max(p[0] for p in s.top if p[1] > s.roof - .03)
        y0 = min(p[0] for p in s.top if p[1] > s.roof - .03)
        V[4:, 1] = [y0, y0, y1, y1]
        V[4:, 0] *= .76
        out.solid(V, F, WINDOW, SHINY)
        for y, z, rgb in ((h + .01, .60, WHITE_LIGHT), (-h - .01, .84, RED_LIGHT)):
            out.solid(*block((-hw * .8, y - .02, z - .03), (hw * .8, y + .02, z + .03)), rgb, GLOW)
        return out, None, out.parts
    body(s, lod, out, glass)
    # Lights: a thin bar right across the nose, and one across the tail.
    z = float(s.at("top", s.length / 2 - .06)) - (.075 if s is not POD else .12)
    light_bar(s, lod, out, True, z, hw * .84, .026 if lod < 2 else .05, WHITE_LIGHT, drop=.07 if lod < 2 else 0)
    zt = .80 if s is SEDAN else .86 if s is HATCH else .92
    light_bar(s, lod, out, False, zt, hw * .86, .030 if lod < 2 else .06, RED_LIGHT, drop=.05 if lod < 2 else 0)
    if lod < 2:
        tyre, disc = wheel(s, lod)
        for side in (-1, 1):
            for y in (s.wheel_y, -s.wheel_y):
                for (V, F), rgb, code in ((tyre, TYRE, PLAIN), (disc, DISC, SHINY)):
                    q = V * (side, 1, 1)
                    out.solid(q + (side * (hw - .135), y, s.wheel), F if side > 0 else F[:, ::-1], rgb, code)
        inside(s, lod, out)
        # A camera on a stalk where a mirror would be.
        y = s.side_y[0] - .16
        x = hw * float(s.at("plan", y)) * .955
        z = float(s.at("shoulder", y)) + .045
        for side in (-1, 1):
            V, F = forma("a = box(0.13, 0.10, 0.034) | bevel(all, 0.012, segs=2)") if lod == 0 else block((-.065, -.05, -.017), (.065, .05, .017))
            q = V.copy()
            q[:, 1] -= .25 * (V[:, 0] + .065)
            out.solid(q * (side, 1, 1) + (side * (x + .035), y, z), F if side > 0 else F[:, ::-1], TRIM, SHINY)
    else:
        for side in (-1, 1):
            for y in (s.wheel_y, -s.wheel_y):
                a = 2 * np.pi * np.arange(8) / 8
                P = np.array([[(x, y + s.wheel * math.cos(q), s.wheel + s.wheel * math.sin(q)) for q in a] for x in (side * (hw - .2), side * (hw - .004))])
                V, F = fk.grid_solid(P if side > 0 else P[:, ::-1])
                if np.einsum("ij,ij->i", (V - V.mean(0))[F[:, 0]], np.cross((V - V.mean(0))[F[:, 1]], (V - V.mean(0))[F[:, 2]])).sum() < 0:
                    F = F[:, ::-1]
                out.solid(V, F, (0.10, 0.10, 0.11), PLAIN)
    return out, (glass if lod < 2 else None), out.parts
