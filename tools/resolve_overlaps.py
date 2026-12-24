"""
resolve_overlaps.py  --  remove the overlapping buildings a tiled export leaves at tile seams.

    python3 resolve_overlaps.py --world ../world [--dry-run]

export_chunks.py --all generates the map tile by tile. Each tile places its buildings
greedily, testing each against the ones it has already placed, and keeps those whose
centre falls inside it. Neighbouring tiles see different streets near their shared
border, so they can choose differently there, and each keeps its own side: on the
default seed ~560 pairs of buildings stood inside each other (median 400 m^2), all
within 50 m of a tile border.

This pass works on the written chunks, so it fixes any export in place. export_all
runs it after every export; run it by hand after a --region export.

1. Every building's footprint, from the manifest's catalogue. Two conflict when the
   generator's own test says so (paris_city.convex_overlap, 5 cm tolerance), which
   two buildings from one tile never do: only seam pairs conflict, whatever the
   tile size.
2. Largest first, a building is kept unless it conflicts with one already kept.
   (Skyscrapers and factories can't: every tile lays their blocks out alike.)
3. Each dropped building's plot is refilled with whatever old-city types fit inside its
   footprint, largest first: the same street line and facing, packed from one end,
   flush against (within 5 mm of) every kept building. Inside the old footprint only
   buildings can be in the way, because the plot was already clear of the roads, the
   river and the parks. About three quarters of the dropped plot area is built on
   again; the rest is slivers no type fits.

Rewrites only the chunks that change, and their building counts in manifest.json.
Running it again changes nothing.
"""

import argparse
import json
import math
import os
import struct
import sys
import time
from collections import defaultdict

import numpy as np
import shapely
from shapely import STRtree

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from paris_city import convex_overlap  # noqa: E402

HEADER = struct.Struct("<4sI2i2f4I")    # ChunkHeader, 40 bytes
VERTEX_SIZE, INDEX_SIZE, MONUMENT_SIZE = 28, 4, 16
INST = struct.Struct("<2H4f")           # type, lod_hint, x, y, z, rot: 20 bytes
SLIDE = 0.25                            # m between the refill positions tried
WRAP_COPY = 150.0                       # m; footprints this near x = 0 are also tested at x + W


class Chunk:
    """One chunk file: everything but the building table is kept as bytes."""

    def __init__(self, path):
        self.path = path
        with open(path, "rb") as f:
            self.data = f.read()
        (magic, self.version, self.i, self.j, self.cx, self.cy,
         self.nv, self.ni, nb, self.nm) = HEADER.unpack_from(self.data, 0)
        if magic != b"CHNK":
            raise ValueError(f"{path}: not a chunk file")
        self.boff = HEADER.size + self.nv * VERTEX_SIZE + self.ni * INDEX_SIZE
        if self.boff + nb * INST.size + self.nm * MONUMENT_SIZE != len(self.data):
            raise ValueError(f"{path}: size doesn't match its header")
        self.buildings = [INST.unpack_from(self.data, self.boff + INST.size * k) for k in range(nb)]

    def write(self, buildings):
        head = HEADER.pack(b"CHNK", self.version, self.i, self.j, self.cx, self.cy,
                           self.nv, self.ni, len(buildings), self.nm)
        mesh = self.data[HEADER.size:self.boff]
        monuments = self.data[self.boff + INST.size * len(self.buildings):]
        with open(self.path, "wb") as f:
            f.write(head + mesh + b"".join(INST.pack(*b) for b in buildings) + monuments)


def placed(local, x, y, rot):
    """A footprint in map space: translate(x, y) * rotateZ(rot), as the engine places it."""
    c, s = math.cos(rot), math.sin(rot)
    return np.column_stack((x + local[:, 0] * c - local[:, 1] * s,
                            y + local[:, 0] * s + local[:, 1] * c))


def inside_convex(poly, pts, tol=1e-6):
    """Whether every point lies in the counter-clockwise convex polygon."""
    for k in range(len(poly)):
        ax, ay = poly[k]
        bx, by = poly[(k + 1) % len(poly)]
        if np.any((bx - ax) * (pts[:, 1] - ay) - (by - ay) * (pts[:, 0] - ax) < -tol):
            return False
    return True


