"""
grid_city.py  --  the skyscraper grids and the maglev lines that join them.

Three strips, 2 km wide and ~22 km long, run down the length of the cylinder a third of the
circumference apart. Each is laid out like Manhattan: avenues along the strip, streets
across it, towers of 60 to 400 m on the blocks. Around them the old city (paris_city.py)
stops at an edge avenue, which its boulevards run into and its streets give onto.

    axis      a tree-less mall with a road either side, down the middle of the strip; the
              maglev line runs over its lawn, three tracks wide
    stations  every 4.4 km along the axis, a plot 224 x 178 m kept clear, with a street all
              round it. The maglev's stations stand on them (station_shapes.py)
    cross     through every station a mall like the axis runs right across the strip; the
              lateral line follows it, and then goes on through factories, forest and
              factories (factory_city.py) to the same station of the next strip
    skyline   heights follow a wave along the strip, crest at the stations and trough
              midway, lower toward the strip's edges, with noise on top (skyline())

Coordinates here are map metres. Within a strip, `u` is metres from its axis (+x) and `v`
metres from its first station (+y).

The factories and forests along the lateral lines are factory_city.py's: each Zone carries its
own in `works` and `forests`, and here they count as part of what the old city has to end at.

paris_city.generate_network() calls join_network() to fit the strips into the old city's
network, and paris_city.generate() and build_chunk_meshes() ask for what falls in a region.
Everything here is computed from the network alone, never from a region, so tiles agree.
"""

import math
import os
import sys
import zlib
from collections import namedtuple

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import paris_city as pc  # noqa: E402

# --------------------------------------------------------------------------- #
# CONFIG
# --------------------------------------------------------------------------- #
ZONES = 3
ZONE_WIDTH = 2000.0         # to the outer edges of the edge avenues' roadways
# The first strip's axis; the others follow at a third of the circumference. Chosen for the
# default seed by trying every 10 m: no station plot is within 110 m of the river, the
# avenues cross it at 25 degrees or more and once at a time, and no strip lies across x = 0.
ZONE_X0 = 7110.0
STATION_Y0 = 5000.0         # 4 km from where the city starts (GREEN_BORDER)
STATION_PITCH = 4400.0
STATIONS = 6                # five stretches of 4.4 km: 22 km
STREET_PITCH = 100.0        # 44 to a station pitch, so every station meets the grid alike
STREETS_PER_STATION = int(round(STATION_PITCH / STREET_PITCH))
END_BLOCKS = 2              # rows of blocks past the last station, unless the river is there

STREET_ROAD, STREET_WALK = 14.0, 4.0
AVENUE_ROAD, AVENUE_WALK = pc.MAJOR_WIDTH, 5.0      # so the boulevards' bridges fit them
EDGE_U = ZONE_WIDTH / 2.0 - AVENUE_ROAD / 2.0       # the edge avenues' centrelines
MALL_LAWN = 10.0            # half the lawn between a mall's two roadways
MALL_ROAD = 15.0
MALL_HALF = 32.0            # a mall's building line
PLOT_U, PLOT_V = 112.0, 89.0        # half a station plot
PLOT_RIM = 6.0              # paving round the plot's lawn
PLOT_STREET_U = PLOT_U + STREET_WALK + STREET_ROAD / 2.0    # the streets beside it
COLUMNS = 4                 # blocks between the axis and an edge avenue
BLOCK_U = (EDGE_U - AVENUE_ROAD / 2.0 - AVENUE_WALK - MALL_HALF
           - (COLUMNS - 1) * (AVENUE_ROAD + 2 * AVENUE_WALK)) / COLUMNS
AVENUES_U = [MALL_HALF + (k + 1) * BLOCK_U + (k + 0.5) * (AVENUE_ROAD + 2 * AVENUE_WALK)
             for k in range(COLUMNS - 1)]

QUAY_U = pc.RIVER_SETBACK + pc.MINOR_WIDTH / 2.0 + 1.0      # water's edge to the quay street's middle
QUAY_CLEAR = QUAY_U + pc.MINOR_WIDTH / 2.0 + pc.CURB        # ... to where blocks may start
BRIDGE_ROOM = 260.0         # an avenue's bridge is planned from this far before the water

HUB_CLEAR = 25.0            # a roundabout's roadway to the strip's edge, at least
STUB_MIN = 60.0             # shortest boulevard from a roundabout's edge to an edge avenue
STUB_REACH = 400.0          # a boulevard whose far roundabout went is carried this far on
STUB_APART = 70.0           # boulevards meet an edge avenue at least this far apart

# Maglev lines. Heights are of the running surface.
LATERAL_Z = 17.0            # over the bridges' pylons (9.8 m) and the M monuments (11.5 m)
AXIS_Z = 22.0               # just clear over a train on the lateral line: one ramp joins their platforms
# Tracks, metres off a line's middle: to the left on the lateral lines (+y), and to +x on the
# others. Along a strip the express has the middle track and a local train either side of it.
# They are as far apart as an island platform between two trains needs (station_shapes.py).
LATERAL_TRACKS = [(-2.35, "loop"), (2.35, "loop")]
AXIS_TRACKS = [(-8.2, "local"), (0.0, "express"), (8.2, "local")]
CORRIDOR = 12.0             # half the strip under a line where nothing grows and no hill rises
SPAN = STATION_PITCH / 132.0        # 33.33 m, pillar to pillar: three to a block, none on a street
LONG_SPAN = 2.0 * SPAN
SPAN_MIN, SPAN_MAX = 18.0, 47.0     # what a span module stretches to
LONG_MAX = 120.0            # and a long one, for roads and roundabouts crossed at a slant
PILLAR_R = 2.4              # clearance of a pillar's middle from a road's edge
BENT_X = 5.6                # the strips' pillars are pairs of shafts, this far off the middle
# Past each end station the express stops (its buffers at 1.5 spans), and the locals go on two-track
# under the concourse to a transfer table (station_shapes.py: TABLE_*), which takes a train from one to the
# other: the locals run round a circuit.
EXPRESS_END = 1.5 * SPAN    # its last pillar from the end station's middle; its buffers just past it
LOCALS_END = 88.0           # where the locals' guideway meets the table, from the end station's middle
LINE_MODULES = ["span", "long", "pillar", "trio", "triolong", "bent", "stop", "duo", "duolong", "stop_mid"]

# The features: where the strips' towers are lowest, a few stretches of blocks are given over to something
# else (plan_features). Each kind takes columns c0 .. c1 of blocks on one side of the axis (counted from the
# mall, 0 .. COLUMNS - 1) and `rows` blocks along it, centred midway between two stations, where the
# skyline's wave is at its trough; `avenue`: whether the avenue between its columns stays.
FEATURE_KINDS = {
    "stadium": dict(c0=1, c1=2, rows=3, avenue=True),     # the stadium in column 1, its car park across the avenue
    "park": dict(c0=1, c1=2, rows=20, avenue=False),      # a Central Park: 2 km of hilly green
    "fair": dict(c0=1, c1=2, rows=4, avenue=False),       # an amusement park
    "zoo": dict(c0=1, c1=2, rows=6, avenue=False),
}
FEATURE_SITES = 6           # every kind once, and two more drawn by the seed
FEATURES = pc.setting("features.kinds", [])     # or exactly these, a kind as often as it is named
SKYLINE = pc.setting("skyline.height", 1.0, 0.3, 1.25)      # how high the towers aim, of the first cylinder's
RUGGED = pc.setting("skyline.rugged", 1.0, 0.0, 2.5)        # how much neighbours differ, likewise

