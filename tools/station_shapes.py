"""
station_shapes.py  --  the maglev's stations: where everything stands, how big it is, and what of
it one collides with.

forma_stations.py models the modules named here; export_chunks.py places them (plan()) and
writes their collision into the manifest.

A station is a cross. The line round the cylinder runs through it 17 m up, with a platform
outside either track. The strip's line crosses 5 m higher, with a platform outside either of its
local tracks. In each of the four corners one straight ramp, 1 in 13, joins the two platforms
that meet there, so whoever gets off one train walks to the other without a step. Stairs go down
to the street from the ends of the lower platforms.

At the ends of a strip the express stops: island platforms stand between it and the locals, and
stairs go up from them and from the outer platforms to a concourse over the tracks' ends. The locals
go on under it to a transfer table, a length of guideway on a frame across both their tracks that
carries a train from one to the other: they run round a circuit. At the north end (+y) the
concourse's far end is a landing pad for the flying craft that go up to the hub in the end cap
(hub_shapes.py), open to the sky.

Module-local x is along the track, y across it and away from it, z up from the running surface,
except where a module says otherwise.
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import grid_city as gc  # noqa: E402
import maglev_shapes as ms  # noqa: E402


# --------------------------------------------------------------------------- #
# Platforms
# --------------------------------------------------------------------------- #
EDGE = 1.58                         # from a track's middle to its platform: 8 cm off the train
TOP = 0.45                          # the platform's height, a train's floor (trains.py FLOOR)
SLAB = -0.30                        # its underside at the edge, clear of the guideway's kerb
BEAM = (1.2, 5.6, -0.90)            # the beam under it: from, to, underside
WIDTH = 6.0
RAIL = (5.8, 6.0, 1.10)             # the parapet: inner and outer face, height over the platform
BAY = 13.5
BAYS = 5                            # either side of the crossing
END = BAYS * BAY                    # 67.5 m: the doors reach to 40.6
ROOF_POST = (4.5, 5.45)             # posts, along (either way) and across
ROOF = (3.45, 3.80)                 # over the running surface
ROOF_Y = (0.35, 6.5)
LEG_Y = 4.3
RISE = gc.AXIS_Z - gc.LATERAL_Z     # 5 m
RING_Y = ms.TRACK_Y + EDGE          # the lower platforms' inner edge, off the crossing
AXIS_X = gc.AXIS_TRACKS[-1][0] + EDGE       # ... and the upper ones'
SPAN_ROOF = BAY                     # the lower platforms have no roof under the upper ones

# Ramps: from the outer edge of a lower platform to that of the upper one round the corner.
RAMP_AT = (BAYS - 0.5) * BAY        # the middle of the last bay, on both
RAMP_HALF = 1.6                     # clear, between
RAMP_WALL = 0.2                     # ... parapets this thick
GAP = 2.75                          # half the opening in a platform's parapet
P = (RAMP_AT, RING_Y + WIDTH)
Q = (AXIS_X + WIDTH, RAMP_AT)
RAMP_L = math.hypot(Q[0] - P[0], Q[1] - P[1])
RAMP_U = ((Q[0] - P[0]) / RAMP_L, (Q[1] - P[1]) / RAMP_L)

# Stairs, down from the lower platforms' ends. Local x down the stairs, y about their middle.
STAIR_Y = 3.3                       # their middle, from the platform's edge
STAIR_HALF = 2.5
RISERS, TREAD, LANDING = 100, 0.30, 1.6
RISER = (gc.LATERAL_Z + TOP) / RISERS
STAIR_L = RISERS * TREAD + LANDING

# --------------------------------------------------------------------------- #
# The end stations
# --------------------------------------------------------------------------- #
TRACK_END = gc.EXPRESS_END + ms.STOP       # 54 m: four bays; where the express ends, and the islands
ISLAND_Y = (gc.AXIS_TRACKS[-1][0]) / 2.0    # an island's middle, off the express's
ISLAND = ISLAND_Y - EDGE                    # half its width
HALL = gc.LOCALS_END                        # 88 m: the concourse's outer edge, from the crossing
HALL_X = 71.0                               # its module's origin
# The concourse is over the tracks: its floor clears the trains (trains.py ROOF, 3.05 m) and the
# platforms' roofs (ROOF, 3.8 m), and it reaches out over the outer platforms, its legs outside them.
HALL_TOP = 4.75                             # its floor, over the running surface
HALL_SLAB = HALL_TOP - 0.40                 # its underside
HALL_W = AXIS_X + WIDTH + 1.2               # half its width
HALL_LEGS = [(60.0, 4.1), (72.0, 4.1), (84.0, 4.1), (70.0, HALL_W - 0.6), (86.0, HALL_W - 0.6)]   # (from the crossing, off the middle)
# Stairs up to it, from the islands and the outer platforms: local x up them, toward the end, y across.
HS_RISERS, HS_TREAD = 24, 0.28
HS_RISE = (HALL_TOP - TOP) / HS_RISERS
HS_L = (HS_RISERS - 1) * HS_TREAD           # the last riser is up onto the concourse's floor
HS_HALF = 1.0                               # half the stair's width, clear
HS_X = [ISLAND_Y, AXIS_X + 3.7]             # their middles, off the middle of the line
assert HS_RISE < 0.19

# --------------------------------------------------------------------------- #
# The transfer tables, one past either end of every strip
# --------------------------------------------------------------------------- #
TABLE_FROM = HALL + 0.5                     # from the crossing: where its deck starts
TABLE_L = 104.0                             # a train (trains.py: 101.5 m) and its buffers
TABLE_MID = TABLE_FROM + TABLE_L / 2.0      # 140.5 m: where a train stands on it
TABLE_SHIFT = 2.0 * gc.AXIS_TRACKS[-1][0]   # 16.4 m, from one local track to the other
TABLE_GIRDERS = [-51.4, -25.7, 0.0, 25.7, 51.4]     # the frame's cross girders, along it from the middle
TABLE_RAIL = -2.0                           # their tops, which the deck's carriages run on
TABLE_HALF = gc.AXIS_TRACKS[-1][0] + 3.0    # half the frame's width: the deck's travel and its carriages
TABLE_POST = TABLE_HALF - 0.2               # its posts, off the middle

# --------------------------------------------------------------------------- #
# The pads, at both ends of every strip: the north's for the hub's craft, the south's for the gallery's
# --------------------------------------------------------------------------- #
ENDS = {gc.STATIONS - 1: 1, 0: -1}          # the stations with one, and which way each faces along y
PAD_AT = (END + HALL) / 2                   # its middle, from the crossing: the concourse's wide end
PAD_R = 9.5                                 # its painted ring, 19 m across: for a craft the size of a small bus

STATION = ["bay", "gap", "roof", "leg_ring", "leg_axis", "end", "stair", "ramp_a", "ramp_b",
           "island", "island_roof", "island_end", "hall", "hall_pad", "hall_stair", "table_frame", "table_deck",
           "sign_hang", "sign_isle", "sign_wall", "sign_hall"]

# --------------------------------------------------------------------------- #
# The signs, which the game writes on (src/game/signs.h)
# --------------------------------------------------------------------------- #
# Hung under a roof across a platform, or an island, read from along it: this platform's trains. Behind a
# bench, read from the tracks, and standing on a concourse before its pad: everything that calls here.
SIGN_HANG = (1.25, 5.15, 2.78, 3.42)        # y0, y1, z0, z1
SIGN_ISLE = (-1.95, 1.95, 2.78, 3.42)
SIGN_WALL = (2.05, 5.62, 5.74, 1.86, 3.34)  # half its length, y0, y1, z0, z1
SIGN_HALL = (2.6, HALL_TOP + 1.15, HALL_TOP + 3.35)     # half its width, z0, z1
SIGN_HALL_AT = 63.5                         # from the crossing: between the stairs' heads and the pad
SIGN_T = 0.09                               # half a board's thickness
SIGN_BAYS = (2.0, 3.0)                      # where the hung ones are, in bays from the crossing either way
SIGN_ISLES = (-2.0, 0.0, 2.0)
SIGN_WALL_BAY = 1.5


def ramp_plan():
    """The ramp in its own axes, x up it from the middle between its two openings, y to the left:
    where either side's parapet starts and stops, and where the slope does. Left is the corner
    farther from the crossing for `ramp_a` at the +x +y corner."""
    h, ux, uy = RAMP_L / 2.0, *RAMP_U

    def lower(y):                   # where the line at y meets the lower platform's edge
        return -h - y * ux / uy

    def upper(y):                   # ... and the upper one's
        return h + y * uy / ux
    w = RAMP_HALF + RAMP_WALL
    s0, s1 = max(lower(-w), lower(w)), min(upper(-w), upper(w))
    return lower, upper, s0, s1


RAMP_SLOPE = RISE / (ramp_plan()[3] - ramp_plan()[2])
assert RAMP_SLOPE < 1.0 / 12.0 and RAMP_SLOPE * 12 > 0.9


def ramp_z(x):
    _, _, s0, s1 = ramp_plan()
    return TOP + RISE * min(1.0, max(0.0, (x - s0) / (s1 - s0)))


# --------------------------------------------------------------------------- #
# Collision: boxes, and triangles for what isn't square
# --------------------------------------------------------------------------- #
def prism_xz(pts, y0, y1):
    """Triangles of a convex polygon in (x, z) run from y0 to y1."""
    out = []
    for k in range(1, len(pts) - 1):
        for y in (y0, y1):
            out.append([(p[0], y, p[1]) for p in (pts[0], pts[k], pts[k + 1])])
    for p, q in zip(pts, pts[1:] + pts[:1]):
        a, b, c, d = (p[0], y0, p[1]), (q[0], y0, q[1]), (q[0], y1, q[1]), (p[0], y1, p[1])
        out += [[a, b, c], [a, c, d]]
    return out


def prism_xy(pts, z0, z1):
    """... and of one in (x, y) from z0 to z1."""
    return [[(x, y, z) for x, z, y in t] for t in prism_xz(pts, z0, z1)]


def collision():
    """Module name -> (boxes, triangles)."""
    box, tri = {}, {}
    y0, y1, h = RAIL
    slab = [(-BAY / 2, 0.0, SLAB, BAY / 2, WIDTH, TOP), (-BAY / 2, BEAM[0], BEAM[2], BAY / 2, BEAM[1], SLAB)]
    box["bay"] = slab + [(-BAY / 2, y0, TOP, BAY / 2, y1, TOP + h)]
    box["gap"] = slab + [(sg * GAP if sg > 0 else -BAY / 2, y0, TOP, BAY / 2 if sg > 0 else -GAP, y1, TOP + h)
                         for sg in (-1, 1)]
    px, py = ROOF_POST
    box["roof"] = [(-BAY / 2, ROOF_Y[0], ROOF[0], BAY / 2, ROOF_Y[1], ROOF[1])]
    box["roof"] += [(sg * px - 0.15, py - 0.15, TOP, sg * px + 0.15, py + 0.15, ROOF[0]) for sg in (-1, 1)]
    for name, z in (("leg_ring", gc.LATERAL_Z), ("leg_axis", gc.AXIS_Z)):
        box[name] = [(-0.45, LEG_Y - 0.7, -z - 1.0, 0.45, LEG_Y + 0.7, BEAM[2] + 0.05)]
    box["end"] = [(-0.1, 0.3, TOP, 0.1, WIDTH, TOP + h)]

    # Stairs: a slope through the middles of the treads, walls either side, nothing under the top half.
    m = RISERS // 2 * TREAD
    zm, zg = TOP - RISERS // 2 * RISER, -gc.LATERAL_Z
    lift = -RISER / 2
    line = [(0.0, TOP + lift), (m, zm + lift), (m + LANDING, zm), (STAIR_L, zg + lift)]
    line[2] = (m + LANDING, zm + lift)
    box["stair"], tri["stair"] = [], []
    for (xa, za), (xb, zb) in zip(line, line[1:]):
        tri["stair"] += prism_xz([(xa, za - 0.6), (xb, zb - 0.6), (xb, zb), (xa, za)], -STAIR_HALF, STAIR_HALF)
        for sg in (-1, 1):
            a, b = sorted((sg * STAIR_HALF, sg * (STAIR_HALF + 0.2)))
            tri["stair"] += prism_xz([(xa, za - 0.6), (xb, zb - 0.6), (xb, zb + 1.15), (xa, za + 1.15)], a, b)

    lower, upper, s0, s1 = ramp_plan()
    w, t = RAMP_HALF + RAMP_WALL, 0.4
    for name, flip in (("ramp_a", 1), ("ramp_b", -1)):
        out = []
        for za, xs in ((TOP - 0.01, [lower(-w) - 0.3, s0, s0, lower(w) - 0.3]),
                       (TOP + RISE - 0.01, [s1, upper(-w) + 0.3, upper(w) + 0.3, s1])):
            out += prism_xy([(x, flip * y) for x, y in zip(xs, (-w, -w, w, w))], za - t, za)
        out += prism_xz([(s0, TOP - t), (s1, TOP + RISE - t), (s1, TOP + RISE - 0.01), (s0, TOP - 0.01)], -w, w)
        for sg in (-1, 1):
            xs = [lower(sg * w), s0, s1, upper(sg * w)]
            a, b = sorted((flip * sg * RAMP_HALF, flip * sg * w))
            for xa, xb in zip(xs, xs[1:]):
                if xb - xa > 1e-6:
                    za, zb = ramp_z(xa), ramp_z(xb)
                    out += prism_xz([(xa, za - t), (xb, zb - t), (xb, zb + h), (xa, za + h)], a, b)
        tri[name] = out
        box[name] = [(x - 0.35, -0.9, -gc.LATERAL_Z - 1.0, x + 0.35, 0.9, ramp_z(x) - t) for x in ramp_legs()]

    b2 = BAY / 2
    box["island"] = [(-b2, -ISLAND, SLAB, b2, ISLAND, TOP), (-b2, -1.4, BEAM[2], b2, 1.4, SLAB),
                     (-0.45 - b2, -0.7, -gc.AXIS_Z - 1.0, 0.45 - b2, 0.7, BEAM[2] + 0.05)]
    box["island_roof"] = [(-b2, -ISLAND + 0.35, ROOF[0], b2, ISLAND - 0.35, ROOF[1]), (-0.2, -0.2, TOP, 0.2, 0.2, ROOF[0])]
    box["island_end"] = [(-0.1, -ISLAND + 0.3, TOP, 0.1, ISLAND - 0.3, TOP + h)]
    for name in ("hall", "hall_pad"):
        box[name] = [(x0, yy0, HALL_SLAB, x1, yy1, HALL_TOP) for x0, yy0, x1, yy1 in hall_floors()]
        box[name] += [(x0, yy0, HALL_TOP, x1, yy1, HALL_TOP + z) for x0, yy0, x1, yy1, z in hall_walls()]
        box[name] += [(x - 0.45, y - 0.45, -gc.AXIS_Z - 1.0, x + 0.45, y + 0.45, HALL_SLAB) for x, y in hall_legs()]

    # The stairs up to the concourse: a slope along the treads' nosings, solid underneath, walls either side.
    w, top = HS_HALF, TOP + (HS_RISERS - 1) * HS_RISE
    tri["hall_stair"] = prism_xz([(0.0, SLAB), (HS_L, SLAB), (HS_L, top), (0.0, TOP)], -w, w)
    for sg in (-1, 1):
        a, b = sorted((sg * w, sg * (w + 0.15)))
        tri["hall_stair"] += prism_xz([(-0.3, SLAB), (HS_L, SLAB), (HS_L, top + RAIL[2]), (-0.3, TOP + RAIL[2])], a, b)
    box["hall_stair"] = []

    # The table's frame: cross girders on posts. Its deck moves, so the static world leaves its boxes out.
    box["table_frame"] = []
    for x in TABLE_GIRDERS:
        box["table_frame"].append((x - 0.7, -TABLE_HALF, TABLE_RAIL - 1.6, x + 0.7, TABLE_HALF, TABLE_RAIL))
        box["table_frame"] += [(x - 0.45, sg * TABLE_POST - 0.45, -gc.AXIS_Z - ms.FOOT, x + 0.45, sg * TABLE_POST + 0.45,
                                TABLE_RAIL - 1.6) for sg in (-1, 1)]
    # The deck, about its own track: where it is comes from the engine (TrainSystem::gather_tables), not the static world.
    half = TABLE_L / 2.0
    box["table_deck"] = [(-half, -ms.SLIM, TABLE_RAIL + 0.45, half, ms.SLIM, ms.DECK_TOP),
                         (-half, -ms.TRACK, ms.DECK_TOP, half, ms.TRACK, 0.0),
                         (half - 0.45, -0.9, 0.0, half - 0.05, 0.9, 1.2)]
    for name, (sy0, sy1, z0, z1) in (("sign_hang", SIGN_HANG), ("sign_isle", SIGN_ISLE)):
        box[name] = [(-SIGN_T, sy0, z0, SIGN_T, sy1, z1)]
    w, sy0, sy1, z0, z1 = SIGN_WALL
    box["sign_wall"] = [(-w, sy0, z0, w, sy1, z1)]
    w, z0, z1 = SIGN_HALL
    box["sign_hall"] = [(-SIGN_T, -w, z0, SIGN_T, w, z1)] + [(-0.12, sg * w - 0.1, HALL_TOP, 0.12, sg * w + 0.1, z1)
                                                             for sg in (-1, 1)]
    assert list(box) == STATION
    return {name: (box[name], tri.get(name, [])) for name in box}


def screens():
    """Module name -> its boards' faces: the middle (x, y, z), width, height, and which way it faces, in
    degrees from the module's +x."""
    out, m, t = {}, 0.05, SIGN_T + 0.012        # a margin round each, and clear of the board
    for name, (y0, y1, z0, z1) in (("sign_hang", SIGN_HANG), ("sign_isle", SIGN_ISLE)):
        out[name] = [(sg * t, (y0 + y1) / 2, (z0 + z1) / 2, y1 - y0 - 2 * m, z1 - z0 - 2 * m, a)
                     for sg, a in ((1, 0.0), (-1, 180.0))]
    w, y0, _, z0, z1 = SIGN_WALL
    out["sign_wall"] = [(0.0, y0 - 0.012, (z0 + z1) / 2, 2 * (w - m), z1 - z0 - 2 * m, -90.0)]
    w, z0, z1 = SIGN_HALL
    out["sign_hall"] = [(sg * t, 0.0, (z0 + z1) / 2, 2 * (w - 0.15), z1 - z0 - 2 * m, a) for sg, a in ((1, 0.0), (-1, 180.0))]
    return out


