"""
cathedrals.py  --  puts the six cathedrals (forma_cathedrals.py) about the old city and the skyscraper strips.

    python3 cathedrals.py --world ../world [--jobs 4] [--dry-run]

Runs on a finished export, after resolve_overlaps.py and before diners.py, ground_floors.py and fronts.py, which fill
whatever buildings it leaves. A target every SPACING metres, in rows set off like bricks, wrapping round the
cylinder; the nearest block to each with room for one gets it, lying along the block with its front to the block's end,
where there is a road before it. The designs are dealt so that the same two are far apart.

The buildings on the site go. They are written to world/cathedrals.json, and put back before the sites are looked for again,
so a rerun starts from the same city. Writes world/cathedrals.bin and the manifest's "cathedrals" block; the chunks'
buildings change.

Round each, on whatever pavement is open beside it, go its close's trees and benches: rows along the nave, cherries at one
and birches at the next. They are left in cathedrals.json too, for place_trees.py and paths.py to put with theirs, so rerun
those after (--closes works out only these again).
"""

import argparse
import json
import math
import os
import sys
import time
from multiprocessing import Pool

import numpy as np
import shapely
from shapely import STRtree, affinity
from shapely.ops import unary_union

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cylinder  # noqa: E402
import diners  # noqa: E402
import forma_cathedrals as fc  # noqa: E402
import ground_floors as gf  # noqa: E402
import paris_city as pc  # noqa: E402
from resolve_overlaps import Chunk, placed  # noqa: E402

COLUMNS = pc.setting("cathedrals.columns", 10, 4, 14)       # targets round the cylinder: 2,510 m apart at 10
PITCH = pc.MAP_W / COLUMNS
ROW = 2174.0 / 2510.0 * PITCH   # and along it, so that all neighbours are as far
ENDS = 2600.0                   # no nearer to the map's ends (parkland, mostly)
REACH = 700.0 / 2510.0 * PITCH                   # how far from its target one may stand
LEAST = 1900.0 / 2510.0 * PITCH                  # and how near to another
MARGIN, PARVIS = 3.0, 11.0      # clear ground beside and behind it, and before its doors
TREE_OFF, TREE_ROW, TREE_PITCH = 6.0, 8.0, 8.5        # from the walls to the first row of trees, between rows, and along one
TREE_ROWS = 3
TREE_ROOM = 3.4                 # clear pavement round a trunk, to the kerb with its lamps and signs
TREE_WALL = 4.5                 # and to a building
DEEP = (45.0, 39.0)             # from a building's street front to the middle of its block: old city, strips

_near = {}


def _ground(x, y, r=110.0):
    """The pavement about a place, in metres from it."""
    cx, cy = diners._job["cx"], diners._job["cy"]
    out = []
    for i in range(math.floor((x - r) / cx), math.floor((x + r) / cx) + 1):
        for j in range(math.floor((y - r) / cy), math.floor((y + r) / cy) + 1):
            g = diners._surfaces(i % diners._job["cols"], j)[1]
            if not g.is_empty:
                out.append(affinity.translate(g, (i + 0.5) * cx - x, (j + 0.5) * cy - y).buffer(0.03, join_style=2))
    return unary_union(out) if out else shapely.Polygon()


def site(name, x, y, h):
    """The ground a cathedral takes, on the map (or about x, y)."""
    x0, y0, x1, y1 = fc.extent(name)
    return shapely.Polygon(placed(np.array([(x0 - MARGIN, y0 - PARVIS), (x1 + MARGIN, y0 - PARVIS), (x1 + MARGIN, y1 + MARGIN), (x0 - MARGIN, y1 + MARGIN)]), x, y, h))


