"""
place_trees.py  --  plant the park and forest trees in an exported world.

    python3 place_trees.py --world ../world [--report]

Reads the exported chunks (not the generator), so it takes about a minute on any
export and needs no regeneration: export_chunks.py calls it after --all and
--ends, and it can be rerun alone after changing the densities or the species.

1. Green, rasterised at the generator's park cell (2.5 m) from the terrain itself:
   every park-coloured face (parks, the green strips in front of the mountains, the
   hills raised on them, river islands), minus wherever water lies over it.
2. The green expanses: connected regions of that raster, wrapping around the
   circumference. Gaps of one cell are bridged first: no road or river is that
   narrow, so such a gap is a rasterising sliver where two green faces meet.
3. The four largest expanses become forest, at a mean spacing of FOREST_SPACING
   (one tree per 43 m^2), and so does any expanse that reaches into the green strip in
   front of either end's mountains (the river can cut a piece of a strip off from the
   rest, and the strips are all forest), and so do the forests the generator lays out
   between the factories (the manifest's "forests"); everywhere else gets one per PARK_SPACING^2
   (one per 2,500 m^2). Both are a jittered grid (each cell one uniformly random
   candidate), so the density is exact on average and nothing lines up. Trunks are
   thinned so the player can always pass between two: their colliders (TRUNK_MARGIN
   wider than modelled) keep WALK_GAP of air, more than the 0.6 m capsule, so it can
   never touch two at once and wedge. Nothing grows on paths.py's paths (with a margin
   either side), its benches or its clearings (paths.npz, if it is there); the density is
   still aimed at the whole setting's area, so the rest grows that much thicker.
4. Species by weight per setting (tree_species.py), modulated by slow noise so
   trees grow in stands rather than salt-and-pepper. A tree near the edge of its
   green is held to a crown that fits (it may overhang a road by a couple of
   metres, not stand in it), by scale and if need be by species.
5. Each tree stands on the terrain: on the hills (hills.npz, from hills.py, which
   export_chunks.py runs first) at the meshed surface's height, on an island at
   its 15 cm, otherwise at ground level.

Writes trees.bin beside the chunks and a "trees" block into manifest.json.

trees.bin (little-endian)
    magic       char[4]  "TREE"
    version     u32      2
    species     u32      number of species (manifest trees.species, in order)
    columns     u32      chunk columns
    rows        u32      chunk rows (trees only grow in rows 0 .. rows - 1)
    count       u32      trees
    offsets     u32[columns * rows + 1]   first tree of chunk (i, j) at j * columns + i
    trees       { u16 x, y; u8 kind; u8 scale; u16 rot; u16 z }  10 bytes, by chunk
                x, y   across the chunk: (x / 65535 - 0.5) * chunk_x from the chunk centre
                kind   bits 0-6 species, bit 7 set: stands on a river island
                scale  0.5 + scale / 255 (0.5 .. 1.5), uniform
                rot    angle about z, rot / 65536 * 2 pi
                z      height of its foot above the floor, centimetres
                (version 1 had no z: 8 bytes, island trees at manifest trees.island_z,
                the rest at 0)
"""

import argparse
import json
import math
import os
import struct
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cylinder  # noqa: E402

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from tree_species import SPECIES  # noqa: E402

CELL = 2.5                  # raster cell, m (the generator's PARK_CELL)
PARK_SPACING = cylinder.setting("green.park_spacing", 50.0, 12.0, 200.0)         # mean spacing in ordinary green: one tree per 2,500 m^2
FOREST_SPACING = 5.0 / math.sqrt(0.64 * 0.9)  # mean spacing in the forests: 6.59 m, one tree per
                                              # 43 m^2, thinned twice by a fifth and once by a tenth
                                              # from the one per 25 m^2 they were first planted at
FORESTS = cylinder.setting("green.forests", 4, 0, 40)                 # the largest green expanses become forest (with the end strips')
EDGE_CELLS = 1              # trunks stand at least this many cells inside the green
DIST_CAP = 6                # edge distance is measured out to this many cells (15 m)
CROWN_OVERHANG = 2.0        # m a crown may reach past the edge of its green
STAND_WAVELENGTH = 400.0    # m; size of the species stands
GROVE_SPACING = 9.0         # m; a strip's park (feature_shapes, `park`) is planted at this spacing,
GROVE_WAVELENGTH = 260.0    # then thinned by noise of this size, from thick wood to open meadow
TRUNK_MARGIN = 1.15         # trunks collide this much wider (physics/collision_world.cpp)
WALK_GAP = 0.8              # m of air between trunk colliders: the 0.6 m capsule and 0.2 m spare
SEED_SALT = 0x7EE5