def ramp_legs():
    return (-RAMP_L * 0.28, 0.0, RAMP_L * 0.28)


def hall_floors():
    """The concourse's floor: x0, y0, x1, y1 from HALL_X outward."""
    a, c = TRACK_END - HALL_X, HALL - HALL_X
    return [(a, -HALL_W, c, HALL_W)]


def hall_walls():
    """Its parapets: x0, y0, x1, y1, height. Along its inner edge they open where the stairs come up."""
    a, c = TRACK_END - HALL_X, HALL - HALL_X
    w, h = HALL_W, RAIL[2]
    out = [(c - 0.2, -w, c, w, h)]
    gaps = sorted((sg * x - (HS_HALF + 0.15), sg * x + HS_HALF + 0.15) for x in HS_X for sg in (-1, 1))
    y = -w
    for g0, g1 in gaps + [(w, w)]:
        if g0 > y:
            out.append((a, y, a + 0.2, g0, h))
        y = g1
    for sg in (-1, 1):
        p, q = sorted((sg * (w - 0.2), sg * w))
        out.append((a, p, c, q, h))
    return out


def hall_legs():
    return [(y - HALL_X, sg * x) for sg in (-1, 1) for y, x in HALL_LEGS]


def shade():
    """As maglev_shapes.shade(): what the platforms keep the light off."""
    b2 = BAY / 2
    a, b, c = TRACK_END - HALL_X, END - HALL_X, HALL - HALL_X
    w = AXIS_X + WIDTH
    out = {k: [(-b2, 0.0, b2, WIDTH, BEAM[2], BEAM[2])] for k in ("bay", "gap")}
    out["island"] = [(-b2, -ISLAND, b2, ISLAND, BEAM[2], BEAM[2])]
    out["hall"] = out["hall_pad"] = [(a, -HALL_W, c, HALL_W, HALL_SLAB, HALL_SLAB)]
    out["table_frame"] = [(x - 0.7, -TABLE_HALF, x + 0.7, TABLE_HALF, TABLE_RAIL - 1.6, TABLE_RAIL - 1.6)
                          for x in TABLE_GIRDERS]
    _, _, s0, s1 = ramp_plan()
    v = RAMP_HALF + RAMP_WALL
    for k in ("ramp_a", "ramp_b"):
        out[k] = [(s0, -v, s1, v, TOP - 0.4, TOP + RISE - 0.4)]
    return out