def look(job):
    """For one target: [(how good, design, x, y, heading)], the best few of each design."""
    (tx, ty), spots, blocked = job
    best = {n: [] for n in fc.NAMES}
    tree = STRtree(blocked) if blocked else None
    done = set()
    for x, y, rot, deep in spots:
        c, s = math.cos(rot), math.sin(rot)
        mx, my = x - s * deep, y + c * deep                 # the block's middle line
        key = (round(mx / 12.0), round(my / 12.0), round(math.degrees(rot) % 180.0 / 5.0))
        if key in done:
            continue
        done.add(key)
        off = math.hypot(mx - tx, my - ty)
        ground = None
        for way in (1.0, -1.0):
            h = math.atan2(way * s, way * c) - math.pi / 2  # the nave runs along the street
            for name in fc.NAMES:
                L = fc.extent(name)[3]
                px, py = mx - way * c * L / 2, my - way * s * L / 2
                if len(best[name]) >= 3 and off / 400.0 > best[name][-1][0] + 1.0:
                    continue
                if ground is None:
                    ground = _ground(mx, my)
                    shapely.prepare(ground)
                p = site(name, px - mx, py - my, h)
                if not ground.contains(p):
                    continue
                q = affinity.translate(p, mx, my)
                if tree is not None and len(tree.query(q, "intersects")):
                    continue
                road = diners._road((px, py), (-way * c, -way * s))
                if road is None:
                    continue
                score = off / 400.0 + max(0.0, road[0] - PARVIS - 3.0) / 25.0 - (0.5 if road[1] >= diners.MAJOR else 0.0)
                best[name] = sorted(best[name] + [(score, name, px, py, h)])[:3]
    return [v for n in fc.NAMES for v in best[n]]


def _close(job):
    """([(x, y, species, scale)], [(x, y, heading)]) about one cathedral."""
    k, name, x, y, h, walls = job
    x0, y0, x1, y1 = fc.extent(name)
    ground = _ground(x - math.sin(h) * y1 / 2, y + math.cos(h) * y1 / 2, 140.0)
    ox, oy = x - math.sin(h) * y1 / 2, y + math.cos(h) * y1 / 2         # what _ground is about
    room = ground.buffer(-TREE_ROOM)
    if walls:
        room = room.difference(unary_union([affinity.translate(w, -ox, -oy).buffer(TREE_WALL) for w in walls]))
    shapely.prepare(room)
    rng = np.random.default_rng([pc.SEED, 77, k])
    rows = [(s * (x1 + TREE_OFF + TREE_ROW * r), s) for s in (-1, 1) for r in range(TREE_ROWS)]
    n = int((y1 - y0 + 24.0) / TREE_PITCH)
    trees, benches = [], []
    for lx, s in rows:
        for q in range(n):
            ly = y0 - 4.0 + TREE_PITCH * q
            p = placed(np.array([(lx, ly), (lx, ly + TREE_PITCH / 2)]), x, y, h)
            if room.contains(shapely.Point(p[0][0] - ox, p[0][1] - oy)):
                trees.append((float(p[0][0]), float(p[0][1]), ("cherry", "birch")[k % 2], float(rng.uniform(0.80, 1.05))))
            if q % 2 == 0 and abs(lx) < x1 + TREE_OFF + 1 and room.contains(shapely.Point(p[1][0] - ox, p[1][1] - oy)):
                benches.append((float(p[1][0]), float(p[1][1]), h + s * math.pi / 2))      # its -y toward the church
    return trees, benches


def closes(world, manifest, jobs):
    """Works out every close's trees and benches, into cathedrals.json."""
    W = manifest["map"]["width"]
    local = [np.array(t["footprint"], float) for t in manifest["building_types"]]
    at = []
    for e in manifest["chunks"]:
        if e["buildings"]:
            ch = Chunk(os.path.join(world, e["file"]))
            at += [(ch.cx + b[2], ch.cy + b[3], b[5], b[0]) for b in ch.buildings]
    polys = shapely.polygons(np.array([placed(local[int(t)], x, y, rot) for x, y, rot, t in at]))
    tree = STRtree(polys)
    work = []
    for k, (name, x, y, _, h) in enumerate(gf.find(world, manifest, "cathedrals")):
        walls = [affinity.translate(polys[q], -shift) for shift in (-W, 0.0, W) for q in tree.query(shapely.Point(x + shift, y).buffer(190.0))]
        work.append((k, name, float(x), float(y), float(h), walls))
    with Pool(jobs, diners._start, (world, manifest)) as pool:
        out = pool.map(_close, work, chunksize=2)
    path = os.path.join(world, "cathedrals.json")
    kept = json.load(open(path))
    kept["trees"] = [[round(x % W, 2), round(y, 2), s, round(c, 3)] for t, _ in out for x, y, s, c in t]
    kept["benches"] = [[round(x % W, 2), round(y, 2), round(h, 4)] for _, b in out for x, y, h in b]
    with open(path + ".tmp", "w") as fh:
        json.dump(kept, fh, indent=None)
    os.replace(path + ".tmp", path)
    print(f"closes: {len(kept['trees'])} trees and {len(kept['benches'])} benches; {sum(1 for t, _ in out if len(t) < 6)} cathedrals with under six trees")


