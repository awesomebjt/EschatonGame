"""
diners.py  --  opens a diner in the corner of the Court65s that stand on major corners.

    python3 diners.py --world ../world [--jobs N] [--dry-run]

Runs on a finished export, before street_life.py, which seats people in them (export_chunks.py runs it after
the seams are repaired). A Court65 whose left front corner (seen from the street) meets a side street, with
one of the two roads a boulevard or an avenue, and with room on the pavements for the tables, becomes a
Court65Diner: the same building with shopfronts there (diner_shapes.py). Writes:

the chunks          the type of those buildings, and nothing else in them
world/diners.bin    the diners' modules, three to each (export_chunks.write_modules's format)
manifest.json       the "diners" block, and the type in "building_types" if an older export lacks it

Running it again starts from Court65s, so it changes nothing unless the world or the rules have changed.
"""

import argparse
import json
import math
import os
import sys
import time
from functools import lru_cache
from multiprocessing import Pool

import numpy as np
import shapely
from shapely import STRtree

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import diner_shapes as ds  # noqa: E402
import paris_city as pc  # noqa: E402
import street_life as sl  # noqa: E402
from resolve_overlaps import Chunk, placed  # noqa: E402

MAJOR = 20.0            # m: a road at least this wide is a boulevard or an avenue (30 m; minor streets are 8)
FRONT_REACH = 4.5       # m from the street front to the road: the pavement is 3 m
SIDE_REACH = 9.0        # m from the side wall to the road beside it
STEP = 0.5

_job = {}


def _start(world, manifest):
    m = manifest["map"]
    _job.update(world=world, materials=manifest["materials"], cx=m["chunk_x"], cy=m["chunk_y"], cols=m["columns"],
                files={(c["i"], c["j"]): c["file"] for c in manifest["chunks"]})


@lru_cache(maxsize=12)
def _surfaces(i, j):
    """(road, pavement) of a chunk, chunk-local."""
    if (i, j) not in _job["files"]:
        return shapely.Polygon(), shapely.Polygon()
    _, _, _, _, v, idx = sl.read_chunk(os.path.join(_job["world"], _job["files"][(i, j)]))
    out = (sl.surface(v, idx, sl.rgb_bytes(_job["materials"]["2"])),
           sl.surface(v, idx, sl.rgb_bytes(_job["materials"]["0"]), zmax=0.02, zmin=-0.02))
    for s in out:
        shapely.prepare(s)
    return out


def _on(which, pts):
    """Whether each map point is on the road (0) or the pavement (1), whatever chunk it is in."""
    ci, cj = np.floor(pts[:, 0] / _job["cx"]).astype(int), np.floor(pts[:, 1] / _job["cy"]).astype(int)
    on = np.zeros(len(pts), bool)
    for i, j in set(zip(ci.tolist(), cj.tolist())):
        sel = (ci == i) & (cj == j)
        p = pts[sel] - ((i + 0.5) * _job["cx"], (j + 0.5) * _job["cy"])
        on[sel] = shapely.contains_xy(_surfaces(i % _job["cols"], j)[which], p[:, 0], p[:, 1])
    return on


def _road(at, way):
    """(how far the road is from a point along a direction, how wide it is there), or None."""
    s = np.arange(STEP / 2, 45.0, STEP)
    on = np.flatnonzero(_on(0, np.array(at) + s[:, None] * np.array(way)))
    if not len(on):
        return None
    end = on[0]
    while end + 1 in on:
        end += 1
    return s[on[0]], (end - on[0] + 1) * STEP


def _spots():
    """Points of the pavement the terrace takes, building-local, half a metre apart."""
    out = []
    for x0, y0, x1, y1 in ds.FOOTPRINT:
        xs, ys = np.arange(x0, x1 - 0.1, STEP), np.arange(y0, y1 - 0.1, STEP)
        out += [(x, y) for x in xs for y in ys]
    return np.array(out)


def judge(plots):
    """Of one chunk's Court65s (key, x, y, rot in map metres), those that get a diner."""
    out, why = [], dict(no_corner=0, minor=0, no_room=0)
    spots = _spots()
    for key, x, y, rot in plots:
        c, s = math.cos(rot), math.sin(rot)
        front = _road(placed(np.array([(-20.0, 0.0)]), x, y, rot)[0], (s, -c))
        side = _road(placed(np.array([(ds.WALL_X, ds.SIDE_BAY)]), x, y, rot)[0], (-c, -s))
        if not front or not side or front[0] > FRONT_REACH or side[0] > SIDE_REACH:
            why["no_corner"] += 1
        elif max(front[1], side[1]) < MAJOR:
            why["minor"] += 1
        elif not _on(1, placed(spots, x, y, rot)).all():
            why["no_room"] += 1
        else:
            out.append(key)
    return out, why


def find(world):
    """[(x, y, rot)] of the diners' buildings in a finished world, from diners.bin; none if it has none."""
    path = os.path.join(world, "diners.bin")
    if not os.path.exists(path):
        return []
    rec = np.frombuffer(open(path, "rb").read(), np.dtype(
        [("t", "<u2"), ("num", "<u2"), ("i", "<i2"), ("j", "<i2"), ("x", "<f4"), ("y", "<f4"), ("z", "<f4"), ("h", "<f4"),
         ("s", "<f4"), ("sl", "<f4")]), offset=12)
    out = []
    for r in rec[rec["t"] == ds.MODULES.index("diner_room")]:
        h = float(r["h"])
        ox, oy = ds.turn(ds.AT, math.degrees(h), (0.0, 0.0))
        out.append(((r["i"] + 0.5) * pc.CHUNK_X + float(r["x"]) - ox, (r["j"] + 0.5) * pc.CHUNK_Y + float(r["y"]) - oy, h))
    return out


