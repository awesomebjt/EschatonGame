"""
lakes.py  --  the lakes: where they lie, their shores, and their terrain.

Called by paris_city.py when a cylinder has any (cylinders/*.toml, [lakes]). A lake is laid down after the river and
the strips and before the roundabouts, so the city's network leaves room for it: no roundabout or boulevard comes
within LAKE_ROAD_CLEAR of the water, and the superblock that is left round it is parkland whatever the green's
share (paris_city.is_green_face). So a lake always lies in a park, which gets its trees, paths, benches and hills as
any other does, from the terrain alone.

The water stands where the river's does. A beach rises from it, 1 in 4, to the grass. Some lakes have an island.
"""

import math

import numpy as np
import shapely
from shapely.geometry import LineString, Point, Polygon, box

import paris_city as pc

SHORE_RUN = 4.0 * pc.RIVER_DROP     # m from the water's edge to the grass
TUCK = 0.8                          # the beach goes on this far under the water
STEP = 14.0                         # m between two points of a shore
CLEAR_RIVER = 170.0                 # m from the water to the river's: a quay and a row of houses at the least
CLEAR_STRIP = 200.0                 # ... to a strip, factories, or a forest between them
CLEAR_LAKE = 600.0                  # ... to another lake
CLEAR_END = 250.0                   # ... to the forest at the ends
ISLAND_FROM = 260.0                 # mean radius a lake needs for an island
WET, DRY = tuple(0.62 * c for c in pc.COL_SHORE), pc.COL_SHORE
CANDIDATES, TRIES = 24, 4000


class Lake:
    """A star-shaped blob: its shore is r(angle) = R (1 + a few harmonics)."""

    def __init__(self, x, y, R, rng, island):
        self.x, self.y, self.R = x, y, R
        self.waves = [(k, a * rng.uniform(0.5, 1.0), rng.uniform(0.0, 2.0 * math.pi))
                      for k, a in ((2, 0.30), (3, 0.15), (4, 0.08), (5, 0.05), (6, 0.03))]
        self.shore = self._ring(0.0, 0.0, lambda t: R * (1.0 + sum(a * np.cos(k * t + p) for k, a, p in self.waves)),
                                2.0 * math.pi * R * 1.15)
        self.reach = float(np.hypot(*self.shore[0].T).max())
        self.island = None
        if island and R >= ISLAND_FROM:
            r, way, off = R * rng.uniform(0.13, 0.22), rng.uniform(0.0, 2.0 * math.pi), R * rng.uniform(0.05, 0.28)
            p, q = rng.uniform(0.0, 2.0 * math.pi), rng.uniform(0.12, 0.28)
            pts, out = self._ring(off * math.cos(way), off * math.sin(way),
                                  lambda t: r * (1.0 + q * np.cos(2 * t + p) + 0.07 * np.cos(3 * t - p)), 2.0 * math.pi * r)
            self.island = pts, -out             # its land is inside
        self.water = Polygon(self.shore[0], [self.island[0]] if self.island else [])
        self.area = self.water.area
        self.whole = Polygon(self.shore[0])

    @staticmethod
    def _ring(x, y, radius, about):
        """(points, the unit normals away from the ring's inside), counter-clockwise, about (x, y)."""
        t = np.linspace(0.0, 2.0 * math.pi, max(24, int(about / STEP)), endpoint=False)
        r = radius(t)
        pts = np.stack([x + r * np.cos(t), y + r * np.sin(t)], axis=1)
        d = np.roll(pts, -1, axis=0) - np.roll(pts, 1, axis=0)
        return pts, np.stack([d[:, 1], -d[:, 0]], axis=1) / np.hypot(*d.T)[:, None]

    # -- what the network asks --------------------------------------------------------------------
    def _local(self, p):
        return pc.wrapdx(p[0] - self.x), p[1] - self.y

    def signed(self, p):
        """Metres from the shore; negative in the lake (or on its island). Rough from 400 m."""
        dx, dy = self._local(p)
        d = math.hypot(dx, dy) - self.reach
        if d > 400.0:
            return d
        q = Point(dx, dy)
        return -self.whole.exterior.distance(q) if self.whole.contains(q) else self.whole.distance(q)

    def near(self, a, b, clear):
        ax, ay = self._local(a)
        return self.whole.distance(LineString([(ax, ay), (ax + b[0] - a[0], ay + b[1] - a[1])])) < clear

    def within(self, pts):
        """Whether it lies in the polygon pts, whichever way round the map that is given."""
        x = pc.wrap_near(self.x, sum(p[0] for p in pts) / len(pts))
        return any(pc.point_in_poly((x + sh, self.y), pts) for sh in (-pc.MAP_W, 0.0, pc.MAP_W))

    # -- terrain -----------------------------------------------------------------------------------
    def touches(self, reg, sh):
        r = self.reach + SHORE_RUN + 30.0
        return (reg[0] - r < self.x + sh < reg[2] + r) and (reg[1] - r < self.y < reg[3] + r)

    def _at(self, ring, out, sh):
        """A ring moved `out` metres onto the land, in the map's coordinates."""
        return ring[0] + ring[1] * out + (self.x + sh, self.y)

    def outline(self, sh):
        """What is cut out of the ground for it: to the top of its beach."""
        return Polygon(self._at(self.shore, SHORE_RUN, sh))

    def emit(self, acc_at, sh):
        """Water, beaches and the island's lawn, each face to the chunk it is in."""
        rings = [(self.shore, pc.Z_GROUND)] + ([(self.island, pc.Z_ISLAND)] if self.island else [])
        water = Polygon(self._at(self.shore, 0.5 * TUCK, sh),
                        [self._at(self.island, 0.5 * TUCK, sh)] if self.island else [])
        self._area(acc_at, water, pc.Z_WATER, pc.MAT_WATER)
        if self.island:
            self._area(acc_at, Polygon(self._at(self.island, SHORE_RUN, sh)), pc.Z_ISLAND, pc.MAT_PARK)
        for ring, top in rings:
            rise = (top - pc.Z_WATER) / SHORE_RUN
            n = np.concatenate([-ring[1] * rise, np.ones((len(ring[1]), 1))], axis=1) / math.hypot(1.0, rise)
            # Under the water, the wet sand by it, the dry sand up to the grass, and an edge down into that: the grass
            # has more points along it than the beach, and between them the curvature opens a crack (paris_city's skirt).
            rows = [(self._at(ring, d, sh), z, c) for d, z, c in (
                (-TUCK, pc.Z_WATER - TUCK * rise, WET), (1.6, pc.Z_WATER + 1.6 * rise, WET),
                (3.4, pc.Z_WATER + 3.4 * rise, DRY), (SHORE_RUN, top, DRY), (SHORE_RUN, top - pc.CHANNEL_SKIRT, DRY))]
            m = len(ring[0])
            for k in range(m):
                j = (k + 1) % m
                mid = 0.5 * (rows[0][0][k] + rows[0][0][j])
                acc = acc_at(float(mid[0]), float(mid[1]))
                if acc is None:
                    continue
                for (p, zp, cp), (q, zq, cq) in zip(rows, rows[1:]):
                    quad = [(p[k], zp, cp, k), (p[j], zp, cp, j), (q[j], zq, cq, j), (q[k], zq, cq, k)]
                    # Seen from above, or for the edge from the land, which is what lies outside it.
                    turn = ring is self.shore
                    if turn:
                        quad.reverse()
                    acc.face([acc.vert(float(v[0]), float(v[1]), z, n=tuple(float(e) for e in n[i]), c=c)
                              for v, z, c, i in quad], pc.MAT_SHORE)

    @staticmethod
    def _area(acc_at, poly, z, mat):
        """A flat area, chunk by chunk."""
        x0, y0, x1, y1 = poly.bounds
        for i in range(math.floor(x0 / pc.CHUNK_X), math.floor(x1 / pc.CHUNK_X) + 1):
            for j in range(math.floor(y0 / pc.CHUNK_Y), math.floor(y1 / pc.CHUNK_Y) + 1):
                acc = acc_at((i + 0.5) * pc.CHUNK_X, (j + 0.5) * pc.CHUNK_Y)
                if acc is not None:
                    pc._emit_area(acc, poly.intersection(box(i * pc.CHUNK_X, j * pc.CHUNK_Y,
                                                             (i + 1) * pc.CHUNK_X, (j + 1) * pc.CHUNK_Y)), z, mat)

    def as_dict(self):
        return dict(x=round(self.x % pc.MAP_W, 1), y=round(self.y, 1), radius=round(self.R, 1), area=round(self.area),
                    island=self.island is not None,
                    shore=[[round(float(px), 1), round(float(py), 1)] for px, py in self.shore[0][::4]])


