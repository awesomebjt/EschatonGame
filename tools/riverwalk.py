"""
riverwalk.py  --  walks along the river where it crosses the skyscraper strips, and marinas beside them.

    python3 riverwalk.py --world ../world [--report]        (~1 min)

Runs after paths.py and before street_lamps.py. The river and the city stay as they are: everything stands on the river's
banks or out over its water. Rerunning it is safe: it takes out the faces it laid before.

1. Where. Every stretch of the river within a strip, both banks; and on from there past the strip's edge to a marina,
   where within MARINA_NEAR of it the river runs MARINA_LEAST or more between bridges at least MARINA_W wide, clear of
   the factories and forests. The banks are handled in sections, the river's own 20 m between samples, so whatever is
   laid follows its bends exactly.
2. The ground, laid into the chunks (Faces, from paths.py, but upright walls too): the street carried on over the
   concrete slope, a wall down, the walk 0.7 m over the water, its kerb and the wall down through the bed, and ramps.
   Vertex alpha marks it (LID, WALK, STONE_ALPHA), which is how the engine tells the surfaces and a rerun finds them.
3. What stands on it (riverwalk_shapes.py): in each run of sections between two bridges, stairs at both ends, the
   restaurants and shops in a row after them, and seating steps, planting, ramps and a landing stage in the middle.
4. Marinas: a harbour office, docks run out from the walk with fingers and boats at them, clear of a channel down the
   middle.
5. What later passes stand here: lamps, trees, people and the ways of those who walk (riverwalk.json, `left`).

Writes riverwalk.bin and marina.bin (the module format of bridges.bin), riverwalk.json, and the manifest's `riverwalk` and
`marina` blocks.
"""

import argparse
import json
import math
import os
import random
import struct
import sys
import time

import numpy as np
import shapely
from shapely.geometry import Polygon

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cylinder  # noqa: E402
import paris_city as pc  # noqa: E402
import place_trees  # noqa: E402
import riverwalk_shapes as rs  # noqa: E402

BUILD = cylinder.setting("riverwalk.build", True)
MARINAS = cylinder.setting("riverwalk.marinas", True)
PAVILION_SHARE = cylinder.setting("riverwalk.pavilions", 0.27, 0.0, 0.45)   # of a run's sections, at each end of it

VERTEX = place_trees.VERTEX
LID_ALPHA, WALK_ALPHA, STONE_ALPHA = 249, 248, 247      # world_loader.cpp's tag_surfaces knows them
WALK_RGB = (0.60, 0.57, 0.51)

MARINA_W, MARINA_LEAST, MARINA_NEAR, MARINA_MOST = 160.0, 200.0, 500.0, 420.0
DOCK_PITCH = 33.0           # m along the bank between two docks
DOCK_MOST = 6               # lengths of dock run out from the walk
TREES_APART = 4.0           # m between two trees by the street's edge
CHANNEL = 50.0              # m of open water left down the middle
BERTH = 4.7                 # m along a dock for a boat
MOORED = 0.82               # of the berths, taken
FLEET = {"cruiser": 5, "yacht": 6, "runabout": 3, "launch": 3}


def wrap(d):
    return d - pc.MAP_W * np.round(d / pc.MAP_W)


# --------------------------------------------------------------------------- #
# What is in the way: the bridges' and the maglev's stonework near the ground
# --------------------------------------------------------------------------- #
class Obstacles:
    def __init__(self, world, manifest):
        polys, self.decks = [], []
        for block, under in (("bridges", None), ("maglev", 5.0), ("stations", 5.0)):
            b = manifest.get(block)
            if not b:
                continue
            data = open(os.path.join(world, b["file"]), "rb").read()
            rec = np.frombuffer(data, np.dtype([("t", "<u2"), ("num", "<u2"), ("i", "<i2"), ("j", "<i2"), ("x", "<f4"), ("y", "<f4"),
                                                ("z", "<f4"), ("h", "<f4"), ("s", "<f4"), ("sl", "<f4")]), struct.unpack_from("<4s2I", data)[2], 12)
            for r in rec:
                t = b["types"][r["t"]]
                x, y = (r["i"] + 0.5) * pc.CHUNK_X + float(r["x"]), (r["j"] + 0.5) * pc.CHUNK_Y + float(r["y"])
                c, s, k = math.cos(r["h"]), math.sin(r["h"]), float(r["s"])

                def rect(x0, y0, x1, y1):
                    return Polygon([(x + c * u - s * v, y + s * u + c * v) for u, v in ((x0 * k, y0), (x1 * k, y0), (x1 * k, y1), (x0 * k, y1))])
                q = t["collision"]
                if block == "bridges" and q:
                    self.decks.append(rect(min(e[0] for e in q), min(e[1] for e in q), max(e[3] for e in q), max(e[4] for e in q)))
                for e in q:
                    if float(r["z"]) + e[2] < rs.CLEAR - 0.6 and float(r["z"]) + e[5] > rs.WALK_Z - 1.0:
                        polys.append(rect(e[0], e[1], e[3], e[4]))
        self.polys = np.array(polys)
        self.tree, self.deck_tree = shapely.STRtree(self.polys), shapely.STRtree(self.decks)

    def _hit(self, tree, shape, margin):
        # The river's x runs on lap after lap; and what is by the wrap is looked for on both sides of it.
        lap = -pc.MAP_W * math.floor(shape.bounds[0] / pc.MAP_W)
        return any(len(tree.query(shapely.affinity.translate(shape, lap + sh), "dwithin", margin)) for sh in (0.0, -pc.MAP_W, pc.MAP_W))

    def solid(self, shape, margin=0.4):
        return self._hit(self.tree, shape, margin)

    def under(self, shape, margin=0.5):
        """Beneath a bridge (or in it)."""
        return self._hit(self.deck_tree, shape, margin)


