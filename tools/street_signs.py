"""
street_signs.py  --  names a world's streets and stands a sign on their corners.

    python3 street_signs.py --world ../world [--jobs N]

Runs on a finished export (export_chunks.py runs it after the lamps). Which way has which name is
street_names.py's to say, from the list in street_names.toml. The skyscraper strips' go into the manifest's
`strips`, for whatever wants to say where it is: `name`, `avenues` [{x, name}] and `streets` {y, pitch, count}, y
the first's, the northmost.

The signs (sign_shapes.py) are modules in world/street_signs.bin with the manifest's `street_signs` block, whose
`names` a blade's owner number counts in:

    the strips      wherever the pavement has a corner between an avenue and a street, BACK from both kerbs: on
                    two opposite corners of a crossing, on all four where a mall makes it wide
    the old city    where a road or a boulevard ends on another way, on one side of its mouth; and at every
                    roundabout, between each two boulevards that leave it side by side

What is there is read from the terrain, so the river, the stations' plots and the features need no rules of their
own. A sign keeps out of the diners' terraces and clear of the lamps.
"""

import argparse
import collections
import json
import math
import os
import sys
import time
from functools import lru_cache
from multiprocessing import Pool

import numpy as np
import shapely

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cylinder  # noqa: E402
import grid_city as gc  # noqa: E402
import paris_city as pc  # noqa: E402
import sign_shapes as sg  # noqa: E402
import street_life as sl  # noqa: E402
import street_names as sn  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
BACK = 0.55             # m behind both kerbs
ACROSS = 1.0            # m from the sign, past a kerb, where the road must be
ROOM = 2.8              # m behind a post that one must be able to stand on to read it (k_back in signs.cpp)
APART = 2.0             # m between two posts
LAMP_CLEAR = 0.8        # m from a lamp's post
MOUTH = 60.0            # m from where two ways' middles meet that their corner may be: they meet very aslant beyond
RECORD = np.dtype([("t", "<u2"), ("num", "<u2"), ("i", "<i2"), ("j", "<i2"), ("p", "<f4", 6)])        # of a module file
MALL = gc.MALL_LAWN + gc.MALL_ROAD      # from a mall's middle to its outer kerbs


