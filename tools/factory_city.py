"""
factory_city.py  --  the factories and forests along the lateral maglev lines.

From one skyscraper strip (grid_city.py) to the next, a lateral line runs up the middle of one
straight belt, 0.7 km wide: 2 km of factories against the first strip, then unbroken forest,
then 2 km of factories against the second. The factories are long sheds of corrugated steel,
20 to 100 m wide, 100 to 300 m long and at most 15 m high, all lying along the cylinder's
axis, one row deep on either side of the line: one block each side.

    line      up the middle: the lateral line. In the factories it has a freight road either
              side, in line with the strip's mall; in the forest, a cutting (grid_city.CORRIDOR)
    streets   across the line between the blocks of sheds, and along it between the rows. The
              forest has none, and the river's quay streets stop at its edge
    outline   an avenue all round the belt, which the old city's boulevards run into and its
              streets give onto, as at a strip's edge, and one between factories and forest.
              At the strips it is their own edge avenue
    river     nothing bridges it: roads stop at the quays and the sheds keep clear, so where it
              runs through the factories there are shorter rows. The forest grows to its banks

Coordinates: `p` is metres out from the strip's axis, `v` metres from the lateral line (+y).
The two sides of the line mirror each other, and so do the factories on a strip's two sides.

grid_city.plan_zones() gives every Zone its `works` (factories) and `forests`; the rest is
called from there and from paris_city. Like the strips, nothing here depends on the region
being generated.
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import grid_city as gc  # noqa: E402
import paris_city as pc  # noqa: E402

# --------------------------------------------------------------------------- #
# CONFIG
# --------------------------------------------------------------------------- #
LENGTH = pc.setting("works.length", 2000.0, 700.0, 2850.0)   # out from the strip's edge
ROWS = pc.setting("works.rows", 1, 1, 4)    # of sheds, either side of the line
SHED_MAX = 300.0            # a row's depth: the longest shed
ROAD, WALK = gc.STREET_ROAD, gc.STREET_WALK
OUTLINE_ROAD, OUTLINE_WALK = pc.MAJOR_WIDTH, gc.AVENUE_WALK
ROW_PITCH = SHED_MAX + ROAD + 2.0 * WALK
FREIGHT_V = gc.MALL_LAWN + gc.MALL_ROAD / 2.0           # the freight roads, as the mall's
FIRST_V = gc.MALL_HALF                                  # the first row's building line
BLOCKS = max(2, round(LENGTH / 2000.0 * 7))     # along the line, a street between each two
YARD = 14.0                 # least gap between two sheds side by side
END_YARD = 18.0             # ... and end to end, where the river cuts a row in two

BASE_P = gc.EDGE_U                                      # the strip's edge avenue
FAR_P = gc.ZONE_WIDTH / 2.0 + LENGTH - OUTLINE_ROAD / 2.0       # the avenue at the forest
_RIM = OUTLINE_ROAD / 2.0 + OUTLINE_WALK                # outline's middle to a building line
HALF_V = FIRST_V + (ROWS - 1) * ROW_PITCH + SHED_MAX + _RIM     # half the belt, to the avenue's middle

P0, P1 = BASE_P + _RIM, FAR_P - _RIM                    # the blocks, from first to last
BLOCK_W = (P1 - P0 - (BLOCKS - 1) * (ROAD + 2.0 * WALK)) / BLOCKS

SIDE_IDS = 200000           # the outlines' ids in the road graph (Road.side)


class _Rect:
    """Part of a belt: p0 .. p1 out from strip `zone` on its +x or -x side (sg), along the
    lateral line `k`, bounded by the middles of the avenues round it."""

    def __init__(self, zone, sg, k, p0, p1):
        self.zone, self.sg, self.k = zone.index, sg, k
        self.xc, self.y = zone.xc, gc.STATION_Y0 + gc.STATION_PITCH * k
        self.p0, self.p1 = p0, p1
        # The belt's sides are straight through from strip to strip, so its parts share their ids.
        belt = zone.index if sg > 0 else (zone.index - 1) % gc.ZONES
        self.side0 = SIDE_IDS + 100 * belt + 8 * k

    def world(self, p, v):
        return self.xc + self.sg * p, self.y + v

    def local(self, q):
        return self.sg * pc.wrapdx(q[0] - self.xc), q[1] - self.y

    def polygon(self, grow=OUTLINE_ROAD / 2.0):
        """It out to `grow` metres past the outline's middle, counter-clockwise."""
        x0, x1 = sorted(self.world(p, 0.0)[0] for p in (self.p0 - grow, self.p1 + grow))
        y0, y1 = self.y - HALF_V - grow, self.y + HALF_V + grow
        return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]

    def distance(self, q):
        """Metres from q to the outline's outer kerb; 0 inside."""
        p, v = self.local(q)
        h = OUTLINE_ROAD / 2.0
        return math.hypot(max(self.p0 - h - p, 0.0, p - self.p1 - h), max(abs(v) - HALF_V - h, 0.0))

    def holds(self, q, tol=1.0):
        """Whether q is inside the outline's middle, or on it."""
        p, v = self.local(q)
        return self.p0 - tol < p < self.p1 + tol and abs(v) < HALF_V + tol

    def _long_sides(self):
        """The belt's two sides, with it on their left: +x below the line, -x above."""
        (x0, y0), _, (x1, y1), _ = self.polygon(0.0)
        return [((x0, y0), (x1, y0), self.side0), ((x1, y1), (x0, y1), self.side0 + 1)]


