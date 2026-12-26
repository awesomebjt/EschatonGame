"""
street_lamps.py  --  the street lamps: along the kerbs of the old city's and the skyscraper strips' roads, and
by the benches on the parks' paved paths.

    python3 street_lamps.py --world ../world [--jobs N] [--report]

Runs on a finished export, after paths.py (which places the benches; export_chunks.py runs it after the
paths). Writes world/lamps.bin (export_chunks.write_modules's format, as props.bin) and the manifest's
"lamps" block: the two lamps (lamp_shapes.py) with their collision, and where each one's light is and
how far it reaches, for the engine's glow and pools of light (src/render/lamp_lights.*).

    kerbs   a street lamp KERB_BACK behind every kerb (lamp_shapes: material 8's faces, as street_life.py
            finds them), its arm out over the road, every PITCH along it. The places are a grid on the
            kerb's own line, so a kerb cut into pieces by chunks and crossings keeps its spacing, and the
            grid's phase is a hash of the line, so the two sides of a street stagger. None within CORNER
            of a corner, nor on a bridge (those kerbs aren't found), nor where the pavement isn't
            (material 0, or a park's grass behind it), nor under a bridge, nor in front of a door or carriage
            passage (moved along the kerb). None in the factory belts or the forests between
            them: the old city and the strips only.
    parks   a park lamp beside every other bench along the paved paths, at its end, so a path has one
            every ~60 m, alternating sides as the benches do.
"""

import argparse
import json
import math
import os
import struct
import sys
import time
from multiprocessing import Pool

import numpy as np
import shapely

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cylinder  # noqa: E402
import lamp_shapes as ls  # noqa: E402
import street_life as sl  # noqa: E402

PITCH = 34.0            # m between lamps along a kerb
KERB_BACK = 0.45        # m behind the kerb's top edge, on the pavement
CORNER = 4.0            # m clear of a corner
DOOR_CLEAR = 3.7        # m from a building's door (its origin, the middle of its front) a lamp keeps: it
                        # stands 2.55 m out from the wall, so this keeps it 2.6 m to one side
DOOR_STEP = 3.0         # m along the kerb a lamp in front of a door moves
BENCH_EVERY = 2         # a park lamp at every second bench
BENCH_SIDE = 1.35       # m along the path from the bench's middle
MODULES_VERSION = 1


def _phase(n, c):
    """The grid's phase on a kerb line (unit normal n, offset c = n . p), from a hash of the line, rounded
    so the pieces of one line agree."""
    a, o = int(round(math.atan2(n[1], n[0]) * 100)), int(round(c / 2.0))
    h = ((a * 73856093) ^ (o * 19349663)) & 0xFFFFFFFF
    h = (h * 2654435761) & 0xFFFFFFFF
    return h / float(1 << 32) * PITCH


def building_origins(path):
    """Every building's origin in the chunk, chunk-local: the middle of its front, where its door is."""
    data = open(path, "rb").read()
    nv, ni, nb, _ = struct.unpack_from("<4I", data, 24)
    at = 40 + nv * 28 + ni * 4
    rows = [struct.unpack_from("<HHffff", data, at + 20 * k)[2:4] for k in range(nb)]
    return np.array(rows, dtype=float).reshape(-1, 2)