def left(world, what):
    """What cathedrals.json has under `what`, for place_trees.py and paths.py."""
    path = os.path.join(world, "cathedrals.json")
    return json.load(open(path)).get(what, []) if os.path.exists(path) else []


def apply(world, jobs=None, dry_run=False):
    t0 = time.time()
    cpus = os.cpu_count() or 4
    jobs = max(1, min(jobs or max(1, cpus // 4), max(1, cpus // 2)))
    mpath, kept = os.path.join(world, "manifest.json"), os.path.join(world, "cathedrals.json")
    manifest = json.load(open(mpath))
    W, H = manifest["map"]["width"], manifest["map"]["height"]
    types = manifest["building_types"]
    towers = {k for k, t in enumerate(types) if t["name"] in {T.name for T in pc.TOWER_TYPES}}
    city = {k for k, t in enumerate(types) if t["name"] in {T.name for T in pc.BUILDING_TYPES + pc.DINER_TYPES}}
    local = [np.array(t["footprint"], float) for t in types]
    chunks = {(e["i"], e["j"]): Chunk(os.path.join(world, e["file"])) for e in manifest["chunks"] if e["buildings"]}
    files = {(e["i"], e["j"]): e for e in manifest["chunks"]}
    if os.path.exists(kept):
        for i, j, *b in json.load(open(kept))["removed"]:
            if (i, j) not in chunks:                        # it was left without any
                chunks[(i, j)] = Chunk(os.path.join(world, files[(i, j)]["file"]))
            # A chunk exported anew since has it already.
            if not any(q[0] == b[0] and math.hypot(q[2] - b[2], q[3] - b[3]) < 0.1 for q in chunks[(i, j)].buildings):
                chunks[(i, j)].buildings.append((int(b[0]), int(b[1]), *b[2:]))
    was = {k: Chunk(ch.path).buildings for k, ch in chunks.items()}

    at, who = [], []
    for key, ch in chunks.items():
        for k, (t, _, x, y, _, rot) in enumerate(ch.buildings):
            at.append((ch.cx + x, ch.cy + y, rot, t))
            who.append((key, k))
    a = np.array(at)
    # Lines, stations and the strips' features are in the way; so is what isn't city.
    blocked = []
    for which, r in (("maglev", 22.0), ("stations", 14.0), ("bridges", 30.0)):
        blocked += [shapely.Point(x, y).buffer(r, 4) for _, x, y, _, _ in gf.find(world, manifest, which)]
    blocked += [shapely.box(*f["rect"]) for f in manifest["features"]["sites"]]
    btree = STRtree(blocked)

    targets = []
    rows = int((H - 2 * ENDS) / ROW) + 1
    y0 = (H - (rows - 1) * ROW) / 2
    for r in range(rows):
        targets += [((k + (0.5 if r % 2 else 0.0)) * W / COLUMNS, y0 + r * ROW) for k in range(COLUMNS)]
    work = []
    for tx, ty in targets:
        dx = a[:, 0] - tx
        dx -= W * np.round(dx / W)
        near = np.flatnonzero(np.hypot(dx, a[:, 1] - ty) < REACH)
        near = [k for k in near[np.argsort(np.hypot(dx[near], a[near, 1] - ty))] if int(a[k, 3]) in towers or int(a[k, 3]) in city]
        spots = [(tx + dx[k], a[k, 1], a[k, 2], DEEP[1] if int(a[k, 3]) in towers else DEEP[0]) for k in near]
        box = shapely.box(tx - REACH - 200, ty - REACH - 200, tx + REACH + 200, ty + REACH + 200)
        hits = []
        for shift in (-W, 0.0, W):
            hits += [affinity.translate(blocked[q], shift) for q in btree.query(affinity.translate(box, -shift))]
        work.append(((tx, ty), spots, hits))
    with Pool(jobs, diners._start, (world, manifest)) as pool:
        found = pool.map(look, work, chunksize=1)

    chosen, count = [], dict.fromkeys(fc.NAMES, 0)

    def apart(p, q):
        dx = p[2] - q[2]
        return math.hypot(dx - W * round(dx / W), p[3] - q[3])

    for options in found:
        options = [o for o in options if all(apart(o, q) > LEAST for q in chosen)]
        if not options:
            continue
        # A design not seen for a long way, on a good site.
        def worth(o):
            same = min((apart(o, q) for q in chosen if q[1] == o[1]), default=9000.0)
            return min(same, 7000.0) / 1500.0 - 0.35 * count[o[1]] - o[0]
        o = max(options, key=worth)
        chosen.append(o)
        count[o[1]] += 1

    # What stood there.
    polys = shapely.polygons(np.array([placed(local[int(t)], x, y, rot) for x, y, rot, t in at]))
    tree, gone = STRtree(polys), {}
    for _, name, x, y, h in chosen:
        for shift in (-W, 0.0, W):
            for k in tree.query(site(name, x + shift, y, h), "intersects"):
                gone[int(k)] = who[int(k)]
    drop = set(gone.values())
    removed = []
    for (i, j), ch in chunks.items():
        ch.kept = [b for k, b in enumerate(ch.buildings) if ((i, j), k) not in drop]
        removed += [(i, j, *b) for k, b in enumerate(ch.buildings) if ((i, j), k) in drop]
    nearest = [min(apart(p, q) for q in chosen if q is not p) for p in chosen]
    strip = 0
    for _, _, x, y, _ in chosen:
        z = [z for z in manifest["strips"]] if isinstance(manifest.get("strips"), list) else []
        strip += any(abs((x - s["x"] + W / 2) % W - W / 2) < 1000.0 for s in z if "x" in s)
    print(f"cathedrals: {len(chosen)} for {len(targets)} places ({', '.join(f'{n} {k}' for k, n in count.items())}), {strip} in the strips; each "
          f"{min(nearest):.0f} to {max(nearest):.0f} m from the next (half within {np.median(nearest):.0f}); {len(removed)} buildings gone; {time.time() - t0:.0f} s")
    if dry_run:
        return None

    import export_chunks as ec
    with open(kept + ".tmp", "w") as fh:
        json.dump(dict(note="buildings that stood where the cathedrals are: chunk column and row, then the instance (cathedrals.py)", removed=removed), fh)
    os.replace(kept + ".tmp", kept)
    for key, ch in chunks.items():
        if ch.kept != was[key]:
            Chunk(ch.path).write(ch.kept)
        files[key]["buildings"] = len(ch.kept)
    ec.write_modules(os.path.join(world, "cathedrals.bin"), fc.NAMES, [(n, k, x % W, y, 0.0, h, 1.0, 0.0) for k, (_, n, x, y, h) in enumerate(chosen)])
    manifest["cathedrals"] = dict(file="cathedrals.bin", modules=len(chosen), width=0.0, types=ec.module_types(
        fc.NAMES, {n: (fc.plan(n).hard, fc.plan(n).tris) for n in fc.NAMES}, {n: fc.plan(n).shade for n in fc.NAMES}))
    with open(mpath + ".tmp", "w") as fh:
        json.dump(manifest, fh, indent=1)
    os.replace(mpath + ".tmp", mpath)
    closes(world, manifest, jobs)
    return manifest["cathedrals"]


def main():
    ap = argparse.ArgumentParser(description="tools/cathedrals.py")
    ap.add_argument("--world", default=cylinder.world_dir())
    ap.add_argument("--jobs", type=int, default=None, help="worker processes (default: a quarter of the logical CPUs; more than half is clamped)")
    ap.add_argument("--dry-run", action="store_true", help="report, write nothing")
    ap.add_argument("--closes", action="store_true", help="only the trees and benches round those there are")
    a = ap.parse_args()
    if a.closes:
        closes(a.world, json.load(open(os.path.join(a.world, "manifest.json"))), max(1, min(a.jobs or 4, (os.cpu_count() or 4) // 2)))
        return
    apply(a.world, a.jobs, a.dry_run)


if __name__ == "__main__":
    main()
