"""
paths.py  --  footpaths through the green, clearings in the forests, benches by the park paths.

    python3 paths.py --world ../world [--report]

Runs on the exported chunks after hills.py and before place_trees.py (export_chunks.py runs all
three after --all and --ends), so the paths lie on the hills and the trees keep off them. Rerunning
it is safe: it takes out the path faces it laid before and lays them again. Rerun it after hills.py,
then place_trees.py.

1. The green, split as place_trees.py splits it (place_trees.classify): forest, and the rest, park.
   River islands get no paths.
2. Per setting, a network: nodes scattered through the green (a jittered grid, thinned), and
   entrances on its edge wherever a road is close outside, so the paths open toward a street.
   Candidate links join nearby nodes, and each entrance to a node; a link survives if its path stays
   well inside the green. The links kept are a spanning tree of the nodes, a few more for loops
   (none crossing another), and each entrance's shortest link. Small parks without a node get one
   path across, entrance to entrance.
3. Winding: every path point is moved by a smooth noise field (the same field for all, so paths
   still meet at their nodes), gentle in the parks, sweeping in the forests. Where that would take a
   path out of the green, less of the field is applied, down to none.
4. The paths are laid into the chunks as ribbons PATH_LIFT over the ground (over the hills' surface
   where there are hills), with a disc at every node: packed earth in the forests (DIRT), paving in
   the parks (PAVED). Their vertices' alpha marks them (DIRT_ALPHA, PAVED_ALPHA), which is how the
   engine tells their surfaces and how a rerun finds them.
5. Clearings in the forests, CLEARING_D across, at random, never nearer each other than
   CLEARING_GAP edge to edge.
6. A bench every BENCH_PITCH along each park path, on alternate sides, facing it (world/props.bin,
   the module format of bridges.bin, and the manifest's "props" block; the models are
   forma_props.py's, the shapes prop_shapes.py's).

Writes the chunks in place, props.bin, paths.npz (where trees mustn't grow: the cells a path or a
bench covers, with room either side, and the clearings, for place_trees.py) and the manifest's
"paths" and "props" blocks.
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
import hills  # noqa: E402
import paris_city as pc  # noqa: E402
import place_trees  # noqa: E402
import prop_shapes  # noqa: E402

CELL = place_trees.CELL                 # 2.5 m raster, as the trees'
VERTEX = place_trees.VERTEX
PATH_LIFT = 0.05                        # m over the ground: the terrain's layers sit 5 cm apart
HILL_LIFT = 0.05                        # m more on the hills, whose faces a ribbon only samples
DIRT_ALPHA, PAVED_ALPHA = 252, 251      # vertex alpha marking path faces (hills use 254, banks 253)
DIRT = (0.47, 0.38, 0.27)               # packed earth
PAVED = (0.62, 0.61, 0.58)              # paving slabs, a little darker than the pavements

# (setting, ribbon width, node spacing, entrance spacing, warp amplitude, warp wavelength, sample)
SETTINGS = {
    "forest": dict(width=1.8, spacing=380.0, entrance=450.0, amp=34.0, wavelength=220.0, sample=4.0,
                   rgb=DIRT, alpha=DIRT_ALPHA),
    "park": dict(width=3.0, spacing=130.0, entrance=160.0, amp=16.0, wavelength=90.0, sample=3.0,
                 rgb=PAVED, alpha=PAVED_ALPHA),
}
LINK_REACH = 1.7                        # node to node: links up to this many spacings long
ENTRANCE_REACH = 1.2                    # entrance to node, likewise
LOOPS = 0.35                            # of the links not in the spanning tree, the share kept
MIN_ANGLE = math.radians(35.0)          # between two links at a node
NODE_CELLS = 3                          # a node at least ~6 m inside the green
PATH_CELLS = 2                          # a path's middle at least ~4 m inside it
ENTRANCE_RUN = 12.0                     # m from an entrance over which a path may run nearer the edge
ROAD_NEAR = 4                           # cells: an entrance has a road within ~10 m outside
DIST_CAP = 8
WARP_STEPS = (1.0, 0.6, 0.3, 0.0)

CLEARING_D = (20.0, 30.0)               # m across: under 20 the crowns round one all but close it
CLEARING_GAP = 500.0                    # m between two clearings' edges, at least
CLEARING_TRUNKS = 4.0                   # m beyond a clearing's edge where no trunk stands, so the
                                        # crowns round it don't close over it

BENCH_PITCH = 30.0                      # m along a park path
FOREST_PITCH = 240.0                    # and along a forest's
LOGS = 3                                # round the stones in a clearing's middle
BENCH_END = 8.0                         # m: none nearer a path's ends (its nodes, its entrances)
BENCH_OFF = 0.25                        # m from the path's edge to the seat's front
BENCH_CLEAR = 1.4                       # m round a bench where no tree grows
TREE_CLEAR = 0.9                        # m beyond a path's edge where no trunk stands
KEY_CELL = 1.25                         # m: the keep-out raster's cell
SEED_SALT = 0x9A75

MODULES_VERSION = 1                     # export_chunks.BRIDGES_VERSION: props.bin is the same format


# --------------------------------------------------------------------------- #
# Rasters and sampling
# --------------------------------------------------------------------------- #
class Grid:
    def __init__(self, shape, map_w):
        self.ny, self.nx = shape
        self.W = map_w

    def cells(self, x, y):
        ix = np.floor(np.asarray(x) / CELL).astype(np.int64) % self.nx
        iy = np.clip(np.floor(np.asarray(y) / CELL).astype(np.int64), 0, self.ny - 1)
        return iy, ix


def wrap(dx, W):
    return dx - W * np.round(dx / W)


def dilate(mask, n):
    """Square dilation by n cells, x wrapping."""
    out = mask.copy()
    for _ in range(n):
        o = out | np.roll(out, 1, axis=1) | np.roll(out, -1, axis=1)
        o[1:] |= out[:-1] | np.roll(out[:-1], 1, axis=1) | np.roll(out[:-1], -1, axis=1)
        o[:-1] |= out[1:] | np.roll(out[1:], 1, axis=1) | np.roll(out[1:], -1, axis=1)
        out = o
    return out


def thin(x, y, r, W, order):
    """Greedy: in `order`, keep each point with no kept point within r. Returns indices kept."""
    grid, kept = {}, []
    r2 = r * r
    ncx = max(1, int(W // r))
    sx = W / ncx
    for k in order:
        cx_, cy_ = int(x[k] // sx) % ncx, int(y[k] // r)
        ok = True
        for i in (cx_ - 1, cx_, cx_ + 1):
            for j in (cy_ - 1, cy_, cy_ + 1):
                for q in grid.get((i % ncx, j), ()):
                    dx = wrap(x[k] - x[q], W)
                    if dx * dx + (y[k] - y[q]) ** 2 < r2:
                        ok = False
                        break
                if not ok:
                    break
            if not ok:
                break
        if ok:
            grid.setdefault((cx_, cy_), []).append(k)
            kept.append(k)
    return np.array(kept, np.int64)


def pairs_within(x, y, r, W, x2=None, y2=None):
    """All (i, j) with point i of (x, y) and j of (x2, y2) (or of (x, y), i < j) within r."""
    same = x2 is None
    if same:
        x2, y2 = x, y
    ncx = max(1, int(W // r))
    sx = W / ncx
    buckets = {}
    for j in range(len(x2)):
        buckets.setdefault((int(x2[j] // sx) % ncx, int(y2[j] // r)), []).append(j)
    out_i, out_j = [], []
    for i in range(len(x)):
        cx_, cy_ = int(x[i] // sx) % ncx, int(y[i] // r)
        for a in (cx_ - 1, cx_, cx_ + 1):
            for b in (cy_ - 1, cy_, cy_ + 1):
                for j in buckets.get((a % ncx, b), ()):
                    if same and j <= i:
                        continue
                    dx = wrap(x2[j] - x[i], W)
                    if dx * dx + (y2[j] - y[i]) ** 2 < r * r:
                        out_i.append(i)
                        out_j.append(j)
    return np.array(out_i, np.int64), np.array(out_j, np.int64)


class Warp:
    """A smooth displacement field, two octaves of the trees' value noise, tiling the circumference."""

    def __init__(self, seed, W, amp, wavelength):
        self.seed, self.W, self.amp, self.wl = seed, W, amp, wavelength

    def __call__(self, x, y):
        n = place_trees.value_noise
        out = []
        for axis in (0, 1):
            s = self.seed + 7919 * axis
            a = 2.0 * n(x, y, s, self.W, self.wl) - 1.0
            b = 2.0 * n(x, y, s + 31, self.W, self.wl / 2.3) - 1.0
            out.append(self.amp * (a + 0.5 * b) / 1.5)
        return np.stack(out, -1)