def chunk_lamps(args):
    """Street lamps along one chunk's kerbs: (x, y, z, heading) in map metres."""
    path, materials, half, keep_out, W = args
    ci, cj, ox, oy, v, idx = sl.read_chunk(path)
    if cj < 0 or not len(idx):
        return []
    doors = building_origins(path)
    road = sl.surface(v, idx, sl.rgb_bytes(materials["2"]))
    ground = sl.surface(v, idx, sl.rgb_bytes(materials["0"]), zmax=0.02, zmin=-0.02)
    grass = sl.surface(v, idx, sl.rgb_bytes(materials["1"]), zmax=0.06, zmin=-0.02)
    segs = sl.curbs(v, idx, sl.rgb_bytes(materials["8"]))
    if not segs or road.is_empty:
        return []
    for g in (road, ground, grass):
        shapely.prepare(g)
    ends = {}
    for k, (a, b, n) in enumerate(segs):
        for e, p in ((0, a), (1, b)):
            ends.setdefault(tuple(np.round(p, 1)), []).append((k, e))

    def corner(k, e):
        a, b, n = segs[k]
        p = a if e == 0 else b
        if abs(abs(p[0]) - half[0]) < 0.05 or abs(abs(p[1]) - half[1]) < 0.05:
            return False
        meet = [m for m in ends[tuple(np.round(p, 1))] if m[0] != k]
        if len(meet) != 1:
            return True
        a2, b2, _ = segs[meet[0][0]]
        d1, d2 = (b - a) / np.hypot(*(b - a)), (b2 - a2) / np.hypot(*(b2 - a2))
        return abs(d1[0] * d2[1] - d1[1] * d2[0]) > math.sin(sl.STRAIGHT) or d1 @ d2 * (1 if meet[0][1] != e else -1) < 0

    out = []
    for k, (a, b, n) in enumerate(segs):
        L = float(np.hypot(*(b - a)))
        if L < 0.5:
            continue
        d = (b - a) / L
        # The grid on the kerb's line, in map coordinates so neighbouring chunks agree.
        A = a + (ox, oy)
        s0 = float(A @ d)
        phase = _phase(n, float(A @ n))
        t = (phase - s0) % PITCH
        t0 = CORNER if corner(k, 0) else 0.0
        t1 = L - (CORNER if corner(k, 1) else 0.0)
        heading = math.atan2(n[0], -n[1])        # rotateZ(heading) of local -y (the arm) is n, the road
        while t < L:
            s = t
            if len(doors):
                for _ in range(3):
                    q = a + d * s - n * KERB_BACK
                    near = doors[np.hypot(*(doors - q).T) < DOOR_CLEAR]
                    if not len(near):
                        break
                    s += DOOR_STEP if float((q - near[0]) @ d) >= 0 else -DOOR_STEP
                else:
                    s = -1.0
            if t0 <= s <= t1:
                p = a + d * s - n * KERB_BACK
                x, y = p[0] + ox, p[1] + oy
                on = shapely.contains_xy(ground, p[0], p[1]) or shapely.contains_xy(grass, p[0], p[1])
                if on and not shapely.contains_xy(road, p[0], p[1]) and not any(
                        x0 <= x % W <= x1 and y0 <= y <= y1 for x0, y0, x1, y1 in keep_out):
                    out.append((x, y, 0.0, heading))
            t += PITCH
    return out


def park_lamps(world, manifest):
    """A park lamp beside every BENCH_EVERY-th bench, at its end along the path."""
    props = manifest.get("props")
    if not props:
        return []
    data = open(os.path.join(world, props["file"]), "rb").read()
    _, ver, n = struct.unpack_from("<4s2I", data, 0)
    cx, cy = manifest["map"]["chunk_x"], manifest["map"]["chunk_y"]
    n = manifest["paths"].get("park_benches", n)        # the forests' are dark
    out = []
    for k in range(n):
        mod, num, i, j, x, y, z, heading, stretch, slope = struct.unpack_from("<2H2h6f", data, 12 + 32 * k)
        if k % BENCH_EVERY:
            continue
        # The bench's local x runs along the path; rotateZ(heading) of (BENCH_SIDE, 0).
        X = (i + 0.5) * cx + x + BENCH_SIDE * math.cos(heading)
        Y = (j + 0.5) * cy + y + BENCH_SIDE * math.sin(heading)
        out.append((X, Y, z, heading))
    return out


