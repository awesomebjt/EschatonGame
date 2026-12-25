"""
road_markings.py  --  what is painted on the roads, and the manhole covers in them.

    python3 road_markings.py --world ../world [--jobs N]

Runs on a finished export, after the features and before street_life.py, which parks nobody on a crossing
(export_chunks.py runs it there). Writes world/markings.bin and the manifest's "markings" block; the
chunks don't change. Drawn by src/render/marking_renderer.*.

Everything is laid out from the kerbs in the chunks themselves (street_life.curbs), so it fits the roads that
are really there:

    stretches   two kerbs facing each other, 8, 14, 15 or 30 m apart, for as long as both run. They stop
                where a road opens into one side, so the ends of a stretch are its junctions.
    chains      stretches of a 30 m road in one line: across a side street's mouth, over a bridge (its deck
                has no kerbs) and across a junction. Its lines run on past a mouth and stop at a junction.
    crossings   a zebra at the end of every stretch that ends in a junction or a roundabout, across the road,
                with a stop line before it on the side that drives up to it. On a 30 m road with streets
                opening into one side only, one every CROSSING_APART at most.
    lines       30 m roads: a double yellow line down the middle, two dashed lane lines a side where
                street_life.py's lanes don't run, and a cycle lane between the outer lane and the parked cars.
                14 and 15 m: a dashed line down the middle. The 8 m streets, one lane between parked cars, none.
    rings       dashed circles between the lanes round every roundabout.
    car parks   the bays of the stadiums' (street_life.car_parks).
    manholes    a cast-iron cover every MANHOLE_PITCH or so along every road, in a lane rather than a wheel track.

markings.bin (little-endian; docs/WORLD_PIPELINE.md -> "Road Markings"): "MARK", u32 version 1, u32 columns,
u32 rows, u32 count; u32 offsets[columns * rows + 1], a chunk's records from offsets[j * columns + i]; then
count x 16 bytes, each a rectangle lying on the road:
    u16 x, y      its middle in the chunk, 0..65535 across it
    i16 z         mm over the map's floor, at its middle
    u16 yaw       0..65535 a full turn: its length's direction, anticlockwise from +x
    u16 length    cm
    u16 width     mm
    i16 rise      mm from the start of its length to the end
    u8  kind      KINDS
    u8  seed      its wear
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
import street_life as sl  # noqa: E402

VERSION = 1
KINDS = ["line", "dash", "double", "zebra", "manhole"]
LINE, DASH, DOUBLE, ZEBRA, MANHOLE = range(5)
ROAD_Z = -0.12

WIDTHS = (8.0, 14.0, 15.0, 30.0)
WIDE = 30.0
# Painted lines. DASH_ON and DASH_PITCH are the shader's too (fs_marking.sc).
LINE_W = 0.12
DOUBLE_W = 0.36                 # two lines of 0.12 with as much between
DASH_ON, DASH_PITCH = 3.0, 9.0
PIECE = 45.0                    # the longest piece, a whole number of dashes
LANE_LINES = (4.0, 7.5)         # off a 30 m road's middle, between and outside street_life.LANES
CYCLE = (11.0, 12.7)            # the cycle lane's edges; the parked cars are outside it
# Crossings, from the end of a stretch back along the road
ZEBRA_BACK = 1.0
ZEBRA_DEPTH = {8.0: 2.6, 14.0: 3.2, 15.0: 3.2, 30.0: 4.0}
ZEBRA_SIDE = 0.35               # m between a zebra's end and the kerb
STOP_BACK, STOP_W = 1.0, 0.35   # from the zebra to the stop line
CROSSING_APART = 140.0          # on a 30 m road where only side streets open
CLEAR = 8.0                     # a stretch shorter than its crossings and this gets none
# A junction: this far past a stretch's end the road is wider by this much, on both sides
PROBE, PROBE_SIDE = (3.0, 6.0), 5.0
MOUTH = 60.0                    # the widest junction a 30 m road's lines are carried over
BRIDGE = 700.0                  # the longest bridge, ramps included
MANHOLE_PITCH, MANHOLE_D = 55.0, 0.70
RING_LINES = (7.6, 12.9, 18.1)  # m outside a roundabout's platform: between street_life's rings
DECK_PIECE = 4.5                # on a bridge's deck, which bends


# --------------------------------------------------------------------------- #
# The roads, from the chunks
# --------------------------------------------------------------------------- #
def chunk_roads(args):
    """One chunk's kerbs, road faces and roundabouts, in map metres."""
    path, kerb_rgb, road_rgb = args
    _, _, ox, oy, v, idx = sl.read_chunk(path)
    kerbs = [(a[0] + ox, a[1] + oy, b[0] + ox, b[1] + oy, n[0], n[1]) for a, b, n in sl.curbs(v, idx, kerb_rgb)] if len(idx) else []
    faces = np.zeros((0, 3, 3))
    if len(idx):
        c = v["c"][idx[:, 0], :3].astype(int)
        faces = v["p"][idx[np.all(np.abs(c - road_rgb) <= 1, axis=1)]].astype(float) + (ox, oy, 0.0)
    data = open(path, "rb").read()
    nv, ni, nb, nm = struct.unpack_from("<4I", data, 24)
    at = 40 + nv * sl.VERTEX.itemsize + ni * 4 + nb * 20
    rounds = []
    for k in range(nm):
        size, _, x, y, _ = struct.unpack_from("<HHfff", data, at + 16 * k)
        rounds.append((size, x + ox, y + oy))
    return np.array(kerbs, float).reshape(-1, 6), faces, rounds