def resolve(world, dry_run=False):
    """Resolves the seam overlaps in an exported world. Returns a dict of counts."""
    t0 = time.time()
    mpath = os.path.join(world, "manifest.json")
    with open(mpath) as fh:
        manifest = json.load(fh)
    m = manifest["map"]
    W, CX, CY, cols = m["width"], m["chunk_x"], m["chunk_y"], m["columns"]
    types = manifest["building_types"]
    local = [np.array(t["footprint"], float) for t in types]
    area = [abs(shapely.area(shapely.Polygon(f))) for f in local]
    entries = {(c["i"], c["j"]): c for c in manifest["chunks"]}

    chunks, recs = {}, []                  # recs: (chunk key, index, type, x, y, rot)
    for key, e in entries.items():
        if e["buildings"]:
            ch = chunks[key] = Chunk(os.path.join(world, e["file"]))
            for k, (t, _, x, y, _, rot) in enumerate(ch.buildings):
                recs.append((key, k, t, ch.cx + x, ch.cy + y, rot))

    coords, owner = [], []
    for n, (_, _, t, x, y, rot) in enumerate(recs):
        p = placed(local[t], x, y, rot)
        coords.append(p)
        owner.append(n)
        if p[:, 0].min() < WRAP_COPY:
            coords.append(p + (W, 0.0))
            owner.append(n)
    owner = np.array(owner)
    polys = shapely.polygons(np.array(coords))
    tree = STRtree(polys)

    # Conflicts: the generator's own test, on pairs that share some area at all.
    a, b = tree.query(polys, predicate="intersects")
    sel = owner[a] < owner[b]
    a, b = a[sel], b[sel]
    sel = shapely.area(shapely.intersection(polys[a], polys[b])) > 1e-4
    adj = defaultdict(set)
    for ia, ib in zip(a[sel], b[sel]):
        if convex_overlap(coords[ia], coords[ib]):
            na, nb = int(owner[ia]), int(owner[ib])
            adj[na].add(nb)
            adj[nb].add(na)
    pairs = sum(len(v) for v in adj.values()) // 2

    keep, dropped = set(), []
    planned = [bool(t.get("tower") or t.get("factory")) for t in types]
    for n in sorted(adj, key=lambda n: (not planned[recs[n][2]], -area[recs[n][2]], recs[n][0], recs[n][1])):
        if adj[n] & keep:
            dropped.append(n)
        else:
            keep.add(n)
    dropped_set = set(dropped)

    # Refill each dropped plot, largest footprint first, packed from its +x end. (Not with a type made from
    # another: diners.py decides where those go.)
    by_size = sorted((k for k in range(len(types)) if not planned[k] and not types[k].get("made_from")), key=lambda k: (-area[k], k))
    obstacle = np.array([owner[k] not in dropped_set for k in range(len(owner))])
    refills = []                          # (type, x, y, rot, coords)
    for n in sorted(dropped, key=lambda n: (recs[n][0], recs[n][1])):
        key, _, t, x, y, rot = recs[n]
        plot = local[t]
        u = np.array([math.cos(rot), math.sin(rot)])
        here = placed(plot, x, y, rot)
        near = []
        for sh in (-W, 0.0, W):
            for k in tree.query(shapely.Polygon(here + (sh, 0.0)).buffer(1.0)):
                if obstacle[k]:
                    near.append(coords[k] - (sh, 0.0))
        for sh in (-W, 0.0, W):
            near += [r[4] - (sh, 0.0) for r in refills if np.abs(r[4] - (sh, 0.0) - here).max() < 250.0]

        def fits(rect, s):
            if not inside_convex(plot, rect + (s, 0.0)):
                return False
            world_rect = placed(rect + (s, 0.0), x, y, rot)
            return not any(convex_overlap(world_rect, o, eps=0.005) for o in near)

        half = types[t]["front"] / 2.0
        while True:
            for c in by_size:
                if types[c]["front"] > types[t]["front"] or types[c]["depth"] > types[t]["depth"]:
                    continue
                rect, h = local[c], types[c]["front"] / 2.0
                s = half - h
                while s >= -half + h - 1e-9 and not fits(rect, s):
                    s -= SLIDE
                if s < -half + h - 1e-9:
                    continue
                lo, hi = s, min(s + SLIDE, half - h)    # hi is blocked: close in on it
                while hi - lo > 0.005:
                    mid = (lo + hi) / 2.0
                    lo, hi = (mid, hi) if fits(rect, mid) else (lo, mid)
                ox, oy = x + u[0] * lo, y + u[1] * lo
                r = placed(rect, ox, oy, rot)
                refills.append((c, ox, oy, rot, r))
                near.append(r)
                break
            else:
                break

    # Rewrite the chunks that changed.
    out = defaultdict(list)
    for c, ox, oy, rot, r in refills:
        cx, cy = r[:, 0].mean(), r[:, 1].mean()     # the generator's centre: mean of corners
        i = math.floor(cx / CX)
        ox -= W * math.floor(i / cols)
        i %= cols
        out[(i, math.floor(cy / CY))].append((c, ox, oy, rot))
    touched = sorted({recs[n][0] for n in dropped} | set(out))
    for key in touched:
        if key not in chunks:
            chunks[key] = Chunk(os.path.join(world, entries[key]["file"]))
        ch = chunks[key]
        gone = {recs[n][1] for n in dropped if recs[n][0] == key}
        rows = [b for k, b in enumerate(ch.buildings) if k not in gone]
        rows += [(c, 0, ox - ch.cx, oy - ch.cy, 0.0, rot) for c, ox, oy, rot in out[key]]
        entries[key]["buildings"] = len(rows)
        if not dry_run:
            ch.write(rows)
    if touched and not dry_run:
        with open(mpath, "w") as fh:
            json.dump(manifest, fh, indent=1)

    lost = sum(types[recs[n][2]]["front"] for n in dropped)
    gained = sum(types[r[0]]["front"] for r in refills)
    stats = dict(buildings=len(recs), conflicts=pairs, dropped=len(dropped),
                 refilled=len(refills), frontage_lost=lost, frontage_refilled=gained,
                 chunks=len(touched))
    print(f"resolve_overlaps: {len(recs)} buildings, {pairs} overlapping pairs; dropped "
          f"{len(dropped)} ({lost:.0f} m of frontage), refilled {len(refills)} "
          f"({gained:.0f} m); {len(touched)} chunks {'would change' if dry_run else 'rewritten'}"
          f", {time.time() - t0:.0f} s")
    return stats


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0].strip())
    ap.add_argument("--world", default=os.path.join(os.path.dirname(__file__), "..", "world"))
    ap.add_argument("--dry-run", action="store_true", help="report, write nothing")
    a = ap.parse_args()
    resolve(a.world, a.dry_run)


if __name__ == "__main__":
    main()
