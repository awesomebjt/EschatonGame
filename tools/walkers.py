"""
walkers.py  --  the ways that people walk along the pavements.

    python3 walkers.py --world ../world [--jobs N]

street_life.py runs it; alone it takes ~30 s. Writes world/walks.bin and the manifest's "walks" block.

The kerbs of every chunk (street_life.curbs) are joined end to end into the outlines of the blocks. A way runs
BACK metres behind one, two a block: round one way and, KEEP apart, round the other, so that people keep right.
Where the pavement is broken, by a restaurant's tables, a diner's terrace, grass or a road, the whole pieces
that are left are walked up and down instead, out on one side and back on the other. Nobody crosses a road.

walks.bin (little-endian): "WALK", u32 version 1, u32 ways, u32 points; ways x (u32 first point, u32 points,
u32 people); points x (f32 x, f32 y), map metres, a closed way (x may pass the map's width: it wraps). Where on it
each of them is, and how fast, is the engine's (game::StreetLife::walkers_near), a pure function of the clock.
"""

import argparse
import json
import math
import os
import struct
import time
from multiprocessing import Pool

import numpy as np
import shapely

import street_life as sl

import cylinder

BACK, KEEP = 2.05, 0.30     # m behind the kerb, on a pavement 3 m wide; those going either way are KEEP off that
STEP = 2.0                  # m between the places tried
LEAST = 30.0                # m: a shorter piece of pavement isn't worth walking up and down
PITCH = 42.0                # m of pavement a person walking
RIVER_PITCH = 13.0          # ... and of a riverwalk
MOST = 3000.0               # m: a longer outline is cut into pieces (the wrap, the culling)


def chunk_curbs(args):
    path, materials = args
    ci, cj, ox, oy, v, idx = sl.read_chunk(path)
    if cj < 0 or not len(idx):
        return np.zeros((0, 6))
    return np.array([(a[0] + ox, a[1] + oy, b[0] + ox, b[1] + oy, n[0], n[1])
                     for a, b, n in sl.curbs(v, idx, sl.rgb_bytes(materials["8"]))]).reshape(-1, 6)


def chunk_free(args):
    """Which of the places P (chunk-local) are on the pavement, with room to either side."""
    path, materials, P = args
    _, _, _, _, v, idx = sl.read_chunk(path)
    ground = sl.surface(v, idx, sl.rgb_bytes(materials["0"]), zmax=0.02, zmin=-0.02).buffer(0.02)
    shapely.prepare(ground)
    return shapely.contains_xy(ground, P[:, 0], P[:, 1])


def chains(seg, W):
    """The kerbs joined into lines, each with the road on its right: [(points, closed)], x unwrapped."""
    a, b, n = seg[:, 0:2].copy(), seg[:, 2:4].copy(), seg[:, 4:6]
    d = b - a
    flip = d[:, 1] * n[:, 0] - d[:, 0] * n[:, 1] < 0          # right of d is (dy, -dx)
    a[flip], b[flip] = b[flip].copy(), a[flip].copy()
    # Ends that are the same place, across chunks and the wrap: within 6 cm, whichever cell each fell in.
    ends = np.vstack([a, b])
    ends[:, 0] = np.mod(ends[:, 0], W)
    order = np.arange(len(ends))
    tree = shapely.STRtree(shapely.points(ends))
    who, other = tree.query(shapely.points(ends), "dwithin", 0.06)
    np.minimum.at(order, who, other)
    near = ends[:, 0] < 0.06
    if near.any():
        who, other = tree.query(shapely.points(ends[near] + (W, 0)), "dwithin", 0.06)
        order[other] = np.minimum(order[other], order[np.nonzero(near)[0][who]])
    order = order[order]
    m = len(a)
    start = {}
    for k in range(m):
        start.setdefault(int(order[k]), []).append(k)
    into = np.bincount(order[m:], minlength=2 * m)
    used = np.zeros(m, bool)
    out = []

    def follow(k):
        pts, first = [a[k]], int(order[k])
        while True:
            used[k] = True
            step = b[k] - a[k]
            pts.append(pts[-1] + step)
            at = int(order[m + k])
            if at == first:
                return np.array(pts[:-1]), True
            nxt = [q for q in start.get(at, ()) if not used[q]]
            if not nxt:
                return np.array(pts), False
            k = nxt[0]
    for k in np.nonzero(into[order[:m]] == 0)[0]:           # the open ones, from their beginnings
        if not used[k]:
            out.append(follow(k))
    for k in range(m):
        if not used[k]:
            out.append(follow(k))
    return out


