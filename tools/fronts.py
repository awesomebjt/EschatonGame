"""
fronts.py  --  fills the old city's street fronts: shops, offices, the doors and windows of flats.

    python3 fronts.py --world ../world [--jobs 4] [--dry-run]

Runs on a finished export, after ground_floors.py (which does the same for the towers) and before street_life.py. The
shells' street walls are open on the ground floor (prototypes.py); front_shapes.py says what can stand there. Each
building draws what it is from a hash of its place, shops more often on a boulevard or an avenue. Writes
world/fronts.bin and the manifest's "fronts" block; a front's colour is in its heading, as a tower's shop's.
"""

import argparse
import json
import math
import os
import random
import sys
import time
from multiprocessing import Pool

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import diners  # noqa: E402
import front_shapes as fr  # noqa: E402
import ground_floors as gf  # noqa: E402
import ground_shapes as gs  # noqa: E402
import paris_city as pc  # noqa: E402
import prototypes as pt  # noqa: E402
from resolve_overlaps import Chunk  # noqa: E402

REACH, STEP = 26.0, 1.0         # m out from the front, for how wide the road is there


def wide(spots):
    """For one chunk's buildings (x, y, rot), whether each looks out on a boulevard or an avenue."""
    a = np.array(spots)
    s = np.arange(3.5, 3.5 + REACH, STEP)
    p = np.stack([a[:, 0, None] + np.sin(a[:, 2, None]) * s, a[:, 1, None] - np.cos(a[:, 2, None]) * s], axis=-1)
    on = diners._on(0, p.reshape(-1, 2)).reshape(len(a), len(s))
    return (on.sum(axis=1) * STEP >= diners.MAJOR).tolist()


def apply(world, jobs=None, dry_run=False):
    t0 = time.time()
    cpus = os.cpu_count() or 4
    jobs = max(1, min(jobs or max(1, cpus // 4), max(1, cpus // 2)))
    mpath = os.path.join(world, "manifest.json")
    manifest = json.load(open(mpath))
    by_name = {T.name: T for T in pc.BUILDING_TYPES + pc.DINER_TYPES}
    bays = {t: fr.slots(by_name[e["name"]], pt.built_footprint(by_name[e["name"]]))
            for t, e in enumerate(manifest["building_types"]) if e["name"] in by_name}
    spots = []
    for e in manifest["chunks"]:
        if e["buildings"]:
            ch = Chunk(os.path.join(world, e["file"]))
            here = [(t, ch.cx + x, ch.cy + y, z, rot) for t, _, x, y, z, rot in ch.buildings if bays.get(t)]
            if here:
                spots.append(here)
    with Pool(jobs, diners._start, (world, manifest)) as pool:
        major = pool.map(wide, [[(x, y, rot) for _, x, y, _, rot in here] for here in spots], chunksize=8)

    rows, uses, n = [], dict.fromkeys(fr.SHARES[True], 0), 0
    for here, broad in zip(spots, major):
        for (t, x, y, z, rot), b in zip(here, broad):
            rng = random.Random(f"front {round(x * 10)} {round(y * 10)}")
            use = rng.choices(list(fr.SHARES[b]), list(fr.SHARES[b].values()))[0]
            uses[use] += 1
            accent = rng.randrange(gs.ACCENTS)
            home = accent                                       # a house's doors and shutters are one colour
            for module, at in fr.layout(bays[t], use, rng):
                if module not in ("hall", "window", "gate"):
                    accent = (accent + rng.randrange(1, gs.ACCENTS)) % gs.ACCENTS
                px, py = gs.turn((at, 0.0), math.degrees(rot), (x, y))
                rows.append((module, n % 65536, px, py, z, gf.coloured(rot, home if module in ("hall", "window", "gate") else accent), 1.0, 0.0))
            n += 1
    count = {}
    for r in rows:
        count[r[0]] = count.get(r[0], 0) + 1
    offices = sum(count.get(k, 0) for v in fr.OFFICES.values() for k in v)
    shops = sum(count.get(k, 0) for v in gs.SHOPS.values() for k in v)
    print(f"fronts: {n} buildings, {sum(sum(b) for b in major)} on a wide road: {uses['shops']} of shops, {uses['offices']} of offices, "
          f"{uses['flats']} of flats; {len(rows)} units: {shops} shops, {offices} offices, {count['reception']} receptions, "
          f"{count['hall']} halls, {count['window']} windows; {time.time() - t0:.0f} s")
    if dry_run:
        return None
    import export_chunks as ec
    ec.write_modules(os.path.join(world, "fronts.bin"), fr.MODULES, rows)
    manifest["fronts"] = dict(file="fronts.bin", modules=len(rows), width=0.0, types=ec.module_types(fr.MODULES, fr.collision()))
    with open(mpath + ".tmp", "w") as fh:
        json.dump(manifest, fh, indent=1)
    os.replace(mpath + ".tmp", mpath)
    return manifest


def main():
    ap = argparse.ArgumentParser(description="tools/fronts.py")
    ap.add_argument("--world", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "world"))
    ap.add_argument("--jobs", type=int, default=None, help="worker processes (default: a quarter of the logical CPUs; more than half is clamped)")
    ap.add_argument("--dry-run", action="store_true", help="report, write nothing")
    a = ap.parse_args()
    apply(a.world, a.jobs, a.dry_run)


if __name__ == "__main__":
    main()