# --------------------------------------------------------------------------- #
# The network
# --------------------------------------------------------------------------- #
def curves(ax, ay, bx, by, wa, wb, k, step, warp):
    """Sample points of each link a -> b (b unwrapped near a): the chord, moved by the warp field
    pinned at the ends to wa and wb, of which k of the rest is applied. Returns the points (M, 2),
    each one's link, its t along the link, and each link's first sample."""
    L = np.hypot(bx - ax, by - ay)
    n = np.maximum(2, np.ceil(L / step).astype(np.int64) + 1)
    starts = np.concatenate([[0], np.cumsum(n)[:-1]])
    e = np.repeat(np.arange(len(ax)), n)
    t = (np.arange(n.sum()) - starts[e]) / (n[e] - 1)
    px = ax[e] + t * (bx - ax)[e]
    py = ay[e] + t * (by - ay)[e]
    w = warp(px, py)
    lin = wa[e] * (1 - t)[:, None] + wb[e] * t[:, None]
    q = np.stack([px, py], -1) + lin + k[e][:, None] * (w - lin)
    return q, e, t, starts, L


def link_ok(q, e, t, L, starts, mask, dist, grid, at_a, at_b):
    """Which links stay inside the green: PATH_CELLS in, except near an entrance at either end."""
    iy, ix = grid.cells(q[:, 0], q[:, 1])
    need = np.full(len(q), PATH_CELLS)
    near = (at_a[e] & (t * L[e] < ENTRANCE_RUN)) | (at_b[e] & ((1 - t) * L[e] < ENTRANCE_RUN))
    need[near] = 1
    ok = mask[iy, ix] & (dist[iy, ix] >= need)
    return np.logical_and.reduceat(ok, starts)


def find(parent, a):
    while parent[a] != a:
        parent[a] = parent[parent[a]]
        a = parent[a]
    return a