# --------------------------------------------------------------------------- #
# Where
# --------------------------------------------------------------------------- #
class Banks:
    """The river's sections and points on its banks."""

    def __init__(self, river):
        self.x, self.y, self.w = np.array(river.x, float), np.array(river.y, float), np.array(river.w, float)
        self.nx, self.ny, self.ih = np.array(river.nx, float), np.array(river.ny, float), np.array(river.ih, float)
        # How far out the walk reaches at each sample, eased so its edge never steps.
        f = np.clip((self.w - rs.NARROW) / (rs.WIDE - rs.NARROW), 0.0, 1.0)
        self.out = rs.OUT_NARROW + (rs.OUT - rs.OUT_NARROW) * f * f * (3 - 2 * f)

    def p(self, i, side, u):
        """The map point u metres out over the water from the water's edge at sample i."""
        d = side * (self.w[i] / 2 - u)
        return np.array((self.x[i] + self.nx[i] * d, self.y[i] + self.ny[i] * d))

    def quad(self, i, side, u0, u1, more=0.0):
        a, b, c, d = self.p(i, side, u0), self.p(i + 1, side, u0), self.p(i + 1, side, u1), self.p(i, side, u1)
        return Polygon([a, b, c, d]).buffer(more)


def stretches(banks, manifest, obstacles):
    """[(first section, last + 1, [(first, last + 1) of each marina], strip)]: sections by their first sample."""
    n = len(banks.x)
    x, y = np.mod(banks.x, pc.MAP_W), banks.y
    bridged = np.zeros(n, bool)

    def under(k):
        if not bridged_known[k]:
            bridged_known[k] = True
            bridged[k] = obstacles.under(banks.quad(k, 1, -4.0, banks.w[k] + 4.0), 1.0)
        return bridged[k]
    bridged_known = np.zeros(n, bool)
    rects = [w["rect"] for w in manifest.get("works", [])] + list(manifest.get("forests", []))

    def industry(k):
        return any(r[1] - 40 < y[k] < r[3] + 40 and abs(wrap(x[k] - (r[0] + r[2]) / 2)) < (r[2] - r[0]) / 2 + 40 for r in rects)
    out = []
    for s in manifest["strips"]:
        x0, y0, x1, y1 = s["rect"]
        idx = np.flatnonzero((np.abs(wrap(x - (x0 + x1) / 2)) <= (x1 - x0) / 2 - 4.0) & (y > y0 + 10) & (y < y1 - 10))
        for q in np.split(idx, np.flatnonzero(np.diff(idx) > 1) + 1):
            if len(q) < 20:
                continue
            a, b, marinas = int(q[0]), int(q[-1]), []
            for way in ((-1, 1) if MARINAS else ()):
                edge, run, best = (a if way < 0 else b), [], []
                k = edge + way
                while 0 < k < n - 2 and abs(k - edge) * pc.RIVER_STEP < MARINA_NEAR + 1200.0:
                    if banks.w[k] >= MARINA_W and not under(k) and not industry(k) and abs(y[k] - pc.MAP_H / 2) < pc.MAP_H / 2 - 1200:
                        run.append(k)
                    else:
                        if len(run) > len(best) and abs(run[0] - edge) * pc.RIVER_STEP <= MARINA_NEAR:
                            best = run
                        run = []
                        if abs(k - edge) * pc.RIVER_STEP > MARINA_NEAR:
                            break
                    k += way
                if len(best) * pc.RIVER_STEP >= MARINA_LEAST:
                    best = best[:int(MARINA_MOST / pc.RIVER_STEP)]
                    marinas.append((min(best), max(best) + 1))
            lo, hi = min([a] + [m[0] for m in marinas]), max([b] + [m[1] for m in marinas])
            out.append((lo, hi, marinas, s["name"]))
    return out


