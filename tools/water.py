"""
water.py  --  how deep the river and the lakes are, and how the river runs.

    python3 water.py --world ../world        # writes world/water.bin and the manifest's water block (~15 s)

The chunks hold only the water's surface and the banks down to it. This lays the bed under them: a grid of 4 m over the
whole floor, kept in tiles only where there is water, that says at each node how far the bed lies under the surface and
which way the water goes. The game wades, swims, floats and sinks by it (physics::CollisionWorld::water), and draws the bed and the
water's colour from it (render::WaterRenderer). It comes from the same sections and shores as the banks
(paris_city.Channel, lakes.Lake), so a bank goes on under the water as the bed: the concrete's 1 in 2, easing off to
DEPTH; a lake's beach, 1 in 4 and then flatter. Format: docs/WORLD_PIPELINE.md, "Water".

It also brings the manifest's boxes for the bridges' and the maglev's feet up to date, since they stand on this bed.
"""
import argparse
import json
import math
import os
import struct

import numpy as np

import cylinder
from cylinder import setting

CELL = 4.0              # m between nodes; divides the circumference and the length
TILE = 25               # nodes a side of a tile
MARGIN = 10.0           # m past the water's edge that are still said: every cell with water in it has four corners
DEPTH = setting("river.depth", 4.5, 2.5, 5.0)       # m, the river's middle; the feet of the bridges go to 5.5
LAKE_DEPTH = setting("lakes.depth", 5.0, 2.5, 5.0)
UNDER = 0.03            # m the bed is kept under the banks' own faces, so that those are what one sees
CURRENT = 0.6           # m/s down the middle where the river is 180 m wide
NONE = -32768


def _ease(s, slope, depth):
    """The bed's depth s metres from the water's edge: the bank's own slope to begin with, `depth` far out."""
    return np.where(s > 0, depth * (1.0 - np.exp(-np.maximum(s, 0.0) * slope / depth)), slope * s)


def _sandbars(x, y, W, H):
    """-1..1, smooth and seamless round the cylinder: where the bed is a little higher or lower."""
    a, b = 2 * math.pi * x / W, 2 * math.pi * y / H
    return (np.sin(311 * a + 97 * b) + np.sin(-173 * a + 263 * b + 1.7) + 0.7 * np.sin(701 * a - 401 * b + 0.6)) / 2.7


class Grid:
    def __init__(self, W, H):
        self.nx, self.ny = round(W / CELL), round(H / CELL) + 1
        assert abs(self.nx * CELL - W) < 1e-6 and self.nx % TILE == 0
        self.W, self.H = W, H
        self.depth = np.full((self.ny, self.nx), -1e9, np.float32)
        self.flow = np.zeros((self.ny, self.nx, 2), np.float32)

    def nodes(self, x0, y0, x1, y1):
        """(columns, not wrapped, and rows) of the nodes in a rectangle; None if it has none."""
        i = np.arange(math.ceil(x0 / CELL), math.floor(x1 / CELL) + 1)
        j = np.arange(max(0, math.ceil(y0 / CELL)), min(self.ny - 1, math.floor(y1 / CELL)) + 1)
        return (i, j) if len(i) and len(j) else None

    def put(self, i, j, depth, u=0.0, v=0.0):
        """Where it is deeper than what is there already."""
        i = i % self.nx
        more = depth > self.depth[j, i]
        i, j = i[more], j[more]
        self.depth[j, i] = depth[more]
        self.flow[j, i, 0] = np.broadcast_to(u, more.shape)[more]
        self.flow[j, i, 1] = np.broadcast_to(v, more.shape)[more]


def river(grid, r):
    import paris_city as pc
    slope = pc.RIVER_DROP / pc.RIVER_BANK_RUN
    # Past an island's tips its shoal goes on under the water: half a metre narrower each metre.
    ih = np.where(r.ih >= 0.5, r.ih, -1e9)
    for run in (range(1, len(ih)), range(len(ih) - 2, -1, -1)):
        back = 1 if run.step > 0 else -1
        for k in run:
            ih[k] = max(ih[k], ih[k - back] - 0.5 * pc.RIVER_STEP)
    for k in range(len(r.x) - 1):
        n0, n1 = np.array([r.nx[k], r.ny[k]]), np.array([r.nx[k + 1], r.ny[k + 1]])
        c0, c1 = np.array([r.x[k], r.y[k]]), np.array([r.x[k + 1], r.y[k + 1]])
        h0, h1 = r.w[k] / 2 + MARGIN, r.w[k + 1] / 2 + MARGIN
        corners = np.array([c0 + n0 * h0, c0 - n0 * h0, c1 + n1 * h1, c1 - n1 * h1])
        got = grid.nodes(*corners.min(0), *corners.max(0))
        if not got:
            continue
        i, j = (q.ravel() for q in np.meshgrid(*got))
        p = np.stack([i * CELL, j * CELL], 1)
        # The section p lies on, t of the way from this one to the next: where (p - c(t)) is along n(t).
        t = np.clip(((p - c0) @ (c1 - c0)) / max(1e-9, float((c1 - c0) @ (c1 - c0))), -0.5, 1.5)
        for _ in range(4):
            q, n = p - c0 - t[:, None] * (c1 - c0), n0 + t[:, None] * (n1 - n0)
            f = q[:, 0] * n[:, 1] - q[:, 1] * n[:, 0]
            df = -(c1 - c0)[0] * n[:, 1] + (c1 - c0)[1] * n[:, 0] + q[:, 0] * (n1 - n0)[1] - q[:, 1] * (n1 - n0)[0]
            t = np.clip(t - f / np.where(np.abs(df) < 1e-9, 1e-9, df), -1.0, 2.0)
        inside = (t > -0.02) & (t < 1.02)
        i, j, p, t = i[inside], j[inside], p[inside], t[inside]
        if not len(t):
            continue
        n = n0 + t[:, None] * (n1 - n0)
        across = ((p - c0 - t[:, None] * (c1 - c0)) * n).sum(1) / (n * n).sum(1)
        w = r.w[k] + t * (r.w[k + 1] - r.w[k])
        s = np.minimum(w / 2 - np.abs(across), np.abs(across) - (ih[k] + t * (ih[k + 1] - ih[k])))
        ok = w / 2 - np.abs(across) > -MARGIN
        i, j, s, w = i[ok], j[ok], s[ok], w[ok]
        bars = _sandbars(i * CELL, j * CELL, grid.W, grid.H)
        depth = _ease(s, slope, DEPTH * (1.0 + 0.1 * bars))
        # Slack along the banks; faster where it is narrow.
        speed = np.clip(CURRENT * (180.0 / w) ** 0.7, 0.3, 1.2) * np.clip(s / 16.0, 0.0, 1.0) ** 0.5
        way = (c1 - c0) / max(1e-9, float(np.hypot(*(c1 - c0))))
        grid.put(i, j, depth.astype(np.float32), speed * way[0], speed * way[1])