class Works(_Rect):
    """The factories on one side of a strip, along one line."""

    def __init__(self, zone, sg, k):
        super().__init__(zone, sg, k, BASE_P, FAR_P)
        # The strip's ends, seen from this line: past them the base needs an avenue of its own.
        self.strip_v = (zone.y0 - self.y, zone.y1 - self.y)

    def outline(self):
        """The avenues round it as (a, b, side id), the factories on their left, in the strip's
        own x."""
        s = self.sg
        own = self.side0 + (2 if s > 0 else 4)      # not shared with the belt's other end
        out = self._long_sides()
        out.append((self.world(FAR_P, -s * HALF_V), self.world(FAR_P, s * HALF_V), own))
        lo, hi = self.strip_v
        if lo > -HALF_V:            # the base past the strip's end
            a, b = self.world(BASE_P, lo), self.world(BASE_P, -HALF_V)
            out.append((a, b, own + 1) if s > 0 else (b, a, own + 1))
        if hi < HALF_V:
            a, b = self.world(BASE_P, HALF_V), self.world(BASE_P, hi)
            out.append((a, b, own + 1) if s > 0 else (b, a, own + 1))
        return out

    def base(self):
        """The stretch of the strip's side it stands against, y0 .. y1."""
        return self.y - HALF_V, self.y + HALF_V


class Forest(_Rect):
    """What lies between a strip's factories on its +x side and the next strip's, along one line."""

    def __init__(self, zone, k):
        super().__init__(zone, 1.0, k, FAR_P, pc.MAP_W / gc.ZONES - FAR_P)

    def outline(self):
        """As Works.outline(). The avenues at its two ends are the factories'."""
        return self._long_sides()

    def ground(self):
        """The forest itself, inside the avenues' pavements: x0, y0, x1, y1. x1 may pass MAP_W."""
        (x0, y0), _, (x1, y1), _ = self.polygon(-_RIM)
        return x0, y0, x1, y1


def plan(zone):
    """A strip's (works, forests)."""
    lines = range(gc.STATIONS)
    return [Works(zone, sg, k) for k in lines for sg in (-1.0, 1.0)], [Forest(zone, k) for k in lines]


def belt_parts(zone):
    return zone.works + zone.forests


def _images(rects, reg):
    """(rect, x shift) for every copy that touches the box reg."""
    out = []
    for f in rects:
        (x0, y0), _, (x1, y1), _ = f.polygon()
        if y1 <= reg[1] or y0 >= reg[3]:
            continue
        out += [(f, sh) for sh in (-pc.MAP_W, 0.0, pc.MAP_W) if x1 + sh > reg[0] and x0 + sh < reg[2]]
    return out


def works_images(zones, reg):
    return _images([f for z in zones for f in z.works], reg)


def forest_images(zones, reg):
    return _images([f for z in zones for f in z.forests], reg)


# --------------------------------------------------------------------------- #
# Roads
# --------------------------------------------------------------------------- #
def outline_roads(river, zones, avenue_bridges):
    """The outlines as 30 m roads, without what the river or an edge avenue's bridge takes."""
    out = []
    for z in zones:
        for f in belt_parts(z):
            for a, b, side in f.outline():
                for p, q in gc._dry_runs(river, a, b):
                    for c, d in _clear_of(avenue_bridges, p, q):
                        # In pieces of a few blocks, as the edge avenues.
                        n = max(1, round(math.dist(c, d) / 400.0))
                        pts = [pc.add(c, pc.mul(pc.sub(d, c), k / n)) for k in range(n + 1)]
                        out += [gc.Road(s, e, "works", side) for s, e in zip(pts, pts[1:])]
    return out


