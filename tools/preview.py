"""
preview.py  --  a cylinder's plan as a picture, in a minute or two, before generating it.

    python3 preview.py --cylinder NAME [--out plan.png] [--jobs 4]

North (y = 32 km) is up, x runs to the right, 10 m a pixel. From the network alone: the river and lakes, the strips
with their features and stations, factories and the forests between them, the superblocks set aside as parkland, the
boulevards and roundabouts. The hills, trees and buildings aren't in it. It also prints what there is of each, so that
two cylinders can be compared, and draws the seam (x = 0) at the picture's sides.
"""

import argparse
import math
import os
import struct
import sys
import zlib
from multiprocessing import Pool

import numpy as np
import shapely

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cylinder  # noqa: E402
import paris_city as pc  # noqa: E402
import grid_city as gc  # noqa: E402

CELL = 10.0
CITY, GREEN, FOREST, MOUNTAIN = (203, 192, 172), (120, 168, 92), (62, 108, 62), (112, 120, 132)
WATER, ROAD, STRIP, AVENUE = (52, 98, 150), (250, 247, 238), (92, 100, 122), (150, 156, 170)
WORKS, HUB, STATION = (190, 122, 84), (255, 214, 120), (228, 62, 62)
FEATURE = dict(park=(120, 168, 92), fair=(236, 96, 170), zoo=(170, 190, 90), stadium=(90, 200, 220))


def png(path, rgb):
    h, w, _ = rgb.shape
    raw = np.concatenate([np.zeros((h, 1), np.uint8), rgb.reshape(h, w * 3)], axis=1).tobytes()
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))     # noqa: E731
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">2I5B", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


class Sheet:
    def __init__(self):
        self.w, self.h = int(pc.MAP_W / CELL), int(pc.MAP_H / CELL)
        self.rgb = np.zeros((self.h, self.w, 3), np.uint8)
        self.rgb[:] = GREEN         # whatever is in no superblock, as outside the outermost boulevards, stays parkland

    def fill(self, poly, colour):
        """A shapely polygon, wherever round the map it is given."""
        x0, y0, x1, y1 = poly.bounds
        i = np.arange(math.floor(x0 / CELL), math.ceil(x1 / CELL) + 1)
        j = np.arange(max(0, math.floor(y0 / CELL)), min(self.h, math.ceil(y1 / CELL) + 1))
        if not len(i) or not len(j):
            return
        X, Y = np.meshgrid((i + 0.5) * CELL, (j + 0.5) * CELL)
        on = shapely.contains_xy(poly, X, Y)
        jj, ii = np.nonzero(on)
        self.rgb[j[jj], i[ii] % self.w] = colour

    def rect(self, x0, y0, x1, y1, colour):
        self.fill(shapely.box(x0, y0, x1, y1), colour)

    def line(self, pts, width, colour):
        self.fill(shapely.LineString(pts).buffer(max(width, 1.5 * CELL) / 2, cap_style="flat"), colour)


def _blocks(args):
    """A box's superblocks: [(outline, whether it is parkland)]."""
    net, box = args
    return [(p, pc.is_green_face(p, net["river"])) for p, _ in pc.plan_streets(net, box)["faces"]]


def draw(net, path, jobs):
    s = Sheet()
    river, zones = net["river"], net["zones"]
    boxes = [(x, y, x + 5020.0, y + 8000.0) for x in np.arange(0.0, pc.MAP_W, 5020.0) for y in np.arange(0.0, pc.MAP_H, 8000.0)]
    seen, green = set(), 0.0
    with Pool(jobs) as pool:
        for blocks in pool.imap_unordered(_blocks, [(net, b) for b in boxes]):
            for p, parkland in blocks:
                key = (round(sum(q[0] for q in p) / len(p) % pc.MAP_W), round(sum(q[1] for q in p) / len(p)))
                if key in seen:
                    continue
                seen.add(key)
                green += abs(pc.poly_area(p)) if parkland else 0.0
                if not parkland:
                    s.fill(shapely.Polygon(p).buffer(0), CITY)
    B, M = pc.GREEN_BORDER, pc.MOUNTAIN_DEPTH
    for y0, y1, c in ((0.0, M, MOUNTAIN), (M, B, FOREST), (pc.MAP_H - B, pc.MAP_H - M, FOREST), (pc.MAP_H - M, pc.MAP_H, MOUNTAIN)):
        s.rect(0.0, y0, pc.MAP_W - 1e-3, y1, c)
    for r in net["roads"]:
        if r.kind == "boulevard":
            s.line([r.a, (r.a[0] + pc.wrapdx(r.b[0] - r.a[0]), r.b[1])], pc.MAJOR_WIDTH, ROAD)
    for z in zones:
        s.rect(*z.rect, STRIP)
        for f in z.features:
            s.rect(*f.rect(), FEATURE[f.kind])
        for f in z.works:
            s.fill(shapely.Polygon(f.polygon()), WORKS)
        for f in z.forests:
            s.fill(shapely.Polygon(f.polygon()), FOREST)
    k = np.arange(0, len(river.x), 2)
    for a, b in zip(k, k[1:]):
        q = [*river.bank_points(a, river.w[a] / 2), *reversed(river.bank_points(b, river.w[b] / 2))]
        s.fill(shapely.Polygon(q).buffer(4.0), WATER)
    for l in river.lakes:
        s.fill(shapely.affinity.translate(l.water, l.x, l.y), WATER)
    for r in net["roads"]:
        if r.kind != "boulevard":
            s.line([r.a, (r.a[0] + pc.wrapdx(r.b[0] - r.a[0]), r.b[1])], pc.MAJOR_WIDTH / 2, AVENUE)
    for h, size in zip(net["hubs"], net["sizes"]):
        s.fill(shapely.Point(h).buffer(pc.ROUNDABOUT_TYPES[size][1]), HUB if size == 2 else ROAD)
    for z in zones:
        for x, y in z.stations():
            s.fill(shapely.Point(x, y).buffer(130.0), STATION)
    png(path, s.rgb[::-1])
    water = float((river.w[:-1] * np.hypot(np.diff(river.x), np.diff(river.y))).sum())
    lakes = sum(l.area for l in river.lakes)
    works = sum(f.p1 - f.p0 for z in zones for f in z.works) * 2 * __import__("factory_city").HALF_V
    print(f"{cylinder.NAME}: river {water / 1e6:.1f} km2, {len(river.lakes)} lakes {lakes / 1e6:.1f} km2, parkland superblocks "
          f"{green / 1e6:.0f} km2, factories {works / 1e6:.0f} km2, {len(net['hubs'])} roundabouts, "
          f"{len(net['bridges'])} bridges -> {path}")


if __name__ == "__main__":
    import shapely.affinity  # noqa: F401
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=None, help="the picture (default: plan_NAME.png here)")
    ap.add_argument("--jobs", type=int, default=4)
    a = ap.parse_args()
    draw(pc.generate_network(), a.out or f"plan_{cylinder.NAME}.png", min(a.jobs, max(1, (os.cpu_count() or 2) // 2)))