VERSION = 2
ISLAND_Z = 0.15             # paris_city.Z_ISLAND
HILL_ALPHA = 254            # hills.HILL_ALPHA: terrain vertex alpha marking shaded park
VERTEX = np.dtype([("p", "<f4", 3), ("n", "<f4", 3), ("c", "u1", 4)])


def rgb_bytes(c):
    return tuple(int(max(0.0, min(1.0, v)) * 255 + 0.5) for v in c)


# --------------------------------------------------------------------------- #
# 1. Rasterise green and water from the chunks
# --------------------------------------------------------------------------- #
def scan_triangles(tri, nx, ny0, band, grid, cell=CELL):
    """Marks every cell of `grid` (band rows from ny0) whose centre lies inside one
    of the triangles (T, 3, 2), in global map metres. x wraps at nx cells."""
    if len(tri) == 0:
        return
    ys = tri[:, :, 1] / cell - 0.5
    lo = np.ceil(ys.min(axis=1)).astype(np.int64)
    hi = np.floor(ys.max(axis=1)).astype(np.int64)
    lo = np.maximum(lo, ny0)
    hi = np.minimum(hi, ny0 + band - 1)
    n = np.maximum(hi - lo + 1, 0)
    keep = n > 0
    tri, lo, n = tri[keep], lo[keep], n[keep]
    if len(tri) == 0:
        return
    t_idx = np.repeat(np.arange(len(tri)), n)
    row = lo.repeat(n) + (np.arange(n.sum()) - np.repeat(np.cumsum(n) - n, n))
    yc = (row + 0.5) * cell
    xl = np.full(len(row), np.inf)
    xr = np.full(len(row), -np.inf)
    T = tri[t_idx]
    for a, b in ((0, 1), (1, 2), (2, 0)):
        xa, ya = T[:, a, 0], T[:, a, 1]
        xb, yb = T[:, b, 0], T[:, b, 1]
        dy = yb - ya
        ok = (np.minimum(ya, yb) <= yc) & (yc <= np.maximum(ya, yb)) & (np.abs(dy) > 1e-9)
        with np.errstate(divide="ignore", invalid="ignore"):
            x = xa + (yc - ya) * (xb - xa) / np.where(ok, dy, 1.0)
        xl = np.where(ok, np.minimum(xl, x), xl)
        xr = np.where(ok, np.maximum(xr, x), xr)
    cl = np.ceil(xl / cell - 0.5 - 1e-6)
    cr = np.floor(xr / cell - 0.5 + 1e-6)
    good = np.isfinite(cl) & np.isfinite(cr) & (cr >= cl)
    row, cl, cr = row[good] - ny0, cl[good].astype(np.int64), cr[good].astype(np.int64)
    # Difference array with a margin either side for faces past the wrap.
    pad = 8
    diff = np.zeros((band, nx + 2 * pad + 1), np.int16)
    np.add.at(diff, (row, np.clip(cl + pad, 0, nx + 2 * pad)), 1)
    np.add.at(diff, (row, np.clip(cr + 1 + pad, 0, nx + 2 * pad)), -1)
    cover = np.cumsum(diff, axis=1)[:, :-1] > 0
    grid |= cover[:, pad:pad + nx]
    grid[:, :pad] |= cover[:, nx + pad:nx + 2 * pad]          # past the +X end
    grid[:, nx - pad:] |= cover[:, :pad]                       # before x = 0