def _clear_of(bridges, a, b):
    """The parts of a -> b that keep off every bridge's ramps and stonework."""
    L, t = math.dist(a, b), pc.unit(pc.sub(b, a))
    n = max(1, math.ceil(L / 5.0))
    near = [br for br in bridges
            if abs(pc.wrapdx(br.at(br.length / 2)[0] - (a[0] + b[0]) / 2)) < L + br.length
            and abs(br.at(br.length / 2)[1] - (a[1] + b[1]) / 2) < L + br.length]
    if not near:
        return [(a, b)]
    keep, reach = [], pc.MAJOR_WIDTH + 5.0
    for k in range(n + 1):
        q = pc.add(a, pc.mul(t, L * k / n))
        ok = True
        for br in near:
            base = br.at(0.0)
            d = (pc.wrapdx(q[0] - base[0]), q[1] - base[1])
            along, off = pc.dot(d, br.t), abs(pc.cross(br.t, d))
            ok = ok and not (off < reach and br.start - reach < along < br.end + reach)
        keep.append(ok)
    out, k = [], 0
    while k <= n:
        if not keep[k]:
            k += 1
            continue
        k0 = k
        while k < n and keep[k + 1]:
            k += 1
        if L * (k - k0) / n > 15.0:
            out.append((pc.add(a, pc.mul(t, L * k0 / n)), pc.add(a, pc.mul(t, L * k / n))))
        k += 1
    return out


def block_p(k):
    """Where block k starts, counted from the strip."""
    return P0 + k * (BLOCK_W + ROAD + 2.0 * WALK)


def street_lines():
    """The streets within the factories, as ((p, v), (p, v), half width)."""
    out = [((BASE_P, sg * FREIGHT_V), (FAR_P, sg * FREIGHT_V), gc.MALL_ROAD / 2.0) for sg in (-1.0, 1.0)]
    for k in range(1, BLOCKS):                          # between the blocks, across the line
        p = block_p(k) - WALK - ROAD / 2.0
        out.append(((p, -HALF_V), (p, HALF_V), ROAD / 2.0))
    for r in range(1, ROWS):                            # between the rows
        v = FIRST_V + r * ROW_PITCH - WALK - ROAD / 2.0
        out += [((BASE_P, sg * v), (FAR_P, sg * v), ROAD / 2.0) for sg in (-1.0, 1.0)]
    return out


def streets(river, works):
    """The factories' own streets on dry land: [(a, b, half width)], in the strip's x."""
    return [(a, b, half) for (p0, v0), (p1, v1), half in street_lines()
            for a, b in gc._dry_runs(river, works.world(p0, v0), works.world(p1, v1))]


def outside_forests(zones, streets, reg):
    """Streets (polylines) without what runs through a forest: the quays stop at the avenues
    along its edge."""
    boxes = []
    for f, sh in forest_images(zones, (reg[0] - 1000, reg[1] - 1000, reg[2] + 1000, reg[3] + 1000)):
        (x0, y0), _, (x1, y1), _ = f.polygon(0.0)
        boxes.append((x0 + sh, y0, x1 + sh, y1))
    for b in boxes:
        out = []
        for line in streets:
            run = [line[0]]
            for p, q in zip(line, line[1:]):
                c = pc.clip_segment(p, q, *b)
                if c is None or math.dist(*c) < 1e-6:
                    run.append(q)
                    continue
                if math.dist(p, c[0]) > 1e-6:
                    run.append(c[0])
                if len(run) > 1:
                    out.append(run)
                run = [c[1]] if math.dist(c[1], q) < 1e-6 else [c[1], q]
            if len(run) > 1:
                out.append(run)
        streets = out
    return streets