class Roads:
    """Whether points of the map are on a road, and how high it is there."""

    def __init__(self, faces, W):
        # Beyond both sides of the wrap too, so that a road across it is whole.
        near = 50.0
        lo, hi = faces[:, :, 0].min(1), faces[:, :, 0].max(1)
        faces = np.concatenate([faces, faces[lo < near] + (W, 0.0, 0.0), faces[hi > W - near] - (W, 0.0, 0.0)])
        self.W = W
        self.tree = shapely.STRtree(shapely.polygons(faces[:, :, :2]))
        # The bridges' decks and ramps: the only roads off ROAD_Z.
        self.deck = faces[faces[:, :, 2].max(1) > ROAD_Z + 0.005]
        self.deck_tree = shapely.STRtree(shapely.polygons(self.deck[:, :, :2]))

    def points(self, P):
        P = np.array(P, float).reshape(-1, 2)
        P[:, 0] %= self.W
        return P

    def __call__(self, P):
        P = self.points(P)
        out = np.zeros(len(P), bool)
        out[self.tree.query(shapely.points(P), "intersects")[0]] = True
        return out

    def z(self, P):
        """The road's height at each point: a deck's where one is overhead."""
        P = self.points(P)
        out = np.full(len(P), ROAD_Z)
        who, which = self.deck_tree.query(shapely.points(P), "intersects")
        if len(who):
            a, b, c = (self.deck[which, k] for k in range(3))
            x, y = P[who].T
            det = (b[:, 1] - c[:, 1]) * (a[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (a[:, 1] - c[:, 1])
            ok = np.abs(det) > 1e-9
            det = np.where(ok, det, 1.0)
            u = ((b[:, 1] - c[:, 1]) * (x - c[:, 0]) + (c[:, 0] - b[:, 0]) * (y - c[:, 1])) / det
            v = ((c[:, 1] - a[:, 1]) * (x - c[:, 0]) + (a[:, 0] - c[:, 0]) * (y - c[:, 1])) / det
            z = u * a[:, 2] + v * b[:, 2] + (1 - u - v) * c[:, 2]
            np.maximum.at(out, who[ok], z[ok])
        return out


def join(kerbs, W):
    """Kerbs laid end to end in one line, joined: rows (x, y, dx, dy, length), the way the traffic beside
    them goes: the kerb on its right, the road on its left."""
    a, b, n = kerbs[:, 0:2].copy(), kerbs[:, 2:4].copy(), kerbs[:, 4:6]
    d = np.stack([n[:, 1], -n[:, 0]], 1)
    back = np.einsum("ij,ij->i", b - a, d) < 0
    a[back], b[back] = b[back], a[back]
    # Each kerb's end to the start of the next, over the wrap too.
    shift = np.floor(b[:, 0] / W) * W
    ends = b - np.stack([shift, np.zeros(len(b))], 1)
    starts = a.copy()
    starts[:, 0] %= W
    images = np.concatenate([starts, starts + (W, 0), starts - (W, 0)])
    who, which = shapely.STRtree(shapely.points(images)).query(shapely.points(ends), "dwithin", 0.03)
    which %= len(kerbs)
    ok = (np.einsum("ij,ij->i", d[who], d[which]) > 0.99995) & (who != which)
    nxt, prev = np.full(len(kerbs), -1), np.full(len(kerbs), -1)
    for i, j in zip(who[ok], which[ok]):
        if nxt[i] < 0 and prev[j] < 0:
            nxt[i], prev[j] = j, i
    length = np.hypot(*(b - a).T)
    out, done = [], np.zeros(len(kerbs), bool)
    for first in list(np.nonzero(prev < 0)[0]) + list(range(len(kerbs))):     # the second: a closed ring round the map
        if done[first]:
            continue
        L, end, k = 0.0, a[first], first
        while k >= 0 and not done[k]:
            done[k] = True
            L += length[k]
            end = end + (b[k] - a[k])
            k = nxt[k]
        g = (end - a[first]) / max(L, 1e-9)
        out.append((*a[first], *(g / np.hypot(*g)), L))
    return np.array(out)


def stretches(runs, W):
    """(x, y, dx, dy, length, width): the middle of the road wherever two kerbs face each other."""
    p, d, L = runs[:, 0:2], runs[:, 2:4], runs[:, 4]
    left = np.stack([-d[:, 1], d[:, 0]], 1)
    q = p + d * L[:, None]
    n = len(runs)
    images = np.concatenate([np.stack([p + s, q + s], 1) for s in ((0, 0), (W, 0), (-W, 0))])
    tree = shapely.STRtree(shapely.linestrings(images))
    reach = max(WIDTHS) + 0.5
    boxes = shapely.polygons(np.stack([p, q, q + left * reach, p + left * reach], 1))
    who, which = tree.query(boxes, "intersects")
    image, which_run = which, which % n
    keep = (np.einsum("ij,ij->i", d[who], d[which_run]) < -0.99995) & (who < which_run)
    who, image, which_run = who[keep], image[keep], which_run[keep]
    out = []
    for i, m in zip(who, image):
        a2, b2 = images[m] - p[i]
        w = float(a2 @ left[i])
        width = min(WIDTHS, key=lambda v: abs(v - w))
        if abs(width - w) > 0.25:
            continue
        s0, s1 = max(0.0, min(a2 @ d[i], b2 @ d[i])), min(L[i], max(a2 @ d[i], b2 @ d[i]))
        if s1 - s0 > 3.0:
            c = p[i] + d[i] * s0 + left[i] * (w / 2)
            out.append((*c, *d[i], s1 - s0, width))
    return np.array(out)


def chains(st, on_road, W):
    """30 m stretches in one line: [[(stretch, s0, s1), ...] along the first one's direction, with its start]."""
    n = len(st)
    # Every stretch both ways round, so that each end has something that starts there.
    fwd = [(st[k, 0:2], st[k, 2:4], st[k, 4]) for k in range(n)]
    ends = np.array([p + d * L for p, d, L in fwd] + [p for p, _, _ in fwd])        # end k: k's end; n + k: its start
    out_dir = np.array([d for _, d, _ in fwd] + [-d for _, d, _ in fwd])
    e = ends.copy()
    e[:, 0] %= W
    images = np.concatenate([e, e + (W, 0), e - (W, 0)])
    tree = shapely.STRtree(shapely.points(images))
    links = {}
    reach = shapely.linestrings(np.stack([e + out_dir * 0.5, e + out_dir * BRIDGE], 1))
    who, which = tree.query(reach, "dwithin", 0.35)
    best = {}
    for i, m in zip(who, which):
        j = m % (2 * n)
        if j % n == i % n or out_dir[i] @ out_dir[j] > -0.9998:
            continue
        gap = float((images[m] - e[i]) @ out_dir[i])
        if gap > 0 and (i not in best or gap < best[i][0]):
            best[i] = (gap, j)
    for i, (gap, j) in best.items():
        if best.get(j, (0, -1))[1] != i or i in links:
            continue
        if gap > MOUTH:         # a bridge, if there is road all the way
            s = np.arange(5.0, gap, 5.0)
            if not on_road(e[i] + out_dir[i] * s[:, None]).all():
                continue
        links[i], links[j] = (gap, j), (gap, i)
    out, done = [], np.zeros(n, bool)
    # From the ends that lead nowhere; then whatever closes on itself round the cylinder.
    order = [k for k in range(2 * n) if k not in links] + list(range(2 * n))
    for end in order:
        k = end % n
        if done[k]:
            continue
        forward = end >= n              # leaving through the other end
        origin, d = (st[k, 0:2], st[k, 2:4]) if forward else (st[k, 0:2] + st[k, 2:4] * st[k, 4], -st[k, 2:4])
        row, s = [], 0.0
        while not done[k]:
            done[k] = True
            row.append((s, s + st[k, 4]))
            s += st[k, 4]
            link = links.get(k if forward else n + k)
            if link is None:
                break
            s += link[0]
            forward = link[1] >= n
            k = link[1] % n
        out.append((origin, d, row))
    return out


# --------------------------------------------------------------------------- #
# What is painted
# --------------------------------------------------------------------------- #
def less(spans, holes):
    """Intervals without others."""
    for h0, h1 in holes:
        spans = [q for a, b in spans for q in ((a, min(b, h0)), (max(a, h1), b)) if q[1] - q[0] > 0.5]
    return spans


class Paint:
    def __init__(self, roads, seed):
        self.rows, self.roads = [], roads
        self.rng = np.random.default_rng([seed, 0x9A17])

    def add(self, kind, c, d, length, width, z=ROAD_Z, rise=0.0):
        self.rows.append((kind, c[0], c[1], z, math.atan2(d[1], d[0]), length, width, rise, int(self.rng.integers(256))))

    def run(self, kind, o, d, s0, s1, width, deck=False):
        """A line along the road from s0 to s1."""
        if not deck:
            while s1 - s0 > 0.05:
                e = min(s1, s0 + PIECE)
                self.add(kind, o + d * ((s0 + e) / 2), d, e - s0, width)
                s0 = e
            return
        cuts = []
        if kind == DASH:            # each dash its own
            kind, s = LINE, s0
            while s < s1:
                cuts += [(s, min(s1, s + DASH_ON / 2)), (min(s1, s + DASH_ON / 2), min(s1, s + DASH_ON))]
                s += DASH_PITCH
        else:
            n = max(1, math.ceil((s1 - s0) / DECK_PIECE))
            cuts = [(s0 + (s1 - s0) * k / n, s0 + (s1 - s0) * (k + 1) / n) for k in range(n)]
        cuts = [c for c in cuts if c[1] - c[0] > 0.05]
        if not cuts:
            return
        z = self.roads.z([o + d * s for cut in cuts for s in cut]).reshape(-1, 2)
        for (a, b), (z0, z1) in zip(cuts, z):
            self.add(kind, o + d * ((a + b) / 2), d, b - a, width, (z0 + z1) / 2, z1 - z0)

    def crossing(self, o, d, end, width):
        """A zebra across the road just before its end at o + d end, d the way out of the stretch, and the
        stop line of the traffic going that way (it keeps right). Returns how far back it all reaches."""
        depth = ZEBRA_DEPTH[width]
        across = np.array([d[1], -d[0]])
        self.add(ZEBRA, o + d * (end - ZEBRA_BACK - depth / 2), across, width - 2 * ZEBRA_SIDE, depth)
        back = ZEBRA_BACK + depth
        if width > 8.0:
            half = width / 2 - ZEBRA_SIDE
            self.add(LINE, o + d * (end - back - STOP_BACK) + across * (0.25 + half / 2), across, half - 0.25, STOP_W)
            back += STOP_BACK + STOP_W
        return back

    def manholes(self, o, d, s0, s1, offsets):
        s = s0 + 10.0 + self.rng.uniform(0, MANHOLE_PITCH)
        right = np.array([d[1], -d[0]])
        while s < s1 - 10.0:
            off = offsets[int(self.rng.integers(len(offsets)))]
            self.add(MANHOLE, o + d * s + right * (off + self.rng.uniform(-0.15, 0.15)), d, MANHOLE_D, MANHOLE_D)
            s += MANHOLE_PITCH * self.rng.uniform(0.75, 1.25)


def opens(on_road, o, d, s, width):
    """How the road opens out just past s: (on its right, on its left)."""
    right = np.array([d[1], -d[0]])
    side = width / 2 + PROBE_SIDE
    P = [o + d * (s + a) + right * (g * side) for g in (1, -1) for a in PROBE] + [o + d * (s + a) for a in PROBE]
    r = on_road(P)
    return (bool(r[0:2].any()), bool(r[2:4].any())) if r[4:].any() else (False, False)


def narrow(paint, st, on_road):
    """Streets under 30 m: each stretch on its own."""
    crossings = 0
    for x, y, dx, dy, L, w in st:
        o, d = np.array([x, y]), np.array([dx, dy])
        ends = [all(opens(on_road, o + d * L, d, 0.0, w)), all(opens(on_road, o, -d, 0.0, w))]
        # A quay street stops under the foot of a bridge: that is no crossing.
        ends = [e and z < ROAD_Z + 0.05 for e, z in zip(ends, on_road.z([o + d * L, o]))]
        need = ZEBRA_DEPTH[w] + ZEBRA_BACK
        if L < sum(ends) * need + CLEAR:
            ends = [False, False]
        a = paint.crossing(o + d * L, d, 0.0, w) if ends[0] else 0.0
        b = paint.crossing(o, -d, 0.0, w) if ends[1] else 0.0
        crossings += sum(ends)
        if w > 8.0 and L - a - b > 6.0:
            paint.run(DASH, o, d, b, L - a, LINE_W)
        paint.manholes(o, d, b, L - a, (-1.6, 1.6) if w == 8.0 else (-2.6, 2.6))
    return crossings


def over_bridge(on_road, o, d, s, rounds):
    """How much further than s the road goes on over a bridge that begins there and ends without kerbs of its
    own (at a roundabout by the river): 0 if it doesn't."""
    at = np.arange(2.0, BRIDGE, 2.0)
    P = o + d * (s + at[:, None])
    if not (on_road.z(P[at < 40.0]) > ROAD_Z + 0.05).any():
        return 0.0
    off = ~on_road(P)
    for x, y, r in rounds:
        g = P - (x, y)
        g[:, 0] -= on_road.W * np.round(g[:, 0] / on_road.W)
        off |= np.hypot(*g.T) < r
    n = int(np.argmax(off)) if off.any() else len(at)
    return float(at[n - 1]) if n and (on_road.z(P[:n]) > ROAD_Z + 0.05).any() else 0.0


def wide(paint, rows, on_road, rounds):
    """30 m roads, chain by chain."""
    crossings = 0
    for o, d, row in rows:
        blocked, open_side = [], {1: [], -1: []}        # where no line runs; where one side is a street's mouth
        last = -1e9

        def cross(end, way):
            """A crossing at `end`, seen from the stretch it closes: way +1 at its far end, -1 at its near one."""
            nonlocal crossings, last
            back = paint.crossing(o + d * end, d * way, 0.0, WIDE)
            blocked.append((end - back, end) if way > 0 else (end, end + back))
            crossings += 1
            last = end

        room = ZEBRA_BACK + ZEBRA_DEPTH[WIDE] + STOP_BACK + STOP_W
        long_ = [b - a > 2 * room + CLEAR for a, b in row]
        end = row[-1][1]
        before, after = over_bridge(on_road, o, -d, 0.0, rounds), over_bridge(on_road, o, d, end, rounds)
        if not before and long_[0] and all(opens(on_road, o, -d, 0.0, WIDE)):
            cross(row[0][0], -1)
        for k in range(1, len(row)):
            g0, g1 = row[k - 1][1], row[k][0]
            # Over a bridge, or a wedge of pavement between two roads that is narrower than any street.
            if not 7.5 < g1 - g0 <= MOUTH or on_road.z(o + d * ((g0 + g1) / 2))[0] > ROAD_Z + 0.05:
                continue
            right, left = opens(on_road, o, d, (g0 + g1) / 2 - PROBE[0], WIDE)
            if right and left:
                blocked.append((g0, g1))
                if long_[k - 1]:
                    cross(g0, 1)
                if long_[k]:
                    cross(g1, -1)
                continue
            for side, is_open in ((1, right), (-1, left)):
                if is_open:
                    open_side[side].append((g0, g1))
            if (right or left) and long_[k - 1] and g0 - last > CROSSING_APART:
                cross(g0, 1)
        if not after and long_[-1] and all(opens(on_road, o + d * end, d, 0.0, WIDE)):
            cross(end, 1)
        start, end = -before, end + after
        rt = np.array([d[1], -d[0]])
        # Where it is off the street's level: a bridge.
        at = np.arange(start, end, 4.0)
        up = np.concatenate([[False], on_road.z(o + d * at[:, None]) > ROAD_Z + 0.003, [False]])
        rises, falls = np.nonzero(up[1:] & ~up[:-1])[0], np.nonzero(up[:-1] & ~up[1:])[0]
        near = []
        for a, b in zip(rises, falls):
            if near and at[a] - near[-1][1] < 20.0:
                near[-1] = (near[-1][0], at[b - 1] + 4.0)
            else:
                near.append((at[a] - 4.0, at[b - 1] + 4.0))
        for holes, lines in ((blocked, [(DOUBLE, 0.0, DOUBLE_W)] + [(DASH, s * u, LINE_W) for s in (1, -1) for u in LANE_LINES]),
                             (blocked + open_side[1], [(LINE, u, LINE_W) for u in CYCLE]),
                             (blocked + open_side[-1], [(LINE, -u, LINE_W) for u in CYCLE])):
            whole = less([(start, end)], holes)
            flat = less(whole, near)
            over = [(max(a, n0), min(b, n1)) for a, b in whole for n0, n1 in near if min(b, n1) - max(a, n0) > 0.5]
            for kind, u, w in lines:
                for a, b in flat:
                    paint.run(kind, o + rt * u, d, a, b, w)
                for a, b in over:
                    paint.run(kind, o + rt * u, d, a, b, w, deck=True)
        for a, b in less([(start, end)], blocked + near):
            paint.manholes(o, d, a, b, (-9.2, -5.75, -2.2, 2.2, 5.75, 9.2))
    return crossings


def rings(paint, rounds, manifest):
    names = {r["name"]: r for r in manifest["roundabouts"]}
    for size, x, y in rounds:
        r = names["SML"[size]]
        for u in RING_LINES:
            R = r["platform_radius"] + u
            n = int(2 * math.pi * R / (DASH_ON + 3.0))
            for k in range(n):
                th = 2 * math.pi * k / n
                paint.add(LINE, (x + R * math.cos(th), y + R * math.sin(th)), (-math.sin(th), math.cos(th)), DASH_ON, LINE_W)


def car_parks(paint, manifest):
    """The bays' lines, where street_life.car_parks puts the cars."""
    for site in manifest.get("features", {}).get("sites", ()):
        if "parking" not in site:
            continue
        x0, y0, x1, y1 = site["parking"]
        x0, x1, y0, y1 = x0 + 14.0, x1 - 14.0, y0 + 14.0, y1 - 14.0
        x = x0
        while x + 2 * 5.2 <= x1:
            n = int((y1 - y0) / 2.6)
            for k in range(n + 1):
                paint.add(LINE, (x + 5.2, y0 + 2.6 * k), (1.0, 0.0), 10.4, 0.10, site.get("parking_z", 0.0))
            paint.run(LINE, np.array([x + 5.2, y0]), np.array([0.0, 1.0]), 0.0, 2.6 * n, 0.10)
            x += 2 * 5.2 + 7.0


# --------------------------------------------------------------------------- #
# The file
# --------------------------------------------------------------------------- #
RECORD = np.dtype([("x", "<u2"), ("y", "<u2"), ("z", "<i2"), ("yaw", "<u2"), ("length", "<u2"), ("width", "<u2"),
                   ("rise", "<i2"), ("kind", "u1"), ("seed", "u1")])


def write(world, manifest, rows):
    m = manifest["map"]
    cx, cy, cols, nrows = m["chunk_x"], m["chunk_y"], m["columns"], m["rows"]
    a = np.array(rows, float)
    px, py = np.mod(a[:, 1], m["width"]), a[:, 2]
    i = np.floor(px / cx).astype(np.int64) % cols
    j = np.clip(np.floor(py / cy).astype(np.int64), 0, nrows - 1)
    chunk = j * cols + i
    order = np.argsort(chunk, kind="stable")
    a, px, py, i, j, chunk = a[order], px[order], py[order], i[order], j[order], chunk[order]
    offsets = np.zeros(cols * nrows + 1, np.uint32)
    np.add.at(offsets, chunk + 1, 1)
    offsets = np.cumsum(offsets).astype("<u4")
    rec = np.zeros(len(a), RECORD)
    rec["x"] = np.clip(np.round((px / cx - i) * 65535), 0, 65535)
    rec["y"] = np.clip(np.round((py / cy - j) * 65535), 0, 65535)
    rec["z"] = np.round(a[:, 3] * 1000)
    rec["yaw"] = np.round(np.mod(a[:, 4], 2 * math.pi) / (2 * math.pi) * 65536).astype(np.int64) % 65536
    rec["length"], rec["width"] = np.round(a[:, 5] * 100), np.round(a[:, 6] * 1000)
    rec["rise"], rec["kind"], rec["seed"] = np.round(a[:, 7] * 1000), a[:, 0], a[:, 8]
    path = os.path.join(world, "markings.bin")
    with open(path + ".tmp", "wb") as f:
        f.write(b"MARK" + struct.pack("<4I", VERSION, cols, nrows, len(a)))
        f.write(offsets.tobytes())
        f.write(rec.tobytes())
    os.replace(path + ".tmp", path)
    return np.bincount(rec["kind"], minlength=len(KINDS))


def zebras(world, manifest):
    """The crossings of a finished markings.bin: (x, y, yaw, length, width), map metres. For street_life.py."""
    path = os.path.join(world, manifest.get("markings", {}).get("file", "markings.bin"))
    if not os.path.exists(path):
        return np.zeros((0, 5))
    data = open(path, "rb").read()
    _, cols, rows, n = struct.unpack_from("<4I", data, 4)
    offsets = np.frombuffer(data, "<u4", cols * rows + 1, 20)
    rec = np.frombuffer(data, RECORD, n, 20 + 4 * (cols * rows + 1))
    chunk = np.repeat(np.arange(cols * rows), np.diff(offsets.astype(np.int64)))
    m = manifest["map"]
    z = rec["kind"] == ZEBRA
    x = (chunk[z] % cols + rec["x"][z] / 65535) * m["chunk_x"]
    y = (chunk[z] // cols + rec["y"][z] / 65535) * m["chunk_y"]
    return np.stack([x, y, rec["yaw"][z] * (2 * math.pi / 65536), rec["length"][z] / 100, rec["width"][z] / 1000], 1)


def apply(world, jobs=None):
    t0 = time.time()
    path = os.path.join(world, "manifest.json")
    manifest = json.load(open(path))
    W = manifest["map"]["width"]
    cpus = os.cpu_count() or 4
    jobs = max(1, min(jobs or cpus // 4, cpus // 2))
    mats = manifest["materials"]
    tasks = [(os.path.join(world, c["file"]), sl.rgb_bytes(mats["8"]), sl.rgb_bytes(mats["2"]))
             for c in sorted(manifest["chunks"], key=lambda c: (c["j"], c["i"])) if 0 <= c["j"] < manifest["map"]["rows"]]
    kerbs, faces, rounds = [], [], []
    with Pool(jobs) as pool:
        for k, f, r in pool.imap(chunk_roads, tasks, chunksize=16):
            kerbs.append(k)
            faces.append(f)
            rounds += r
    on_road = Roads(np.concatenate(faces), W)
    runs = join(np.concatenate(kerbs), W)
    st = stretches(runs, W)
    by_width = {w: float(st[st[:, 5] == w, 4].sum()) / 1000 for w in WIDTHS}
    seed = 0
    try:
        import paris_city as pc
        seed = pc.SEED
    except ImportError:
        pass
    paint = Paint(on_road, seed)
    rows = chains(st[st[:, 5] == WIDE], on_road, W)
    radius = {k: r["road_radius"] for k, r in enumerate(manifest["roundabouts"])}
    crossings = wide(paint, rows, on_road, [(x, y, radius[k]) for k, x, y in rounds]) + narrow(paint, st[st[:, 5] < WIDE], on_road)
    rings(paint, rounds, manifest)
    car_parks(paint, manifest)
    counts = write(world, manifest, paint.rows)
    manifest["markings"] = dict(file="markings.bin", count=int(counts.sum()),
                                kinds={k: int(n) for k, n in zip(KINDS, counts)})
    with open(path + ".tmp", "w") as fh:
        json.dump(manifest, fh, indent=1)
    os.replace(path + ".tmp", path)
    roads = ", ".join(f"{by_width[w]:.0f} km at {w:g} m" for w in WIDTHS)
    print(f"road markings: {crossings} crossings, {counts[MANHOLE]} manholes, {counts.sum()} pieces on {len(rows)} main roads "
          f"and {int((st[:, 5] < WIDE).sum())} stretches of street ({roads}); {time.time() - t0:.0f} s")
    return manifest["markings"]


def main():
    ap = argparse.ArgumentParser(description="tools/road_markings.py")
    ap.add_argument("--world", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "world"))
    ap.add_argument("--jobs", type=int, default=None)
    a = ap.parse_args()
    apply(a.world, a.jobs)


if __name__ == "__main__":
    main()
