"""
ground_floors.py  --  fills the skyscrapers' ground storeys: shops, restaurants, lobbies.

    python3 ground_floors.py --world ../world [--dry-run]

Runs on a finished export, after diners.py and before street_life.py, which seats people in the restaurants
and halls. The towers' shells leave their ground storeys' bays open (towers.py); ground_shapes.py says what
can stand in them. Every tower draws what its ground floor is, and then every shop, from a hash of its place,
so the same world always gets the same shops, and one tower's change nobody else's. Writes:

world/shops.bin, eateries.bin, lobbies.bin      the units (export_chunks.write_modules's format)
manifest.json                                   the "shops", "eateries" and "lobbies" blocks

A shop's heading has a whole number of turns added, which say what colour it is (forma_shops.ACCENTS);
anything that only turns by it needn't know.
"""

import argparse
import json
import math
import os
import random
import sys
import time

import numpy as np
import shapely
from shapely import STRtree

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ground_shapes as gs  # noqa: E402
import paris_city as pc  # noqa: E402
from resolve_overlaps import Chunk, placed  # noqa: E402

CLOSE = 7.5         # m: a wall with another plot nearer than this is the back of the house. Two towers back
                    # to back are 6.5 m apart; the gaps between them along a street are 9.5
SETS = ("shops", "eateries", "lobbies")
TURN = 2.0 * math.pi
FIRST = -0.3        # headings run from here, so that one just under 0 isn't taken for a turn more


def coloured(heading, accent):
    return (heading - FIRST) % TURN + FIRST + TURN * accent


def find(world, manifest, which):
    """[(module, x, y, z, heading)] of a set in a finished world; none if it has none."""
    if which not in manifest:
        return []
    names = [t["name"] for t in manifest[which]["types"]]
    rec = np.frombuffer(open(os.path.join(world, manifest[which]["file"]), "rb").read(), np.dtype(
        [("t", "<u2"), ("num", "<u2"), ("i", "<i2"), ("j", "<i2"), ("x", "<f4"), ("y", "<f4"), ("z", "<f4"), ("h", "<f4"),
         ("s", "<f4"), ("sl", "<f4")]), offset=12)
    return [(names[r["t"]], (r["i"] + 0.5) * pc.CHUNK_X + float(r["x"]), (r["j"] + 0.5) * pc.CHUNK_Y + float(r["y"]),
             float(r["z"]), float(r["h"])) for r in rec]


def apply(world, dry_run=False):
    t0 = time.time()
    mpath = os.path.join(world, "manifest.json")
    manifest = json.load(open(mpath))
    types = manifest["building_types"]
    names = [t["name"] for t in types]
    floors = {names.index(T.name): gs.Floor(T) for T in pc.TOWER_TYPES if T.name in names}
    local = [np.array(t["footprint"], float) for t in types]
    spots, coords = [], []
    for e in manifest["chunks"]:
        if e["buildings"]:
            ch = Chunk(os.path.join(world, e["file"]))
            for t, _, x, y, z, rot in ch.buildings:
                if t in floors:
                    spots.append((t, ch.cx + x, ch.cy + y, z, rot, len(coords)))
                coords.append(placed(local[t], ch.cx + x, ch.cy + y, rot))
    tree = STRtree(shapely.polygons(np.array(coords)))

    # What each tower's back and sides look out on.
    strips, whose = [], []
    for n, (t, x, y, _, rot, own) in enumerate(spots):
        for wall in (1, 2, 3):
            at, h, bays, m = floors[t].walls[wall]
            L = 2 * m + gs.BAY * bays
            strips.append(placed(np.array([gs.turn(p, h, at) for p in ((1.0, -CLOSE), (L - 1.0, -CLOSE), (L - 1.0, -0.3), (1.0, -0.3))]), x, y, rot))
            whose.append((n, wall, own))
    a, b = tree.query(shapely.polygons(np.array(strips)), "intersects")
    blocked = {(whose[i][0], whose[i][1]) for i, k in zip(a, b) if whose[i][2] != k}

    rows, uses = {k: [] for k in SETS}, dict.fromkeys(gs.SHARES, 0)
    for n, (t, x, y, z, rot, _) in enumerate(spots):
        floor = floors[t]
        rng = random.Random(f"ground floor {round(x * 10)} {round(y * 10)}")
        use = rng.choices(list(gs.SHARES), list(gs.SHARES.values()))[0]
        uses[use] += 1
        accent = rng.randrange(gs.ACCENTS)
        for which, module, wall, k, bays in gs.layout(floor, use, [(n, w) in blocked for w in range(4)], rng):
            if wall is None:
                x0, y0, x1, y1 = floor.rect
                p, h = ((x0 + x1) / 2, (y0 + y1) / 2), 0.0
            else:
                *p, h = floor.place(wall, k, bays)
            px, py = gs.turn(p, math.degrees(rot), (x, y))
            h = coloured(rot + math.radians(h), 0)
            if which == "shops":
                accent = (accent + rng.randrange(1, gs.ACCENTS)) % gs.ACCENTS       # never the one next door's
                h = coloured(h, accent)
            rows[which].append((module, n % 65536, px, py, z, h, 1.0, 0.0))
    print(f"ground floors: {len(spots)} towers: {uses['shops']} with shops, {uses['eatery']} with a restaurant too, {uses['offices']} "
          f"all lobby; {sum(1 for r in rows['shops'] if r[0] not in gs.SHOWS + gs.BACKS)} shops, {len(rows['eateries'])} restaurants, "
          f"{len(rows['lobbies'])} lobbies; {len(blocked)} walls against another; {time.time() - t0:.0f} s")
    if dry_run:
        return None

    import export_chunks as ec
    glow = gs.glow()
    for which, modules, boxes in (("shops", gs.SHOP_MODULES, gs.shop_collision()), ("eateries", list(gs.EATERIES), gs.eatery_collision()),
                                  ("lobbies", gs.LOBBY_MODULES, gs.lobby_collision())):
        ec.write_modules(os.path.join(world, f"{which}.bin"), modules, rows[which])
        kinds = ec.module_types(modules, boxes)
        for t in kinds:
            if t["name"] in glow:
                g = glow[t["name"]]
                t["glow"], t["reach"], t["power"] = [round(v, 3) for v in g["at"]], g["reach"], g["power"]
        manifest[which] = dict(file=f"{which}.bin", modules=len(rows[which]), width=0.0, types=kinds)
    with open(mpath + ".tmp", "w") as fh:
        json.dump(manifest, fh, indent=1)
    os.replace(mpath + ".tmp", mpath)
    return manifest


def main():
    ap = argparse.ArgumentParser(description="tools/ground_floors.py")
    ap.add_argument("--world", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "world"))
    ap.add_argument("--dry-run", action="store_true", help="report, write nothing")
    a = ap.parse_args()
    apply(a.world, a.dry_run)


if __name__ == "__main__":
    main()