def rasterise(world, manifest, cell=CELL, roads=False):
    """Green, river-island and water rasters at `cell` over rows 0 .. rows - 1; with `roads`, a
    fourth: the roads and their curbs (paths.py opens its paths toward them)."""
    m = manifest["map"]
    cx, cy = m["chunk_x"], m["chunk_y"]
    cols, rows = m["columns"], m["rows"]
    nx = int(round(m["width"] / cell))
    ny = int(round(m["height"] / cell))
    band = int(round(cy / cell))
    pal = manifest["materials"]
    park = np.array(rgb_bytes(pal["1"]), np.uint8)
    water = np.array(rgb_bytes(pal["4"]), np.uint8)
    road_rgb = [np.array(rgb_bytes(pal[k]), np.uint8) for k in ("2", "8")]

    green = np.zeros((ny, nx), bool)
    street = np.zeros((ny, nx), bool) if roads else None
    island = np.zeros((ny, nx), bool)
    wet = np.zeros((ny, nx), bool)
    by_row = {}
    for c in manifest["chunks"]:
        if 0 <= c["j"] < rows:
            by_row.setdefault(c["j"], []).append(c)
    for j in range(rows):
        ny0 = j * band
        g, isl, w, r = (np.zeros((band, nx), bool) for _ in range(4))
        for c in by_row.get(j, []):
            data = open(os.path.join(world, c["file"]), "rb").read()
            _, _, i, jj, ox, oy, nv, ni, _, _ = struct.unpack_from("<4sI2i2f4I", data, 0)
            v = np.frombuffer(data, VERTEX, nv, 40)
            idx = np.frombuffer(data, "<u4", ni, 40 + nv * VERTEX.itemsize).reshape(-1, 3)
            col = v["c"][idx[:, 0], :3]
            alpha = v["c"][idx[:, 0], 3]
            pos = v["p"][idx].astype(np.float64)
            pos[:, :, 0] += ox
            pos[:, :, 1] += oy
            # Hill grass is shaded per vertex and tagged by its alpha (hills.HILL_ALPHA).
            is_park = np.all(col == park, axis=1) | (alpha == HILL_ALPHA)
            is_water = np.all(col == water, axis=1)
            z = pos[:, :, 2].mean(axis=1)
            flat = np.abs(pos[:, :, 2].max(axis=1) - pos[:, :, 2].min(axis=1)) < 0.02
            # Islands are flat at their own height over the river; every other park
            # face is ground, sloping where hills.py has raised it.
            on_island = is_park & flat & (np.abs(z - ISLAND_Z) < 0.01)
            scan_triangles(pos[is_park & ~on_island][:, :, :2], nx, ny0, band, g, cell)
            scan_triangles(pos[on_island][:, :, :2], nx, ny0, band, isl, cell)
            scan_triangles(pos[is_water][:, :, :2], nx, ny0, band, w, cell)
            if roads:
                is_road = np.all(col == road_rgb[0], axis=1) | np.all(col == road_rgb[1], axis=1)
                scan_triangles(pos[is_road][:, :, :2], nx, ny0, band, r, cell)
        green[ny0:ny0 + band] = isl | (g & ~w)
        island[ny0:ny0 + band] = isl & w
        wet[ny0:ny0 + band] = w & ~isl
        if roads:
            street[ny0:ny0 + band] = r
    if roads:
        return green, island, wet, street
    return green, island, wet


def clear_mask(manifest, shape, cell=CELL):
    """Cells the manifest keeps clear: under the maglev lines, the stations' plots, and the strips'
    stadiums, fairs and zoos (whose models stand on flat ground; the zoo's enclosures are lawn)."""
    sites = [s["rect"] for s in manifest.get("features", {}).get("sites", ()) if s["kind"] != "park"]
    return rect_mask(list(manifest.get("maglev", {}).get("clear", ())) + sites, shape, cell)


def grove_rects(manifest):
    """The strips' parks: green that is neither forest nor ordinary park, planted from wood to meadow."""
    return [s["rect"] for s in manifest.get("features", {}).get("sites", ()) if s["kind"] == "park"]


def rect_mask(rects, shape, cell=CELL):
    """Cells touched by any of the rectangles x0, y0, x1, y1; x wraps."""
    out = np.zeros(shape, bool)
    ny, nx = shape
    for x0, y0, x1, y1 in rects:
        cols = np.arange(math.floor(x0 / cell), math.ceil(x1 / cell)) % nx
        out[max(0, math.floor(y0 / cell)):min(ny, math.ceil(y1 / cell)), cols] = True
    return out


# --------------------------------------------------------------------------- #
# 2. Green expanses: connected components, wrapping in x
# --------------------------------------------------------------------------- #
def bridge_gaps(green):
    """Fills single-cell gaps along x (rasterising slivers between green faces), wrapping."""
    return green | (np.roll(green, 1, axis=1) & np.roll(green, -1, axis=1))