# --------------------------------------------------------------------------- #
# Sheds
# --------------------------------------------------------------------------- #
def _lanes(rng):
    """A block cut into strips for sheds side by side: [(left, width)], filling BLOCK_W."""
    widths = sorted({T.F for T in pc.FACTORY_TYPES})
    row, room = [], BLOCK_W
    while True:
        fits = [w for w in widths if w <= room + 1e-6]
        if not fits:
            break
        # Wide ones likelier, or a block would be all narrow sheds.
        w = rng.choices(fits, weights=[math.sqrt(q) for q in fits])[0]
        row.append(w)
        room -= w + YARD
    rng.shuffle(row)
    gap = (BLOCK_W - sum(row)) / (len(row) - 1) if len(row) > 1 else 0.0
    out, u = [], 0.0 if len(row) > 1 else (BLOCK_W - row[0]) / 2.0
    for w in row:
        out.append((u, w))
        u += w + gap
    return out


def _dry_stretches(river, works, p0, p1, v0, v1):
    """The parts of v0 .. v1 (v outward, v0 < v1 in |v|) where p0 .. p1 keeps clear of the quays."""
    step = 4.0
    n = int((v1 - v0) / step)
    if n < 1:
        return []
    ps = [p0 + (p1 - p0) * k / max(1, math.ceil((p1 - p0) / 25.0)) for k in range(max(1, math.ceil((p1 - p0) / 25.0)) + 1)]
    mid = works.world((p0 + p1) / 2.0, (v0 + v1) / 2.0)
    if river.signed(mid) > gc.QUAY_CLEAR + math.hypot(p1 - p0, v1 - v0) / 2.0:
        return [(v0, v1)]
    dry = [all(river.signed(works.world(p, v0 + step * k)) > gc.QUAY_CLEAR for p in ps) for k in range(n + 1)]
    out, k = [], 0
    while k <= n:
        if not dry[k]:
            k += 1
            continue
        k0 = k
        while k < n and dry[k + 1]:
            k += 1
        out.append((v0 + step * k0, v1 if k == n else v0 + step * k))
        k += 1
    return out


def sheds(river, works):
    """The factories: [(type, plot polygon)], in the strip's x."""
    out = []
    for k in range(BLOCKS):
        for sg in (-1.0, 1.0):
            rng = pc.sub_rng("works", works.zone, int(works.sg), works.k, k, int(sg))
            for r in range(ROWS):
                v0 = FIRST_V + r * ROW_PITCH
                lo, hi = (v0, v0 + SHED_MAX) if sg > 0 else (-v0 - SHED_MAX, -v0)
                for left, w in _lanes(rng):
                    p0 = block_p(k) + left
                    for a, b in _dry_stretches(river, works, p0, p0 + w, lo, hi):
                        out += _row(works, rng, w, p0 + w / 2.0, a, b, sg)
    return out


def _row(works, rng, w, pm, lo, hi, sg):
    """Sheds of width w end to end over lo .. hi, the first against the end nearer the line."""
    kinds = sorted((T for T in pc.FACTORY_TYPES if T.F == w), key=lambda T: T.D)
    out, room = [], hi - lo
    at = lo if sg > 0 else hi
    while room >= kinds[0].D - 1e-6:
        fits = [T for T in kinds if T.D <= room + 1e-6]
        T = fits[-1] if rng.random() < 0.7 else rng.choice(fits)
        # Front (its street doors) toward the line. T.world lays depth out to the left of the front.
        x, y = works.world(pm, at)
        t, n = ((1.0, 0.0), (0.0, 1.0)) if sg > 0 else ((-1.0, 0.0), (0.0, -1.0))
        out.append((T, T.world((x - t[0] * T.F / 2.0, y), t, n)))
        at += sg * (T.D + END_YARD)
        room -= T.D + END_YARD
    return out


def fill_region(river, zones, reg):
    """The sheds near reg, in reg's own x."""
    out = []
    for f, sh in works_images(zones, reg):
        out += [(T, [(x + sh, y) for x, y in poly]) for T, poly in sheds(river, f)]
    return out


def works_block(zones):
    """The manifest's list of factory districts: x0, y0, x1, y1 to the outline avenue's outer
    kerb. x may pass either end of the map."""
    out = []
    for z in zones:
        for f in z.works:
            (x0, y0), _, (x1, y1), _ = f.polygon()
            out.append(dict(zone=z.index, line=f.k, side=int(f.sg), rect=[round(c, 2) for c in (x0, y0, x1, y1)]))
    return out


def forests_block(zones):
    """The manifest's list of forests between them, which place_trees.py plants: x0, y0, x1, y1
    inside the avenues. x1 may pass MAP_W."""
    return [[round(c, 2) for c in f.ground()] for z in zones for f in z.forests]