def apply(world, jobs=None, dry_run=False):
    t0 = time.time()
    jobs = max(1, min(jobs or max(1, (os.cpu_count() or 4) // 4), max(1, (os.cpu_count() or 4) // 2)))
    mpath = os.path.join(world, "manifest.json")
    manifest = json.load(open(mpath))
    m, types = manifest["map"], manifest["building_types"]
    names = [t["name"] for t in types]
    host = names.index(ds.HOST)
    if ds.NAME not in names:                    # an export from before there were diners
        assert len(types) == [T.name for T in pc.ALL_TYPES].index(ds.NAME), "the manifest's catalogue isn't this one"
        types.append(dict(types[host], name=ds.NAME))
        names.append(ds.NAME)
    types[names.index(ds.NAME)]["made_from"] = ds.HOST
    diner = names.index(ds.NAME)

    chunks, plots, coords = {}, {}, []
    local = [np.array(t["footprint"], float) for t in types]
    for e in manifest["chunks"]:
        if not e["buildings"]:
            continue
        ch = chunks[(e["i"], e["j"])] = Chunk(os.path.join(world, e["file"]))
        for k, (t, _, x, y, _, rot) in enumerate(ch.buildings):
            p = placed(local[t], ch.cx + x, ch.cy + y, rot)
            coords.append(p)
            if t in (host, diner):
                plots.setdefault((ch.i, ch.j), []).append(((ch.i, ch.j, k), ch.cx + x, ch.cy + y, rot))
    total = sum(len(v) for v in plots.values())

    picked, why = [], {}
    with Pool(jobs, _start, (world, manifest)) as pool:
        for keys, w in pool.imap_unordered(judge, [plots[k] for k in sorted(plots)], chunksize=8):
            picked += keys
            for k, n in w.items():
                why[k] = why.get(k, 0) + n
    # No neighbour may stand where the tables go.
    polys = shapely.polygons(np.array(coords))
    tree = STRtree(polys)
    where = {key: (x, y, rot) for v in plots.values() for key, x, y, rot in v}
    x0, y0, x1, y1 = ds.FOOTPRINT[0]
    side = np.array([(x0, y0), (-32.6, y0), (-32.6, y1), (x0, y1)])
    clear = [key for key in sorted(picked) if not len(tree.query(shapely.Polygon(placed(side, *where[key])), "intersects"))]
    why["neighbour"] = len(picked) - len(clear)
    chosen = set(clear)

    changed, rows = 0, []
    for (i, j), ch in chunks.items():
        out = []
        for k, b in enumerate(ch.buildings):
            t = diner if (i, j, k) in chosen else host if b[0] == diner else b[0]
            out.append((t, *b[1:]))
        if out != ch.buildings:
            changed += 1
            if not dry_run:
                ch.write(out)
    for n, key in enumerate(clear):
        x, y, rot = where[key]
        z = chunks[key[:2]].buildings[key[2]][4]
        px, py = ds.turn(ds.AT, math.degrees(rot), (x, y))
        rows += [(name, n % 65536, px, py, z, rot, 1.0, 0.0) for name in ds.MODULES]
    print(f"diners: {len(clear)} in {total} {ds.HOST}s ({why.get('no_corner', 0)} not on a corner, {why.get('minor', 0)} on minor "
          f"streets, {why.get('no_room', 0) + why['neighbour']} without room for the tables); {changed} chunks "
          f"{'would change' if dry_run else 'rewritten'}, {time.time() - t0:.0f} s")
    if dry_run:
        return None

    import export_chunks as ec
    ec.write_modules(os.path.join(world, "diners.bin"), ds.MODULES, rows)
    kinds = ec.module_types(ds.MODULES, ds.collision(), ds.shade())
    for t in kinds:
        g = ds.GLOW.get(t["name"])
        if g:
            t["glow"] = [round(g["at"][0] - ds.AT[0], 3), round(g["at"][1] - ds.AT[1], 3), g["at"][2]]
            t["reach"], t["power"] = g["reach"], g["power"]
    manifest["diners"] = dict(file="diners.bin", modules=len(rows), width=0.0, diners=len(clear), types=kinds)
    with open(mpath + ".tmp", "w") as fh:
        json.dump(manifest, fh, indent=1)
    os.replace(mpath + ".tmp", mpath)
    return manifest["diners"]


def main():
    ap = argparse.ArgumentParser(description="tools/diners.py")
    ap.add_argument("--world", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "world"))
    ap.add_argument("--jobs", type=int, default=None, help="worker processes (default: a quarter of the logical CPUs; "
                                                           "more than half is clamped)")
    ap.add_argument("--dry-run", action="store_true", help="report, write nothing")
    a = ap.parse_args()
    apply(a.world, a.jobs, a.dry_run)


if __name__ == "__main__":
    main()
