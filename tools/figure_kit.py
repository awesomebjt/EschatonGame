"""
figure_kit.py  --  what the people and cars are made with (figure_people.py, figure_cars.py): ring surfaces,
Forma for the solid work on them, normals, baked occlusion, and the glb.

Forma's own loft resamples every section to 24 points on a smooth curve, which loses a car's window line or a
jacket's hem. So the skins are swept here from rings (Rings), and Forma loads them to cut wheel arches,
necklines and hairlines, models what is solid (seats, wheels, bags), and rejects whatever isn't watertight.

Model-local metres as map space is: x right, y forward, z up.
"""

import json
import math
import os
import shutil
import struct
import subprocess
import tempfile

import numpy as np

# What a vertex's COLOR_0 alpha says of its colour (shaders/vs_figure.sc). For all but PLAIN, GLOW, SHINY and
# GLASS, rgb is a shade the figure's own colour is multiplied by.
PLAIN, GLOW, TINT_A, SHINY, TINT_B, GLASS, SKIN, TINT_C, HAIR, WING = 1.0, 0.9, 0.8, 0.7, 0.6, 0.5, 0.4, 0.3, 0.2, 0.1


# --------------------------------------------------------------------------- #
# Curves and rings
# --------------------------------------------------------------------------- #
def curve(xs, ys, x):
    """A smooth curve through (xs, ys) that never overshoots them (monotone cubic); xs ascending."""
    xs, ys, x = np.asarray(xs, float), np.asarray(ys, float), np.asarray(x, float)
    h = np.diff(xs)
    d = np.diff(ys, axis=0) / (h if ys.ndim == 1 else h[:, None])
    m = np.zeros_like(ys)
    if len(xs) > 2:
        w1 = 2 * h[1:] + h[:-1]
        w2 = h[1:] + 2 * h[:-1]
        if ys.ndim > 1:
            w1, w2 = w1[:, None], w2[:, None]
        a, b = d[:-1], d[1:]
        same = a * b > 0
        with np.errstate(divide="ignore", invalid="ignore"):
            m[1:-1] = np.where(same, (w1 + w2) / (w1 / a + w2 / b), 0.0)
    m[0], m[-1] = d[0], d[-1]
    k = np.clip(np.searchsorted(xs, x, side="right") - 1, 0, len(xs) - 2)
    t = np.clip((x - xs[k]) / h[k], 0.0, 1.0)
    hk = h[k]
    if ys.ndim > 1:
        t, hk = t[..., None], hk[..., None]
    t2, t3 = t * t, t * t * t
    return ((2 * t3 - 3 * t2 + 1) * ys[k] + (t3 - 2 * t2 + t) * hk * m[k] + (3 * t2 - 2 * t3) * ys[k + 1] + (t3 - t2) * hk * m[k + 1])


def grid_solid(P):
    """A closed solid from rings of points P (stations, around, 3), in triangles facing out, the ends fanned
    about their middles. The rings turn counter-clockwise seen from the far end."""
    n, m = P.shape[:2]
    V = np.vstack([P.reshape(-1, 3), P[0].mean(0)[None], P[-1].mean(0)[None]])
    F = []
    for i in range(n - 1):
        for j in range(m):
            k = (j + 1) % m
            a, b, c, d = i * m + j, i * m + k, (i + 1) * m + k, (i + 1) * m + j
            F += [(a, b, c), (a, c, d)]
    lo, hi = n * m, n * m + 1
    for j in range(m):
        k = (j + 1) % m
        F += [(lo, k, j), (hi, (n - 1) * m + j, (n - 1) * m + k)]
    return V, np.array(F)


def rings(rows, stations, segs, at=None, turn=0.0):
    """An upright solid from control rings, lowest first: rows of (z, cx, cy, half width, front depth, back
    depth, squareness), a smooth curve through each column. Squareness 1 is an ellipse, less is boxier.
    `at` are the ring numbers to sample (default: evenly)."""
    R = np.array([tuple(r) + (1.0,) * (7 - len(r)) for r in rows], float)
    t = np.linspace(0, len(R) - 1, stations) if at is None else np.asarray(at, float)
    R = curve(np.arange(len(R)), R, t)
    a = 2 * np.pi * (np.arange(segs) + 0.5) / segs + turn
    c, s = np.cos(a), np.sin(a)
    P = np.zeros((len(R), segs, 3))
    for i, (z, cx, cy, w, f, b, p) in enumerate(R):
        P[i, :, 0] = cx + w * np.sign(c) * np.abs(c) ** p
        P[i, :, 1] = cy + np.where(s > 0, f, b) * np.sign(s) * np.abs(s) ** p
        P[i, :, 2] = z
    return grid_solid(P)