def label_runs(mask):
    """Run-length components (4-connected, x wraps). Returns the runs as arrays
    (row, start, end) and a component label per run."""
    ny, nx = mask.shape
    padded = np.zeros((ny, nx + 2), np.int8)
    padded[:, 1:-1] = mask
    d = np.diff(padded, axis=1)
    sr, sc = np.nonzero(d == 1)
    er, ec = np.nonzero(d == -1)
    row, start, end = sr, sc, ec          # cells [start, end)
    order = np.lexsort((start, row))
    row, start, end = row[order], start[order], end[order]
    n = len(row)
    parent = np.arange(n)

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a

    pairs = []
    first = np.searchsorted(row, np.arange(ny + 1))
    for r in range(ny):
        a0, a1 = first[r], first[r + 1]
        if a1 > a0 and start[a0] == 0 and end[a1 - 1] == nx and a1 - 1 > a0:
            pairs.append(np.array([[a0, a1 - 1]]))          # the run across x = 0
        if r + 1 >= ny:
            continue
        b0, b1 = first[r + 1], first[r + 2]
        if a1 == a0 or b1 == b0:
            continue
        s_a, e_a = start[a0:a1], end[a0:a1]
        s_b, e_b = start[b0:b1], end[b0:b1]
        lo = np.searchsorted(e_a, s_b, side="right")
        hi = np.searchsorted(s_a, e_b, side="left")
        cnt = np.maximum(hi - lo, 0)
        if cnt.sum() == 0:
            continue
        bi = np.repeat(np.arange(b1 - b0), cnt)
        ai = np.repeat(lo, cnt) + (np.arange(cnt.sum()) - np.repeat(np.cumsum(cnt) - cnt, cnt))
        pairs.append(np.stack([ai + a0, bi + b0], axis=1))
    if pairs:
        for a, b in np.concatenate(pairs):
            ra, rb = find(a), find(b)
            if ra != rb:
                parent[max(ra, rb)] = min(ra, rb)
    labels = np.array([find(k) for k in range(n)])
    return row, start, end, labels


# --------------------------------------------------------------------------- #
# 3-4. Planting
# --------------------------------------------------------------------------- #
def edge_distance(green):
    """Cells to the nearest non-green cell (4-neighbour erosions), capped."""
    dist = np.zeros(green.shape, np.uint8)
    e = green.copy()
    for k in range(DIST_CAP):
        dist += e
        up = np.zeros_like(e); up[1:] = e[:-1]
        dn = np.zeros_like(e); dn[:-1] = e[1:]
        e = e & np.roll(e, 1, axis=1) & np.roll(e, -1, axis=1) & up & dn
    return dist


def value_noise(x, y, seed, map_w, wavelength):
    """Smooth [0, 1) noise on a lattice that tiles the circumference exactly."""
    nxl = max(1, int(round(map_w / wavelength)))
    sx = map_w / nxl
    gx, gy = x / sx, y / wavelength
    ix, iy = np.floor(gx).astype(np.int64), np.floor(gy).astype(np.int64)
    fx, fy = gx - ix, gy - iy
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)

    def h(i, j):
        v = ((i % nxl) * 73856093) ^ (j * 19349663) ^ (seed * 83492791)
        v = (v ^ (v >> 13)) * 0x5BD1E995
        return ((v ^ (v >> 15)) & 0xFFFF) / 65536.0

    a, b = h(ix, iy), h(ix + 1, iy)
    c, d = h(ix, iy + 1), h(ix + 1, iy + 1)
    return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy


def jittered(rng, x0, y0, x1, y1, step):
    """One uniformly random point per step x step cell over the box."""
    nx = int(math.ceil((x1 - x0) / step))
    ny = int(math.ceil((y1 - y0) / step))
    gx, gy = np.meshgrid(np.arange(nx), np.arange(ny))
    px = x0 + (gx.ravel() + rng.random(gx.size)) * step
    py = y0 + (gy.ravel() + rng.random(gy.size)) * step
    return px, py, gx.ravel(), gy.ravel(), nx, ny