def resample(line, closed):
    """Every STEP along a line, its corners kept near enough."""
    P = np.vstack([line, line[:1]]) if closed else line
    s = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(P, axis=0).T))])
    n = max(int(round(s[-1] / STEP)), 3)
    t = np.linspace(0, s[-1], n + 1)
    Q = np.stack([np.interp(t, s, P[:, 0]), np.interp(t, s, P[:, 1])], 1)
    return Q[:-1] if closed else Q


def tidy(P):
    """Without the points that a straight line goes through anyway, but no gap over 200 m."""
    g = shapely.simplify(shapely.LineString(np.vstack([P, P[:1]])), 0.04)
    return np.array(g.coords)[:-1]


def tables(world, manifest):
    """Where restaurants' and diners' tables stand on the pavement: polygons, map metres."""
    import diner_shapes as ds
    import diners
    import ground_floors as gf
    import ground_shapes as gs
    out = []
    for px, py, rot in ((p[0], p[1], p[2]) for p in diners.find(world)):
        for x0, y0, x1, y1 in ds.FOOTPRINT:
            out.append(shapely.Polygon([ds.turn(q, math.degrees(rot), (px, py)) for q in ((x0, y0), (x1, y0), (x1, y1), (x0, y1))]))
    for name, x, y, _, rot in gf.find(world, manifest, "eateries"):
        hw = gs.BAY * gs.EATERIES[name] / 2 + 0.3
        out.append(shapely.Polygon([gs.turn(q, math.degrees(rot), (x, y)) for q in
                                    ((-hw, -gs.CAFE_TABLES - 0.3), (hw, -gs.CAFE_TABLES - 0.3), (hw, 0.5), (-hw, 0.5))]))
    return out


def there_and_back(P, keep=KEEP):
    """A closed way out along P on its right side and back on the other."""
    d = np.gradient(P, axis=0)
    d /= np.maximum(np.hypot(d[:, 0], d[:, 1]), 1e-9)[:, None]
    right = np.stack([d[:, 1], -d[:, 0]], 1) * keep
    return np.vstack([P + right, (P - right)[::-1]])