Road = namedtuple("Road", "a b kind side")      # kind: boulevard, edge, avenue, or works (round the factories and forests)


# --------------------------------------------------------------------------- #
# Layout of one strip
# --------------------------------------------------------------------------- #
class Zone:
    """One strip. Streets are numbered from its first station: street j is at v = 100 j."""

    def __init__(self, index, xc, first, last):
        self.index, self.xc = index, xc
        self.first, self.last = first, last             # the end avenues' street numbers
        self.y0, self.y1 = street_y(first), street_y(last)
        self.works, self.forests = [], []               # factory_city's, set by plan_zones
        self.features = []                              # Sites, set by plan_zones

    @property
    def rect(self):
        """The strip out to the edge avenues' far kerbs: x0, y0, x1, y1."""
        h = AVENUE_ROAD / 2.0
        return (self.xc - ZONE_WIDTH / 2.0, self.y0 - h, self.xc + ZONE_WIDTH / 2.0, self.y1 + h)

    def stations(self):
        return [(self.xc, STATION_Y0 + STATION_PITCH * k) for k in range(STATIONS)]


def street_y(j):
    return STATION_Y0 + STREET_PITCH * j


def is_mall(j):
    """Whether the street numbered j is one of the malls across the strip."""
    return j % STREETS_PER_STATION == 0


def half_corridor(zone, j):
    """From street j's centreline to its building line."""
    if j in (zone.first, zone.last):
        return AVENUE_ROAD / 2.0 + AVENUE_WALK
    return MALL_HALF if is_mall(j) else STREET_ROAD / 2.0 + STREET_WALK


def rect_river_gap(river, x0, y0, x1, y1):
    """Metres from the water's edge to a rectangle; negative if they meet."""
    dx = np.maximum(np.abs(wrap(river.x - (x0 + x1) / 2.0)) - (x1 - x0) / 2.0, 0.0)
    dy = np.maximum(np.abs(river.y - (y0 + y1) / 2.0) - (y1 - y0) / 2.0, 0.0)
    return float((np.hypot(dx, dy) - river.w / 2.0).min())


def wrap(dx):
    return dx - pc.MAP_W * np.round(dx / pc.MAP_W)


class Site:
    """A feature on one side (sg) of a strip's axis: the blocks of columns c0 .. c1 between streets j0 and
    j1, and the streets (and, but for a stadium, the avenue) among them."""

    def __init__(self, kind, zone, sg, j0, j1, score):
        k = FEATURE_KINDS[kind]
        self.kind, self.zone, self.sg, self.j0, self.j1, self.score = kind, zone.index, sg, j0, j1, score
        self.c0, self.c1, self.keep_avenue = k["c0"], k["c1"], k["avenue"]
        self.xc = zone.xc
        # Building lines: from column c0's inner edge to c1's outer one, from street j0's far kerb's walk to
        # street j1's.
        pitch = BLOCK_U + AVENUE_ROAD + 2 * AVENUE_WALK
        self.u0 = MALL_HALF + self.c0 * pitch
        self.u1 = MALL_HALF + self.c1 * pitch + BLOCK_U
        self.v0 = STREET_PITCH * j0 + STREET_ROAD / 2.0 + STREET_WALK
        self.v1 = STREET_PITCH * j1 - STREET_ROAD / 2.0 - STREET_WALK
        # The roads round it: the avenues either side, the streets at its ends.
        self.cut_u = (AVENUES_U[self.c0 - 1], AVENUES_U[self.c1])

    def rect(self, grow=0.0):
        """Map rectangle (x0, y0, x1, y1) of the building lines, grown by `grow`; x of the strip's own."""
        xa, xb = self.xc + self.sg * (self.u0 - grow), self.xc + self.sg * (self.u1 + grow)
        return (min(xa, xb), STATION_Y0 + self.v0 - grow, max(xa, xb), STATION_Y0 + self.v1 + grow)

    def column_rect(self, c):
        """One column's blocks, as one rectangle (the stadium's or its car park's)."""
        pitch = BLOCK_U + AVENUE_ROAD + 2 * AVENUE_WALK
        u0 = MALL_HALF + c * pitch
        xa, xb = self.xc + self.sg * u0, self.xc + self.sg * (u0 + BLOCK_U)
        return (min(xa, xb), STATION_Y0 + self.v0, max(xa, xb), STATION_Y0 + self.v1)

    def holds_block(self, j, col):
        c = col - COLUMNS if self.sg > 0 else COLUMNS - 1 - col
        if (col >= COLUMNS) != (self.sg > 0):
            return False
        return self.j0 <= j < self.j1 and self.c0 <= c <= self.c1

    def as_dict(self):
        out = dict(kind=self.kind, zone=self.zone, side=self.sg, rect=[round(v, 2) for v in self.rect()])
        if self.kind == "stadium":
            out["stadium"] = [round(v, 2) for v in self.column_rect(self.c0)]
            out["parking"] = [round(v, 2) for v in self.column_rect(self.c1)]
        return out