def ball(centre, r, segs=8, stations=6, squash=(1, 1, 1)):
    t = np.linspace(-0.48 * np.pi, 0.48 * np.pi, stations)
    a = 2 * np.pi * np.arange(segs) / segs
    P = np.stack([np.cos(t)[:, None] * np.cos(a), np.cos(t)[:, None] * np.sin(a), np.repeat(np.sin(t)[:, None], segs, 1)], -1)
    return grid_solid(np.asarray(centre) + r * np.asarray(squash) * P)


def sweep(path, radii, segs, closed_up=(0, 0, 1), flat=1.0):
    """A tube along `path` (n, 3), of radius radii[i]; `flat` squashes it across its second axis."""
    path = np.asarray(path, float)
    radii = np.broadcast_to(np.asarray(radii, float), (len(path),))
    d = np.gradient(path, axis=0)
    d /= np.linalg.norm(d, axis=1)[:, None]
    a = 2 * np.pi * np.arange(segs) / segs
    P = np.zeros((len(path), segs, 3))
    u = np.cross(closed_up, d[0])
    if np.linalg.norm(u) < 1e-3:
        u = np.cross((1, 0, 0), d[0])
    for i in range(len(path)):
        u = u - d[i] * (u @ d[i])
        u /= np.linalg.norm(u)
        v = np.cross(d[i], u)
        P[i] = path[i] + radii[i] * (np.cos(a)[:, None] * u + flat * np.sin(a)[:, None] * v)
    return grid_solid(P)


def block(lo, hi):
    """A box."""
    (x0, y0, z0), (x1, y1, z1) = lo, hi
    P = np.array([[(x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z)] for z in (z0, z1)], float)
    V, F = grid_solid(P)
    F = np.vstack([F[:8], [(0, 3, 2), (0, 2, 1), (4, 5, 6), (4, 6, 7)]])
    return V[:8], F


# --------------------------------------------------------------------------- #
# Forma
# --------------------------------------------------------------------------- #
FORMA = shutil.which("forma") or os.path.expanduser("~/.local/bin/forma")


def write_obj(path, V, F):
    with open(path, "w") as f:
        f.writelines("v %.6f %.6f %.6f\n" % tuple(v) for v in V)
        f.writelines("f %d %d %d\n" % tuple(int(i) + 1 for i in t) for t in F)


def read_obj(path):
    V, F = [], []
    with open(path) as f:
        for line in f:
            p = line.split()
            if not p:
                continue
            if p[0] == "v":
                V.append([float(c) for c in p[1:4]])
            elif p[0] == "f":
                q = [int(c.split("/")[0]) - 1 for c in p[1:]]
                F += [(q[0], q[k], q[k + 1]) for k in range(1, len(q) - 1)]
    return np.array(V), np.array(F)


def forma(script, meshes=()):
    """Runs a Forma-Pipe script under --strict and returns its last part, (V, F). `meshes` are (V, F) pairs the
    script loads as {0}, {1}, ...  Raises if what comes of it isn't watertight."""
    if not os.path.exists(FORMA):
        raise SystemExit("figures: needs the `forma` CLI on the PATH")
    with tempfile.TemporaryDirectory() as d:
        paths = []
        for k, (V, F) in enumerate(meshes):
            paths.append(os.path.join(d, f"in{k}.obj"))
            write_obj(paths[-1], V, F)
        src, out = os.path.join(d, "a.fp"), os.path.join(d, "out.obj")
        text = script.format(*[f'load("{p}")' for p in paths]) if paths else script
        with open(src, "w") as f:
            f.write(text + "\n")
        r = subprocess.run([FORMA, "eval", "--strict", "--out", out, src], capture_output=True, text=True)
        if r.returncode or not os.path.exists(out):
            raise RuntimeError(f"forma: {(r.stdout + r.stderr).strip()[:300]}\n{script[:300]}")
        return read_obj(out)


# Forma's booleans have a fixed tolerance, made for parts metres across. A jacket's front, cut at its own
# size, leaves a hole three times in four, and never at a hundred times it; a car's wheel arch is best at ten.
SCALES = (100.0, 10.0, 30.0, 1.0)