def run(world, jobs):
    t0 = time.time()
    path = os.path.join(world, "manifest.json")
    manifest = json.load(open(path))
    m = manifest["map"]
    W, H, cx, cy, cols, rows = m["width"], m["height"], m["chunk_x"], m["chunk_y"], m["columns"], m["rows"]
    files = {(c["i"], c["j"]): os.path.join(world, c["file"]) for c in manifest["chunks"] if 0 <= c["j"] < rows}
    mats = manifest["materials"]
    with Pool(jobs) as pool:
        seg = np.vstack(pool.map(chunk_curbs, [(f, mats) for f in files.values()], chunksize=16))
        lines = chains(seg, W)
        t1 = time.time()
        # Each kerb's ways: the middle one, tried for whether it is free, and the two walked.
        mids = []
        for P, closed in lines:
            if len(P) < (3 if closed else 2):
                continue
            if closed:
                block = shapely.Polygon(P)
                if not block.is_valid:
                    block = block.buffer(0)
                # The road on the right of the kerb: a block's own outline runs counter-clockwise.
                if shapely.is_ccw(shapely.LinearRing(P)) and block.geom_type == "Polygon" and block.area > 400:
                    ring = block.buffer(-BACK, join_style="mitre", mitre_limit=2.0)
                    if ring.geom_type == "Polygon" and not ring.is_empty and ring.exterior.length < MOST:
                        mids.append((np.array(ring.exterior.coords)[:-1], True, block))
                        continue
                P = np.vstack([P, P[:1]])
            line = shapely.LineString(P).offset_curve(BACK, join_style="mitre", mitre_limit=2.0)     # to the left
            for g in getattr(line, "geoms", [line]):
                if g.length > LEAST:
                    mids.append((np.array(g.coords), False, None))
        tried = [resample(P, closed) for P, closed, _ in mids]
        at = np.concatenate([[0], np.cumsum([len(q) for q in tried])])
        allp = np.vstack(tried)
        x, y = np.mod(allp[:, 0], W), allp[:, 1]
        i, j = np.floor(x / cx).astype(int) % cols, np.floor(y / cy).astype(int)
        free = np.zeros(len(allp), bool)
        key = np.where((j >= 0) & (j < rows), j * cols + i, -1)
        order = np.argsort(key, kind="stable")
        cut = np.nonzero(np.diff(key[order]))[0] + 1
        groups = [g for g in np.split(order, cut) if key[g[0]] >= 0 and (i[g[0]], j[g[0]]) in files]
        tasks = [(files[(i[g[0]], j[g[0]])], mats, np.stack([x[g] - (i[g] + 0.5) * cx, y[g] - (j[g] + 0.5) * cy], 1)) for g in groups]
        for g, ok in zip(groups, pool.imap(chunk_free, tasks, chunksize=8)):
            free[g] = ok
    blocked = tables(world, manifest)
    who, _ = shapely.STRtree(blocked).query(shapely.points(np.stack([x, y], 1)), "dwithin", 0.35 + KEEP)
    free[who] = False
    t2 = time.time()

    ways, whole = [], 0
    for k, (P, closed, block) in enumerate(mids):
        ok, Q = free[at[k]:at[k + 1]], tried[k]
        if closed and ok.all():
            whole += 1
            for off, back in ((BACK + KEEP, False), (BACK - KEEP, True)):
                ring = block.buffer(-off, join_style="mitre", mitre_limit=2.0)
                if ring.geom_type == "Polygon" and not ring.is_empty:
                    # With the road on the right the walker keeps to the outside.
                    c = np.array(shapely.geometry.polygon.orient(ring).exterior.coords)[:-1]
                    ways.append(tidy(c[::-1] if not back else c))
            continue
        if closed and ok.any():                              # start where it is broken
            s = int(np.nonzero(~ok)[0][0])
            ok, Q = np.roll(ok, -s), np.roll(Q, -s, axis=0)
        edge = np.nonzero(np.diff(np.concatenate([[0], ok.astype(int), [0]])))[0]
        for s, e in zip(edge[::2], edge[1::2]):
            while e - s >= LEAST / STEP:
                q = min(e, s + int(MOST / 2 / STEP))
                ways.append(tidy(there_and_back(Q[s:q])))
                s = q
    rng = np.random.default_rng([0x3A1C, len(ways)])
    people = []
    for w in ways:
        L = float(np.hypot(*(np.roll(w, -1, 0) - w).T).sum())
        people.append(int(L / (2 * PITCH) + rng.random()))
    keep = [k for k in range(len(ways)) if people[k] and len(ways[k]) >= 3]
    ways, people = [ways[k] for k in keep], [people[k] for k in keep]
    # The riverwalks', last, so that those before keep their numbers, which say who walks how.
    import riverwalk
    heights = [0.0] * len(ways)
    for line in riverwalk.left(world, "ways"):
        Q = np.array(line)
        for s in range(0, len(Q), int(MOST / 2 / STEP)):
            q = Q[s:s + int(MOST / 2 / STEP)]
            if len(q) >= LEAST / STEP:
                w = tidy(there_and_back(q, 2.2 * KEEP))
                ways.append(w)
                heights.append(riverwalk.rs.WALK_Z)
                people.append(max(1, int(len(q) * STEP / RIVER_PITCH + rng.random())))
    first = np.concatenate([[0], np.cumsum([len(w) for w in ways])])
    with open(os.path.join(world, "walks.bin.tmp"), "wb") as f:
        f.write(b"WALK" + struct.pack("<3I", 2, len(ways), int(first[-1])))
        f.write(np.stack([first[:-1], [len(w) for w in ways], people], 1).astype("<u4").tobytes())
        f.write(np.vstack(ways).astype("<f4").tobytes())
        f.write(np.array(heights, "<f4").tobytes())
    os.replace(os.path.join(world, "walks.bin.tmp"), os.path.join(world, "walks.bin"))
    km = sum(float(np.hypot(*(np.roll(w, -1, 0) - w).T).sum()) for w in ways) / 1000
    manifest["walks"] = dict(file="walks.bin", ways=len(ways), people=sum(people), km=round(km, 1))
    with open(path + ".tmp", "w") as fh:
        json.dump(manifest, fh, indent=1)
    os.replace(path + ".tmp", path)
    print(f"walkers: {sum(people)} people on {len(ways)} ways ({km:.0f} km, {whole} blocks walked all round; {len(lines)} kerbs, "
          f"{free.mean() * 100:.0f}% of the pavement behind them free; {time.time() - t0:.0f} s: kerbs {t1 - t0:.0f}, pavements {t2 - t1:.0f})")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[1])
    ap.add_argument("--world", default=cylinder.world_dir())
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4) // 4),
                    help="worker processes (default: a quarter of the logical CPUs; more than half is clamped)")
    a = ap.parse_args()
    run(a.world, min(max(1, a.jobs), max(1, (os.cpu_count() or 2) // 2)))


if __name__ == "__main__":
    main()