# --------------------------------------------------------------------------- #
# Where everything goes
# --------------------------------------------------------------------------- #
def plan(zones):
    """Station rows, as export_chunks.write_modules takes them: module, number, x, y, z, heading,
    stretch, slope."""
    st = []
    quarter = math.pi / 2
    for n, (z, k) in enumerate((z, k) for z in zones for k in range(gc.STATIONS)):
        xc, yc = z.stations()[k]
        ring, axis = gc.LATERAL_Z, gc.AXIS_Z
        out = {0: -1, gc.STATIONS - 1: 1}.get(k, 0)         # which way a strip's end faces

        def put(kind, x, y, alt, heading):
            st.append((kind, n, xc + x, yc + y, alt, heading, 1.0, 0.0))
        bays = [(b + 0.5) * BAY for b in range(-BAYS, BAYS)]
        for sg in (-1, 1):
            # Below, outside either track of the line round the cylinder.
            turn = 0.0 if sg > 0 else math.pi
            for s in bays:
                put("gap" if abs(abs(s) - RAMP_AT) < 0.1 else "bay", s, sg * RING_Y, ring, turn)
                if abs(s) > SPAN_ROOF:
                    put("roof", s, sg * RING_Y, ring, turn)
            for way in (-1, 1):
                for b in SIGN_BAYS:
                    put("sign_hang", way * b * BAY, sg * RING_Y, ring, turn)
                put("sign_wall", way * SIGN_WALL_BAY * BAY, sg * RING_Y, ring, turn)
            for b in range(-BAYS, BAYS + 1):
                put("leg_ring", b * BAY, sg * RING_Y, ring, turn)
            for way in (-1, 1):
                put("stair", way * END, sg * (RING_Y + STAIR_Y), ring, 0.0 if way > 0 else math.pi)
            # Above, outside either local track. Away from the track is +x or -x.
            turn = -sg * quarter
            for s in bays:
                put("gap" if abs(abs(s) - RAMP_AT) < 0.1 else "bay", sg * AXIS_X, s, axis, turn)
                if not (out and s * out > TRACK_END - BAY):     # the stairs up to the concourse, and under it
                    put("roof", sg * AXIS_X, s, axis, turn)
            for way in (-1, 1):
                for b in SIGN_BAYS:
                    if not (out == way and b > 2.5):        # the roof stops short there
                        put("sign_hang", sg * AXIS_X, way * b * BAY, axis, turn)
                put("sign_wall", sg * AXIS_X, way * SIGN_WALL_BAY * BAY, axis, turn)
            for b in range(-BAYS, BAYS + 1):
                if b:                                       # the lower line is in the way of the middle one
                    put("leg_axis", sg * AXIS_X, b * BAY, axis, turn)
            for way in (-1, 1):
                put("end", sg * AXIS_X, way * (END - 0.1), axis, turn)
            for way in (-1, 1):                             # the ramp in the corner (sg, way)
                (px, py), (qx, qy) = (sg * P[0], way * P[1]), (sg * Q[0], way * Q[1])
                put("ramp_a" if sg == way else "ramp_b", (px + qx) / 2, (py + qy) / 2, ring,
                    math.atan2(qy - py, qx - px))
        if not out:
            continue
        for sg in (-1, 1):
            for b in range(-4, 4):
                s = out * (b + 0.5) * BAY
                # Its leg stands at local -x: turned away from the crossing, where the lower line is.
                put("island", sg * ISLAND_Y, s, axis, -quarter if s > 0 else quarter)
                if b < 3:                                   # the last bay has the stairs
                    put("island_roof", sg * ISLAND_Y, s, axis, quarter)
            for b in SIGN_ISLES:
                put("sign_isle", sg * ISLAND_Y, out * b * BAY, axis, quarter)
            for way in (-1, 1):
                put("island_end", sg * ISLAND_Y, way * (4 * BAY - 0.1), axis, quarter)
        heading = out * quarter
        put("hall_pad", 0.0, out * HALL_X, axis, heading)
        put("sign_hall", 0.0, out * SIGN_HALL_AT, axis, heading)
        for x in HS_X:
            for sg in (-1, 1):
                put("hall_stair", sg * x, out * (TRACK_END - HS_L), axis, heading)
        # The table: its deck waits on the track a train comes in on (keeping right: +x going north).
        put("table_frame", 0.0, out * TABLE_MID, axis, heading)
        put("table_deck", out * gc.AXIS_TRACKS[-1][0], out * TABLE_MID, axis, heading)
    return st