def plan(river, zones):
    """The lakes, the largest placed first and each as far from the others as a few dozen tries find. Fewer than
    asked for when there is no more room."""
    rng = pc.sub_rng("lakes")
    lo, hi = min(pc.LAKE_R), max(pc.LAKE_R)
    radii = sorted((lo + (hi - lo) * rng.random() ** 1.6 for _ in range(pc.LAKE_COUNT)), reverse=True)
    rects = [z.rect for z in zones]
    for z in zones:
        for f in z.works + z.forests:
            (x0, y0), _, (x1, y1), _ = f.polygon()
            rects.append((x0, y0, x1, y1))
    out = []
    for R in radii:
        island = rng.random() < pc.LAKE_ISLANDS
        lake = Lake(0.0, 0.0, R, rng, island)
        best = None
        found = 0
        for _ in range(TRIES):
            x, y = rng.uniform(0.0, pc.MAP_W), rng.uniform(pc.GREEN_BORDER, pc.MAP_H - pc.GREEN_BORDER)
            r = lake.reach
            if not pc.GREEN_BORDER + CLEAR_END + r < y < pc.MAP_H - pc.GREEN_BORDER - CLEAR_END - r:
                continue
            if any(math.hypot(max(abs(pc.wrapdx(x - (a + c) / 2)) - (c - a) / 2, 0.0),
                              max(abs(y - (b + d) / 2) - (d - b) / 2, 0.0)) < r + CLEAR_STRIP for a, b, c, d in rects):
                continue
            dx = river.x - x
            dx = dx - pc.MAP_W * np.round(dx / pc.MAP_W)
            if float((np.hypot(dx, river.y - y) - river.w / 2).min()) < r + CLEAR_RIVER:
                continue
            gap = min((math.hypot(pc.wrapdx(x - o.x), y - o.y) - o.reach - r for o in out), default=1e9)
            if gap < CLEAR_LAKE:
                continue
            if best is None or gap > best[0]:
                best = gap, x, y
            found += 1
            if found == CANDIDATES:
                break
        if best:
            lake.x, lake.y = best[1], best[2]
            out.append(lake)
    return out