def lake(grid, l):
    import lakes
    import paris_city as pc
    import shapely
    got = grid.nodes(l.x - l.reach - MARGIN - 5, l.y - l.reach - MARGIN - 5, l.x + l.reach + MARGIN + 5, l.y + l.reach + MARGIN + 5)
    i, j = (q.ravel() for q in np.meshgrid(*got))
    p = shapely.points(i * CELL - l.x, j * CELL - l.y)
    shapely.prepare(l.water)
    away = shapely.distance(shapely.boundary(l.water), p)
    s = np.where(shapely.contains(l.water, p), away, -away)
    ok = s > -MARGIN
    bars = _sandbars(i * CELL, j * CELL, grid.W, grid.H)
    grid.put(i[ok], j[ok], _ease(s[ok], pc.RIVER_DROP / lakes.SHORE_RUN, LAKE_DEPTH * (0.9 + 0.1 * bars[ok])).astype(np.float32))


def feet(manifest):
    """The boxes of what stands in the water, as the shapes have them now."""
    import bridge_shapes
    import maglev_shapes
    for block, boxes in (("bridges", bridge_shapes.collision()), ("maglev", maglev_shapes.collision())):
        for t in manifest.get(block, {}).get("types", []):
            b = boxes.get(t["name"])
            if b is not None and not isinstance(b, tuple):
                t["collision"] = [[round(v, 3) for v in q] for q in b]


def apply(world, network=None):
    import export_chunks as ec
    import paris_city as pc
    network = network or pc.generate_network()
    grid = Grid(pc.MAP_W, pc.MAP_H)
    river(grid, network["river"])
    for l in network["river"].lakes:
        lake(grid, l)
    said = grid.depth > -1e8
    tx, ty = grid.nx // TILE, math.ceil(grid.ny / TILE)
    index = np.full((ty, tx), 0xFFFFFFFF, np.uint32)
    record = np.dtype([("depth", "<i2"), ("u", "i1"), ("v", "i1")])
    tiles = []
    for b in range(ty):
        for a in range(tx):
            cut = np.s_[b * TILE:(b + 1) * TILE, a * TILE:(a + 1) * TILE]
            here = said[cut]
            if not here.any():
                continue
            t = np.zeros((TILE, TILE), record)
            t["depth"] = NONE
            part = t[:here.shape[0], :here.shape[1]]
            part["depth"][here] = np.round((grid.depth[cut][here] + UNDER) * 100.0)
            part["u"] = np.round(grid.flow[cut][..., 0] * 50.0)
            part["v"] = np.round(grid.flow[cut][..., 1] * 50.0)
            index[b, a] = len(tiles)
            tiles.append(t.tobytes())
    path = os.path.join(world, "water.bin")
    with open(path + ".tmp", "wb") as f:
        f.write(b"WATR" + struct.pack("<5I", 1, TILE, tx, ty, len(tiles)) + index.tobytes() + b"".join(tiles))
    os.replace(path + ".tmp", path)

    path = os.path.join(world, "manifest.json")
    with open(path) as fh:
        manifest = json.load(fh)
    wet = grid.depth > 0
    manifest["water"] = dict(file="water.bin", cell=CELL, tile=TILE, tiles=len(tiles),
                             level=pc.Z_WATER, deepest=round(float(grid.depth.max()), 2),
                             area=round(float(wet.sum()) * CELL * CELL))
    feet(manifest)
    with open(path + ".tmp", "w") as fh:
        json.dump(manifest, fh, indent=1)
    os.replace(path + ".tmp", path)
    speed = np.hypot(grid.flow[..., 0], grid.flow[..., 1])[wet]
    print(f"water: {wet.sum() * CELL * CELL / 1e6:.1f} km2 in {len(tiles)} tiles, {os.path.getsize(os.path.join(world, 'water.bin')) / 1e6:.1f} MB; "
          f"depth {np.median(grid.depth[wet]):.1f} m, at most {grid.depth.max():.1f}; current {speed.mean():.2f} m/s, at most {speed.max():.2f}")
    return grid


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--world", default=cylinder.world_dir())
    apply(ap.parse_args().world)


if __name__ == "__main__":
    main()