# --------------------------------------------------------------------------- #
# The ground
# --------------------------------------------------------------------------- #
class Ground:
    """Faces per chunk, with normals. Points are map metres, x as it comes."""

    def __init__(self):
        self.by_chunk = {}

    def face(self, pts, rgba, toward=None):
        """A convex polygon facing `toward`, a direction (default: up)."""
        P = np.array(pts, float)
        keep = [k for k in range(len(P)) if np.linalg.norm(P[k] - P[k - 1]) > 1e-4]
        P = P[keep]
        if len(P) < 3:
            return
        n = sum(np.cross(P[k] - P[0], P[k + 1] - P[0]) for k in range(1, len(P) - 1))
        L = np.linalg.norm(n)
        if L < 1e-5:
            return
        n = n / L
        C = [rgba] * len(P) if isinstance(rgba[0], (int, np.integer)) else [rgba[k] for k in keep]
        if n @ np.array(toward if toward is not None else (0.0, 0.0, 1.0)) < 0:
            P, n, C = P[::-1], -n, C[::-1]
        key = (int(P[:, 0].mean() // pc.CHUNK_X) % int(round(pc.MAP_W / pc.CHUNK_X)), int(P[:, 1].mean() // pc.CHUNK_Y))
        self.by_chunk.setdefault(key, []).append((P, n, C))

    def write(self, world, manifest):
        """Every chunk: out with the faces of an earlier run, in with these."""
        written = tris = 0
        for c in manifest["chunks"]:
            path = os.path.join(world, c["file"])
            data = open(path, "rb").read()
            _, ver, ci, cj, ox, oy, nv, ni, nb, nm = struct.unpack_from("<4sI2i2f4I", data, 0)
            v = np.frombuffer(data, VERTEX, nv, 40)
            idx = np.frombuffer(data, "<u4", ni, 40 + nv * VERTEX.itemsize).reshape(-1, 3)
            new = self.by_chunk.get((ci, cj), [])
            old = np.isin(v["c"][idx[:, 0], 3], (LID_ALPHA, WALK_ALPHA, STONE_ALPHA)) if len(idx) else np.zeros(0, bool)
            if not old.any() and not new:
                continue
            used, inverse = np.unique(idx[~old].ravel(), return_inverse=True)
            out_v, out_i, base = [v[used]], [inverse.reshape(-1, 3).astype("<u4")], len(used)
            for P, n, C in new:
                q = np.zeros(len(P), VERTEX)
                q["p"][:, 0], q["p"][:, 1], q["p"][:, 2] = wrap(P[:, 0] - ox), P[:, 1] - oy, P[:, 2]
                q["n"], q["c"] = n, C
                out_v.append(q)
                out_i.append(np.array([(base, base + k, base + k + 1) for k in range(1, len(P) - 1)], "<u4"))
                base += len(P)
                tris += len(P) - 2
            nv2, ni2 = np.concatenate(out_v), np.concatenate(out_i)
            with open(path + ".tmp", "wb") as fh:
                fh.write(b"CHNK" + struct.pack("<I2i2f4I", ver, ci, cj, ox, oy, len(nv2), ni2.size, nb, nm))
                fh.write(nv2.tobytes() + ni2.tobytes() + data[40 + nv * VERTEX.itemsize + ni * 4:])
            os.replace(path + ".tmp", path)
            c["vertices"], c["triangles"] = len(nv2), int(len(ni2))
            written += 1
        return written, tris


def rgba(c, a):
    return (*(int(round(v * 255)) for v in c), a)


# --------------------------------------------------------------------------- #
# One bank of one stretch
# --------------------------------------------------------------------------- #
class Bank:
    def __init__(self, job, banks, side, lo, hi, marinas, number, rng):
        self.job, self.b, self.side, self.lo, self.hi, self.marinas, self.number, self.rng = job, banks, side, lo, hi, marinas, number, rng
        self.slopes = {}                    # section -> (height at its first sample, at its last)
        self.brink = None                   # the walk's outer edge
        self.gaps = {}                      # section -> [(x0, x1) along it] where the street's edge is open or built on
        ob = job.obstacles
        self.free = {i: not ob.under(banks.quad(i, side, -5.5, banks.out[i] + 1.0), 1.0)
                     and not ob.solid(banks.quad(i, side, -5.5, banks.out[i] + 1.0), 1.2) for i in range(lo, hi)}
        self.layout()
        for i in range(lo, hi):
            self.ground(i)
            self.rails(i)
        self.caps()
        self.ways()
        for m in marinas:
            self.docks(*m)

    # -- a section's own frame -------------------------------------------------------------------
    def frame(self, i):
        """(origin at the middle of the wall's line, unit along, unit out over the river, half its length)."""
        a, b = self.b.p(i, self.side, rs.WALL), self.b.p(i + 1, self.side, rs.WALL)
        t = (b - a) / np.linalg.norm(b - a)
        r = np.array((t[1], -t[0]))
        c = np.array((self.b.x[i], self.b.y[i])) - a
        if r @ c < 0:
            r = -r
        x = np.array((-r[1], r[0]))         # so that module -y is r
        return (a + b) / 2, x, r, np.linalg.norm(b - a) / 2

    def room(self, i, deep, back=0.0):
        """(lo, hi) along the section's x that a rectangle from `back` behind the wall to `deep` before it may take."""
        o, x, r, _ = self.frame(i)
        ends = []
        for k in (i, i + 1):
            ends.append([float((self.b.p(k, self.side, u) - o) @ x) for u in (rs.WALL, rs.WALL + deep, rs.WALL - back)])
        a, b = sorted(ends, key=lambda e: e[0])
        return max(a), min(b)

    def edge(self, i, x, half=0.0):
        """How far before the section's wall the walk ends at x along it, the least and most over `half` either way. Where the river
        narrows on the inside of a bend the bank is askew to it, by up to 27 degrees, and that isn't the walk's width."""
        if self.brink is None:
            self.brink = shapely.LineString([self.b.p(k, self.side, self.b.out[k]) for k in range(self.lo, self.hi + 1)])
        o, ax, r, _ = self.frame(i)
        far = []
        for s in ((-half, 0.0, half) if half else (0.0,)):
            a = o + ax * (x + s)
            hit = shapely.LineString([a, a + r * 3 * rs.OUT]).intersection(self.brink)
            far.append(shapely.Point(a).distance(hit) if not hit.is_empty else 0.0)     # past the stretch's end
        return min(far), max(far)

    def place(self, which, name, i, x, y=0.0, z=rs.WALK_Z, turn=0.0, stretch=1.0, slope=0.0, accent=None):
        o, ax, r, _ = self.frame(i)
        q = o + ax * x - r * y
        h = math.atan2(ax[1], ax[0]) + turn
        self.job.add(which, name, self.number, q[0], q[1], z, h, stretch, slope, accent)
        return q

    # -- what goes where --------------------------------------------------------------------------
    def layout(self):
        rng, runs, run = self.rng, [], []
        marina = {i for a, b in self.marinas for i in range(a, b)}
        edge = {a for a, _ in self.marinas} | {b for _, b in self.marinas}
        for i in list(range(self.lo, self.hi)) + [None]:
            if i is not None and self.free[i] and i not in edge:
                run.append(i)
            else:
                if run:
                    runs.append(run)
                run = [i] if i is not None and self.free[i] else []
        deck = rng.sample(list(rs.EATERIES), len(rs.EATERIES)), rng.sample(list(rs.SHOPS), len(rs.SHOPS))
        dealt, accent = [0, 0], rng.randrange(rs.ACCENTS)

        def deal(room):
            """The next restaurant or shop no wider than that, in turn."""
            nonlocal accent
            first = 0 if rng.random() < 0.62 else 1
            for which in (first, 1 - first):
                d = deck[which]
                for k in range(len(d)):
                    name = d[(dealt[which] + k) % len(d)]
                    if rs.PAVILIONS[name] <= room:
                        dealt[which] += k + 1
                        accent = (accent + rng.randrange(1, rs.ACCENTS)) % rs.ACCENTS
                        return name, accent
            return None
        for run in runs:
            wide = [i for i in run if min(self.b.out[i], self.b.out[i + 1]) > rs.OUT - 0.5]
            n = len(run)
            at_marina = sum(i in marina for i in run) > n / 2
            kinds = dict.fromkeys(run, "plain")
            if n >= 4:
                kinds[run[0]] = kinds[run[-1]] = "stair"
            k = max(1, round(PAVILION_SHARE * n)) if n >= 6 else 0
            if at_marina:
                k = min(k, 2)
            for i in run[1:1 + k] + run[n - 1 - k:n - 1]:
                kinds[i] = "pavilions"
            mid = run[1 + k:n - 1 - k] if n >= 4 else run
            cycle = ["garden", "amphi", "ramp", "ramp2", "garden", "landing", "garden", "amphi", "garden"]
            if at_marina:
                cycle = ["harbour", "garden", "ramp", "ramp2", "garden", "amphi", "garden", "garden"]
            shift = 0 if at_marina else rng.choice((0, 1, 4))
            for q, i in enumerate(mid):
                kinds[i] = cycle[(q + shift) % len(cycle)]
            order = list(run)
            for q, i in enumerate(order):       # a ramp takes two
                if kinds[i] == "ramp" and not (q + 1 < n and kinds[order[q + 1]] == "ramp2"):
                    kinds[i] = "garden"
                if kinds[i] == "ramp2" and not (q and kinds[order[q - 1]] == "ramp"):
                    kinds[i] = "garden"
            for i in run:
                if i not in wide:               # nothing but the walk where that is all there is room for
                    kinds[i] = "plain"
            for i in run:                       # (a ramp whose other half went with that goes too)
                if (kinds[i] == "ramp" and kinds.get(i + 1) != "ramp2") or (kinds[i] == "ramp2" and kinds.get(i - 1) != "ramp"):
                    kinds[i] = "garden"
            for i in run:
                getattr(self, kinds[i])(i, deal) if kinds[i] == "pavilions" else getattr(self, kinds[i])(i)
                self.quay(i, kinds[i], i in marina)

    def gap(self, i, x0, x1):
        self.gaps.setdefault(i, []).append((x0, x1))

    def plain(self, i):
        pass

    def pavilions(self, i, deal):
        lo, hi = self.room(i, rs.PAVILION_D + 0.3, 3.0)
        lo, hi = lo + 0.15, hi - 0.15
        picked, left = [], hi - lo
        while left >= 8.0 and (got := deal(left)):
            picked.append(got)
            left -= rs.PAVILIONS[got[0]] + 0.1
        if not picked:
            return self.garden(i)
        # The row's middle; what is over goes between them, or to a tub at either end.
        x, space = lo, left / len(picked)
        for name, accent in picked:
            w = rs.PAVILIONS[name]
            c = x + space / 2 + w / 2
            self.place("riverwalk", name, i, c, accent=accent)
            self.gap(i, c - w / 2 + 0.1, c + w / 2 - 0.1)
            x += w + space + 0.1

    def stair(self, i):
        lo, hi = self.room(i, 4.4)
        c = (lo + hi) / 2
        self.place("riverwalk", "stair", i, c)
        self.gap(i, c - 1.75, c + 1.75)
        for s in (-1, 1):
            if (hi - lo) / 2 > 5.0:
                self.place("riverwalk", "planter", i, c + s * ((hi - lo) / 4 + 1.6), -1.1, turn=self.rng.uniform(0, 6))

    def garden(self, i):
        lo, hi = self.room(i, 2.2)
        n = int((hi - lo) // 8.0)
        for k in range(n):
            self.place("riverwalk", "garden", i, (lo + hi) / 2 + (k - (n - 1) / 2) * 8.0)

    def amphi(self, i):
        lo, hi = self.room(i, 4.0)
        if hi - lo < 12.2:
            return self.garden(i)
        c = (lo + hi) / 2
        self.place("riverwalk", "amphi", i, c)
        self.gap(i, c - 5.9, c + 5.7)

    def harbour(self, i):
        lo, hi = self.room(i, rs.PAVILION_D + 0.3)
        if hi - lo < 11.8:
            return self.garden(i)
        c = (lo + hi) / 2
        self.place("riverwalk", "harbour", i, c, accent=self.rng.randrange(rs.ACCENTS))
        self.gap(i, c - 5.7, c + 5.7)

    def landing(self, i):
        self.garden(i)
        lo, hi = self.room(i, rs.OUT)
        if hi - lo < rs.LANDING[0] + 0.6:
            return
        c = (lo + hi) / 2
        near, far = self.edge(i, c, rs.LANDING[0] / 2)
        if far - near > 0.6:                # it would leave a gap to step over
            return
        y = -(near + far) / 2 - 0.05
        self.place("riverwalk", "landing", i, c, y, accent=self.rng.randrange(rs.ACCENTS))
        if self.rng.random() < 0.7:
            self.place("marina", "taxi", i, c, y - rs.LANDING[1] - rs.BOATS["taxi"][1] / 2 - 0.25, pc.Z_WATER,
                       turn=self.rng.choice((0.0, math.pi)), accent=0)

    def ramp(self, i):
        self.slopes[i] = (0.0, rs.WALK_Z / 2)

    def ramp2(self, i):
        self.slopes[i] = (rs.WALK_Z / 2, rs.WALK_Z)


    def quay(self, i, kind, marina):
        """The street's edge and the walk's: trees and benches above, benches, lamps and tubs below."""
        job, rng = self.job, self.rng
        o, x, r, half = self.frame(i)
        if kind not in ("pavilions", "harbour", "stair"):
            lo, hi = self.room(i, 0.0, 5.0)
            for s in (-0.28, 0.28):
                q = o + x * ((lo + hi) / 2 + s * (hi - lo)) - r * 3.9
                tree = (round(float(q[0] % pc.MAP_W), 2), round(float(q[1]), 2), rng.choice(("cherry", "red_maple", "birch")),
                        round(rng.uniform(0.80, 0.98), 2))
                # On the inside of a bend a section may be 4 m long.
                if all(math.hypot(wrap(tree[0] - o_[0]), tree[1] - o_[1]) >= TREES_APART for o_ in job.trees[-12:]):
                    job.trees.append(tree)
            self.place("riverwalk", "quay_bench", i, (lo + hi) / 2, 1.7, 0.0)
        out = min(self.b.out[i], self.b.out[i + 1])
        if out < rs.OUT - 0.5:
            return
        if kind == "landing":
            return
        for x_ in ((-half * 0.42, half * 0.42) if kind != "stair" else (0.0,)):
            if not marina or kind == "stair":
                self.place("riverwalk", "quay_bench", i, x_, 1.1 - self.edge(i, x_, 1.0)[0])
        if marina:
            return
        if rng.random() < 0.4:
            at = rng.uniform(-half * 0.2, half * 0.2)
            face = math.atan2(r[0], r[1])       # a figure's yaw is its forward's angle from y toward x
            for s in ((-0.45, 0.45) if rng.random() < 0.6 else (0.0,)):
                turned = rng.uniform(-0.6, 0.6)
                w = o + x * (at + s) + r * (self.edge(i, at + s)[0] - 0.85)
                job.stand.append((round(float(w[0] % pc.MAP_W), 2), round(float(w[1]), 2), rs.WALK_Z, round(face + turned, 2)))

    # -- the ground ---------------------------------------------------------------------------------
    def ground(self, i):
        g, b, s, z = self.job.ground, self.b, self.side, rs.WALK_Z
        _, _, r, _ = self.frame(i)
        out = (r[0], r[1], 0.0)
        ground, walk = self.job.lid, rgba(WALK_RGB, WALK_ALPHA)
        seed = ((i * 151 + (77 if s > 0 else 0)) % 256)

        def at(k, u, h):
            return (*b.p(k, s, u), h)

        def stone(pts, toward=None):
            """Dressed as the banks are: red runs along the section, green is its number."""
            across = len({q[0] for q in pts}) == 1          # a wall square to the bank: a slab of its own, no joint
            cols = [(80 if across else 0 if q[0] == i else 255, seed, 0, STONE_ALPHA) for q in pts]
            g.face([at(*q) for q in pts], cols, toward)
        j, o0, o1 = i + 1, b.out[i], b.out[i + 1]
        g.face([at(i, rs.LID, 0.0), at(j, rs.LID, 0.0), at(j, rs.WALL, 0.0), at(i, rs.WALL, 0.0)], ground)
        stone([(i, rs.WALL, z), (j, rs.WALL, z), (j, rs.WALL, 0.0), (i, rs.WALL, 0.0)], out)
        g.face([at(i, rs.WALL, z), at(j, rs.WALL, z), at(j, o1 - rs.KERB_W, z), at(i, o0 - rs.KERB_W, z)], walk)
        stone([(i, o0 - rs.KERB_W, z), (j, o1 - rs.KERB_W, z), (j, o1 - rs.KERB_W, z + rs.KERB), (i, o0 - rs.KERB_W, z + rs.KERB)], (-out[0], -out[1], 0.0))
        stone([(i, o0 - rs.KERB_W, z + rs.KERB), (j, o1 - rs.KERB_W, z + rs.KERB), (j, o1, z + rs.KERB), (i, o0, z + rs.KERB)])
        stone([(i, o0, rs.FOOT), (j, o1, rs.FOOT), (j, o1, z + rs.KERB), (i, o0, z + rs.KERB)], out)
        if i in self.slopes:
            z0, z1 = self.slopes[i]
            w = rs.WALL + rs.RAMP_W
            for tri in (((i, rs.WALL, z0), (j, rs.WALL, z1), (j, w, z1)), ((i, rs.WALL, z0), (j, w, z1), (i, w, z0))):
                g.face([at(*q) for q in tri], walk)
            stone([(i, w, z), (j, w, z), (j, w, z1), (i, w, z0)], out)
            if z0 == 0.0:
                stone([(i, rs.WALL, z), (i, w, z), (i, w, 0.0), (i, rs.WALL, 0.0)], np.append(b.p(i, s, 0) - b.p(j, s, 0), 0.0))

    def caps(self):
        """The walls that close it at either end."""
        for k, away in ((self.lo, self.lo + 1), (self.hi, self.hi - 1)):
            d = np.append(self.b.p(k, self.side, 0) - self.b.p(away, self.side, 0), 0.0)
            for pts in (((rs.LID, 0.0), (rs.WALL, 0.0), (rs.WALL, -3.4)),
                        ((rs.WALL, rs.FOOT), (self.b.out[k], rs.FOOT), (self.b.out[k], rs.WALK_Z + rs.KERB), (rs.WALL, rs.WALK_Z + rs.KERB))):
                self.job.ground.face([(*self.b.p(k, self.side, u), h) for u, h in pts], [(80, 9, 0, STONE_ALPHA) for _ in pts], d)

    def rails(self, i):
        """Railings along the street's edge wherever it is a drop, and down a ramp's outer side."""
        _, x, _, half = self.frame(i)
        forward = (self.b.p(i + 1, self.side, rs.WALL) - self.b.p(i, self.side, rs.WALL)) @ x > 0      # sections run along x, or against it
        gaps = list(self.gaps.get(i, []))
        if i in self.slopes and self.slopes[i][0] == 0.0:           # one steps on to it at the top
            gaps.append((-half - 1, -half + 3.2) if forward else (half - 3.2, half + 1))
        at, spans = -half, []
        for a, b in sorted(gaps):
            if a - at > 0.35:
                spans.append((at, a))
            at = max(at, b)
        if half - at > 0.35:
            spans.append((at, half))
        for a, b in spans:
            n = max(1, round((b - a) / rs.RAIL))
            w = (b - a) / n
            for k in range(n):
                self.place("riverwalk", "rail", i, a + w * (k + 0.5), 0.12, 0.0, stretch=w / rs.RAIL)
        if i in self.slopes:
            z0, z1 = self.slopes[i]
            u = rs.WALL + rs.RAMP_W - 0.08
            a, b = self.b.p(i, self.side, u), self.b.p(i + 1, self.side, u)
            L, h = float(np.linalg.norm(b - a)), math.atan2(*(b - a)[::-1])
            n = max(1, round(L / rs.RAIL))
            for k in range(n):
                f = (k + 0.5) / n
                q = a + (b - a) * f
                self.job.add("riverwalk", "rail", self.number, q[0], q[1], z0 + (z1 - z0) * f, h, L / n / rs.RAIL, (z1 - z0) / L, None)

    def ways(self):
        """Where people walk, broken at the bridges' feet; and the lamps and lifebuoys along the walk's edge."""
        job, b = self.job, self.b
        P = [b.p(i, self.side, min(rs.LANE, b.out[i] - 2.2)) for i in range(self.lo, self.hi + 1)]
        line = shapely.LineString(P)
        n = int(line.length // 2.0)
        Q = np.array([line.interpolate(2.0 * k).coords[0] for k in range(n + 1)])
        ok = [not job.obstacles.solid(shapely.Point(q), 1.25) for q in Q]
        ok[0] = ok[-1] = ok[1] = ok[-2] = False
        k = 0
        while k < len(Q):
            e = k
            while e < len(Q) and ok[e]:
                e += 1
            if e - k > 12:
                job.ways.append([[round(float(v), 2) for v in q] for q in Q[k:e]])
            k = max(e, k + 1)
        for i in range(self.lo, self.hi + 1):
            q = b.p(i, self.side, b.out[i] - 0.75)
            if not job.obstacles.solid(shapely.Point(q), 0.8):
                h = math.atan2(b.ny[i], b.nx[i])
                if (i - self.lo) % 4 == 2:
                    job.add("riverwalk", "lifebuoy", self.number, *(q + 0.9 * np.array((-b.ny[i], b.nx[i]))), rs.WALK_Z,
                            h - math.pi / 2 * self.side, 1.0, 0.0, None)
                job.lamps.append(("park_lamp", round(float(q[0] % pc.MAP_W), 2), round(float(q[1]), 2), rs.WALK_Z, round(h, 3)))

    # -- a marina's water ---------------------------------------------------------------------------
    def docks(self, a, b):
        job, rng, banks = self.job, self.rng, self.b
        wet = Polygon([banks.p(k, 1, 0) for k in range(max(a - 8, 0), b + 9)] + [banks.p(k, -1, 0) for k in range(b + 8, max(a - 8, 0) - 1, -1)]).buffer(0)
        line = shapely.LineString([banks.p(k, self.side, banks.out[k]) for k in range(a, b + 1)])
        n = int((line.length - 24.0) // DOCK_PITCH) + 1
        start = (line.length - (n - 1) * DOCK_PITCH) / 2
        for k in range(n):
            s = start + k * DOCK_PITCH
            p0, p1 = (np.array(line.interpolate(s + d).coords[0]) for d in (-3.0, 3.0))
            p, t = (p0 + p1) / 2, (p1 - p0) / np.linalg.norm(p1 - p0)
            r = np.array((t[1], -t[0]))
            mid = int(np.argmin(np.hypot(banks.x[a:b + 1] - p[0], banks.y[a:b + 1] - p[1]))) + a
            if r @ (np.array((banks.x[mid], banks.y[mid])) - p) < 0:
                r = -r
            half = banks.w[mid] / 2 - (banks.ih[mid] if banks.ih[mid] > 0.5 else CHANNEL / 2) - rs.OUT
            m = min(DOCK_MOST, int((half - 5.0) // rs.DOCK))
            if m < 2:
                continue
            y = np.array((-r[1], r[0]))             # across the dock
            h = math.atan2(r[1], r[0])

            def put(name, u, v, turn=0.0, accent=None, z=pc.Z_WATER):
                q = p + r * u + y * v
                job.add("marina", name, self.number, q[0], q[1], z, h + turn, 1.0, 0.0, accent)
                return q
            for q in range(m):
                put("dock", rs.DOCK * q - 0.04, 0.0)
                put("pile", rs.DOCK * (q + 1) - 0.5, rs.DOCK_W / 2 + 0.24 if q % 2 else -rs.DOCK_W / 2 - 0.24)
            L = rs.DOCK * m
            for v in (-rs.DOCK, 0.0):               # the head, across its end
                put("head", L + 1.55, v, math.pi / 2)
            for u, v in ((6.0, -0.9), (18.0, 0.9), (30.0, -0.9), (L + 1.6, 5.4), (L + 1.6, -5.4)):
                if u < L or abs(v) > 3:
                    q = p + r * u + y * v
                    job.lamps.append(("dock_lamp", round(float(q[0] % pc.MAP_W), 2), round(float(q[1]), 2), pc.Z_WATER + rs.DOCK_Z, 0.0))
            slots = int((L - 5.0) // BERTH)
            for side in (-1, 1):
                for q in range(slots):
                    u = 4.2 + BERTH * q
                    if q % 2 == 0:
                        put("finger", u + BERTH / 2, side * rs.DOCK_W / 2, side * math.pi / 2)
                        put("pile", u + BERTH / 2, side * (rs.DOCK_W / 2 + rs.FINGER + 0.2))
                    if rng.random() > MOORED:
                        continue
                    name = rng.choices(list(FLEET), list(FLEET.values()))[0]
                    long, beam = rs.BOATS[name]
                    bow_in = rng.random() < 0.55
                    # Against its finger, bow or stern to the dock.
                    v = side * (rs.DOCK_W / 2 + 0.5 + long / 2)
                    du = (BERTH / 2 - rs.FINGER_W / 2 - 0.12 - beam / 2) * (1 if q % 2 == 0 else -1)
                    self.moor(name, p + r * (u + du) + y * v, h + side * math.pi / 2 * (-1 if bow_in else 1), wet)
            # Alongside the head, something long; a rowing boat or two in close by the walk.
            if rng.random() < 0.7:
                name = rng.choice(("houseboat", "taxi", "yacht", "houseboat"))
                self.moor(name, p + r * (L + 3.35 + rs.BOATS[name][1] / 2), h + math.pi / 2 * rng.choice((-1, 1)), wet)
            for side in (-1, 1):
                if rng.random() < 0.6:
                    self.moor("rowboat", p + r * 1.6 + y * side * 3.6, h + math.pi / 2 * side, wet)

    def moor(self, name, at, h, wet):
        L, B = rs.BOATS[name]
        c, s = math.cos(h), math.sin(h)
        hull = Polygon([(at[0] + c * u - s * v, at[1] + s * u + c * v) for u, v in ((-L / 2, -B / 2), (L / 2, -B / 2), (L / 2, B / 2), (-L / 2, B / 2))])
        near = self.job.boats_near(at)
        if not wet.contains(hull) or any(hull.distance(o) < 0.05 for o in near):
            return
        self.job.moored(at, hull)
        self.job.add("marina", name, self.number, at[0], at[1], pc.Z_WATER, h, 1.0, 0.0, self.rng.randrange(rs.ACCENTS))


class Job:
    """The whole of it, gathered."""

    def __init__(self, world, manifest):
        self.obstacles, self.ground = Obstacles(world, manifest), Ground()
        self.lid = (*place_trees.rgb_bytes(manifest["materials"]["0"]), LID_ALPHA)
        self.lid = tuple(int(v) for v in self.lid)
        self.rows = {"riverwalk": [], "marina": []}
        self.trees, self.lamps, self.stand, self.ways, self._hulls = [], [], [], [], {}

    def add(self, which, name, number, x, y, z, h, stretch, slope, accent):
        from ground_floors import coloured
        h = coloured(h, accent) if accent is not None else coloured(h, 0)
        self.rows[which].append((name, number, float(x), float(y), z, h, stretch, slope))

    def clear_benches(self):
        """Nobody stands in a bench: where the sections are short, the next one's may be where this one's people are."""
        at = np.array([(r[2] % pc.MAP_W, r[3]) for r in self.rows["riverwalk"] if r[0] == "quay_bench" and r[4] < -1.0])
        if len(at) and self.stand:
            tree = shapely.STRtree(shapely.points(at))
            hit = tree.query(shapely.points([s[:2] for s in self.stand]), "dwithin", 1.5)[0]
            near = set(hit.tolist())
            self.stand = [s for k, s in enumerate(self.stand) if k not in near]

    def boats_near(self, at):
        i, j = int(at[0] // 40), int(at[1] // 40)
        return [h for a in (-1, 0, 1) for b in (-1, 0, 1) for h in self._hulls.get((i + a, j + b), [])]

    def moored(self, at, hull):
        self._hulls.setdefault((int(at[0] // 40), int(at[1] // 40)), []).append(hull)


def left(world, what):
    """What riverwalk.json has under `what`, for the passes after this one."""
    path = os.path.join(world, "riverwalk.json")
    return json.load(open(path)).get(what, []) if os.path.exists(path) else []


def apply(world, network, report=False):
    t0 = time.time()
    mpath = os.path.join(world, "manifest.json")
    manifest = json.load(open(mpath))
    job, places = Job(world, manifest), []
    if BUILD:
        banks = Banks(network["river"])
        for n, (lo, hi, marinas, strip) in enumerate(stretches(banks, manifest, job.obstacles)):
            for side in (-1, 1):
                Bank(job, banks, side, lo, hi, marinas, n, random.Random(f"{pc.SEED} riverwalk {n} {side}"))
            for a, b in marinas:
                k = (a + b) // 2
                places.append(dict(at=[round(float(banks.x[k] % pc.MAP_W), 1), round(float(banks.y[k]), 1)], strip=strip,
                                   length=round((b - a) * pc.RIVER_STEP)))
            if report:
                print(f"  {strip}: y {banks.y[lo]:.0f} .. {banks.y[hi]:.0f}, {(hi - lo) * pc.RIVER_STEP / 1000:.1f} km a bank, {len(marinas)} marinas")
    job.clear_benches()
    written, tris = job.ground.write(world, manifest)

    import export_chunks as ec
    import forma_marina
    import forma_riverwalk
    count = {}
    for which, names, piece in (("riverwalk", rs.RIVERWALK, forma_riverwalk.piece), ("marina", rs.MARINA, forma_marina.piece)):
        rows = job.rows[which]
        for r in rows:
            count[r[0]] = count.get(r[0], 0) + 1
        ec.write_modules(os.path.join(world, f"{which}.bin"), names, rows)
        kinds = ec.module_types(names, {k: piece(k).hard for k in names}, {k: piece(k).shade for k in names if piece(k).shade})
        for t in kinds:
            if g := piece(t["name"]).glow:
                t["glow"], t["reach"], t["power"] = [round(v, 3) for v in g["at"]], g["reach"], g["power"]
        manifest[which] = dict(file=f"{which}.bin", modules=len(rows), width=0.0, types=kinds)
    manifest["marina"]["places"] = places
    with open(os.path.join(world, "riverwalk.json"), "w") as fh:
        json.dump(dict(note="what other passes stand on the riverwalks (riverwalk.py)", trees=job.trees, lamps=job.lamps, stand=job.stand,
                       ways=job.ways, walk_z=rs.WALK_Z), fh)
    with open(mpath + ".tmp", "w") as fh:
        json.dump(manifest, fh, indent=1)
    os.replace(mpath + ".tmp", mpath)
    print(f"riverwalk: {sum(count.get(k, 0) for k in rs.EATERIES)} restaurants, {sum(count.get(k, 0) for k in rs.SHOPS)} shops, {count.get('stair', 0)} stairs, "
          f"{count.get('landing', 0)} landings; {len(places)} marinas, {sum(count.get(k, 0) for k in rs.BOATS)} boats; {tris} triangles in {written} chunks; "
          f"{sum(len(w) for w in job.ways) * 2 / 1000:.0f} km to walk; {time.time() - t0:.0f} s")
    if report:
        print(" ", dict(sorted(count.items())))


def main():
    ap = argparse.ArgumentParser(description="tools/riverwalk.py")
    ap.add_argument("--world", default=cylinder.world_dir())
    ap.add_argument("--report", action="store_true")
    a = ap.parse_args()
    apply(a.world, pc.generate_network(), a.report)


if __name__ == "__main__":
    main()
