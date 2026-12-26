"""
hills.py  --  roll the large green expanses of an exported world into gentle hills.

    python3 hills.py --world ../world [--report] [--jobs N]

Runs on the exported chunks, like place_trees.py and resolve_overlaps.py, so it sees
the finished world rather than one tile of it and can't leave a seam where two tiles
meet. export_chunks.py runs it after --all and --ends, before planting the trees
(which stand on the hills). Rerunning it is safe: it rebuilds the hills from the
green's outline, which it never changes.

1. Green, rasterised at CELL from the terrain: ground-level park faces (not river
   islands), minus wherever water lies over them. The mountains count as edge.
2. Where the hills may rise. The green is blurred (three box passes, about a Gaussian
   of BLUR_SIGMA): deep inside a large expanse the blur is 1, at a straight edge 0.5,
   and in a strip much narrower than the blur it never gets far above 0.5. The
   amplitude ramps from 0 at BLUR_LO to 1 at BLUR_HI of that, so parks under ~200 m
   across stay flat and a large one has its full hills ~230 m in from its edge. It is
   also held at exactly 0 within EDGE_ZERO of anything that isn't green, rising to 1
   by EDGE_FULL, so the hills meet roads, plots and the river at the city's own level,
   and a small hole in a large expanse (a plot, a platform) sits in a gentle hollow.
3. Height on the lattice of the mountains' heightfield (columns every CURVE_STRIP,
   rows every MOUNTAIN_GRID_Y; both divide a chunk exactly, and the columns are the
   engine's curvature strips, so no hill face is cut again at load): HEIGHT times
   smooth noise sampled on the cylinder (so it wraps), times the amplitude.
4. Each chunk with hills: every lattice cell with a raised corner becomes two
   smooth-shaded triangles (split on the flatter diagonal, normals from the field).
   EDGE_ZERO is wider than a cell, so those cells lie well inside the green and their
   outer corners are all at ground level. The park faces around them are
   re-triangulated flat, keeping every vertex the old faces had on their outline, so
   the neighbouring faces still meet them edge to edge.
5. The column lights the floor from straight overhead, so a 10-degree slope is only
   1.5% darker: the relief has to show in the grass. Each hill vertex's colour is
   the park's, lighter and yellower on crests and high ground, darker and lusher in
   hollows (from the field's curvature and height), fading to the park's own colour
   where the hills meet level ground. Its alpha is HILL_ALPHA rather than 255, which
   is how the tools (this pass, place_trees.py) and the engine (which draws
   grass on it) still know it for park.

Writes the chunks in place, hills.npz beside them (the lattice heights, for
place_trees.py to stand trees on), and a "hills" block into manifest.json.
"""

import argparse
import json
import math
import multiprocessing as mp
import os
import struct
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cylinder  # noqa: E402
import paris_city as pc  # noqa: E402
import place_trees  # noqa: E402

CELL = 5.0                  # raster cell, m
HEIGHT = pc.setting("hills.height", 20.0, 0.0, 45.0)               # m: the highest a hill rises above the city's level
BREADTH = pc.setting("hills.breadth", 1.0, 0.6, 2.5)      # how much broader (and so gentler) than the first cylinder's
WAVELENGTHS = tuple(BREADTH * v for v in (1000.0, 470.0, 220.0))    # noise octaves, m
AMPLITUDES = (1.0, 0.5, 0.22)
NOISE_LO, NOISE_HI = -0.42, 0.42       # noise mapped onto 0 .. HEIGHT between these
BLUR_SIGMA = 100.0          # m, how far the green is blurred to judge an expanse's size
# The ramp starts where a straight edge's blur is at EDGE_ZERO in from it (0.69), so the
# hills begin gently right where the flat band ends rather than rising out of it.
BLUR_LO, BLUR_HI = 0.69, 0.99
CREST_TINT = (0.07, 0.05, 0.015)        # added to the park colour at full crest, taken in a hollow
CURVATURE_GAIN = 1200.0     # per (1/m): a crest's -Laplacian to tint, 1 at ~8e-4 /m
HEIGHT_TINT = 0.3           # of the tint at the full HEIGHT, on top of curvature
HILL_ALPHA = 254            # vertex alpha marking shaded park (the hills)
EDGE_ZERO = 50.0            # m: no rise this close to anything that isn't green
EDGE_FULL = 200.0           # m: the edge no longer holds the hills down (a 20 m hill over
                            # the 150 m between is ~11 degrees at its steepest)
