"""
boats.py  --  the boats under way on the river, through the skyscraper strips and past the marinas.

    python3 boats.py [--world ../world] [--report]        (after riverwalk.py; ~20 s, most of it the river's course)

world/boats.bin is laid out as traffic.bin is (street_life.py): closed lanes, up one side of the river and back down the other,
each boat keeping its place on its lane, so that where they all are is a pure function of the clock. A boat's kind is its number in
the manifest's `boats.types`. A lane keeps right, finds its way between the bridges' piers and past whatever is moored, and turns
where there is room.
"""

import argparse
import json
import math
import os
import random
import struct
import sys

import numpy as np
import shapely
from shapely.geometry import Polygon

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cylinder  # noqa: E402
import paris_city as pc  # noqa: E402
import riverwalk as rw  # noqa: E402
import riverwalk_shapes as rs  # noqa: E402

PITCH = cylinder.setting("riverwalk.boats", 85.0, 0.0, 2000.0)     # m between boats on a lane; 0: none
STEP = 4.0              # m between the places a lane is worked out at
SIDE = np.arange(-60.0, 60.01, 1.0)
BEAM, ROOM = 1.95, 1.2  # half the widest, and the water left beside it
KEEP = 9.0              # how far right of the middle they like to be
APART = 4.0             # and always are
TURN = 11.0             # the least radius of a turn
BEYOND = 500.0          # how far past a stretch's end a lane may look for room to turn
FULL = 25100.0


def solids(world, manifest, ob):
    """Every solid thing in the water, on the map as it is; `ob`: the bridges and the maglev."""
    polys = list(ob.polys)
    for block in ("riverwalk", "marina"):
        b = manifest.get(block)
        if not b:
            continue
        data = open(os.path.join(world, b["file"]), "rb").read()
        rec = np.frombuffer(data, np.dtype([("t", "<u2"), ("num", "<u2"), ("i", "<i2"), ("j", "<i2"), ("x", "<f4"), ("y", "<f4"),
                                            ("z", "<f4"), ("h", "<f4"), ("s", "<f4"), ("sl", "<f4")]), struct.unpack_from("<4s2I", data)[2], 12)
        for r in rec:
            x, y = (r["i"] + 0.5) * pc.CHUNK_X + float(r["x"]), (r["j"] + 0.5) * pc.CHUNK_Y + float(r["y"])
            c, s = math.cos(r["h"]), math.sin(r["h"])
            for e in b["types"][r["t"]]["collision"]:
                polys.append(Polygon([(x + c * u - s * v, y + s * u + c * v) for u, v in ((e[0], e[1]), (e[3], e[1]), (e[3], e[4]), (e[0], e[4]))]))
    # What is by the wrap stands on both sides of it.
    more = [shapely.affinity.translate(p, sh) for p in polys for sh in (-FULL, FULL)
            if p.bounds[0] + sh < FULL + 300 and p.bounds[2] + sh > -300]
    return shapely.STRtree(np.array(polys + more))