def plan_features(zones, river):
    """The features: the FEATURE_SITES stretches of the strips with the lowest towers, at most one between
    any two stations, every kind once and the rest drawn by the seed. Judged on a park's footprint (the
    largest) midway between each two stations on either side, by the skyline() its blocks would aim for; any
    the river comes near is passed over."""
    big = FEATURE_KINDS["park"]
    cands = []
    for z in zones:
        for k in range(STATIONS - 1):
            mid = k * STREETS_PER_STATION + STREETS_PER_STATION // 2
            for sg in (-1.0, 1.0):
                site = Site("park", z, sg, mid - big["rows"] // 2, mid - big["rows"] // 2 + big["rows"], 0.0)
                if rect_river_gap(river, *site.rect(QUAY_CLEAR + 20.0)) < 0.0:
                    continue
                hs = [skyline(z.index, u, v) for u in np.linspace(site.u0, site.u1, 6)
                      for v in np.linspace(site.v0, site.v1, 21)]
                cands.append((float(np.mean(hs)), z.index, k, sg))
    cands.sort()
    rng = pc.sub_rng("features")
    kinds = list(FEATURES) if FEATURES else list(FEATURE_KINDS) + [rng.choice(list(FEATURE_KINDS)) for _ in range(FEATURE_SITES - len(FEATURE_KINDS))]
    rng.shuffle(kinds)
    taken, out = set(), []
    for score, zi, k, sg in cands:
        if (zi, k) in taken or len(out) == len(kinds):
            continue
        taken.add((zi, k))
        kind = kinds[len(out)]
        rows = FEATURE_KINDS[kind]["rows"]
        mid = k * STREETS_PER_STATION + STREETS_PER_STATION // 2
        z = zones[zi]
        site = Site(kind, z, sg, mid - rows // 2, mid - rows // 2 + rows, score)
        z.features.append(site)
        out.append(site)
    return out


def street_gaps(zone, j):
    """Where a street across the strip numbered j is left out, as u intervals on either side (signed)."""
    out = []
    for f in zone.features:
        if f.j0 < j < f.j1:
            a, b = f.cut_u
            out.append((min(f.sg * a, f.sg * b), max(f.sg * a, f.sg * b)))
    return out


def avenue_gaps(zone, u):
    """Where the avenue at signed u is left out, as y intervals (between the middles of two streets)."""
    out = []
    for f in zone.features:
        if f.keep_avenue or u * f.sg <= 0:
            continue
        if any(abs(abs(u) - AVENUES_U[c]) < 1.0 for c in range(f.c0, f.c1)):
            out.append((street_y(f.j0), street_y(f.j1)))
    return out


def plan_zones(river):
    """The strips. One ends END_BLOCKS past its last stations, or as near that as leaves its
    end avenue clear of the river."""
    zones = []
    for k in range(ZONES):
        xc = (ZONE_X0 + k * pc.MAP_W / ZONES) % pc.MAP_W
        ends = []
        for j0, sg in ((0, -1), ((STATIONS - 1) * STREETS_PER_STATION, 1)):
            for m in (END_BLOCKS, 1, 3, 4, 5, 6, 7, 8):
                y = street_y(j0 + sg * m)
                if rect_river_gap(river, xc - ZONE_WIDTH / 2, y - 15.0, xc + ZONE_WIDTH / 2, y + 15.0) >= 60.0:
                    ends.append(j0 + sg * m)
                    break
            else:
                raise RuntimeError(f"strip {k}: the river runs along its end; move ZONE_X0")
        zones.append(Zone(k, xc, *ends))
    for z in zones:
        for x, y in z.stations():
            gap = rect_river_gap(river, x - PLOT_U, y - PLOT_V, x + PLOT_U, y + PLOT_V)
            if gap < pc.RIVER_SETBACK + 20.0:
                raise RuntimeError(f"the station at {x:.0f}, {y:.0f} is {gap:.0f} m from the river; move ZONE_X0")
    import factory_city
    for z in zones:
        z.works, z.forests = factory_city.plan(z)
    plan_features(zones, river)
    return zones


RIVER_TRIES = 60            # shapes drawn for a river whose place is left open
CROSS_WELL, CROSS_LEAST = 25.0, 18.0    # degrees between the river and an avenue: as wished, and at the very least


def river_starts(river):
    """[(how well, start x)], best first: where a river of this shape can start (its x at y = 0) for the strips to
    stand well clear of it. The strips stay where they are, whatever the cylinder: moving the river round it is the
    same thing. Every 10 m is tried, over the third of the circumference after which the strips repeat. No station
    plot may be within 110 m of the water, nor a strip's end avenue in it, and no avenue may cross it at less than
    CROSS_LEAST. How well: 0 and up if they cross at CROSS_WELL or more."""
    xs = [(ZONE_X0 + k * pc.MAP_W / ZONES) for k in range(ZONES)]
    last = (STATIONS - 1) * STREETS_PER_STATION
    ends = [street_y(-m) for m in range(1, 9)], [street_y(last + m) for m in range(1, 9)]
    out = []
    for s in np.arange(0.0, pc.MAP_W / ZONES, 10.0):
        gap = 1e9
        for x in xs:
            for k in range(STATIONS):
                y = STATION_Y0 + STATION_PITCH * k
                gap = min(gap, rect_river_gap(river, x - s - PLOT_U, y - PLOT_V, x - s + PLOT_U, y + PLOT_V))
            if gap < 110.0:
                break
        if gap < 110.0 or any(max(rect_river_gap(river, x - s - ZONE_WIDTH / 2, y - 15.0, x - s + ZONE_WIDTH / 2, y + 15.0)
                                  for y in row) < 60.0 for x in xs for row in ends):
            continue
        least = 90.0
        for x in xs:
            for u in [-EDGE_U, *(-v for v in AVENUES_U), *AVENUES_U, EDGE_U]:
                for _, sine in river.bank_crossings((x - s + u, street_y(-END_BLOCKS)), (x - s + u, street_y(last + END_BLOCKS))):
                    least = min(least, math.degrees(math.asin(min(1.0, sine))))
            if least < CROSS_LEAST:
                break
        if least >= CROSS_LEAST:
            out.append((min((gap - 110.0) / 250.0, (least - CROSS_WELL) / 25.0), round(float(river.x[0] + s) % pc.MAP_W, 1)))
    return sorted(out, key=lambda q: (-q[0], q[1]))


def strips_fit(river):
    """Whether the strips' avenues can all be bridged where the river now is."""
    try:
        roads = avenue_roads(river, plan_zones(river))
        return not bridge_conflicts(plan_bridges(river, roads), roads)
    except RuntimeError:
        return False


def place_river(rng):
    """A river whose place its cylinder leaves open (river.start_x = -1): shapes are drawn, the first with the drift
    asked for and the rest with others, until one passes the strips well."""
    best = None
    for n in range(RIVER_TRIES):
        state = rng.bit_generator.state
        drift = pc.RIVER_DRIFT if n == 0 else pc.sub_rng("drift", n).uniform(-0.5, 0.5) * pc.MAP_W
        river = pc.River(rng, 0.0, drift)
        starts = river_starts(river) if river.over == 0.0 else []
        after = rng.bit_generator.state
        for score, x in starts[:6]:
            if best and score <= best[0]:
                break
            rng.bit_generator.state = state
            river = pc.River(rng, x, drift)
            if strips_fit(river):
                best = score, river
                break
        rng.bit_generator.state = after
        if best and best[0] >= 0.0:
            break
    if best is None:
        sys.exit(f"{pc.cylinder.PATH}: no river like this passes the strips' {ZONES * STATIONS} stations and crosses their avenues "
                 f"well; {RIVER_TRIES} were tried. Try another river.laps, or less river.meander or width")
    print(f"  shape {n + 1}: it starts at x = {best[1].x[0]:.0f}" + ("" if best[0] >= 0.0 else ", and crosses some avenue at a slant"))
    return best[1]


def zone_images(zones, reg):
    """(zone, x shift) for every copy of a strip that touches the box reg, seam included."""
    out = []
    for z in zones:
        x0, y0, x1, y1 = z.rect
        for sh in (-pc.MAP_W, 0.0, pc.MAP_W):
            if x1 + sh > reg[0] and x0 + sh < reg[2] and y1 > reg[1] and y0 < reg[3]:
                out.append((z, sh))
    return out


def inside(zones, p, margin=0.0):
    """Whether p is in a strip, at least margin from its outline."""
    return any(abs(pc.wrapdx(p[0] - z.xc)) < ZONE_WIDTH / 2.0 - margin
               and z.rect[1] + margin < p[1] < z.rect[3] - margin for z in zones)


def is_strip(zones, pts):
    """Whether a face of the boulevard network is the inside of a strip, or of the factories or
    a forest between strips."""
    if any(all(f.holds(p) for p in pts) for z in zones for f in z.works + z.forests):
        return True
    return any(all(abs(pc.wrapdx(p[0] - z.xc)) < EDGE_U + 1.0 and z.y0 - 1.0 < p[1] < z.y1 + 1.0 for p in pts)
               for z in zones)


# --------------------------------------------------------------------------- #
# Fitting the strips into the old city's network
# --------------------------------------------------------------------------- #
def avenue_roads(river, zones):
    """The strips' avenues as straight 30 m roads: edge avenues all round, and the inner ones
    lengthwise. Cut into pieces, each with at most one river crossing, which starts and ends
    BRIDGE_ROOM from the water."""
    out = []
    for z in zones:
        lines = [((z.xc - EDGE_U, z.y1), (z.xc - EDGE_U, z.y0), "edge", 0),
                 ((z.xc - EDGE_U, z.y0), (z.xc + EDGE_U, z.y0), "edge", 1),
                 ((z.xc + EDGE_U, z.y0), (z.xc + EDGE_U, z.y1), "edge", 2),
                 ((z.xc + EDGE_U, z.y1), (z.xc - EDGE_U, z.y1), "edge", 3)]
        for u in AVENUES_U:
            for sg in (-1.0, 1.0):
                # Where a feature takes the avenue away it stops at the feature's end streets.
                y = z.y0
                for g0, g1 in sorted(avenue_gaps(z, sg * u)):
                    lines.append(((z.xc + sg * u, y), (z.xc + sg * u, g0), "avenue", 0))
                    y = g1
                lines.append(((z.xc + sg * u, y), (z.xc + sg * u, z.y1), "avenue", 0))
        for a, b, kind, side in lines:
            t, L = pc.unit(pc.sub(b, a)), math.dist(a, b)
            hits = [s for s, _ in river.bank_crossings(a, b)]
            if len(hits) % 2:
                raise RuntimeError(f"an avenue of strip {z.index} ends in the river")
            cuts = [0.0]
            for s0, s1 in zip(hits[::2], hits[1::2]):
                cuts += [max(cuts[-1], s0 - BRIDGE_ROOM), min(L, s1 + BRIDGE_ROOM)]
            cuts.append(L)
            for k, (s0, s1) in enumerate(zip(cuts, cuts[1:])):
                if s1 - s0 < 1.0:
                    continue
                # Dry stretches in pieces of a few blocks: frontage is planned piece by piece.
                n = max(1, round((s1 - s0) / 400.0)) if k % 2 == 0 else 1
                for q in range(n):
                    p0 = pc.add(a, pc.mul(t, s0 + (s1 - s0) * q / n))
                    p1 = pc.add(a, pc.mul(t, s0 + (s1 - s0) * (q + 1) / n))
                    out.append(Road(p0, p1, kind, 100000 + 4 * z.index + side))
    return out


def _near_zone(zones, p, gap):
    """Whether p is inside a strip, factories or a forest between strips, or within gap of one."""
    for z in zones:
        if any(f.distance(p) < gap for f in z.works + z.forests):
            return True
        x0, y0, x1, y1 = z.rect
        dx = abs(pc.wrapdx(p[0] - z.xc)) - (x1 - x0) / 2.0
        dy = abs(p[1] - (y0 + y1) / 2.0) - (y1 - y0) / 2.0
        if math.hypot(max(dx, 0.0), max(dy, 0.0)) < gap:
            return True
    return False


def _outer_sides(z):
    """The avenues the old city sees round a strip, its factories and forests: [(p, q, side)], in
    the strip's own x. Its long sides are what the factories leave of them."""
    xc = z.xc
    out = [((xc - EDGE_U, z.y0), (xc + EDGE_U, z.y0), 1), ((xc + EDGE_U, z.y1), (xc - EDGE_U, z.y1), 3)]
    for sg, side in ((-1.0, 0), (1.0, 2)):
        y = z.y0
        for f in sorted((f for f in z.works if f.sg == sg), key=lambda f: f.y):
            a, b = f.base()
            if a - y > 1.0:
                out.append(((xc + sg * EDGE_U, y), (xc + sg * EDGE_U, a), side))
            y = max(y, b)
        if z.y1 - y > 1.0:
            out.append(((xc + sg * EDGE_U, y), (xc + sg * EDGE_U, z.y1), side))
    for f in z.works + z.forests:
        out += f.outline()
    return out


def _edge_hits(zones, a, b):
    """Where a -> b meets the avenues round the strips and what lies between them: sorted (metres from a,
    zone, side, metres to the nearest corner)."""
    out = []
    L = math.dist(a, b)
    for z in zones:
        for p, q, side in _outer_sides(z):
            sh = pc.MAP_W * round((a[0] - (p[0] + q[0]) / 2.0) / pc.MAP_W)
            p, q = (p[0] + sh, p[1]), (q[0] + sh, q[1])
            r = pc.seg_intersect(a, b, p, q)
            if r is not None and 0.0 <= r[0] <= 1.0 and 0.0 <= r[1] <= 1.0:
                run = math.dist(p, q)
                out.append((r[0] * L, z.index, side, min(r[1], 1.0 - r[1]) * run))
    return sorted(out)


def _stubs(river, zones, hubs, edges, kept, sizes, blocked):
    """The boulevards: those between two kept roundabouts that miss the strips, as they were;
    those that ran into a strip, up to its edge avenue. Returns [(road, hubs it serves)].
    `blocked`: the edge avenues' bridges, which nothing can join."""
    whole, stubs = [], []

    def stub(i, far):
        a = hubs[i]
        r = pc.ROUNDABOUT_TYPES[sizes[i]][1]
        L = math.dist(a, far)
        t = pc.unit(pc.sub(far, a))
        hits = _edge_hits(zones, a, pc.add(a, pc.mul(t, L + STUB_REACH)))
        if not hits:
            return
        s, zi, side, corner = hits[0]
        p = pc.add(a, pc.mul(t, s))
        if s < r + STUB_MIN or corner < 45.0 or river.signed(p) < 45.0:
            return
        if any(pc.convex_overlap(pc.rect_poly(pc.sub(p, pc.mul(t, 60.0)), p, pc.MAJOR_WIDTH / 2.0 + 5.0),
                                 [(x + sh, y) for x, y in quad])
               for quad in blocked for sh in (-pc.MAP_W, 0.0, pc.MAP_W)):
            return
        stubs.append((s, i, Road(a, p, "boulevard", None), (zi, side)))

    for i, j in edges:
        a, b = pc.edge_segment(hubs, (i, j))
        back = (hubs[i][0] - (b[0] - hubs[j][0]), hubs[i][1])       # i as seen from j's own image
        if i in kept and j in kept:
            if _edge_hits(zones, a, b):                # it would cut a corner of a strip
                stub(i, b)
                stub(j, back)
            else:
                whole.append((Road(a, b, "boulevard", None), (i, j)))
        elif i in kept:
            stub(i, b)
        elif j in kept:
            stub(j, back)
    # Shortest first, and none that would meet the avenue beside one already there.
    out, taken = whole, {}
    for s, i, road, key in sorted(stubs, key=lambda q: (q[0], q[1])):
        if any(math.hypot(pc.wrapdx(road.b[0] - q[0]), road.b[1] - q[1]) < STUB_APART
               for q in taken.get(key, ())):
            continue
        taken.setdefault(key, []).append(road.b)
        out.append((road, (i,)))
    return out


def bridge_conflicts(bridges, roads):
    """Pairs of roads (k, j) where k's bridge has its stonework in the way of road j: two
    bridges side by side from one roundabout, or crossing, or a road through a ramp. Ends that
    only touch at the foot of their ramps don't count."""
    half = pc.MAJOR_WIDTH / 2.0
    out = []
    for k, br in sorted(bridges.items()):
        stone = pc.rect_poly(br.at(br.stone0), br.at(br.stone1), half + 0.9)
        sx, sy = br.at(br.length / 2.0)
        for j, rd in enumerate(roads):
            if j == k:
                continue
            base = rd.a[0] + pc.MAP_W * round((sx - rd.a[0]) / pc.MAP_W) - rd.a[0]
            reach = br.length + math.dist(rd.a, rd.b)
            if math.hypot(rd.a[0] + base - sx, rd.a[1] - sy) > reach:
                continue
            strip = pc.rect_poly((rd.a[0] + base, rd.a[1]), (rd.b[0] + base, rd.b[1]), half)
            if pc.convex_overlap(stone, strip, eps=2.0):
                out.append((k, j))
    return out


def _fit_sizes(hubs, sizes):
    """The roundabout sizes brought back to 31 : 17 : 2, to the nearest roundabout, with as few
    changes as will do. The old city's own count is a multiple of ROUNDABOUT_MULTIPLE, so
    that its ratio is exact; getting back to one here would cost dozens more."""
    n = len(hubs)
    want = [round(n * share / pc.ROUNDABOUT_MULTIPLE) for _, _, _, share in pc.ROUNDABOUT_TYPES]
    want[0] = n - want[1] - want[2]
    sizes = list(sizes)
    order = sorted(range(n), key=lambda i: pc.sub_rng("resize", round(hubs[i][0], 1), round(hubs[i][1], 1)).random())
    for t in (2, 1):                    # too many: the first in the draw go to the small size
        for i in order:
            if sizes.count(t) <= want[t]:
                break
            if sizes[i] == t:
                sizes[i] = 0
    for t in (2, 1):                    # too few: promote where there is room
        road_r = pc.ROUNDABOUT_TYPES[t][1]
        sep = pc.LARGE_MIN_SEPARATION if t == 2 else 0.0
        while sizes.count(t) < want[t]:
            for i in order:
                if sizes.count(t) >= want[t]:
                    break
                if sizes[i] != 0 or not hubs[i][2] >= road_r:
                    continue
                if sep and any(sizes[j] == 2 and math.hypot(pc.wrapdx(hubs[i][0] - hubs[j][0]),
                                                            hubs[i][1] - hubs[j][1]) < sep for j in range(n)):
                    continue
                sizes[i] = t
            if sizes.count(t) < want[t]:
                if sep < 200.0:
                    raise RuntimeError("no room for the monuments' ratio beside the strips")
                sep *= 0.6
    return sizes


def _room(river, zones, p):
    """The largest roadway radius a roundabout at p can have, clear of the river and the strips."""
    room = river.signed(p) - 20.0
    for z in zones:
        x0, y0, x1, y1 = z.rect
        dx = abs(pc.wrapdx(p[0] - z.xc)) - (x1 - x0) / 2.0
        dy = abs(p[1] - (y0 + y1) / 2.0) - (y1 - y0) / 2.0
        room = min([room, math.hypot(max(dx, 0.0), max(dy, 0.0)) - HUB_CLEAR]
                   + [f.distance(p) - HUB_CLEAR for f in z.works + z.forests])
    return room


def join_network(river, hubs, edges, sizes):
    """Fits the strips into the old city. Roundabouts in and against them go, with any left short
    of roads, and boulevards that ran into them end at their edge avenues. Elsewhere every
    roundabout and boulevard is where it was.

    Returns dict(zones, hubs, sizes, roads, bridges, dropped)."""
    zones = plan_zones(river)
    avenues = avenue_roads(river, zones)
    small = pc.ROUNDABOUT_TYPES[0][1]
    known = {}
    av_bridges = plan_bridges(river, avenues, known=known)
    import factory_city
    avenues = avenues + factory_city.outline_roads(river, zones, list(av_bridges.values()))
    blocked = [pc.rect_poly(b.at(b.start), b.at(b.end), pc.MAJOR_WIDTH / 2.0 + 25.0)
               for k, b in av_bridges.items() if avenues[k].kind == "edge"]

    kept = {i for i, h in enumerate(hubs) if not _near_zone(zones, h, small + HUB_CLEAR)}
    sizes = {i: sizes[i] if _room(river, zones, hubs[i]) >= pc.ROUNDABOUT_TYPES[sizes[i]][1] else 0
             for i in kept}
    dropped_roads = set()
    while True:
        # Roundabouts left with fewer than the least number of roads go, one round at a time.
        while True:
            served = _stubs(river, zones, hubs, edges, kept, sizes, blocked)
            served = [(r, hs) for r, hs in served if _road_key(r) not in dropped_roads]
            links = {i: 0 for i in kept}
            for _, hs in served:
                for i in hs:
                    links[i] += 1
            weak = {i for i, n in links.items() if n < pc.HUB_LINKS_MIN}
            if not weak:
                break
            kept -= weak
        # A bridge whose parapets stand in another road: one of the two boulevards goes.
        boulevards = [r for r, _ in served]
        roads = boulevards + avenues
        bridges = plan_bridges(river, roads, sizes, served, known)
        clash = bridge_conflicts(bridges, roads)
        if not clash:
            break
        k, j = clash[0]
        pair = [q for q in (k, j) if q < len(boulevards)]
        if not pair:
            raise RuntimeError(f"two avenues' bridges are in each other's way near {roads[k].a}")
        worst = max(pair, key=lambda q: (min(links[i] for i in served[q][1]), math.dist(roads[q].a, roads[q].b), q))
        dropped_roads.add(_road_key(roads[worst]))

    order = sorted(kept)
    out_hubs = [hubs[i] for i in order]
    room = [(*hubs[i], _room(river, zones, hubs[i])) for i in order]
    out_sizes = _fit_sizes(room, [sizes[i] for i in order])
    # The new sizes move the feet of a few ramps, so the bridges are planned once more.
    final = {i: out_sizes[n] for n, i in enumerate(order)}
    bridges = plan_bridges(river, roads, final, served, known)
    clash = bridge_conflicts(bridges, roads)
    if clash:
        raise RuntimeError(f"bridges in each other's way after sizing: {clash}")
    return dict(zones=zones, hubs=out_hubs, sizes=out_sizes, roads=roads, bridges=bridges,
                dropped=len(dropped_roads))


def _road_key(r):
    return tuple(round(v, 1) for v in (*r.a, *r.b))


def plan_bridges(river, roads, sizes=None, served=(), known=None):
    """Every road that crosses the river, as {road index: Bridge}. An end without a
    roundabout is an edge avenue, or for the avenues' own pieces open road. `known` keeps the
    crossings and bridges already worked out, from one call to the next."""
    known = {} if known is None else known
    out = {}
    for k, rd in enumerate(roads):
        crossings = known.get((rd.a, rd.b))
        if crossings is None:
            crossings = known[(rd.a, rd.b)] = river.bank_crossings(rd.a, rd.b)
        if len(crossings) < 2:
            continue
        ra = rb = 0.0
        if rd.kind == "boulevard":
            hs = served[k][1]
            ra = pc.ROUNDABOUT_TYPES[sizes[hs[0]]][1]
            rb = pc.ROUNDABOUT_TYPES[sizes[hs[1]]][1] if len(hs) == 2 else pc.MAJOR_WIDTH / 2.0 + 2.0
        key = (rd.a, rd.b, ra, rb)
        if key not in known:
            known[key] = pc.Bridge(rd.a, rd.b, ra, rb, crossings, river)
        out[k] = known[key]
    return out


# --------------------------------------------------------------------------- #
# Streets, malls and plots, at grade
# --------------------------------------------------------------------------- #
def _dry_runs(river, a, b):
    """The parts of a street a -> b on dry land, each ending in the middle of the quay street."""
    L, t = math.dist(a, b), pc.unit(pc.sub(b, a))
    n = max(2, int(L / 5.0))
    s = [L * k / n for k in range(n + 1)]
    dry = [river.signed(pc.add(a, pc.mul(t, q))) >= QUAY_U for q in s]

    def edge(lo, hi, lo_dry):
        for _ in range(12):
            m = (lo + hi) / 2.0
            if (river.signed(pc.add(a, pc.mul(t, m))) >= QUAY_U) == lo_dry:
                lo = m
            else:
                hi = m
        return (lo + hi) / 2.0

    out, start = [], 0.0 if dry[0] else None
    for k in range(1, n + 1):
        if dry[k] and start is None:
            start = edge(s[k - 1], s[k], False)
        elif not dry[k] and start is not None:
            out.append((start, edge(s[k - 1], s[k], True)))
            start = None
    if start is not None:
        out.append((start, L))
    return [(pc.add(a, pc.mul(t, p)), pc.add(a, pc.mul(t, q))) for p, q in out if q - p > 15.0]


def streets(river, zone, y0, y1):
    """The strip's roads other than its avenues that touch y0 .. y1: [(a, b, half width)],
    in map x of the strip itself."""
    x, out = zone.xc, []
    j0 = max(zone.first, math.floor((y0 - STATION_Y0) / STREET_PITCH) - 2)
    j1 = min(zone.last, math.ceil((y1 - STATION_Y0) / STREET_PITCH) + 2)
    lines = []
    for j in range(j0, j1 + 1):
        y = street_y(j)
        if j in (zone.first, zone.last):
            continue
        if is_mall(j):
            for sg in (-1.0, 1.0):
                for dv in (-1.0, 1.0):
                    yy = y + dv * (MALL_LAWN + MALL_ROAD / 2.0)
                    lines.append(((x + sg * PLOT_STREET_U, yy), (x + sg * EDGE_U, yy), MALL_ROAD / 2.0))
                lines.append(((x + sg * PLOT_STREET_U, y - STREET_PITCH), (x + sg * PLOT_STREET_U, y + STREET_PITCH),
                              STREET_ROAD / 2.0))
        else:
            u = -EDGE_U
            for g0, g1 in sorted(street_gaps(zone, j)):
                lines.append(((x + u, y), (x + g0, y), STREET_ROAD / 2.0))
                u = g1
            lines.append(((x + u, y), (x + EDGE_U, y), STREET_ROAD / 2.0))
    for ja, jb in axis_runs(zone):                       # the axis, between the plots
        ya, yb = max(street_y(ja), y0 - 600.0), min(street_y(jb), y1 + 600.0)
        if yb - ya < 1.0:
            continue
        # Whole streets, so that neighbouring tiles look for the quay from the same points.
        ya = max(street_y(ja), street_y(math.floor((ya - STATION_Y0) / STREET_PITCH)))
        yb = min(street_y(jb), street_y(math.ceil((yb - STATION_Y0) / STREET_PITCH)))
        for sg in (-1.0, 1.0):
            u = sg * (MALL_LAWN + MALL_ROAD / 2.0)
            lines.append(((x + u, ya), (x + u, yb), MALL_ROAD / 2.0))
    for a, b, half in lines:
        out += [(p, q, half) for p, q in _dry_runs(river, a, b)]
    return out


def axis_runs(zone):
    """Stretches (first street, last street) of the axis between the station plots."""
    n = STREETS_PER_STATION
    runs = [(zone.first, -1)]
    runs += [(k * n + 1, (k + 1) * n - 1) for k in range(STATIONS - 1)]
    runs.append(((STATIONS - 1) * n + 1, zone.last))
    return [(a, b) for a, b in runs if b > a]


def lawns(zone):
    """Rectangles of plain lawn, map x of the strip: the malls' middles and the plots."""
    x, out = zone.xc, []
    for ja, jb in axis_runs(zone):
        out.append((x - MALL_LAWN, street_y(ja), x + MALL_LAWN, street_y(jb)))
    for _, y in zone.stations():
        out.append((x - PLOT_U + PLOT_RIM, y - PLOT_V + PLOT_RIM, x + PLOT_U - PLOT_RIM, y + PLOT_V - PLOT_RIM))
        for u0, u1 in ((-EDGE_U, -PLOT_STREET_U), (PLOT_STREET_U, EDGE_U)):
            out.append((x + u0, y - MALL_LAWN, x + u1, y + MALL_LAWN))
    return out


def corridors(zones):
    """The ground under the lateral lines: rectangles from one strip to the next. x1 may pass
    MAP_W."""
    out = []
    order = sorted(zones, key=lambda z: z.xc)
    for a, b in zip(order, order[1:] + order[:1]):
        x0 = a.xc + ZONE_WIDTH / 2.0
        x1 = b.xc - ZONE_WIDTH / 2.0 + (pc.MAP_W if b.xc <= a.xc else 0.0)
        for k in range(STATIONS):
            y = STATION_Y0 + STATION_PITCH * k
            out.append((x0, y - CORRIDOR, x1, y + CORRIDOR))
    return out


# --------------------------------------------------------------------------- #
# Blocks and towers
# --------------------------------------------------------------------------- #
def _hash(*key):
    return zlib.crc32("|".join(str(v) for v in key).encode()) / 2 ** 32


def _value_noise(zone, u, v, size, salt):
    """Smooth noise in -1 .. 1, `size` metres from hill to dale."""
    x, y = u / size, v / size
    i, j = math.floor(x), math.floor(y)
    fx, fy = x - i, y - j
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    c = [[_hash("skyline", pc.SEED, salt, zone, i + a, j + b) for a in (0, 1)] for b in (0, 1)]
    top = c[0][0] + (c[0][1] - c[0][0]) * fx
    bot = c[1][0] + (c[1][1] - c[1][0]) * fx
    return 2.0 * (top + (bot - top) * fy) - 1.0


def skyline(zone, u, v):
    """The height the towers around (u, v) aim for: a wave along the strip that crests at every
    station, falling off to the strip's edges, with noise the size of a few blocks."""
    wave = 0.5 + 0.5 * math.cos(2.0 * math.pi * v / STATION_PITCH)
    across = math.cos(0.5 * math.pi * min(1.0, abs(u) / 1250.0))
    s = 0.08 + 0.74 * wave * across ** 0.9
    s += RUGGED * (0.13 * _value_noise(zone, u, v, 420.0, 1) + 0.10 * _value_noise(zone, u, v, 170.0, 2))
    lo, hi = pc.TOWER_TYPES[0].H, pc.TOWER_TYPES[-1].H
    return lo + (hi - lo) * min(1.0, SKYLINE * max(0.0, s) ** 1.15)


def blocks(zone, y0, y1):
    """The strip's blocks that touch y0 .. y1: (row, column, u0, v0, u1, v1), v from the
    first station. Columns count from the strip's west edge, 0 .. 2 * COLUMNS - 1."""
    out = []
    for j in range(max(zone.first, math.floor((y0 - STATION_Y0) / STREET_PITCH) - 1),
                   min(zone.last, math.ceil((y1 - STATION_Y0) / STREET_PITCH) + 1)):
        v0 = STREET_PITCH * j + half_corridor(zone, j)
        v1 = STREET_PITCH * (j + 1) - half_corridor(zone, j + 1)
        beside_plot = is_mall(j) or is_mall(j + 1)
        for c in range(COLUMNS):
            u0 = MALL_HALF + c * (BLOCK_U + AVENUE_ROAD + 2 * AVENUE_WALK)
            u1 = u0 + BLOCK_U
            if c == 0 and beside_plot:
                u0 = PLOT_STREET_U + STREET_ROAD / 2.0 + STREET_WALK
            out.append((j, COLUMNS + c, u0, v0, u1, v1))
            out.append((j, COLUMNS - 1 - c, -u1, v0, -u0, v1))
    return out


LOT_GAP = 7.0               # between two towers' plots
BACK_GAP = 4.0              # between two rows of low ones, back to back


def _dry(river, x0, y0, x1, y1):
    """Whether a rectangle keeps clear of the quay street all along its outline."""
    if river.signed(((x0 + x1) / 2.0, (y0 + y1) / 2.0)) > QUAY_CLEAR + math.hypot(x1 - x0, y1 - y0) / 2.0:
        return True
    for a, b in (((x0, y0), (x1, y0)), ((x1, y0), (x1, y1)), ((x1, y1), (x0, y1)), ((x0, y1), (x0, y0))):
        n = max(1, math.ceil(math.dist(a, b) / 10.0))
        for k in range(n):
            if river.signed((a[0] + (b[0] - a[0]) * k / n, a[1] + (b[1] - a[1]) * k / n)) < QUAY_CLEAR:
                return False
    return True


def fill_block(river, zone, block):
    """Towers for one block: ([(type, plot polygon)], [park rectangles]). Lots run along the
    block; a low tower shares its lot with another behind it, a tall one has the block's whole
    depth. Where the river takes the lots away, what is left is green."""
    j, col, u0, v0, u1, v1 = block
    rng = pc.sub_rng("block", zone.index, j, col)
    depth, y0 = v1 - v0, STATION_Y0 + v0
    towers, spans, u = [], [], u0
    TT = pc.TOWER_TYPES
    while True:
        room = u1 - u
        want = skyline(zone.index, u + min(30.0, room / 2.0), (v0 + v1) / 2.0) * (1.0 + 0.16 * rng.gauss(0.0, 1.0))
        fits = [T for T in TT if T.F <= room + 1e-6 and T.D <= depth + 1e-6]
        if not fits:
            break
        # One of the types nearest the height wanted, nearer ones likelier.
        fits.sort(key=lambda T: abs(math.log(T.H / max(want, 1.0))))
        T = fits[min(int(rng.random() ** 2 * 3.0), len(fits) - 1)]
        row = [T]
        if 2 * T.D + BACK_GAP <= depth + 1e-6:
            mates = [M for M in fits if M.F <= T.F and T.D + M.D + BACK_GAP <= depth + 1e-6]
            row.append(mates[min(int(rng.random() ** 2 * 3.0), len(mates) - 1)])
        spans.append((T.F, row, rng.random() < 0.5))
        u += T.F + LOT_GAP
    if not spans:
        return [], [(zone.xc + u0, y0, zone.xc + u1, y0 + depth)]
    # The slack goes into the gaps, so the row reaches from corner to corner.
    used = sum(F for F, _, _ in spans)
    gap = (u1 - u0 - used) / (len(spans) - 1) if len(spans) > 1 else 0.0
    u = u0 if len(spans) > 1 else (u0 + u1 - used) / 2.0
    dry = []
    for F, row, turned in spans:
        x0 = zone.xc + u
        ok = _dry(river, x0, y0, x0 + F, y0 + depth)
        dry.append((u, u + F, ok))
        if ok:
            for k, T in enumerate(row):
                north = (k == 1) if len(row) == 2 else turned
                if north:                                 # front on the street above
                    towers.append((T, T.world((x0 + (F + T.F) / 2.0, y0 + depth), (-1.0, 0.0), (0.0, -1.0))))
                else:
                    towers.append((T, T.world((x0 + (F - T.F) / 2.0, y0), (1.0, 0.0), (0.0, 1.0))))
        u += F + gap
    parks, k = [], 0
    while k < len(dry):
        if dry[k][2]:
            k += 1
            continue
        k0 = k
        while k < len(dry) and not dry[k][2]:
            k += 1
        a = u0 if k0 == 0 else dry[k0 - 1][1] + LOT_GAP
        b = u1 if k == len(dry) else dry[k][0] - LOT_GAP
        parks.append((zone.xc + a, y0, zone.xc + b, y0 + depth))
    return towers, parks


def fill_region(river, zones, reg):
    """Towers and parks of every block near reg, in reg's own x: ([(type, polygon)], [rect])."""
    towers, parks = [], []
    for z, sh in zone_images(zones, reg):
        for block in blocks(z, reg[1], reg[3]):
            if z.xc + block[4] + sh < reg[0] or z.xc + block[2] + sh > reg[2]:
                continue
            if any(f.holds_block(block[0], block[1]) for f in z.features):
                continue                                # a feature's, not towers'
            t, p = fill_block(river, z, block)
            towers += [(T, [(x + sh, y) for x, y in poly]) for T, poly in t]
            parks += [(x0 + sh, y0, x1 + sh, y1) for x0, y0, x1, y1 in p]
    return towers, parks


# --------------------------------------------------------------------------- #
# Maglev lines
# --------------------------------------------------------------------------- #
def place_pillars(length, no_go):
    """Where a line's pillars stand along `length` metres, one at either end: spans near SPAN,
    none inside a no_go interval if spans up to LONG_MAX can avoid it. Least squares over a
    1 m raster (dynamic programming)."""
    n = int(round(length))
    step = length / n
    bad = np.zeros(n + 1)
    for a, b in no_go:
        i0, i1 = max(0, math.ceil(a / step)), min(n, math.floor(b / step))
        if i1 >= i0:
            bad[i0:i1 + 1] = 4e4
    bad[0] = bad[n] = 0.0
    lens = np.arange(int(SPAN_MIN), int(LONG_MAX) + 1)
    d = lens * step
    cost = (d - SPAN) ** 2
    # Between the two modules' ranges and over them, longer is only for want of a better place.
    long_ = d > SPAN_MAX
    cost[long_] = 900.0 + 0.6 * (d[long_] - SPAN) ** 2
    best = np.full(n + 1, np.inf)
    prev = np.zeros(n + 1, dtype=np.int64)
    best[0] = 0.0
    for i in range(int(SPAN_MIN), n + 1):
        k = lens[lens <= i]
        c = best[i - k] + cost[:len(k)]
        q = int(np.argmin(c))
        best[i] = c[q] + bad[i]
        prev[i] = i - k[q]
    if not math.isfinite(best[n]):
        raise RuntimeError(f"no pillars fit {length:.0f} m")
    out, i = [n], n
    while i > 0:
        i = int(prev[i])
        out.append(i)
    s = [i * step for i in reversed(out)]
    return s, sum(1 for i in out[1:-1] if bad[i] > 0)


class Line:
    """A straight maglev line: modules as (type, s, stretch, turned round) from `a` along `t` at
    height z."""

    def __init__(self, kind, name, a, t, z, s0, pillars):
        self.kind, self.name, self.a, self.t, self.z = kind, name, a, t, z
        self.modules = []
        self.tracks = AXIS_TRACKS if kind == "axis" else LATERAL_TRACKS
        plain, long_, post = ("trio", "triolong", "bent") if kind == "axis" else ("span", "long", "pillar")
        for p, q in zip(pillars, pillars[1:]):
            L = q - p
            kind_, nominal = (plain, SPAN) if L <= SPAN_MAX else (long_, LONG_SPAN)
            self.modules.append((kind_, s0 + (p + q) / 2.0, L / nominal, False))
        self.modules += [(post, s0 + p, 1.0, False) for p in pillars]
        if kind == "axis":
            # Past the express's buffers the locals go on alone to the tables.
            lo, hi = s0 + pillars[1], s0 + pillars[-2]
            self.modules = [(("duo" if m[0] == "trio" else "duolong" if m[0] == "triolong" else m[0]), *m[1:])
                            if m[0] in ("trio", "triolong") and not lo - 1e-6 < m[1] < hi + 1e-6 else m
                            for m in self.modules]
            self.modules += [("stop_mid", lo, 1.0, True), ("stop_mid", hi, 1.0, False)]
        self.start, self.end = s0 + pillars[0], s0 + pillars[-1]

    def at(self, s):
        return pc.add(self.a, pc.mul(self.t, s))


def _merge(intervals):
    out = []
    for a, b in sorted(intervals):
        if out and a <= out[-1][1]:
            out[-1][1] = max(out[-1][1], b)
        else:
            out.append([a, b])
    return out


def _crossings(polys, a, b, margin):
    """Intervals along a -> b (metres) within `margin` of any of the shapely polygons."""
    import shapely
    from shapely.geometry import LineString, Point
    line = LineString([a, b])
    near = [p for p in polys if p.distance(line) < margin]
    if not near:
        return []
    hit = shapely.union_all([p.buffer(margin, join_style="mitre") for p in near]).intersection(line)
    out = []
    for g in getattr(hit, "geoms", [hit]):
        if g.geom_type == "LineString" and g.length > 0.0:
            s = [line.project(Point(c)) for c in (g.coords[0], g.coords[-1])]
            out.append((min(s), max(s)))
    return out


def _road_polys(net, box):
    """Everything a pillar mustn't stand on near a lateral or axial line: roads of every kind,
    roundabouts' roadways, and the monuments."""
    from shapely.geometry import Polygon, box as rect
    river, zones = net["river"], net["zones"]
    plan = pc.plan_streets(net, box)
    out = [Polygon(pc.rect_poly(a, b, pc.MAJOR_WIDTH / 2.0)) for a, b, _ in plan["majors"]]
    for s in plan["streets"]:
        out += [Polygon(pc.rect_poly(a, b, pc.MINOR_WIDTH / 2.0)) for a, b in zip(s, s[1:])]
    import factory_city
    for f, sh in factory_city.works_images(zones, box):
        out += [Polygon(pc.rect_poly((a[0] + sh, a[1]), (b[0] + sh, b[1]), half))
                for a, b, half in factory_city.streets(river, f)]
    for z, sh in zone_images(zones, box):
        for rd in net["roads"]:
            if rd.kind != "avenue":
                continue
            base = sh if abs(rd.a[0] - z.xc) < ZONE_WIDTH else None
            if base is not None and max(rd.a[1], rd.b[1]) > box[1] and min(rd.a[1], rd.b[1]) < box[3]:
                out.append(Polygon(pc.rect_poly((rd.a[0] + base, rd.a[1]), (rd.b[0] + base, rd.b[1]),
                                                pc.MAJOR_WIDTH / 2.0)))
        for a, b, half in streets(river, z, box[1], box[3]):
            out.append(Polygon(pc.rect_poly((a[0] + sh, a[1]), (b[0] + sh, b[1]), half)))
    # Roads are drawn right up to a roundabout's middle, but its platform is laid over them, and
    # a pillar may stand on that, clear of the monument.
    for i, h in enumerate(net["hubs"]):
        _, road_r, plat_r, _ = pc.ROUNDABOUT_TYPES[net["sizes"][i]]
        for sh in (-pc.MAP_W, 0.0, pc.MAP_W):
            p = (h[0] + sh, h[1])
            if box[0] - 150 < p[0] < box[2] + 150 and box[1] - 150 < p[1] < box[3] + 150:
                platform = Polygon(pc.circle_poly(p, plat_r, 48))
                out.append(Polygon(pc.circle_poly(p, road_r, 48)))
                out = [q.difference(platform) if q.intersects(platform) else q for q in out]
                out.append(Polygon(pc.circle_poly(p, 6.0, 12)))
    return out


def plan_lines(net):
    """The lines: one along each strip's axis, from plot to plot, and one round the
    circumference through each set of stations."""
    zones, lines = net["zones"], []
    first = SPAN / 2.0                  # pillars stand half a span either side of a crossing
    on_roads = 0
    for z in zones:
        a, b = (z.xc, STATION_Y0), (z.xc, STATION_Y0 + STATION_PITCH * (STATIONS - 1))
        box = (z.xc - 40.0, a[1] - 120.0, z.xc + 40.0, b[1] + 120.0)
        polys = _road_polys(net, box)
        s0, s1 = -EXPRESS_END, b[1] - a[1] + EXPRESS_END    # a train's length past the end stations' middles
        pillars = [-LOCALS_END, s0, s0 + SPAN]
        feet = [c for u in (-BENT_X, BENT_X)
                for c in _crossings(polys, (a[0] + u, a[1]), (b[0] + u, b[1]), PILLAR_R)]
        for k in range(STATIONS - 1):
            p, q = k * STATION_PITCH + first, (k + 1) * STATION_PITCH - first
            cuts = [(c - p, d - p) for c, d in feet]
            run, bad = place_pillars(q - p, cuts)
            on_roads += bad
            pillars += [p + r for r in run]
        pillars += [s1 - SPAN, s1, b[1] - a[1] + LOCALS_END]
        lines.append(Line("axis", f"axis {z.index}", a, (0.0, 1.0), AXIS_Z, 0.0, pillars))
    order = sorted(zones, key=lambda z: z.xc)
    for k in range(STATIONS):
        y = STATION_Y0 + STATION_PITCH * k
        for za, zb in zip(order, order[1:] + order[:1]):
            L = (zb.xc - za.xc) % pc.MAP_W
            a = (za.xc + first, y)
            b = (za.xc + L - first, y)
            polys = _road_polys(net, (a[0], y - 20.0, b[0], y + 20.0))
            run, bad = place_pillars(b[0] - a[0], _crossings(polys, a, b, PILLAR_R))
            on_roads += bad
            # The span over the station belongs to the stretch that starts there; its first
            # pillar is the last of the stretch before.
            line = Line("lateral", f"lateral {k}, {za.index} to {zb.index}", (za.xc, y), (1.0, 0.0), LATERAL_Z,
                        0.0, [-first] + [first + r for r in run])
            line.modules = [m for m in line.modules if not (m[0] == "pillar" and m[1] < 0.0)]
            lines.append(line)
    if on_roads:
        print(f"  {on_roads} maglev pillars had to stand on a road")
    return lines


def clear_ground(zones):
    """Rectangles (x0, y0, x1, y1) where nothing grows and no hill rises: under the lines,
    and the station plots. x1 may pass MAP_W."""
    out = list(corridors(zones))
    for z in zones:
        out += lawns(z)
        out.append((z.xc - CORRIDOR, z.y0, z.xc + CORRIDOR, z.y1))
    return out


def station_block(zones):
    """The manifest's list of the stations' plots."""
    return [dict(zone=z.index, index=k, x=x, y=y, half_x=PLOT_U, half_y=PLOT_V)
            for z in zones for k, (x, y) in enumerate(z.stations())]