SEED_SALT = 0x4117

STRIP = pc.CURVE_STRIP      # 502 / 21 m: lattice columns
ROW = pc.MOUNTAIN_GRID_Y    # 12.5 m: lattice rows
VERTEX = place_trees.VERTEX
ISLAND_Z = place_trees.ISLAND_Z


def smoothstep(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


# --------------------------------------------------------------------------- #
# 1-2. Green and the amplitude field, on the raster
# --------------------------------------------------------------------------- #
def box_blur(a, r):
    """Mean over a (2r + 1)^2 box, x wrapping, rows beyond the raster counting as 0."""
    w = 2 * r + 1
    ny, nx = a.shape
    ext = np.concatenate([a[:, nx - r - 1:], a, a[:, :r]], axis=1)
    c = np.cumsum(ext, axis=1)
    a = (c[:, w:] - c[:, :-w]) / w
    ext = np.concatenate([np.zeros((r + 1, nx)), a, np.zeros((r, nx))], axis=0)
    c = np.cumsum(ext, axis=0)
    return (c[w:] - c[:-w]) / w


def chebyshev_distance(mask, cap):
    """Square erosions survived, capped: a cell's centre is at least (d - 0.5) cells
    from anything outside the mask, in any direction."""
    d = np.zeros(mask.shape, np.uint8)
    e = mask.copy()
    for _ in range(cap):
        d += e
        e = e & np.roll(e, 1, axis=1) & np.roll(e, -1, axis=1)
        up = np.zeros_like(e)
        up[1:] = e[:-1]
        dn = np.zeros_like(e)
        dn[:-1] = e[1:]
        e = e & up & dn
    return d


def amplitude_raster(green):
    """0 .. 1 per cell: how far hills may rise there."""
    g = green.astype(np.float64)
    r = int(round(BLUR_SIGMA / CELL))          # three passes of width 2r + 1: sigma ~ r cells
    b = g
    for _ in range(3):
        b = box_blur(b, r)
    taper = smoothstep(BLUR_LO, BLUR_HI, b)
    d = chebyshev_distance(green, int(math.ceil(EDGE_FULL / CELL)) + 2)
    edge = smoothstep(EDGE_ZERO, EDGE_FULL, (d.astype(np.float64) - 0.5) * CELL)
    return (taper * edge * green).astype(np.float32)


def sample(raster, x, y):
    """Bilinear sample at map positions, x wrapping, clamped at the ends."""
    ny, nx = raster.shape
    u, v = x / CELL - 0.5, y / CELL - 0.5
    u0, v0 = np.floor(u), np.floor(v)
    fu, fv = u - u0, v - v0
    i0 = u0.astype(np.int64) % nx
    i1 = (i0 + 1) % nx
    j0 = np.clip(v0.astype(np.int64), 0, ny - 1)
    j1 = np.clip(j0 + 1, 0, ny - 1)
    top = raster[j0, i0] * (1 - fu) + raster[j0, i1] * fu
    bot = raster[j1, i0] * (1 - fu) + raster[j1, i1] * fu
    return top * (1 - fv) + bot * fv


# --------------------------------------------------------------------------- #
# 3. Heights on the lattice
# --------------------------------------------------------------------------- #
def hill_noise(X, Y, seed):
    """Smooth 0 .. 1 noise on the cylinder (sampled in 3-D, so it wraps exactly)."""
    R = pc.CYL_RADIUS
    th = X / R
    P = np.stack([R * np.cos(th), R * np.sin(th), Y], -1)
    total = np.zeros(X.shape)
    for o, (lam, amp) in enumerate(zip(WAVELENGTHS, AMPLITUDES)):
        total += amp * pc.gradient_noise3(P / lam + 31.7 * o, seed + o)
    total /= sum(AMPLITUDES)
    return smoothstep(NOISE_LO, NOISE_HI, total)


class HillField:
    """Heights at the lattice nodes, rows 0 .. map_h / ROW, columns 0 .. map_w / STRIP
    (the last column is the first again), and the surface they make."""

    def __init__(self, h):
        self.h = h.astype(np.float32)
        self.rows, self.cols = self.h.shape

    @staticmethod
    def build(amp_raster, map_w, map_h, seed):
        cols = int(round(map_w / STRIP))
        rows = int(round(map_h / ROW)) + 1
        xs = np.arange(cols) * STRIP
        ys = np.arange(rows) * ROW
        X, Y = np.meshgrid(xs, ys)
        a = sample(amp_raster, X, Y)
        h = np.zeros(X.shape)
        on = a > 1e-4
        h[on] = HEIGHT * hill_noise(X[on], Y[on], seed) * a[on]
        h[h < 0.01] = 0.0       # under a centimetre is level: a cell is a hill or it isn't
        return HillField(h)

    def normals(self):
        """Unit normals at the nodes, from central differences (x wrapping)."""
        h = self.h.astype(np.float64)
        dhdx = (np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) / (2.0 * STRIP)
        dhdy = np.gradient(h, ROW, axis=0)
        # Map x shrinks to (R - h) / R real metres; the normal wants the real slope.
        scale = pc.CYL_RADIUS / (pc.CYL_RADIUS - h)
        n = np.stack([-dhdx * scale, -dhdy, np.ones_like(h)], -1)
        return (n / np.linalg.norm(n, axis=-1, keepdims=True)).astype(np.float32)

    def tints(self):
        """-1 .. 1 at the nodes: how far toward a hollow (-1) or a crest (+1) the grass
        is shaded; 0 at ground level, so the hills meet level park in its own colour."""
        h = self.h.astype(np.float64)
        up = np.vstack([h[1:], h[-1:]])
        dn = np.vstack([h[:1], h[:-1]])
        lap = ((np.roll(h, -1, axis=1) + np.roll(h, 1, axis=1) - 2 * h) / (STRIP * STRIP)
               + (up + dn - 2 * h) / (ROW * ROW))
        s = np.clip(-lap * CURVATURE_GAIN + HEIGHT_TINT * h / max(HEIGHT, 1e-6), -1.0, 1.0)
        return (s * smoothstep(0.0, 3.0, h)).astype(np.float32)

    def node(self, l, k):
        return self.h[np.clip(l, 0, self.rows - 1), k % self.cols]

    def surface_z(self, x, y):
        """Height of the meshed surface at map positions (0 off the hills): the same
        two triangles per cell, split on the same diagonal, as the chunks carry."""
        x = np.mod(np.asarray(x, np.float64), self.cols * STRIP)
        y = np.asarray(y, np.float64)
        gx, gy = x / STRIP, y / ROW
        k, l = np.floor(gx).astype(np.int64), np.floor(gy).astype(np.int64)
        fx, fy = gx - k, gy - l
        h00, h10 = self.node(l, k), self.node(l, k + 1)
        h01, h11 = self.node(l + 1, k), self.node(l + 1, k + 1)
        main = np.abs(h00 - h11) <= np.abs(h10 - h01)      # split 00-11, else 10-01
        # Diagonal 00-11: below it (fx >= fy) the triangle 00-10-11, above 00-11-01.
        z_a = np.where(fx >= fy, h00 + fx * (h10 - h00) + fy * (h11 - h10),
                       h00 + fx * (h11 - h01) + fy * (h01 - h00))
        # Diagonal 10-01: fx + fy <= 1 is 00-10-01, beyond it 10-11-01.
        z_b = np.where(fx + fy <= 1.0, h00 + fx * (h10 - h00) + fy * (h01 - h00),
                       h11 + (1 - fx) * (h01 - h11) + (1 - fy) * (h10 - h11))
        return np.where(main, z_a, z_b)

    def save(self, path):
        np.savez_compressed(path, h=self.h, strip=STRIP, row=ROW)

    @staticmethod
    def load(path):
        d = np.load(path)
        if abs(float(d["strip"]) - STRIP) > 1e-9 or abs(float(d["row"]) - ROW) > 1e-9:
            raise ValueError(f"{path} was made on another lattice")
        return HillField(d["h"])


# --------------------------------------------------------------------------- #
# 4. Meshing, per chunk
# --------------------------------------------------------------------------- #
def insert_points(ring, pts, tol=1e-5):
    """Ring coordinates (closed, (n + 1, 2)) with every point of pts that lies on one of
    its segments inserted in order along it."""
    out = []
    a, b = ring[:-1], ring[1:]
    for s in range(len(a)):
        out.append(a[s])
        d = b[s] - a[s]
        L2 = float(d @ d)
        if L2 < 1e-18:
            continue
        rel = pts - a[s]
        t = rel @ d / L2
        perp = np.abs(rel[:, 0] * d[1] - rel[:, 1] * d[0]) / math.sqrt(L2)
        on = (perp < tol) & (t > 1e-9) & (t < 1 - 1e-9)
        if on.any():
            for q in pts[on][np.argsort(t[on])]:
                if np.abs(q - out[-1]).max() > 1e-7:
                    out.append(q)
    out.append(ring[-1])
    return np.array(out)


def flat_faces(geom, keep_pts):
    """Triangles (T, 3, 2) covering a flat (multi)polygon: cut into the engine's
    curvature strips (as the exporter does), every keep_pts point lying on an outline
    made a vertex, then constrained-Delaunay triangulated."""
    import shapely
    from shapely.geometry import Polygon, box
    tris = []
    for poly in pc._polygons(geom):
        x0, y0, x1, y1 = poly.bounds
        k0, k1 = math.floor(x0 / STRIP + 1e-9), math.ceil(x1 / STRIP - 1e-9)
        pieces = []
        if k1 - k0 <= 1:
            pieces.append(poly)
        else:
            for k in range(k0, k1):
                strip = box(k * STRIP, y0 - 1.0, (k + 1) * STRIP, y1 + 1.0)
                pieces += pc._polygons(poly.intersection(strip))
        for piece in pieces:
            if piece.area < 1e-3:
                continue
            bx0, by0, bx1, by1 = piece.bounds
            near = keep_pts[(keep_pts[:, 0] > bx0 - 1e-3) & (keep_pts[:, 0] < bx1 + 1e-3)
                            & (keep_pts[:, 1] > by0 - 1e-3) & (keep_pts[:, 1] < by1 + 1e-3)]
            shell = insert_points(np.asarray(piece.exterior.coords), near)
            holes = [insert_points(np.asarray(h.coords), near) for h in piece.interiors]
            piece = Polygon(shell, holes)
            if not piece.is_valid:
                piece = piece.buffer(0)
            for t in pc._polygons(shapely.constrained_delaunay_triangles(piece)):
                p = np.asarray(t.exterior.coords)[:3]
                a = 0.5 * ((p[1, 0] - p[0, 0]) * (p[2, 1] - p[0, 1])
                           - (p[2, 0] - p[0, 0]) * (p[1, 1] - p[0, 1]))
                if abs(a) < 1e-6:
                    continue
                tris.append(p if a > 0 else p[::-1])
    return np.array(tris).reshape(-1, 3, 2)


_FIELD = None


def _init_worker(h, n, tint, park_rgba, water_rgba):
    global _FIELD
    _FIELD = (HillField(h), n, tint, park_rgba, water_rgba)


def remesh_chunk(job):
    """Rewrites one chunk with its hills. Returns (file, vertices, triangles, hill
    cells, warning) or None if the chunk has no hills."""
    import shapely
    from shapely.geometry import box
    path, i, j, chunk_x, chunk_y = job
    field, normals, tints, park_rgba, water_rgba = _FIELD
    per_x = int(round(chunk_x / STRIP))
    per_y = int(round(chunk_y / ROW))
    k0, l0 = i * per_x, j * per_y
    ks = np.arange(k0, k0 + per_x + 1)
    ls = np.arange(l0, l0 + per_y + 1)
    if l0 < 0 or l0 + per_y >= field.rows:
        return None
    hs = field.h[l0:l0 + per_y + 1][:, ks % field.cols]
    cell = (hs[:-1, :-1] > 0) | (hs[1:, :-1] > 0) | (hs[:-1, 1:] > 0) | (hs[1:, 1:] > 0)
    data = open(path, "rb").read()
    _, ver, ci, cj, ox, oy, nv, ni, nb, nm = struct.unpack_from("<4sI2i2f4I", data, 0)
    v = np.frombuffer(data, VERTEX, nv, 40)
    idx = np.frombuffer(data, "<u4", ni, 40 + nv * VERTEX.itemsize).reshape(-1, 3)
    tail = data[40 + nv * VERTEX.itemsize + ni * 4:]

    col = v["c"][idx[:, 0]]
    pos = v["p"][idx].astype(np.float64)
    pos[:, :, 0] += ox
    pos[:, :, 1] += oy
    is_park = np.all(col[:, :3] == park_rgba[:3], axis=1) | (col[:, 3] == HILL_ALPHA)
    zspan = pos[:, :, 2].max(axis=1) - pos[:, :, 2].min(axis=1)
    raised = np.abs(pos[:, :, 2]).max(axis=1) > 1e-4
    island = is_park & (zspan < 0.02) & (np.abs(pos[:, :, 2].mean(axis=1) - ISLAND_Z) < 0.01)
    if island.any():
        # Islands lie over the river; anything else at their height is a hill face.
        is_water = np.all(col[:, :3] == water_rgba[:3], axis=1)
        wet = shapely.union_all(shapely.polygons(pos[is_water][:, :, :2]))
        island[island] = shapely.contains_xy(wet, *pos[island][:, :, :2].mean(axis=1).T)
    ground = np.nonzero(is_park & ~island)[0]
    if not cell.any() and not raised[ground].any():
        return None             # no hills now, and none left over from an earlier run

    # The x of a chunk's last lattice column is its edge, exactly as the exporter has it.
    def lattice_x(k):
        return np.where(k == k0 + per_x, (i + 1) * chunk_x, k * STRIP)

    cells_l, cells_k = np.nonzero(cell)
    boxes = [box(float(lattice_x(k0 + kk)), (l0 + ll) * ROW, float(lattice_x(k0 + kk + 1)),
                 (l0 + ll + 1) * ROW) for ll, kk in zip(cells_l, cells_k)]
    hill = shapely.union_all(boxes) if boxes else shapely.Polygon()

    tri_xy = pos[ground][:, :, :2]
    polys = shapely.polygons(tri_xy)
    # Every park face touching the hills (or raised by an earlier run) is rebuilt.
    touch = (shapely.intersects(polys, hill) if boxes else np.zeros(len(ground), bool)) \
        | raised[ground]
    rebuilt = ground[touch]
    whole = shapely.union_all(polys[touch]) if touch.any() else shapely.Polygon()
    warning = None
    if boxes:
        stray = hill.difference(whole).area
        if stray > 1.0:
            warning = f"{os.path.basename(path)}: {stray:.1f} m^2 of hill outside the park"
    rest = whole.difference(hill)
    # The hill cells' corners, and every vertex the rebuilt faces had: whichever lie on
    # the flat remainder's outline become its vertices, so nothing meets edge-to-vertex.
    corner = np.zeros((per_y + 1, per_x + 1), bool)
    corner[:-1, :-1] |= cell
    corner[1:, :-1] |= cell
    corner[:-1, 1:] |= cell
    corner[1:, 1:] |= cell
    cl, ck = np.nonzero(corner)
    nodes = np.stack([lattice_x(k0 + ck), (l0 + cl) * ROW], -1).astype(np.float64)
    keep_pts = np.concatenate([tri_xy[touch].reshape(-1, 2), nodes])
    keep_pts = np.unique(keep_pts, axis=0)
    flat = flat_faces(rest, keep_pts)

    # New faces: the hill cells, then the flat remainder.
    out_p, out_n, out_c = [], [], []
    base = park_rgba[:3].astype(np.float64) / 255.0
    crest = np.array(CREST_TINT)
    for ll, kk in zip(cells_l, cells_k):
        q = {(0, 0): (kk, ll), (1, 0): (kk + 1, ll), (1, 1): (kk + 1, ll + 1), (0, 1): (kk, ll + 1)}
        h = {c: float(hs[b, a]) for c, (a, b) in q.items()}
        if abs(h[(0, 0)] - h[(1, 1)]) <= abs(h[(1, 0)] - h[(0, 1)]):
            tris = (((0, 0), (1, 0), (1, 1)), ((0, 0), (1, 1), (0, 1)))
        else:
            tris = (((0, 0), (1, 0), (0, 1)), ((1, 0), (1, 1), (0, 1)))
        for tri in tris:
            for c in tri:
                a, b = q[c]
                k, l = k0 + a, l0 + b
                out_p.append((float(lattice_x(k)), l * ROW, h[c]))
                out_n.append(normals[l, k % field.cols])
                rgb = np.clip(base + float(tints[l, k % field.cols]) * crest, 0.0, 1.0)
                out_c.append(tuple(int(x * 255 + 0.5) for x in rgb) + (HILL_ALPHA,))
    for t in flat:
        for p in t:
            out_p.append((p[0], p[1], pc.Z_PARK))
            out_n.append((0.0, 0.0, 1.0))
            out_c.append(tuple(int(x) for x in park_rgba))

    keep = np.ones(len(idx), bool)
    keep[rebuilt] = False
    kept = idx[keep]
    used, inverse = np.unique(kept.ravel(), return_inverse=True)
    new_v = np.zeros(len(used) + len(out_p), VERTEX)
    new_v[:len(used)] = v[used]
    if out_p:
        P = np.array(out_p, np.float64)
        new_v["p"][len(used):, 0] = P[:, 0] - ox
        new_v["p"][len(used):, 1] = P[:, 1] - oy
        new_v["p"][len(used):, 2] = P[:, 2]
        new_v["n"][len(used):] = np.array(out_n, np.float32)
        new_v["c"][len(used):] = np.array(out_c, np.uint8)
    new_idx = np.concatenate([inverse.reshape(-1, 3),
                              len(used) + np.arange(len(out_p)).reshape(-1, 3)]).astype("<u4")
    tmp = path + ".tmp"
    with open(tmp, "wb") as fh:
        fh.write(b"CHNK" + struct.pack("<I2i2f4I", ver, ci, cj, ox, oy, len(new_v), new_idx.size, nb, nm))
        fh.write(new_v.tobytes())
        fh.write(new_idx.tobytes())
        fh.write(tail)
    os.replace(tmp, path)
    return os.path.basename(path), len(new_v), new_idx.shape[0], len(cells_l), warning


# --------------------------------------------------------------------------- #
def default_jobs():
    return max(1, (os.cpu_count() or 4) // 4)


def max_jobs():
    return max(1, (os.cpu_count() or 2) // 2)


def apply(world, report=False, jobs=None, seed=None):
    t0 = time.time()
    manifest_path = os.path.join(world, "manifest.json")
    manifest = json.load(open(manifest_path))
    m = manifest["map"]
    if seed is None:
        seed = pc.SEED
    seed = int(seed) * 1000003 + SEED_SALT
    jobs = min(max(1, jobs or default_jobs()), max_jobs())

    green, island, _ = place_trees.rasterise(world, manifest, cell=CELL)
    green &= ~island & ~place_trees.clear_mask(manifest, green.shape, CELL)
    t1 = time.time()
    amp = amplitude_raster(green)
    field = HillField.build(amp, m["width"], m["height"], seed)
    normals = field.normals()
    tints = field.tints()
    t2 = time.time()

    pal = manifest["materials"]
    park = np.array(place_trees.rgb_bytes(pal["1"]) + (255,), np.uint8)
    water = np.array(place_trees.rgb_bytes(pal["4"]) + (255,), np.uint8)
    rows = m["rows"]
    jobs_list = [(os.path.join(world, c["file"]), c["i"], c["j"], m["chunk_x"], m["chunk_y"])
                 for c in manifest["chunks"] if 0 <= c["j"] < rows]
    for var in ("OMP_NUM_THREADS", "OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS"):
        os.environ.setdefault(var, "1")
    results = []
    with mp.get_context("spawn").Pool(jobs, initializer=_init_worker,
                                      initargs=(field.h, normals, tints, park, water)) as pool:
        for r in pool.imap_unordered(remesh_chunk, jobs_list, chunksize=8):
            if r is not None:
                results.append(r)
    t3 = time.time()

    by_file = {r[0]: r for r in results}
    for c in manifest["chunks"]:
        r = by_file.get(c["file"])
        if r is not None:
            c["vertices"], c["triangles"] = r[1], r[2]
    for r in results:
        if r[4]:
            print("  warning:", r[4], file=sys.stderr)

    field.save(os.path.join(world, "hills.npz"))
    raised = field.h > 0.01
    area = raised.sum() * STRIP * ROW / 1e6
    cells = sum(r[3] for r in results)
    hn = field.h[raised]
    slope = np.degrees(np.arccos(np.clip(normals[..., 2][raised], -1, 1))) if raised.any() else np.zeros(1)
    manifest["hills"] = dict(
        file="hills.npz", height=HEIGHT, wavelengths=list(WAVELENGTHS), lattice=[STRIP, ROW],
        area_km2=round(float(area), 2), cells=int(cells), chunks=len(results),
        max_height=round(float(hn.max()) if hn.size else 0.0, 2),
        max_slope_deg=round(float(slope.max()), 1))
    tmp = manifest_path + ".tmp"
    with open(tmp, "w") as fh:
        json.dump(manifest, fh, indent=1)
    os.replace(tmp, manifest_path)

    print(f"hills: {area:.1f} km^2 raised in {len(results)} chunks, {cells} lattice cells, "
          f"up to {manifest['hills']['max_height']:.1f} m, slopes up to {slope.max():.1f} deg "
          f"({t3 - t0:.0f} s: raster {t1 - t0:.0f}, field {t2 - t1:.0f}, meshing {t3 - t2:.0f})")
    if report and hn.size:
        q = np.percentile(hn, [10, 50, 90])
        sq = np.percentile(slope, [50, 90, 99])
        print(f"  height p10/p50/p90 {q[0]:.1f} / {q[1]:.1f} / {q[2]:.1f} m; "
              f"slope p50/p90/p99 {sq[0]:.1f} / {sq[1]:.1f} / {sq[2]:.1f} deg")
        tv = sum(r[1] for r in results)
        tt = sum(r[2] for r in results)
        print(f"  rewritten chunks: {tv} vertices, {tt} triangles")
    return field


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--world", default=cylinder.world_dir())
    ap.add_argument("--report", action="store_true")
    ap.add_argument("--jobs", type=int, default=default_jobs(),
                    help="worker processes (default: a quarter of the logical CPUs; more "
                         "than half is clamped)")
    a = ap.parse_args()
    if a.jobs > max_jobs():
        print(f"--jobs {a.jobs} clamped to {max_jobs()} (half the logical CPUs): sustained "
              f"load on nearly every core has crashed this machine", file=sys.stderr)
    apply(os.path.abspath(a.world), report=a.report, jobs=a.jobs)


if __name__ == "__main__":
    main()