def station_lamps(world, manifest):
    """Lamps under every bay of the stations' roofs, and on the end stations' concourses round their pads."""
    import station_shapes as ss
    st = manifest.get("stations")
    if not st:
        return []
    names = [t["name"] for t in st["types"]]
    data = open(os.path.join(world, st["file"]), "rb").read()
    n = struct.unpack_from("<4s2I", data, 0)[2]
    cx, cy = manifest["map"]["chunk_x"], manifest["map"]["chunk_y"]
    out = []
    for k in range(n):
        mod, num, i, j, x, y, z, h, stretch, slope = struct.unpack_from("<2H2h6f", data, 12 + 32 * k)
        X, Y, c, s = (i + 0.5) * cx + x, (j + 0.5) * cy + y, math.cos(h), math.sin(h)
        if names[mod] in ("roof", "island_roof"):
            v = sum(ss.ROOF_Y) / 2 - 0.6 if names[mod] == "roof" else 0.0      # off the row of posts
            out.append(("station_lamp", 0, X - v * s, Y + v * c, z + ss.ROOF[0], h, 1.0, 0.0))
        elif names[mod] == "hall_pad":
            for a in (ss.TRACK_END + 1.2, ss.PAD_AT - ss.PAD_R - 0.5, ss.HALL - 0.9):       # local x is out from the crossing
                for b in (-ss.HALL_W + 0.9, ss.HALL_W - 0.9):
                    u = a - ss.HALL_X
                    out.append(("park_lamp", 0, X + u * c - b * s, Y + u * s + b * c, z + ss.HALL_TOP, h, 1.0, 0.0))
    return out


def write_lamps(world, rows):
    import export_chunks as ec
    ec.write_modules(os.path.join(world, "lamps.bin"), ls.LAMPS, rows)


def apply(world, jobs=None, report=False):
    t0 = time.time()
    mpath = os.path.join(world, "manifest.json")
    manifest = json.load(open(mpath))
    m = manifest["map"]
    half = (m["chunk_x"] / 2.0, m["chunk_y"] / 2.0)
    keep_out = [tuple(r) for r in manifest.get("forests", [])]
    jobs = max(1, min(jobs or max(1, (os.cpu_count() or 4) // 4), max(1, (os.cpu_count() or 4) // 2)))
    tasks = [(os.path.join(world, c["file"]), manifest["materials"], half, keep_out, m["width"])
             for c in manifest["chunks"] if c["j"] >= 0]
    street = []
    with Pool(jobs) as pool:
        for part in pool.imap_unordered(chunk_lamps, tasks, chunksize=8):
            street += part
    street.sort()
    covered = sl.under_bridge(world, manifest, [p[:2] for p in street])
    street = [p for p, no in zip(street, covered) if not no]
    park = park_lamps(world, manifest)
    rows = [("street_lamp", 0, x, y, z, h, 1.0, 0.0) for x, y, z, h in street] \
         + [("park_lamp", 0, x, y, z, h, 1.0, 0.0) for x, y, z, h in park]
    stations = station_lamps(world, manifest)
    rows += stations
    import riverwalk
    river = [(name, 0, x, y, z, h, 1.0, 0.0) for name, x, y, z, h in riverwalk.left(world, "lamps")]
    rows += river
    write_lamps(world, rows)
    import export_chunks as ec
    types = ec.module_types(ls.LAMPS, ls.collision())
    for t in types:
        light = ls.LIGHT[t["name"]]
        t["glow"] = [round(c, 3) for c in light["glow"]]
        t["reach"], t["power"] = light["reach"], light["power"]
    manifest["lamps"] = dict(file="lamps.bin", modules=len(rows), width=0.0, street=len(street), park=len(park), stations=len(stations), river=len(river),
                             types=types)
    with open(mpath + ".tmp", "w") as fh:
        json.dump(manifest, fh, indent=1)
    os.replace(mpath + ".tmp", mpath)
    print(f"lamps: {len(street)} along the kerbs, {len(park)} in the parks, {len(stations)} at the stations, {len(river)} by the river, {time.time() - t0:.0f} s")
    return manifest["lamps"]


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description="tools/street_lamps.py")
    ap.add_argument("--world", default=cylinder.world_dir())
    ap.add_argument("--jobs", type=int, default=None)
    ap.add_argument("--report", action="store_true")
    a = ap.parse_args()
    apply(a.world, a.jobs, a.report)


if __name__ == "__main__":
    main()
