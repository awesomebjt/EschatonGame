"""
cellars.py  --  a cellar under every skyscraper, with the plant that cools it (cellar_shapes.py).

    python3 cellars.py --world ../world

Runs on a finished export, after ground_floors.py, whose lobbies' first lifts go down to them; takes a second. Writes:

world/cellars.bin       one a tower (export_chunks.write_modules's format)
manifest.json           the "cellars" block: its collision, its room, and the points one can look at closely
"""

import argparse
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cellar_shapes as cs  # noqa: E402
import cylinder  # noqa: E402
import ground_floors as gf  # noqa: E402
import ground_shapes as gs  # noqa: E402


def apply(world):
    import export_chunks as ec
    mpath = os.path.join(world, "manifest.json")
    manifest = json.load(open(mpath))
    at = {name: cs.lift(name) for name in gs.LOBBY_MODULES}
    rows = []
    for n, (name, x, y, z, h) in enumerate(gf.find(world, manifest, "lobbies")):
        px, py = gs.turn(at[name], math.degrees(h), (x, y))
        rows.append(("cellar", n % 65536, px, py, z, h, 1.0, 0.0))
        # The supply thermometer's needle, turned about its own x axis by the slope, at the 2 below that is right.
        gx, gy = gs.turn(cs.GAUGE[:2], math.degrees(h), (px, py))
        rows.append(("needle", n % 65536, gx, gy, z + cs.D + cs.GAUGE[2], h + math.pi / 2, 1.0, math.radians(2.0 * cs.DEGREE)))
    names = ["cellar", "needle"]
    ec.write_modules(os.path.join(world, "cellars.bin"), names, rows)
    types = ec.module_types(names, cs.collision())
    types[0]["room"] = [round(v, 3) for v in cs.ROOM]
    types[0]["points"] = {k: [round(v, 3) for v in p] for k, p in cs.points().items()}
    manifest["cellars"] = dict(file="cellars.bin", modules=len(rows), width=0.0, types=types)
    with open(mpath + ".tmp", "w") as fh:
        json.dump(manifest, fh, indent=1)
    os.replace(mpath + ".tmp", mpath)
    print(f"cellars: {len(rows) // 2}")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description="tools/cellars.py")
    ap.add_argument("--world", default=cylinder.world_dir())
    apply(ap.parse_args().world)