class Course:
    """A stretch of the river every STEP metres, and how far each place across it is from anything solid."""

    def __init__(self, banks, tree, lo, hi):
        k = np.arange(lo, hi + 1)
        at = np.arange(lo, hi, STEP / pc.RIVER_STEP)
        take = lambda a: np.interp(at, k, np.asarray(a, float)[lo:hi + 1])
        self.x, self.y, self.w, self.nx, self.ny, self.ih = (take(a) for a in (banks.x, banks.y, banks.w, banks.nx, banks.ny, banks.ih))
        self.n = len(at)
        px = self.x[:, None] + self.nx[:, None] * SIDE
        py = self.y[:, None] + self.ny[:, None] * SIDE
        pts = shapely.points(np.mod(px, FULL).ravel(), py.ravel())
        far = np.full(len(pts), 30.0)
        near, dist = tree.query_nearest(pts, max_distance=30.0, return_distance=True, all_matches=False)
        far[near[0]] = dist
        self.room = far.reshape(self.n, -1)
        # The walls: the walk's edge at either bank, or the bank's own foot; and an island's.
        out = np.interp(at, k, banks.out[lo:hi + 1])
        self.room = np.minimum(self.room, (self.w / 2 - out - 0.5)[:, None] - np.abs(SIDE))
        self.room = np.where((self.ih > 0)[:, None], np.minimum(self.room, np.abs(SIDE) - (self.ih + 7.0)[:, None]), self.room)

    def at(self, i, d):
        return np.array((self.x[i] + self.nx[i] * d, self.y[i] + self.ny[i] * d))

    def lane(self, side):
        """How far off the middle at each place, always on `side` of it, or None if it can't be done."""
        need = BEAM + ROOM
        want = side * np.where(self.ih > 0, self.ih + 7.0 + 14.0, np.minimum(KEEP, self.w * 0.16))
        cost = 0.02 * (SIDE[None, :] - want[:, None]) ** 2 + np.where(self.room < 5.0, 1.5 * (5.0 - self.room), 0.0)
        cost[(self.room < need) | (SIDE[None, :] * side < APART)] = np.inf
        best, back = cost[0].copy(), np.zeros((self.n, len(SIDE)), np.int16)
        for i in range(1, self.n):
            stay = np.stack([np.concatenate(([np.inf], best[:-1])) + 1.0, best, np.concatenate((best[1:], [np.inf])) + 1.0])
            pick = np.argmin(stay, 0)
            back[i] = np.arange(len(SIDE)) + pick - 1
            best = np.take_along_axis(stay, pick[None], 0)[0] + cost[i]
        if not np.isfinite(best).any():
            return None
        q, d = int(np.argmin(best)), np.zeros(self.n)
        for i in range(self.n - 1, -1, -1):
            d[i] = SIDE[q]
            q = back[i][q] if i else q
        # The steps out of it, where that keeps clear.
        for _ in range(14):
            s = d.copy()
            s[1:-1] = (d[:-2] + 2 * d[1:-1] + d[2:]) / 4
            ok = np.array([np.interp(s[i], SIDE, self.room[i]) >= need for i in range(self.n)])
            d = np.where(ok, s, d)
        return d

    def turns(self, i):
        """Whether a boat can come about there: nothing solid in a circle on the middle."""
        near = np.abs(SIDE) <= TURN + 1
        a, b = i - int(TURN / STEP) - 1, i + int(TURN / STEP) + 2
        return a >= 0 and b < self.n and self.room[a:b, near].min() >= BEAM + ROOM


def loops(banks, tree, lo, hi):
    """The closed lanes of one stretch: one, or one either side of a place no two lanes get through."""
    more = int(BEYOND / pc.RIVER_STEP)
    c = Course(banks, tree, max(lo - more, 2), min(hi + more, len(banks.x) - 3))
    turn = [i for i in range(c.n) if c.turns(i)]
    out = []

    def between(a, b):
        """As long a loop as goes, from turning place a to b."""
        part = Course.__new__(Course)
        part.n = b - a + 1
        for name in ("x", "y", "w", "nx", "ny", "ih", "room"):
            setattr(part, name, getattr(c, name)[a:b + 1])
        up, down = part.lane(1), part.lane(-1)
        return None if up is None or down is None else (part, up, down)
    a = 0
    while a < len(turn) - 1:
        # The furthest turning place that can be reached, by halves.
        lo_, hi_, found = a + 1, len(turn) - 1, None
        got = between(turn[a], turn[hi_])
        if got:
            found, lo_ = got, hi_ + 1
            end = hi_
        while lo_ <= hi_ and not (found and end == len(turn) - 1):
            mid = (lo_ + hi_) // 2
            got = between(turn[a], turn[mid])
            if got:
                found, end, lo_ = got, mid, mid + 1
            else:
                hi_ = mid - 1
        if found and (turn[end] - turn[a]) * STEP > 300.0:
            out.append(found)
            # The next begins clear of where these come about.
            a = next((k for k in range(end + 1, len(turn)) if (turn[k] - turn[end]) * STEP > 2 * TURN + 8.0), len(turn))
        else:
            a += 1
    return out