class Ground:
    """What the terrain is at a point: road, pavement or grass, the last two at the ground's own height."""

    def __init__(self, world, manifest):
        m = manifest["map"]
        self.world, self.materials = world, manifest["materials"]
        self.cx, self.cy, self.w = m["chunk_x"], m["chunk_y"], m["width"]
        self.files = {(c["i"], c["j"]): c["file"] for c in manifest["chunks"]}

    @lru_cache(maxsize=12)
    def chunk(self, i, j):
        _, _, ox, oy, v, idx = sl.read_chunk(os.path.join(self.world, self.files[i, j]))
        road = sl.surface(v, idx, sl.rgb_bytes(self.materials["2"]))
        walk = sl.surface(v, idx, sl.rgb_bytes(self.materials["0"]), zmax=0.02, zmin=-0.02)
        grass = sl.surface(v, idx, sl.rgb_bytes(self.materials["1"]), zmax=0.02, zmin=-0.02)
        for g in (road, walk, grass):
            shapely.prepare(g)
        return ox, oy, dict(road=road, walk=walk, grass=grass)

    def at(self, x, y):
        x %= self.w
        ox, oy, what = self.chunk(int(x // self.cx), int(y // self.cy))
        return next((k for k, g in what.items() if shapely.contains_xy(g, x - ox, y - oy)), "")


def posts(world, manifest):
    """Where the signs' posts are, map metres: an (n, 2) array."""
    block = manifest.get("street_signs")
    if not block:
        return np.zeros((0, 2))
    data, m = open(os.path.join(world, block["file"]), "rb").read(), manifest["map"]
    rec = np.frombuffer(data, RECORD, block["modules"], 12)
    rec = rec[np.isin(rec["t"], [sg.SIGNS.index("corner"), sg.SIGNS.index("post")])]
    return np.c_[(rec["i"] + 0.5) * m["chunk_x"] + rec["p"][:, 0], (rec["j"] + 0.5) * m["chunk_y"] + rec["p"][:, 1]]


def strip_signs(args):
    """One stretch of a strip's streets: [(x, y)]."""
    world, manifest, xc, first, last, js = args
    ground, out = Ground(world, manifest), []
    for j in js:
        y = gc.street_y(j)
        hs = gc.AVENUE_ROAD / 2 if j in (first, last) else MALL if gc.is_mall(j) else gc.STREET_ROAD / 2
        for u in sn.AVENUES:
            ha = MALL if u == 0.0 else gc.AVENUE_ROAD / 2
            corners = []
            for sx, sy in ((1, 1), (-1, -1), (-1, 1), (1, -1)):
                x1, y1 = xc + u + sx * (ha + BACK), y + sy * (hs + BACK)
                if ground.at(x1, y1) == "walk" and ground.at(x1 - sx * ACROSS, y1) == "road" \
                        and ground.at(x1, y1 - sy * ACROSS) == "road":
                    corners.append((sx, sy, x1, y1))
            # Two opposite corners do; where a crossing has only one side, both of those.
            if len(corners) == 4 and u != 0.0 and not gc.is_mall(j):
                corners = corners[:2]
            elif len(corners) == 3 and corners[0][:2] == (1, 1) and corners[1][:2] == (-1, -1):
                corners = corners[:2]
            out += [(x1, y1) for _, _, x1, y1 in corners]
    return out


Site = collections.namedtuple("Site", "spots blades green")    # spots: [(x, y, points of road, away)], best first;
#                                                             blades: the upper's and the lower's (way, heading)


def old_city(names):
    """Where the old city's signs may stand."""
    sites = []
    for m in names.meets:
        way, other = names.ways[m.way], names.ways[m.other]
        n = pc.left(m.along)                    # from the other way toward this one
        n = n if pc.dot(n, m.away) > 0 else pc.mul(n, -1.0)
        side = pc.left(m.away)
        spots = []
        for e in (1.0, -1.0):
            # BACK from both kerbs: (q . n, q . side) = (a, b).
            a, b = other.half + BACK, e * (way.half + BACK)
            det = pc.cross(n, side)
            q = ((a * side[1] - b * n[1]) / det, (b * n[0] - a * side[0]) / det)
            if math.hypot(*q) < MOUTH:
                at = pc.add(m.at, q)
                spots.append((*at, [pc.sub(at, pc.mul(n, ACROSS)), pc.sub(at, pc.mul(side, e * ACROSS))],
                              math.atan2(n[1] + e * side[1], n[0] + e * side[0])))
        if len(sites) % 2:
            spots.reverse()
        sites.append(Site(spots, ((m.other, math.atan2(m.along[1], m.along[0])), (m.way, math.atan2(m.away[1], m.away[0]))),
                          way.kind == sn.BOULEVARD))
    for (hx, hy), radius, ends in names.roundabouts:
        ends = sorted(ends, key=lambda e: e[1])
        off = pc.MAJOR_WIDTH / 2 + BACK
        out = math.sqrt((radius + BACK) ** 2 - off * off)
        for (w, a), (w2, a2) in zip(ends, ends[1:] + ends[:1]):
            if w == w2:
                continue
            spots = []
            # Beside the one's mouth, or the next one's.
            for t, e in ((a, 1.0), (a2, -1.0)):
                d, s = (math.cos(t), math.sin(t)), (-math.sin(t) * e, math.cos(t) * e)
                at = (hx + d[0] * out + s[0] * off, hy + d[1] * out + s[1] * off)
                inward = pc.unit((hx - at[0], hy - at[1]))
                spots.append((*at, [pc.add(at, pc.mul(inward, ACROSS)), pc.sub(at, pc.mul(s, ACROSS))],
                              math.atan2(s[1] - inward[1], s[0] - inward[0])))
            sites.append(Site(spots, ((w, a), (w2, a2)), True))
    return sites


def stand(args):
    """Of some sites, by number: which of its spots each can have, or none."""
    world, manifest, sites = args
    ground, out = Ground(world, manifest), []
    for k, site in sites:
        for n, (x, y, roads, away) in enumerate(site.spots):
            if not 1.0 < y < manifest["map"]["height"] - 1.0:
                continue
            floor = ("walk", "grass") if site.green else ("walk",)
            behind = [(x + d * math.cos(away), y + d * math.sin(away)) for d in (0.3, ROOM / 2, ROOM)]
            if all(ground.at(*q) in floor for q in [(x, y), *behind]) and all(ground.at(*q) == "road" for q in roads):
                out.append((k, n))
    return out


def blocked(world, manifest, at):
    """Whether each of the points `at` is on a diner's terrace, or against a lamp."""
    import diner_shapes as ds
    import diners
    m, W = manifest["map"], manifest["map"]["width"]
    out = np.zeros(len(at), bool)
    points = shapely.points(np.c_[at[:, 0] % W, at[:, 1]])
    places = diners.find(world)
    if places:
        tree = shapely.STRtree(shapely.points([(p[0] % W, p[1]) for p in places]))
        who, which = tree.query(points, "dwithin", 50.0)
        x, y, rot = (np.array([p[k] for p in places])[which] for k in range(3))
        dx, dy = at[who, 0] % W - x % W, at[who, 1] - y
        u, v = dx * np.cos(rot) + dy * np.sin(rot), dy * np.cos(rot) - dx * np.sin(rot)
        for x0, y0, x1, y1 in ds.FOOTPRINT:
            out[who[(u > x0 - 0.3) & (u < x1 + 0.3) & (v > y0 - 0.3) & (v < y1 + 0.3)]] = True
    if "lamps" in manifest:
        data = open(os.path.join(world, manifest["lamps"]["file"]), "rb").read()
        rec = np.frombuffer(data, RECORD, manifest["lamps"]["modules"], 12)
        lamps = np.c_[(rec["i"] + 0.5) * m["chunk_x"] + rec["p"][:, 0], (rec["j"] + 0.5) * m["chunk_y"] + rec["p"][:, 1]]
        out[np.unique(shapely.STRtree(shapely.points(lamps)).query(points, "dwithin", LAMP_CLEAR)[0])] = True
    return out


def apply(world, jobs=None, network=None):
    import export_chunks as ec
    t0 = time.time()
    mpath = os.path.join(world, "manifest.json")
    manifest = json.load(open(mpath))
    m, strips = manifest["map"], manifest["strips"]
    cpus = os.cpu_count() or 4
    jobs = max(1, min(jobs or max(1, cpus // 4), max(1, cpus // 2)))
    names = sn.of_world(network, jobs)

    tasks = []
    slim = {k: manifest[k] for k in ("map", "materials", "chunks")}
    north = max(round((s["rect"][3] - gc.AVENUE_ROAD / 2 - gc.STATION_Y0) / gc.STREET_PITCH) for s in strips)     # 1st Street
    for s, who in zip(strips, names.list["strips"]):
        half = gc.AVENUE_ROAD / 2
        first, last = (round((y - gc.STATION_Y0) / gc.STREET_PITCH) for y in (s["rect"][1] + half, s["rect"][3] - half))
        s["name"], s["theme"] = who["name"], who["theme"]
        s["avenues"] = [dict(x=round((s["x"] + u) % pc.MAP_W, 3), name=n) for u, n in zip(sn.AVENUES, who["avenues"])]
        s["streets"] = dict(y=gc.street_y(north), pitch=-gc.STREET_PITCH, first=north - last + 1, count=north - first + 1)
        js = list(range(first, last + 1))
        tasks += [(world, slim, s["x"], first, last, js[k:k + 20]) for k in range(0, len(js), 20)]

    sites = old_city(names)
    by_chunk = collections.defaultdict(list)
    for k, site in enumerate(sites):
        if site.spots:
            x, y = site.spots[0][:2]
            by_chunk[int(x % m["width"] // m["chunk_x"]), int(y // m["chunk_y"])].append((k, site))
    # Neighbouring chunks together, a handful to a task: a spot by a chunk's edge asks after the next one.
    order = [by_chunk[c] for c in sorted(by_chunk)]
    lots = [(world, slim, [s for c in order[k:k + 6] for s in c]) for k in range(0, len(order), 6)]
    with Pool(jobs) as pool:
        grid = [p for part in pool.imap(strip_signs, tasks) for p in part]
        fits = [q for part in pool.imap(stand, lots) for q in part]
    at = np.array([sites[k].spots[n][:2] for k, n in fits])
    bad = blocked(world, manifest, at) | sl.under_bridge(world, manifest, at)
    grid = [p for p, no in zip(grid, sl.under_bridge(world, manifest, grid)) if not no]
    # One to a place, clear of the others; a crossing listed from both its ways has one sign.
    chosen, stood, named = {}, collections.defaultdict(list), collections.defaultdict(list)
    far = lambda p, q: math.hypot(pc.wrapdx(p[0] - q[0]), p[1] - q[1])       # noqa: E731
    cell = lambda p, i=0, j=0: (round(p[0] % pc.MAP_W / 10) + i, round(p[1] / 10) + j)      # noqa: E731
    for p in grid:
        stood[cell(p)].append(p)
    for (k, n), no in zip(fits, bad):
        p = sites[k].spots[n][:2]
        pair = frozenset(w for w, _ in sites[k].blades)
        if no or k in chosen or any(far(p, q) < 30.0 for q in named[pair]) \
                or any(far(p, q) < APART for i in (-1, 0, 1) for j in (-1, 0, 1) for q in stood.get(cell(p, i, j), ())):
            continue
        chosen[k] = n
        stood[cell(p)].append(p)
        named[pair].append(p)

    # What the blades say, each name once.
    labels, rows = {}, [("corner", 0, x, y, 0.0, 0.0, 1.0, 0.0) for x, y in grid]
    for k, n in sorted(chosen.items()):
        x, y, _, away = sites[k].spots[n]
        rows.append(("post", 0, x, y, 0.0, away, 1.0, 0.0))
        for (w, heading), z in zip(sites[k].blades, (sg.HIGH, sg.LOW)):
            way = names.ways[w]
            rows.append((way.kind, labels.setdefault(way.name, len(labels)), x, y, z, heading, 1.0, 0.0))
    ec.write_modules(os.path.join(world, "street_signs.bin"), sg.SIGNS, rows)
    manifest["street_signs"] = dict(file="street_signs.bin", modules=len(rows), width=0.0, names=list(labels),
                                    types=ec.module_types(sg.SIGNS, sg.collision(), screens=sg.screens()))
    with open(mpath + ".tmp", "w") as fh:
        json.dump(manifest, fh, indent=1)
    os.replace(mpath + ".tmp", mpath)
    kinds = collections.Counter(w.kind for w in names.ways)
    print(f"street signs: {len(grid)} on the corners of {', '.join(s['name'] for s in strips)}, {len(chosen)} in the old city "
          f"({len(sites) - len(chosen)} places have no room for one); {kinds[sn.BOULEVARD]} boulevards, {kinds[sn.ROAD]} roads "
          f"({names.strayed} named from another district's theme), {time.time() - t0:.0f} s")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description="tools/street_signs.py")
    ap.add_argument("--world", default=cylinder.world_dir())
    ap.add_argument("--jobs", type=int, default=None)
    a = ap.parse_args()
    apply(a.world, a.jobs)