def carve(solid, cutters, tries=24):
    """`solid` less each of `cutters`, all (V, F). A cutter that leaves a hole is tried again at another scale,
    and then nudged by a fraction of a millimetre."""
    rng = np.random.default_rng(5)
    V, F = np.asarray(solid[0], float), solid[1]
    for C, G in cutters:
        for k in range(tries):
            big = SCALES[k % len(SCALES)]
            nudge = rng.normal(size=3) * 0.0002 * (k // len(SCALES))
            try:
                W, F = forma("a = {0} | cut({1})", [(V * big, F), ((np.asarray(C, float) + nudge) * big, G)])
                V = W / big
                break
            except RuntimeError:
                if k == tries - 1:
                    raise
    return V, F


def check_watertight(parts):
    """Every part through Forma's invariants, in one go."""
    forma("\n".join(f"p{k} = {{{k}}}" for k in range(len(parts))), parts)


# --------------------------------------------------------------------------- #
# Meshes to draw
# --------------------------------------------------------------------------- #
def weld(V, F, eps=1e-5):
    key = np.round(V / eps).astype(np.int64)
    _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
    F = inv.reshape(-1)[F]
    ok = (F[:, 0] != F[:, 1]) & (F[:, 1] != F[:, 2]) & (F[:, 2] != F[:, 0])
    return V[first], F[ok]


def face_normals(V, F):
    n = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]])
    a = np.linalg.norm(n, axis=1)
    return n / np.maximum(a, 1e-12)[:, None], a / 2


def corner_normals(V, F, crease=50.0):
    """A normal per corner (faces, 3, 3): the faces round its vertex that turn less than `crease` degrees from
    its own, by the angle each has there."""
    n, area = face_normals(V, F)
    P = V[F]
    ang = np.zeros((len(F), 3))
    for k in range(3):
        e0, e1 = P[:, (k + 1) % 3] - P[:, k], P[:, (k + 2) % 3] - P[:, k]
        c = (e0 * e1).sum(1) / np.maximum(np.linalg.norm(e0, axis=1) * np.linalg.norm(e1, axis=1), 1e-12)
        ang[:, k] = np.arccos(np.clip(c, -1, 1))
    # Every pair of corners at one vertex, by sorting the corners by theirs.
    corner = F.reshape(-1)
    face, w = np.repeat(np.arange(len(F)), 3), ang.reshape(-1)
    order = np.argsort(corner, kind="stable")
    count = np.bincount(corner, minlength=len(V))
    start = np.concatenate([[0], np.cumsum(count)])[:-1]
    lim, out = math.cos(math.radians(crease)), np.zeros((len(corner), 3))
    for k in range(int(count.max(initial=0))):         # each corner against its vertex's k-th
        has = np.nonzero(count[corner] > k)[0]
        other = order[start[corner[has]] + k]
        near = (n[face[has]] * n[face[other]]).sum(1) > lim
        out[has[near]] += n[face[other[near]]] * w[other[near]][:, None]
    l = np.linalg.norm(out, axis=1)
    out = np.where(l[:, None] > 1e-9, out / np.maximum(l, 1e-9)[:, None], n[face])
    return out.reshape(len(F), 3, 3)


class Mesh:
    """Triangles with a normal, a colour and a code per corner; `solid` says a face shades others."""

    def __init__(self):
        self.P, self.N, self.C, self.G = [], [], [], []

    def add(self, V, F, rgb, code, crease=50.0, normals=None):
        if len(F) == 0:
            return
        V, F = np.asarray(V, float), np.asarray(F)
        if normals is None:
            V, F = weld(V, F)
            normals = corner_normals(V, F, crease)
        self.P.append(V[F])
        self.N.append(normals)
        c = np.zeros((len(F), 3, 4))
        c[..., :3] = rgb
        c[..., 3] = code
        self.C.append(c)
        self.G.append(np.full(len(F), code))

    def arrays(self):
        return np.concatenate(self.P), np.concatenate(self.N), np.concatenate(self.C), np.concatenate(self.G)

    def tris(self):
        return sum(len(p) for p in self.P)