def separate(x, y, r, gap, width):
    """Which trees to keep so that no two trunks (collider radius r) leave less than
    gap between them: of each pair too close, the later one goes. x wraps at width."""
    keep = np.ones(len(x), bool)
    if len(x) < 2:
        return keep
    reach = 2.0 * r.max() + gap                  # the farthest apart a close pair can be
    ncx = max(3, int(width // reach))
    ix = np.floor(x / (width / ncx)).astype(np.int64) % ncx
    iy = np.floor((y - y.min()) / reach).astype(np.int64)
    key = iy * ncx + ix
    order = np.argsort(key, kind="stable")
    sorted_key = key[order]
    for dx, dy in ((0, 0), (1, 0), (-1, 1), (0, 1), (1, 1)):   # each neighbouring pair once
        nk = (iy + dy) * ncx + (ix + dx) % ncx
        lo = np.searchsorted(sorted_key, nk, "left")
        span = np.searchsorted(sorted_key, nk, "right") - lo
        for t in range(int(span.max())):
            p = np.nonzero(span > t)[0]
            q = order[lo[p] + t]
            if dx == 0 and dy == 0:
                p, q = p[p < q], q[p < q]
            ddx = x[p] - x[q]
            ddx -= width * np.round(ddx / width)
            close = np.hypot(ddx, y[p] - y[q]) < r[p] + r[q] + gap
            keep[np.maximum(p[close], q[close])] = False
    return keep


def plant(green, island, forest_mask, dist, manifest, seed, keepout=None, groves=None):
    """Both settings, one 500 m band of chunk rows at a time (the whole map at forest
    density is tens of millions of candidates). Returns one dict per setting."""
    m = manifest["map"]
    W, H, band_h = m["width"], m["height"], m["chunk_y"]
    nx, ny = green.shape[1], green.shape[0]
    S = len(SPECIES)
    crown = np.array([s.crown_radius for s in SPECIES])
    trunk = np.array([s.trunk_radius for s in SPECIES])
    bands = int(round(H / band_h))
    out = []

    def cells(px, py):
        ix = np.floor(px / CELL).astype(np.int64) % nx
        iy = np.clip(np.floor(py / CELL).astype(np.int64), 0, ny - 1)
        return iy, ix

    def band_trees(k, setting_id, band, step, area_mask, base_w):
        rng = np.random.default_rng([seed, setting_id, band, k])
        y0 = band * band_h
        px, py, _, _, _, _ = jittered(rng, 0.0, y0, W, y0 + band_h, step)
        # The grid's last row and column overrun the band and the circumference: drop
        # what falls past them, which leaves the density exactly uniform. (Wrapping x
        # instead would double it in a sliver at x = 0.)
        inside = (py < y0 + band_h) & (px < W)
        iy, ix = cells(px, py)
        keep = inside & area_mask[iy, ix] & (dist[iy, ix] > EDGE_CELLS)
        if keepout is not None:
            # Off the paths, the benches and the clearings. The density is aimed at the whole
            # setting's area all the same, so the rest grows a little thicker to make it up.
            keep[keep] &= ~keepout.blocked(px[keep], py[keep])
        sel = np.nonzero(keep)[0]
        sp = np.zeros(len(px), np.int64)
        scale = np.ones(len(px))
        if len(sel):
            qx, qy = px[sel], py[sel]
            # Species: weights times slow per-species noise, so trees grow in stands.
            noise = np.stack([value_noise(qx, qy, seed + 101 * (s + 1), W, STAND_WAVELENGTH)
                              for s in range(S)], 1)
            w = base_w[None, :] * (0.08 + 2.0 * noise ** 2)
            # Crowns that fit: a tree near the edge of its green can't be one that
            # would stand in the road.
            allow = dist[iy[sel], ix[sel]] * CELL + CROWN_OVERHANG
            w = np.where((crown[None, :] * 0.75) <= allow[:, None], w, 0.0)
            tot = w.sum(axis=1)
            cum = np.cumsum(w, axis=1) / np.maximum(tot, 1e-12)[:, None]
            s_sel = np.minimum((rng.random(len(sel))[:, None] > cum).sum(axis=1), S - 1)
            sc = np.clip(rng.normal(1.0, 0.11, len(sel)), 0.78, 1.25)
            sp[sel] = s_sel
            scale[sel] = np.minimum(sc, allow / crown[s_sel])
            keep[sel[tot <= 0]] = False
        return px[keep], py[keep], sp[keep], scale[keep]

    if groves is None:
        groves = np.zeros_like(forest_mask)
    for setting_id, (setting, step, weights) in enumerate(
            (("forest", FOREST_SPACING, [s.forest_weight for s in SPECIES]),
             ("park", PARK_SPACING, [s.park_weight for s in SPECIES]),
             ("grove", GROVE_SPACING, [s.forest_weight + s.park_weight for s in SPECIES]))):
        base_w = np.array(weights, float)
        area_mask = {"forest": forest_mask, "park": green & ~forest_mask & ~groves, "grove": groves}[setting]
        area = area_mask.sum() * CELL * CELL
        if area == 0:
            continue
        rows = sorted({int(r) // int(round(band_h / CELL)) for r in np.nonzero(area_mask.any(axis=1))[0]})
        # Aim the density at one per step^2 over the whole setting's green, though
        # trunks keep EDGE_CELLS off the edge and some are thinned: start from the
        # eligible fraction, then correct once for what thinning took.
        eligible = (area_mask & (dist > EDGE_CELLS)).sum() * CELL * CELL
        step_eff = step * math.sqrt(eligible / area)
        want = area / (step * step)
        for attempt in range(2):
            got = [band_trees(attempt, setting_id, b, step_eff, area_mask, base_w) for b in rows]
            px, py, sp, scale = (np.concatenate([g[k] for g in got]) for k in range(4))
            # Thinned over the whole setting at once, so pairs across band edges count.
            keep = separate(px, py, trunk[sp] * scale * TRUNK_MARGIN, WALK_GAP, W)
            n = int(keep.sum())
            if attempt == 0 and n:
                step_eff *= math.sqrt(n / want)
        if setting == "grove":
            # From thick wood to open meadow: kept with a chance rising steeply with slow noise, so
            # about a third of it is bare lawn and a quarter close wood.
            n = value_noise(px, py, seed + 7, W, GROVE_WAVELENGTH)
            t = np.clip((n - 0.3) / 0.5, 0.0, 1.0)
            keep &= np.random.default_rng([seed, 77]).random(len(px)) < t * t * (3 - 2 * t)
        px, py, sp, scale = px[keep], py[keep], sp[keep], scale[keep]
        iy, ix = cells(px, py)
        out.append(dict(setting=setting, x=px, y=py, species=sp, scale=scale,
                        island=island[iy, ix], area=area))
    return out


def write(world, manifest, plantings, seed, ground_z):
    m = manifest["map"]
    cx, cy = m["chunk_x"], m["chunk_y"]
    cols, rows = m["columns"], m["rows"]
    nx = int(round(m["width"] / CELL))
    ny = int(round(m["height"] / CELL))
    px = np.mod(np.concatenate([p["x"] for p in plantings]), m["width"])
    py = np.concatenate([p["y"] for p in plantings])
    sp = np.concatenate([p["species"] for p in plantings]).astype(np.uint8)
    sc = np.concatenate([p["scale"] for p in plantings])
    isl = np.concatenate([p["island"] for p in plantings])
    pz = np.where(isl, ISLAND_Z, ground_z(px, py))
    rng = np.random.default_rng(seed + 1)
    rot = rng.integers(0, 65536, len(px), dtype=np.uint16)
    i = np.floor(px / cx).astype(np.int64) % cols
    j = np.clip(np.floor(py / cy).astype(np.int64), 0, rows - 1)
    chunk = j * cols + i
    order = np.lexsort((py, px, chunk))
    px, py, pz, sp, sc, rot, i, j, chunk, isl = (a[order] for a in (px, py, pz, sp, sc, rot, i, j, chunk, isl))
    ux = np.clip(np.round((px / cx - i + 0.0) * 65535), 0, 65535).astype(np.uint16)
    uy = np.clip(np.round((py / cy - j + 0.0) * 65535), 0, 65535).astype(np.uint16)
    kind = sp | (isl.astype(np.uint8) << 7)
    scale_b = np.clip(np.round((sc - 0.5) * 255), 0, 255).astype(np.uint8)
    offsets = np.zeros(cols * rows + 1, np.uint32)
    np.add.at(offsets, chunk + 1, 1)
    offsets = np.cumsum(offsets).astype(np.uint32)

    rec = np.zeros(len(px), np.dtype([("x", "<u2"), ("y", "<u2"), ("kind", "u1"), ("sc", "u1"),
                                      ("rot", "<u2"), ("z", "<u2")]))
    assert rec.dtype.itemsize == 10
    rec["x"], rec["y"], rec["kind"], rec["sc"], rec["rot"] = ux, uy, kind, scale_b, rot
    rec["z"] = np.clip(np.round(pz * 100.0), 0, 65535).astype(np.uint16)
    path = os.path.join(world, "trees.bin")
    with open(path, "wb") as fh:
        fh.write(b"TREE" + struct.pack("<5I", VERSION, len(SPECIES), cols, rows, len(px)))
        fh.write(offsets.astype("<u4").tobytes())
        fh.write(rec.tobytes())
    return path, len(px), np.bincount(sp, minlength=len(SPECIES))


def classify(manifest, green):
    """Which green is forest and which park, as the planting and paths.py both see it. Returns a
    dict: joined (the green with one-cell gaps bridged, less what the maglev keeps clear), planned
    (the forests between the factories), forest (every forest cell), and the expanses' runs, labels
    and sizes, with which became forest, for the report."""
    joined = bridge_gaps(green) & ~clear_mask(manifest, green.shape)
    # The forests between the factories are the generator's, and don't count among the expanses.
    planned = rect_mask(manifest.get("forests", ()), green.shape) & joined
    # The strips' parks are planted their own way (plant()), so they aren't expanses either.
    groves = rect_mask(grove_rects(manifest), green.shape) & joined
    row, start, end, labels = label_runs(joined & ~planned & ~groves)
    sizes = np.bincount(labels, weights=(end - start).astype(np.float64)) * CELL * CELL
    roots = np.nonzero(sizes)[0]
    biggest = roots[np.argsort(-sizes[roots])][:FORESTS]
    # Every expanse in the strips within green_border of the ends (the mountains are
    # slate, so that is the strip in front of them), and the largest still first.
    m = manifest["map"]
    border = m.get("green_border", 1000.0)
    in_strip = ((row + 1) * CELL <= border) | (row * CELL >= m["height"] - border)
    strip = np.setdiff1d(np.unique(labels[in_strip]), biggest)
    strip = strip[np.argsort(-sizes[strip])]
    forests_at = np.concatenate([biggest, strip])
    forest_mask = planned.copy()
    sel = np.isin(labels, forests_at)
    for r, s, e in zip(row[sel], start[sel], end[sel]):
        forest_mask[r, s:e] = True
    forest_mask &= joined
    return dict(joined=joined, planned=planned, forest=forest_mask, groves=groves, row=row, start=start, end=end,
                labels=labels, sizes=sizes, roots=roots, biggest=biggest, strip=strip, forests_at=forests_at)


class KeepOut:
    """Where paths.py wants no trees: its paths (with room either side), the benches, and the
    clearings. Empty if paths.npz isn't there."""

    def __init__(self, keys=None, cell=1.0, nx=1, clearings=None):
        self.keys = np.zeros(0, np.int64) if keys is None else keys
        self.cell, self.nx = cell, nx
        self.clearings = np.zeros((0, 3)) if clearings is None else clearings

    @staticmethod
    def load(path, manifest):
        if not os.path.exists(path):
            return KeepOut()
        d = np.load(path)
        return KeepOut(d["keys"], float(d["key_cell"]), int(d["key_nx"]), d["clearings"])

    def blocked(self, x, y):
        out = np.zeros(len(x), bool)
        if len(self.keys) and len(x):
            k = (np.floor(y / self.cell).astype(np.int64) * self.nx
                 + np.floor(x / self.cell).astype(np.int64) % self.nx)
            at = np.minimum(np.searchsorted(self.keys, k), len(self.keys) - 1)
            out |= self.keys[at] == k
        if len(self.clearings) and len(x):
            y0, y1 = y.min(), y.max()
            for cx_, cy_, r in self.clearings[(self.clearings[:, 1] > y0 - 50) & (self.clearings[:, 1] < y1 + 50)]:
                dx = x - cx_
                dx -= self.width * np.round(dx / self.width)
                out |= dx * dx + (y - cy_) ** 2 < r * r
        return out

    @property
    def width(self):
        return self.nx * self.cell


def place(world, report=False, seed=None):
    t0 = time.time()
    manifest_path = os.path.join(world, "manifest.json")
    manifest = json.load(open(manifest_path))
    if seed is None:
        try:
            import paris_city
            seed = paris_city.SEED
        except Exception:
            seed = 7
    seed = int(seed) * 1000003 + SEED_SALT

    green, island, wet = rasterise(world, manifest)
    t1 = time.time()
    c = classify(manifest, green)
    joined, planned, forest_mask = c["joined"], c["planned"], c["forest"]
    row, start, end, labels, sizes = c["row"], c["start"], c["end"], c["labels"], c["sizes"]
    roots, biggest, strip, forests_at = c["roots"], c["biggest"], c["strip"], c["forests_at"]
    t2 = time.time()

    dist = edge_distance(joined)
    keepout = KeepOut.load(os.path.join(world, "paths.npz"), manifest)
    plantings = plant(joined, island, forest_mask, dist, manifest, seed, keepout, c["groves"])
    # And those of the cathedrals' closes and over the riverwalks, which stand in the paving.
    import cathedrals
    import riverwalk
    closes = cathedrals.left(world, "trees") + riverwalk.left(world, "trees")
    if closes:
        index = {s.name: k for k, s in enumerate(SPECIES)}
        plantings.append(dict(setting="closes", area=0.0, x=np.array([t[0] for t in closes]), y=np.array([t[1] for t in closes]),
                              species=np.array([index[t[2]] for t in closes]), scale=np.array([t[3] for t in closes]),
                              island=np.zeros(len(closes), bool)))
    hills_path = os.path.join(world, "hills.npz")
    if os.path.exists(hills_path):
        import hills                     # here: hills.py imports this module
        field = hills.HillField.load(hills_path)
        ground_z = field.surface_z
    else:
        def ground_z(x, y):
            return np.zeros(np.shape(x))
    path, count, per_species = write(world, manifest, plantings, seed, ground_z)
    t3 = time.time()

    # Describe the forests: area, trees, where.
    forests = []
    for root in forests_at:
        sel = labels == root
        r, s, e = row[sel], start[sel], end[sel]
        mid_y = (np.average(r, weights=e - s) + 0.5) * CELL
        forests.append(dict(area_km2=round(float(sizes[root]) / 1e6, 3),
                            y_range=[round(float(r.min() * CELL), 1), round(float((r.max() + 1) * CELL), 1)],
                            centre_y=round(float(mid_y), 1)))
    for x0, y0, x1, y1 in manifest.get("forests", ()):
        area = (planned & rect_mask([(x0, y0, x1, y1)], green.shape)).sum() * CELL * CELL
        forests.append(dict(area_km2=round(float(area) / 1e6, 3), y_range=[y0, y1],
                            centre_y=round((y0 + y1) / 2.0, 1)))
    stats = {p["setting"]: dict(trees=int(len(p["x"])), area_km2=round(float(p["area"]) / 1e6, 3))
             for p in plantings}
    for setting, st in stats.items():
        st["m2_per_tree"] = round(st["area_km2"] * 1e6 / max(st["trees"], 1), 1)

    manifest["trees"] = dict(
        file="trees.bin", version=VERSION, count=int(count), island_z=ISLAND_Z,
        park_spacing=PARK_SPACING, forest_spacing=FOREST_SPACING, forests=forests, settings=stats,
        species=[dict(name=s.name, label=s.label, height=s.height, crown_radius=s.crown_radius,
                      crown_base=s.crown_base, trunk_radius=s.trunk_radius,
                      collision_height=s.collider_height, shadow=s.shadow,
                      count=int(per_species[k])) for k, s in enumerate(SPECIES)])
    with open(manifest_path, "w") as fh:
        json.dump(manifest, fh, indent=1)

    green_km2 = joined.sum() * CELL * CELL / 1e6
    print(f"trees: {count} in {green_km2:.1f} km^2 of green ({t3 - t0:.1f} s: raster {t1 - t0:.1f}, "
          f"expanses {t2 - t1:.1f}, planting {t3 - t2:.1f})")
    for setting, st in stats.items():
        print(f"  {setting:6s} {st['trees']:8d} trees over {st['area_km2']:7.2f} km^2, "
              f"one per {st['m2_per_tree']:.0f} m^2")
    for f_ in forests[:FORESTS]:
        print(f"  forest {f_['area_km2']:.2f} km^2 at y {f_['y_range'][0]:.0f}-{f_['y_range'][1]:.0f}")
    if len(strip):
        print(f"  forest {sum(f_['area_km2'] for f_ in forests[FORESTS:len(forests_at)]):.2f} km^2 more in "
              f"{len(strip)} pieces of the end strips cut off from the rest")
    if len(forests) > len(forests_at):
        print(f"  forest {sum(f_['area_km2'] for f_ in forests[len(forests_at):]):.2f} km^2 between the factories, "
              f"in {len(forests) - len(forests_at)}")
    if report:
        top = roots[np.argsort(-sizes[roots])][:10]
        print("  largest expanses (km^2):", ", ".join(f"{sizes[r] / 1e6:.2f}" for r in top))
        print("  per species:", ", ".join(f"{s.name} {int(per_species[k])}" for k, s in enumerate(SPECIES)))
    return count


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--world", default=cylinder.world_dir())
    ap.add_argument("--report", action="store_true")
    a = ap.parse_args()
    place(os.path.abspath(a.world), report=a.report)


if __name__ == "__main__":
    main()