def pads(zones):
    """The landing pads, one at either end of every strip, the north ends' first: where a craft's feet stand on
    one (map x, y and altitude: the deck plate's face), the ring's radius, and which end it is at (+1 north). The
    concourse is toward the middle of the strip."""
    out = []
    for k, end in ENDS.items():
        for z in zones:
            xc, yc = z.stations()[k]
            out.append(dict(x=round(xc, 3), y=round(yc + end * PAD_AT, 3), alt=round(gc.AXIS_Z + HALL_TOP + 0.02, 3),
                            radius=PAD_R, end=end))
    return out


def tables(zones):
    """The transfer tables, two to a strip: where a train stands on one (map x and y; the deck waits at x,
    on the track the trains come in on, and takes them to to_x), how long its deck is, and which way the
    strip's end is (+1 north, -1 south)."""
    out = []
    for z in zones:
        for k, end in ((0, -1), (gc.STATIONS - 1, 1)):
            xc, yc = z.stations()[k]
            x = xc + end * gc.AXIS_TRACKS[-1][0]
            out.append(dict(zone=z.index, end=end, x=round(x, 3), to_x=round(2 * xc - x, 3),
                            y=round(yc + end * TABLE_MID, 3), length=TABLE_L))
    return out


if __name__ == "__main__":
    c = collision()
    print(f"ramp {RAMP_L:.1f} m, 1 in {1 / RAMP_SLOPE:.1f}; pad {2 * PAD_R:.0f} m across, {PAD_AT:.1f} m from the crossing")
    print({k: 12 * len(b) + len(t) for k, (b, t) in c.items()})