def occlusion(P, N, solid, floor=None, cell=0.02, reach=0.6, rays=40, strength=0.75, from_above=0.6, seed=1):
    """How open each corner is, 0..1: rays over the hemisphere of its normal through a grid of the faces in
    `solid`, more of them from above, where the light is."""
    rng = np.random.default_rng(seed)
    S = P[solid]
    lo = S.reshape(-1, 3).min(0) - 2 * cell
    dim = np.ceil((S.reshape(-1, 3).max(0) + 2 * cell - lo) / cell).astype(int) + 1
    full = np.zeros(dim, bool)
    for tri in S:
        e = max(np.linalg.norm(tri[1] - tri[0]), np.linalg.norm(tri[2] - tri[0]), np.linalg.norm(tri[2] - tri[1]))
        k = max(1, int(math.ceil(e / (0.7 * cell))))
        i, j = np.meshgrid(np.arange(k + 1), np.arange(k + 1), indexing="ij")
        i, j = i[i + j <= k] / k, j[i + j <= k] / k
        q = tri[0] + i[:, None] * (tri[1] - tri[0]) + j[:, None] * (tri[2] - tri[0])
        full[tuple(((q - lo) / cell).astype(int).T)] = True
    p, n = P.reshape(-1, 3), N.reshape(-1, 3)
    d = rng.normal(size=(rays, 3))
    d /= np.linalg.norm(d, axis=1)[:, None]
    hit, total = np.zeros(len(p)), np.zeros(len(p))
    steps = np.arange(2.2 * cell, reach, cell)
    for v in d:
        side = n @ v
        v2 = np.where(side[:, None] < 0, -v, v)
        w = np.abs(side) * (1 + from_above * v2[:, 2])
        open_ = np.ones(len(p))
        for s in steps:
            q = p + n * (1.2 * cell) + v2 * s
            idx = ((q - lo) / cell).astype(int)
            inside = ((idx >= 0) & (idx < dim)).all(1)
            h = np.zeros(len(p), bool)
            h[inside] = full[tuple(idx[inside].T)]
            if floor is not None:
                h |= q[:, 2] < floor
            open_ = np.where(h & (open_ > 0.99), min(0.95, s / reach), open_)
        hit += w * open_
        total += w
    return (1 - strength + strength * hit / np.maximum(total, 1e-9)).reshape(P.shape[:2])


def write_glb(path, P, N, C, name):
    """glTF is Y-up: local (x, y, z) is written (x, z, -y), as the other models."""
    p, n, c = P.reshape(-1, 3), N.reshape(-1, 3), np.clip(C.reshape(-1, 4), 0, 1)
    key = np.hstack([np.round(p * 1e4), np.round(n * 100), np.round(c * 255)]).astype(np.int64)
    _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
    inv = inv.reshape(-1)
    # In the order the faces first use them, which is kind to the vertex cache.
    order = np.full(len(first), -1)
    seen = 0
    for i in inv:
        if order[i] < 0:
            order[i] = seen
            seen += 1
    idx = order[inv].reshape(-1, 3)
    idx = idx[(idx[:, 0] != idx[:, 1]) & (idx[:, 1] != idx[:, 2]) & (idx[:, 2] != idx[:, 0])]
    at = np.empty(len(first), int)
    at[order] = first
    p, n, c = p[at], n[at], c[at]
    swap = lambda v: np.stack([v[:, 0], v[:, 2], -v[:, 1]], 1).astype("<f4")  # noqa: E731
    p, n = swap(p), swap(n)
    blobs, views, off = [], [], 0
    for data, target in ((p.tobytes(), 34962), (n.tobytes(), 34962), (c.astype("<f4").tobytes(), 34962), (idx.astype("<u4").tobytes(), 34963)):
        views.append(dict(buffer=0, byteOffset=off, byteLength=len(data), target=target))
        blobs.append(data)
        off += len(data)
    count = len(p)
    doc = dict(
        asset=dict(version="2.0", generator="Eschaton tools/figures.py"), scene=0, scenes=[dict(nodes=[0])],
        nodes=[dict(mesh=0, name=name)],
        meshes=[dict(name=name, primitives=[dict(attributes=dict(POSITION=0, NORMAL=1, COLOR_0=2), indices=3, material=0)])],
        materials=[dict(name="figure", pbrMetallicRoughness=dict(baseColorFactor=[1, 1, 1, 1], metallicFactor=0.0, roughnessFactor=0.8))],
        accessors=[dict(bufferView=0, componentType=5126, count=count, type="VEC3", min=p.min(0).tolist(), max=p.max(0).tolist()),
                   dict(bufferView=1, componentType=5126, count=count, type="VEC3"),
                   dict(bufferView=2, componentType=5126, count=count, type="VEC4"),
                   dict(bufferView=3, componentType=5125, count=int(idx.size), type="SCALAR")],
        bufferViews=views, buffers=[dict(byteLength=off)])
    js = json.dumps(doc, separators=(",", ":")).encode()
    js += b" " * (-len(js) % 4)
    body = b"".join(blobs)
    with open(path, "wb") as f:
        f.write(struct.pack("<3I", 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(body)))
        f.write(struct.pack("<2I", len(js), 0x4E4F534A) + js)
        f.write(struct.pack("<2I", len(body), 0x004E4942) + body)
    return len(idx)