def closed(part, up, down):
    """The loop's points: up one side, round, down the other, round. Kept to the right, seen from the boat."""
    def bow(i, a, b, way):
        """Half round from the lane at a to that at b, on past sample i."""
        t = part.at(i, 1.0) - part.at(i, 0.0)
        ahead = np.array((t[1], -t[0]))
        j = min(max(i + way, 0), part.n - 1)
        if j != i and ahead @ (part.at(j, 0.0) - part.at(i, 0.0)) < 0:
            ahead = -ahead
        r, mid = (b - a) / 2, (a + b) / 2
        return [part.at(i, mid - r * math.cos(q)) + ahead * abs(r) * math.sin(q) for q in np.linspace(0.0, math.pi, 9)[1:-1]]
    # Swell out to a turn's radius toward the ends.
    m = min(part.n // 2, int(60 / STEP))
    for d, s in ((up, 1.0), (down, -1.0)):
        for k in range(m):
            q = 0.5 + 0.5 * math.cos(math.pi * k / m)
            for i in (k, part.n - 1 - k):
                new = d[i] + q * (s * (TURN - 1.0) - d[i])
                if np.interp(new, SIDE, part.room[i]) >= BEAM + ROOM:
                    d[i] = new
    go, come = [part.at(i, up[i]) for i in range(part.n)], [part.at(i, down[i]) for i in range(part.n)]
    pts = np.array(go + bow(part.n - 1, up[-1], down[-1], 1) + come[::-1] + bow(0, down[0], up[0], -1))
    # Up the right-hand side: the loop goes round to the left.
    x, y = pts[:, 0], pts[:, 1]
    if np.sum(x * np.roll(y, -1) - np.roll(x, -1) * y) < 0:
        pts = pts[::-1]
    return pts - (math.floor(pts[0, 0] / FULL) * FULL, 0.0)


def apply(world, network, report=False):
    mpath = os.path.join(world, "manifest.json")
    manifest = json.load(open(mpath))
    names = list(rs.AFLOAT)
    rng = random.Random(f"{pc.SEED} boats")
    lanes, boats = [], []
    if PITCH > 0 and manifest.get("marina"):
        banks = rw.Banks(network["river"])
        ob = rw.Obstacles(world, manifest)
        tree = solids(world, manifest, ob)
        for lo, hi, _, strip in rw.stretches(banks, manifest, ob):
            found = [closed(*q) for q in loops(banks, tree, lo, hi)]
            for pts in found:
                L = float(np.hypot(*(np.roll(pts, -1, 0) - pts).T).sum())
                n = max(1, round(L / PITCH))
                deck = [k for k, v in enumerate(names) for _ in range(rs.AFLOAT[v][0])]
                last = None
                for k in range(n):
                    kind = rng.choice([q for q in deck if q != last or rng.random() < 0.3])
                    last = kind
                    boats.append((len(lanes), (k + rng.uniform(0.1, 0.7)) * L / n, kind, rng.randrange(256)))
                lanes.append(pts)
            if report:
                print(f"  {strip}: y {banks.y[lo]:.0f}: lanes of", [round(float(np.hypot(*(np.roll(p, -1, 0) - p).T).sum())) for p in found])
    with open(os.path.join(world, "boats.bin"), "wb") as fh:
        fh.write(b"TRAF" + struct.pack("<3I", 1, len(lanes), len(boats)))
        for pts in lanes:
            fh.write(struct.pack("<If", len(pts), rs.CRUISE))
            fh.write(np.column_stack([pts, np.full(len(pts), -pc.RIVER_DROP)]).astype("<f4").tobytes())
        for lane, s, kind, seed in boats:
            fh.write(struct.pack("<IfBBH", lane, s, kind, seed, 0))
    manifest["boats"] = dict(file="boats.bin", lanes=len(lanes), boats=len(boats), speed=rs.CRUISE,
                             types=[dict(name=k, crew=[[*q[:4], int(q[4]), q[5]] for q in rs.AFLOAT[k][1]], lights=list(rs.LIGHTS[k]), lit=k in rs.LIT) for k in names])
    with open(mpath + ".tmp", "w") as fh:
        json.dump(manifest, fh, indent=1)
    os.replace(mpath + ".tmp", mpath)
    km = sum(float(np.hypot(*(np.roll(p, -1, 0) - p).T).sum()) for p in lanes) / 1000
    print(f"boats: {len(boats)} under way on {len(lanes)} lanes, {km:.0f} km")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description="tools/boats.py")
    ap.add_argument("--world", default=cylinder.world_dir())
    ap.add_argument("--report", action="store_true")
    a = ap.parse_args()
    apply(a.world, pc.generate_network(), a.report)