def crosses(p, q, A, B, W):
    """Whether segment p-q crosses any of segments A[i]-B[i] (endpoints shared don't count)."""
    if len(A) == 0:
        return False
    ax = wrap(A[:, 0] - p[0], W)
    bx = wrap(B[:, 0] - p[0], W)
    ay, by = A[:, 1] - p[1], B[:, 1] - p[1]
    qx, qy = wrap(q[0] - p[0], W), q[1] - p[1]

    def orient(x1, y1, x2, y2, x3, y3):
        return (x2 - x1) * (y3 - y1) - (y2 - y1) * (x3 - x1)

    d1 = orient(0, 0, qx, qy, ax, ay)
    d2 = orient(0, 0, qx, qy, bx, by)
    d3 = orient(ax, ay, bx, by, 0, 0)
    d4 = orient(ax, ay, bx, by, qx, qy)
    hit = (d1 * d2 < -1e-9) & (d3 * d4 < -1e-9)
    return bool(hit.any())


def network(setting, mask, dist, road_near, grid, rng, seed):
    """One setting's paths: a list of polylines (N, 2) in map metres (x unwrapped along each) and
    the node points that are junctions."""
    cfg = SETTINGS[setting]
    W = grid.W
    s = cfg["spacing"]
    warp = Warp(seed, W, cfg["amp"], cfg["wavelength"])

    # Nodes: a jittered grid, kept where well inside the green, thinned to 0.6 spacings apart.
    ny, nx = mask.shape
    H = ny * CELL
    gx, gy = np.meshgrid(np.arange(int(math.ceil(W / s))), np.arange(int(math.ceil(H / s))))
    px = (gx.ravel() + rng.random(gx.size)) * s
    py = (gy.ravel() + rng.random(gy.size)) * s
    keep = (px < W) & (py < H)
    px, py = px[keep], py[keep]
    w0 = warp(px, py)
    wx, wy = px + w0[:, 0], py + w0[:, 1]      # where the node ends up
    iy, ix = grid.cells(wx, wy)
    iy0, ix0 = grid.cells(px, py)
    good = mask[iy, ix] & (dist[iy, ix] >= NODE_CELLS) & mask[iy0, ix0]
    px, py, w0 = px[good], py[good], w0[good]
    kept = thin(px, py, 0.6 * s, W, rng.permutation(len(px)))
    nodes = np.stack([px[kept], py[kept]], -1)
    node_w = w0[kept]

    # Entrances: edge cells of the green with a road close outside, thinned along the edge.
    inner = mask & np.roll(mask, 1, axis=1) & np.roll(mask, -1, axis=1)
    inner[1:] &= mask[:-1]
    inner[:-1] &= mask[1:]
    edge = mask & ~inner & road_near
    ey, ex = np.nonzero(edge)
    ent = np.zeros((0, 2))
    out_dir = np.zeros((0, 2))
    if len(ey):
        # One random candidate per half-spacing square first, so the greedy pass stays short.
        ce = cfg["entrance"] / 2.0
        key = (np.floor(ey * CELL / ce).astype(np.int64) * 100000 + np.floor(ex * CELL / ce).astype(np.int64))
        pri = rng.random(len(ey))
        order = np.lexsort((-pri, key))
        first = np.ones(len(order), bool)
        first[1:] = key[order][1:] != key[order][:-1]
        cand = order[first]
        cx_, cy_ = (ex[cand] + 0.5) * CELL, (ey[cand] + 0.5) * CELL
        k2 = thin(cx_, cy_, cfg["entrance"], W, rng.permutation(len(cand)))
        ent = np.stack([cx_[k2], cy_[k2]], -1)
        # Outward: toward the neighbours that aren't green.
        iy, ix = ey[cand][k2], ex[cand][k2]
        ox = (~mask[iy, (ix + 1) % nx]).astype(float) - (~mask[iy, (ix - 1) % nx]).astype(float)
        oy = ((~mask[np.minimum(iy + 1, ny - 1), ix]).astype(float)
              - (~mask[np.maximum(iy - 1, 0), ix]).astype(float))
        ln = np.hypot(ox, oy)
        good = ln > 0
        ent, ox, oy, ln = ent[good], ox[good], oy[good], ln[good]
        out_dir = np.stack([ox / ln, oy / ln], -1)

    # Candidate links between nodes.
    links = []           # (a, b, kind) kind 0 node-node, 1 entrance-node, 2 entrance-entrance
    ia, ib = pairs_within(nodes[:, 0], nodes[:, 1], LINK_REACH * s, W) if len(nodes) else ([], [])
    ea, eb = (pairs_within(ent[:, 0], ent[:, 1], ENTRANCE_REACH * s, W, nodes[:, 0], nodes[:, 1])
              if len(nodes) and len(ent) else (np.zeros(0, np.int64), np.zeros(0, np.int64)))

    def evaluate(A, B, wa, wb, at_a, at_b):
        """The warp each link can take (1 .. 0), or -1 where none keeps it inside."""
        best = np.full(len(A), -1.0)
        if len(A) == 0:
            return best
        bx = A[:, 0] + wrap(B[:, 0] - A[:, 0], W)
        for k in WARP_STEPS:
            todo = best < 0
            if not todo.any():
                break
            sel = np.nonzero(todo)[0]
            q, e, t, starts, L = curves(A[sel, 0], A[sel, 1], bx[sel], B[sel, 1], wa[sel], wb[sel],
                                        np.full(len(sel), k), CELL, warp)
            ok = link_ok(q, e, t, L, starts, mask, dist, grid, at_a[sel], at_b[sel])
            best[sel[ok]] = k
        return best

    no, yes = (lambda n: np.zeros(n, bool)), (lambda n: np.ones(n, bool))
    nn_k = evaluate(nodes[ia], nodes[ib], node_w[ia], node_w[ib], no(len(ia)), no(len(ia))) if len(ia) else np.zeros(0)
    en_k = (evaluate(ent[ea], nodes[eb], np.zeros((len(ea), 2)), node_w[eb], yes(len(ea)), no(len(ea)))
            if len(ea) else np.zeros(0))

    # A spanning tree of the nodes, shortest links first; then loops; then entrances.
    chosen = []          # (A point, B point, wa, wb, k, a node or -1, b node or -1)
    parent = list(range(len(nodes)))
    valid = np.nonzero(nn_k >= 0)[0]
    length = np.hypot(wrap(nodes[ib, 0] - nodes[ia, 0], W), nodes[ib, 1] - nodes[ia, 1]) if len(ia) else np.zeros(0)
    tree, rest = [], []
    for c in valid[np.argsort(length[valid])]:
        ra, rb = find(parent, ia[c]), find(parent, ib[c])
        if ra != rb:
            parent[max(ra, rb)] = min(ra, rb)
            tree.append(c)
        else:
            rest.append(c)
    final_pos = nodes + node_w                  # the junctions, where they end up
    A_seg, B_seg = [], []
    at_node = {}                                # node -> directions of its links

    def angle_ok(n, d):
        for d2 in at_node.get(n, ()):
            if math.acos(max(-1.0, min(1.0, d[0] * d2[0] + d[1] * d2[1]))) < MIN_ANGLE:
                return False
        return True

    def add(c, p, q, wa, wb, k, na, nb):
        chosen.append((p, q, wa, wb, k, na, nb))
        A_seg.append(p + wa)
        B_seg.append(q + wb)
        for n_, d in ((na, q + wb - (p + wa)), (nb, p + wa - (q + wb))):
            if n_ >= 0:
                d = np.array([wrap(d[0], W), d[1]])
                at_node.setdefault(n_, []).append(d / max(np.hypot(*d), 1e-9))

    def direction(p, q):
        d = np.array([wrap(q[0] - p[0], W), q[1] - p[1]])
        return d / max(np.hypot(*d), 1e-9)

    for c in tree:
        a, b = ia[c], ib[c]
        add(c, nodes[a], nodes[b], node_w[a], node_w[b], nn_k[c], a, b)
    for c in rng.permutation(np.array(rest, np.int64)):
        if rng.random() > LOOPS:
            continue
        a, b = ia[c], ib[c]
        p, q = final_pos[a], final_pos[b]
        if not (angle_ok(a, direction(p, q)) and angle_ok(b, direction(q, p))):
            continue
        if crosses(p, q, np.array(A_seg), np.array(B_seg), W):
            continue
        add(c, nodes[a], nodes[b], node_w[a], node_w[b], nn_k[c], a, b)
    # Each entrance's shortest link that crosses nothing.
    used_ent = np.zeros(len(ent), bool)
    if len(ea):
        el = np.hypot(wrap(nodes[eb, 0] - ent[ea, 0], W), nodes[eb, 1] - ent[ea, 1])
        for c in np.argsort(el):
            if en_k[c] < 0 or used_ent[ea[c]]:
                continue
            p, q = ent[ea[c]], final_pos[eb[c]]
            if not angle_ok(eb[c], direction(q, p)) or crosses(p, q, np.array(A_seg), np.array(B_seg), W):
                continue
            used_ent[ea[c]] = True
            add(c, ent[ea[c]], nodes[eb[c]], np.zeros(2), node_w[eb[c]], en_k[c], -1, eb[c])
    # Small parks with no node in reach: a path across, entrance to entrance.
    lone = np.nonzero(~used_ent)[0]
    if len(lone) > 1:
        la, lb = pairs_within(ent[lone, 0], ent[lone, 1], LINK_REACH * s, W)
        if len(la):
            A, B = ent[lone[la]], ent[lone[lb]]
            z2 = np.zeros((len(la), 2))
            ll = evaluate(A, B, z2, z2, yes(len(la)), yes(len(la)))
            dl = np.hypot(wrap(B[:, 0] - A[:, 0], W), B[:, 1] - A[:, 1])
            for c in np.argsort(-dl):           # the longest crossing of each small park
                if ll[c] < 0 or used_ent[lone[la[c]]] or used_ent[lone[lb[c]]]:
                    continue
                k = ll[c]
                if crosses(A[c], B[c], np.array(A_seg), np.array(B_seg), W):
                    continue
                used_ent[lone[la[c]]] = used_ent[lone[lb[c]]] = True
                add(c, A[c], B[c], np.zeros(2), np.zeros(2), k, -1, -1)

    # The polylines, sampled for the ribbons. An entrance end is pushed out over the edge a little,
    # onto the pavement, so no sliver of grass is left between.
    lines = []
    ends = []                                   # (start is an entrance, end is an entrance)
    for p, q, wa, wb, k, na, nb in chosen:
        bx = p[0] + wrap(q[0] - p[0], W)
        pts, _, _, _, _ = curves(np.array([p[0]]), np.array([p[1]]), np.array([bx]), np.array([q[1]]),
                                 wa[None], wb[None], np.array([k]), cfg["sample"], warp)
        lines.append(pts)
        ends.append((na < 0, nb < 0))
    if len(ent):
        tree_ent = {tuple(np.round(e_, 3)): d for e_, d in zip(ent, out_dir)}
        for li, (pts, (ea_, eb_)) in enumerate(zip(lines, ends)):
            for at, flag in ((0, ea_), (-1, eb_)):
                if flag:
                    d = tree_ent.get(tuple(np.round(pts[at] if at == 0 else pts[at], 3)))
                    if d is not None:
                        extra = pts[at] + 1.6 * d
                        lines[li] = np.vstack([extra[None], pts]) if at == 0 else np.vstack([pts, extra[None]])
                        pts = lines[li]
    degree = {}
    for _, _, _, _, _, na, nb in chosen:
        for n_ in (na, nb):
            if n_ >= 0:
                degree[n_] = degree.get(n_, 0) + 1
    junctions = np.array([final_pos[n_] for n_ in sorted(degree)]) if degree else np.zeros((0, 2))
    stats = dict(nodes=int(len(nodes)), entrances=int(used_ent.sum()), links=len(chosen),
                 tree=len(tree), length_km=round(float(sum(segment_length(l, W) for l in lines)) / 1000.0, 1))
    return lines, junctions, stats


def segment_length(pts, W):
    d = np.diff(pts, axis=0)
    return float(np.hypot(wrap(d[:, 0], W), d[:, 1]).sum())


def clearings(mask, dist, grid, rng):
    """Forest clearings: random, CLEARING_D across, CLEARING_GAP apart edge to edge, as many as fit.

    Centres are kept CLEARING_GAP plus the widest diameter apart, so any two diameters keep the gap.
    A greedy pass keeps far fewer than fit if it takes the candidates in random order (random
    sequential packing stops at about 55% of the plane); one sweeping across the map in rows packs
    nearly hexagonally. Several orders of both kinds are tried and the one keeping most wins, so the
    places stay random but the count is near the most there is room for."""
    W = grid.W
    ny = mask.shape[0]
    step = 20.0
    gx, gy = np.meshgrid(np.arange(int(W // step)), np.arange(int(ny * CELL // step)))
    px = (gx.ravel() + rng.random(gx.size)) * step
    py = (gy.ravel() + rng.random(gy.size)) * step
    d = rng.uniform(*CLEARING_D, px.size)
    iy, ix = grid.cells(px, py)
    need = np.ceil((d / 2 + 3.0) / CELL + 0.5).astype(np.int64)
    good = mask[iy, ix] & (dist[iy, ix] >= need)
    px, py, d = px[good], py[good], d[good]
    gap = CLEARING_GAP + CLEARING_D[1]
    best = []
    for k in range(12):
        if k < 4:
            order = rng.permutation(len(px))
        else:   # rows, at a random angle and starting place, with a little shuffle within them
            a = rng.uniform(0, math.pi)
            u = px * math.cos(a) + py * math.sin(a)
            v = -px * math.sin(a) + py * math.cos(a)
            row = np.floor((v + rng.uniform(0, gap)) / (gap * 0.866))
            order = np.lexsort((u + rng.uniform(0, step, len(px)), row))
        kept = thin(px, py, gap, W, order)
        if len(kept) > len(best):
            best = kept
    return np.stack([px[best], py[best], d[best]], -1)


# --------------------------------------------------------------------------- #
# Geometry into the chunks
# --------------------------------------------------------------------------- #
def ribbon_faces(pts, half, ground_z):
    """A strip of quads along pts (N, 2): returns its left and right edge points (N, 3)."""
    d = np.gradient(pts, axis=0)
    d /= np.maximum(np.hypot(d[:, 0], d[:, 1]), 1e-9)[:, None]
    n = np.stack([-d[:, 1], d[:, 0]], -1)
    left, right = pts + half * n, pts - half * n
    out = []
    for e in (left, right):
        z = ground_z(e[:, 0], e[:, 1])
        z = z + PATH_LIFT + np.where(z > 0.01, HILL_LIFT, 0.0)
        out.append(np.column_stack([e, z]))
    return out


def disc(c, r, ground_z, n=8):
    a = 2 * np.pi * (np.arange(n) + 0.5) / n
    p = np.stack([c[0] + r * np.cos(a), c[1] + r * np.sin(a)], -1)
    z = ground_z(p[:, 0], p[:, 1])
    z = z + PATH_LIFT + np.where(z > 0.01, HILL_LIFT, 0.0)
    return np.column_stack([p, z])


class Faces:
    """Path faces per chunk: vertices in map metres, with fans as the exporter writes them."""

    def __init__(self, cols, chunk_x, chunk_y, W):
        self.cols, self.cx, self.cy, self.W = cols, chunk_x, chunk_y, W
        self.by_chunk = {}

    def chunk(self, x, y):
        return (int(math.floor(x / self.cx)) % self.cols, int(math.floor(y / self.cy)))

    def strip(self, left, right, rgba):
        """Quads between consecutive pairs, each run of them in one chunk sharing its vertices."""
        mid = (left[:-1, :2] + right[:-1, :2] + left[1:, :2] + right[1:, :2]) / 4.0
        keys = [self.chunk(x, y) for x, y in mid]
        k = 0
        while k < len(keys):
            e = k
            while e + 1 < len(keys) and keys[e + 1] == keys[k]:
                e += 1
            verts, idx = self.by_chunk.setdefault(keys[k], ([], []))
            base = sum(len(p) for p, _ in verts)
            run = np.empty((2 * (e - k + 2), 3))
            run[0::2] = left[k:e + 2]
            run[1::2] = right[k:e + 2]
            verts.append((run, rgba))
            for q in range(e - k + 1):
                l0, r0, l1, r1 = base + 2 * q, base + 2 * q + 1, base + 2 * q + 2, base + 2 * q + 3
                # One convex face, fanned from its first corner: (l0, r0, r1), (l0, r1, l1).
                idx += [(l0, r0, r1), (l0, r1, l1)]
            k = e + 1

    def fan(self, poly, rgba):
        verts, idx = self.by_chunk.setdefault(self.chunk(*poly[:, :2].mean(axis=0)), ([], []))
        base = sum(len(p) for p, _ in verts)
        verts.append((poly, rgba))
        idx += [(base, base + k, base + k + 1) for k in range(1, len(poly) - 1)]


def rewrite_chunks(world, manifest, faces):
    """Every chunk: out with the path faces of an earlier run, in with these. Returns what was written."""
    m = manifest["map"]
    rows = m["rows"]
    written = tri_total = 0
    for c in manifest["chunks"]:
        if not (0 <= c["j"] < rows):
            continue
        path = os.path.join(world, c["file"])
        data = open(path, "rb").read()
        _, ver, ci, cj, ox, oy, nv, ni, nb, nm = struct.unpack_from("<4sI2i2f4I", data, 0)
        v = np.frombuffer(data, VERTEX, nv, 40)
        idx = np.frombuffer(data, "<u4", ni, 40 + nv * VERTEX.itemsize).reshape(-1, 3)
        tail = data[40 + nv * VERTEX.itemsize + ni * 4:]
        old = np.isin(v["c"][idx[:, 0], 3], (DIRT_ALPHA, PAVED_ALPHA))
        new = faces.by_chunk.get((ci, cj))
        if not old.any() and new is None:
            continue
        kept = idx[~old]
        used, inverse = np.unique(kept.ravel(), return_inverse=True)
        out_v = [v[used]]
        out_i = [inverse.reshape(-1, 3).astype("<u4")]
        if new is not None:
            verts, tris = new
            P = np.concatenate([p for p, _ in verts])
            C = np.concatenate([np.tile(np.array(rgba, np.uint8), (len(p), 1)) for p, rgba in verts])
            nvx = np.zeros(len(P), VERTEX)
            nvx["p"][:, 0] = wrap(P[:, 0] - ox, faces.W)
            nvx["p"][:, 1] = P[:, 1] - oy
            nvx["p"][:, 2] = P[:, 2]
            nvx["n"][:, 2] = 1.0
            nvx["c"] = C
            out_v.append(nvx)
            out_i.append((np.array(tris, np.int64) + len(used)).astype("<u4"))
            tri_total += len(tris)
        new_v = np.concatenate(out_v)
        new_idx = np.concatenate(out_i)
        tmp = path + ".tmp"
        with open(tmp, "wb") as fh:
            fh.write(b"CHNK" + struct.pack("<I2i2f4I", ver, ci, cj, ox, oy, len(new_v), new_idx.size, nb, nm))
            fh.write(new_v.tobytes())
            fh.write(new_idx.tobytes())
            fh.write(tail)
        os.replace(tmp, path)
        c["vertices"], c["triangles"] = len(new_v), int(new_idx.shape[0])
        written += 1
    return written, tri_total


# --------------------------------------------------------------------------- #
# Benches and the keep-out
# --------------------------------------------------------------------------- #
def benches(lines, half, park, pdist, grid, ground_z, all_lines, pitch=BENCH_PITCH):
    """(x, y, z, heading) per bench: every `pitch` along each path, sides alternating,
    each facing its path, kept where it stands in the green clear of every path and other bench."""
    W = grid.W
    seat = prop_shapes.SEAT_DEPTH
    off = half + BENCH_OFF
    # Every path's middle, a metre apart, to keep benches off them.
    pts = np.concatenate([densify(l, W) for l in all_lines]) if all_lines else np.zeros((0, 2))
    out, flip = [], False
    for line in lines:
        seg = np.diff(line, axis=0)
        seg[:, 0] = wrap(seg[:, 0], W)
        sl = np.hypot(seg[:, 0], seg[:, 1])
        s = np.concatenate([[0], np.cumsum(sl)])
        L = s[-1]
        if L < 2 * BENCH_END:
            continue
        for at in np.arange(BENCH_END + (L - 2 * BENCH_END) % pitch / 2, L - BENCH_END + 1e-6, pitch):
            k = min(np.searchsorted(s, at) - 1, len(seg) - 1)
            k = max(k, 0)
            f = (at - s[k]) / max(sl[k], 1e-9)
            p = line[k] + f * seg[k]
            d = seg[k] / max(sl[k], 1e-9)
            n = np.array([-d[1], d[0]])
            flip = not flip
            side = 1.0 if flip else -1.0
            o = p + side * n * off                   # the seat's front, middle
            heading = math.atan2(-side * n[0], side * n[1])
            out.append((o[0], o[1], heading, side * n[0], side * n[1]))
    if not out:
        return np.zeros((0, 4))
    B = np.array(out)
    # Footprint corners and middle, in the green; middle clear of every path by a margin.
    ux, uy = np.cos(B[:, 2]), np.sin(B[:, 2])               # local x
    vx, vy = B[:, 3], B[:, 4]                                # local y (away from the path)
    hx = prop_shapes.BENCH_HALF
    good = np.ones(len(B), bool)
    for a, b in ((-hx, 0.0), (hx, 0.0), (-hx, prop_shapes.FOOT), (hx, prop_shapes.FOOT), (0.0, seat / 2)):
        x = B[:, 0] + a * ux + b * vx
        y = B[:, 1] + a * uy + b * vy
        iy, ix = grid.cells(x, y)
        good &= park[iy, ix] & (pdist[iy, ix] >= 1)
    mx = B[:, 0] + seat / 2 * vx
    my = B[:, 1] + seat / 2 * vy
    if len(pts):
        # Its own path's middle is half + BENCH_OFF + half the seat away; another's may come no nearer
        # than that less a little, so no corner of a bench stands on a path.
        ii, jj = pairs_within(mx, my, half + 0.3, W, pts[:, 0], pts[:, 1])
        good[np.unique(ii)] = False
    B, mx, my = B[good], mx[good], my[good]
    kept = thin(mx, my, 2.5, W, np.arange(len(B)))
    B = B[np.sort(kept)]
    # On a slope, on the lowest of its corners: the uphill legs sink a little rather than any float.
    zs = []
    for a, b in ((-hx, 0.0), (hx, 0.0), (-hx, prop_shapes.FOOT), (hx, prop_shapes.FOOT)):
        zs.append(ground_z(B[:, 0] + a * np.cos(B[:, 2]) + b * B[:, 3], B[:, 1] + a * np.sin(B[:, 2]) + b * B[:, 4]))
    z = np.min(zs, axis=0)
    return np.column_stack([np.mod(B[:, 0], W), B[:, 1], z, B[:, 2]])


def densify(line, W):
    """The polyline's points a metre (or less) apart, x wrapped."""
    seg = np.diff(line, axis=0)
    seg[:, 0] = wrap(seg[:, 0], W)
    n = np.maximum(1, np.ceil(np.hypot(seg[:, 0], seg[:, 1])).astype(np.int64))
    e = np.repeat(np.arange(len(seg)), n)
    t = (np.arange(n.sum()) - np.repeat(np.cumsum(n) - n, n)) / n[e]
    p = line[e] + seg[e] * t[:, None]
    p[:, 0] = np.mod(p[:, 0], W)
    return np.vstack([p, [[line[-1, 0] % W, line[-1, 1]]]])


def keepout_keys(lines_by_width, bench_xy, W):
    """The KEY_CELL cells within TREE_CLEAR of a path's edge, or BENCH_CLEAR of a bench."""
    nxk = int(round(W / KEY_CELL))
    keys = []

    def mark(x, y, r):
        rc = int(math.ceil(r / KEY_CELL))
        oy, ox = np.mgrid[-rc:rc + 1, -rc:rc + 1]
        disk = (ox * ox + oy * oy) * KEY_CELL * KEY_CELL <= (r + 0.5 * KEY_CELL) ** 2
        ox, oy = ox[disk], oy[disk]
        ix = np.floor(x / KEY_CELL).astype(np.int64)
        iy = np.floor(y / KEY_CELL).astype(np.int64)
        for a, b in zip(ox, oy):
            keys.append((iy + b) * nxk + (ix + a) % nxk)

    for lines, half in lines_by_width:
        for line in lines:
            # Points a metre apart, so the disks overlap into a solid corridor.
            p = densify(line, W)
            mark(p[:, 0], p[:, 1], half + TREE_CLEAR)
    if len(bench_xy):
        mark(bench_xy[:, 0], bench_xy[:, 1], BENCH_CLEAR)
    if not keys:
        return np.zeros(0, np.int64), nxk
    return np.unique(np.concatenate(keys)), nxk


def furnish(glades, ground_z, rng):
    """(prop, x, y, z, heading) in the clearings: logs about a ring of stones, facing it, and boulders and flowers toward the edge."""
    out = []

    def put(prop, x, y, h):
        out.append((prop, x, y, float(ground_z(np.array([x]), np.array([y]))[0]), h % (2 * math.pi)))

    for cx, cy, d in glades:
        put(prop_shapes.PROPS.index("hearth"), cx, cy, rng.uniform(0, 6.28))
        a0 = rng.uniform(0, 2 * math.pi)
        for k in range(LOGS):
            a = a0 + 2 * math.pi * k / LOGS + rng.uniform(-0.15, 0.15)
            r = 2.5 + rng.uniform(0.0, 0.3)
            put(prop_shapes.PROPS.index("log"), cx + r * math.cos(a), cy + r * math.sin(a), a - math.pi / 2)       # its -y toward the middle
        for prop, n in (("boulders", 2), ("flowers", 9)):
            for _ in range(n):
                a, r = rng.uniform(0, 2 * math.pi), d / 2 * rng.uniform(0.55, 0.95)
                put(prop_shapes.PROPS.index(prop), cx + r * math.cos(a), cy + r * math.sin(a), rng.uniform(0, 6.28))
    return out


def write_props(world, rows, W, chunk_x, chunk_y, cols):
    """props.bin: export_chunks.write_modules's format (module, number, chunk, x, y, z, heading,
    stretch, slope), number 0, unstretched, level; the benches first."""
    out = bytearray()
    for prop, x, y, z, heading in rows:
        x %= W
        i, j = int(x // chunk_x) % cols, int(y // chunk_y)
        out += struct.pack("<2H2h6f", int(prop), 0, i, j, x - (i + 0.5) * chunk_x, y - (j + 0.5) * chunk_y,
                           z, heading, 1.0, 0.0)
    path = os.path.join(world, "props.bin")
    with open(path + ".tmp", "wb") as f:
        f.write(b"BRDG" + struct.pack("<2I", MODULES_VERSION, len(rows)) + out)
    os.replace(path + ".tmp", path)


# --------------------------------------------------------------------------- #
def apply(world, report=False, seed=None):
    t0 = time.time()
    manifest_path = os.path.join(world, "manifest.json")
    manifest = json.load(open(manifest_path))
    m = manifest["map"]
    W, rows, cols = m["width"], m["rows"], m["columns"]
    seed = int(pc.SEED if seed is None else seed) * 1000003 + SEED_SALT
    rng = np.random.default_rng(seed)

    green, island, _, road = place_trees.rasterise(world, manifest, roads=True)
    c = place_trees.classify(manifest, green)
    joined, forest = c["joined"], c["forest"] & ~island
    park = joined & ~c["forest"] & ~island
    del c, green
    road_near = dilate(road, ROAD_NEAR)
    del road
    grid = Grid(joined.shape, W)
    t1 = time.time()

    hills_path = os.path.join(world, "hills.npz")
    if os.path.exists(hills_path):
        ground_z = hills.HillField.load(hills_path).surface_z
    else:
        def ground_z(x, y):
            return np.zeros(np.shape(x))

    faces = Faces(cols, m["chunk_x"], m["chunk_y"], W)
    made, stats = {}, {}
    for k, (setting, mask) in enumerate((("forest", forest), ("park", park))):
        cfg = SETTINGS[setting]
        dist = hills.chebyshev_distance(mask, DIST_CAP)
        lines, junctions, st = network(setting, mask, dist, road_near, grid,
                                       np.random.default_rng([seed, k]), seed + 101 * (k + 1))
        rgba = tuple(place_trees.rgb_bytes(cfg["rgb"])) + (cfg["alpha"],)
        half = cfg["width"] / 2
        for line in lines:
            left, right = ribbon_faces(line, half, ground_z)
            faces.strip(left, right, rgba)
        for j in junctions:
            faces.fan(disc(j, half * 1.25, ground_z), rgba)
        made[setting] = (lines, dist)
        stats[setting] = st
        if setting == "forest":
            glades = clearings(mask, dist, grid, np.random.default_rng([seed, 9]))
    t2 = time.time()

    park_lines, park_dist = made["park"]
    all_lines = made["forest"][0] + park_lines
    seats = benches(park_lines, SETTINGS["park"]["width"] / 2, park, park_dist, grid, ground_z,
                    park_lines)
    n_park = len(seats)                     # street_lamps.py stands its lamps by these, the first
    seats = np.vstack([seats, benches(made["forest"][0], SETTINGS["forest"]["width"] / 2, forest, made["forest"][1], grid, ground_z,
                                      made["forest"][0], FOREST_PITCH)])
    things = [(0, *s) for s in seats] + furnish(glades, ground_z, np.random.default_rng([seed, 10]))
    # And the benches of the cathedrals' closes.
    import cathedrals
    things += [(0, x, y, 0.0, h) for x, y, h in cathedrals.left(world, "benches")]
    write_props(world, things, W, m["chunk_x"], m["chunk_y"], cols)
    written, tris = rewrite_chunks(world, manifest, faces)
    t3 = time.time()

    hx = prop_shapes.BENCH_HALF
    bench_mid = np.column_stack([seats[:, 0] - np.sin(seats[:, 3]) * prop_shapes.SEAT_DEPTH / 2,
                                 seats[:, 1] + np.cos(seats[:, 3]) * prop_shapes.SEAT_DEPTH / 2]) if len(seats) else np.zeros((0, 2))
    keys, nxk = keepout_keys([(made["forest"][0], SETTINGS["forest"]["width"] / 2),
                              (park_lines, SETTINGS["park"]["width"] / 2)], bench_mid, W)
    glade_r = (np.column_stack([glades[:, :2], glades[:, 2] / 2 + CLEARING_TRUNKS]) if len(glades)
               else np.zeros((0, 3)))
    np.savez_compressed(os.path.join(world, "paths.npz"), keys=keys, key_cell=KEY_CELL, key_nx=nxk,
                        clearings=glade_r)

    manifest["paths"] = dict(
        file="paths.npz", lift=PATH_LIFT, alphas=dict(dirt=DIRT_ALPHA, paved=PAVED_ALPHA),
        forest=dict(width=SETTINGS["forest"]["width"], **stats["forest"]),
        park=dict(width=SETTINGS["park"]["width"], **stats["park"]),
        triangles=int(tris), benches=int(len(seats)), park_benches=int(n_park), bench_pitch=BENCH_PITCH,
        clearings=[[round(float(x), 1), round(float(y), 1), round(float(d), 1)] for x, y, d in glades])
    import export_chunks as ec              # which imports this
    manifest["props"] = dict(
        file="props.bin", modules=len(things), width=0.0,
        types=ec.module_types(prop_shapes.PROPS, prop_shapes.collision()))
    tmp = manifest_path + ".tmp"
    with open(tmp, "w") as fh:
        json.dump(manifest, fh, indent=1)
    os.replace(tmp, manifest_path)

    print(f"paths: {stats['forest']['length_km']} km of earth through the forests, "
          f"{stats['park']['length_km']} km paved through the parks, {len(glades)} clearings, "
          f"{len(seats)} benches; {tris} triangles in {written} chunks "
          f"({t3 - t0:.0f} s: raster {t1 - t0:.0f}, networks {t2 - t1:.0f}, writing {t3 - t2:.0f})")
    if report:
        for setting in ("forest", "park"):
            print(f"  {setting}: {stats[setting]}")
        print(f"  keep-out: {len(keys)} cells of {KEY_CELL} m")
    return manifest["paths"]


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--world", default=cylinder.world_dir())
    ap.add_argument("--report", action="store_true")
    a = ap.parse_args()
    apply(os.path.abspath(a.world), report=a.report)


if __name__ == "__main__":
    main()
