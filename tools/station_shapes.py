"""
station_shapes.py  --  the maglev's stations, and the scaffold at the north end of every strip:
where everything stands, how big it is, and what of it one collides with.

forma_stations.py models the modules named here; export_chunks.py places them (plan()) and
writes their collision into the manifest; lifts.py makes the elevator and the tram.

A station is a cross. The line round the cylinder runs through it 17 m up, with a platform
outside either track. The strip's line crosses 5 m higher, with a platform outside either of its
local tracks. In each of the four corners one straight ramp, 1 in 13, joins the two platforms
that meet there, so whoever gets off one train walks to the other without a step. Stairs go down
to the street from the ends of the lower platforms.

At the ends of a strip the tracks stop, and the express stops there too: island platforms stand
between it and the locals, and all the platforms open onto a concourse. At the north end (+y)
the mast rises through that, a scaffold round one freight elevator, up to 100 m from the light
column. From its top the arm, a second scaffold with the tram's track down its middle and a
walkway either side, runs level over the mountains to the end cap, where there is a hatch 8 m
across. All three are sized for a cargo capsule of the kind a Starship carries: the elevator's
car, the tram's flatbed, the hatch. The tram and the elevator go only when called (game/trains.h).

Two sets of modules:

    STATION    laid on the cylinder vertex by vertex, as the lines are
    SCAFFOLD   rigid. The mast and the arm are straight things, and beside the axis a metre
               round the cylinder is thirty metres on the map. Module-local axes there are true
               metres: x outward along the axis (away from the line), y across, z up

Elsewhere module-local x is along the track, y across it and away from it, z up from the running
surface, except where a module says otherwise.
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import grid_city as gc  # noqa: E402
import maglev_shapes as ms  # noqa: E402

R = gc.pc.CYL_RADIUS
MAP_H = gc.pc.MAP_H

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
TRACK_END = 1.5 * gc.SPAN + ms.STOP         # 54 m: four bays
ISLAND_Y = (gc.AXIS_TRACKS[-1][0]) / 2.0    # an island's middle, off the express's
ISLAND = ISLAND_Y - EDGE                    # half its width
HALL = 88.0                                 # the concourse's outer edge, from the crossing
HALL_X = 71.0                               # its module's origin
MAST_AT = 79.0                              # the mast's middle, likewise: its legs stand inside the plot

# --------------------------------------------------------------------------- #
# Mast and arm, at the north end only: the last station of every strip, toward +y. Altitudes are
# the structure's own: straight up from the strip's middle.
# --------------------------------------------------------------------------- #
NORTH = gc.STATIONS - 1                     # the station the scaffold stands at
COLUMN_R = 30.0                             # the light column (k_column_radius, world_renderer.cpp)
SHORT = 100.0                               # the scaffold stops this far below it
SCAFFOLD_TOP = R - COLUMN_R - SHORT         # 3,864.8 m

# What it is for: cargo capsules of a size a Starship carries, 7.6 m across and 12 m long, which
# lie along the axis on the tram's flatbed and go through the hatch.
CAPSULE_R, CAPSULE_L = 3.8, 12.0
CRADLE = 0.5                                # under a capsule, over the flatbed's deck
HATCH_R = 4.0                               # 8 m across
HATCH_FRAME = 4.4
HATCH_Z = CRADLE + CAPSULE_R                # its middle over the floor, as a capsule's on the flatbed
DECK_H = 9.8                                # the arm's floor to the top of its roof
ROOF_UNDER = DECK_H - 0.4
DECK_Z = SCAFFOLD_TOP - DECK_H              # that floor
CAR_FLOOR = 0.25                            # a car's floor over its datum

# The elevator: one car, 13 m square, with a door 8 m wide in each side along the axis, the one
# toward the station opening at the foot and the one toward the arm at the top. Its leaves
# telescope, two a side, into the corners.
CAR_HALF = 6.5
CAR_DOOR = 4.0                              # half the opening
CAR_DOOR_TOP = 8.3                          # over the floor
CAR_ROOF = 8.5                              # its roof's underside, over the floor: under the head's crane
SHAFT = CAR_HALF + 0.1                      # the opening round it in floors
GATE_X = CAR_HALF + 0.05                    # the landing gates' plane, off the car's middle
E_GATE_HALF = 6.45                          # an elevator gate's half width, its leaves' pockets included
E_GATE_TOP = 8.7
MAST_X, MAST_Y = 8.0, 8.0                   # the legs, off the mast's middle (MAST_X along the axis)
MAST_BAYS = 120
HEAD_FOOT = 1.2                             # the head's structure under its floor
MAST_BAY = (DECK_Z - HEAD_FOOT) / MAST_BAYS     # 32.1 m
SLOT = E_GATE_HALF + 0.2                    # half the way through the mast's ends, beside its gate

# The tram: a cab for passengers and, coupled outward of it, a flatbed for a capsule.
TRAM_W = 4.3                                # half its width
CAB_HALF, FLAT_HALF, COUPLING = 4.5, 7.5, 0.6
TRAM_L = 2 * CAB_HALF + COUPLING + 2 * FLAT_HALF   # 24.6 m
CAB_AT = -TRAM_L / 2 + CAB_HALF             # the cars' middles, off the tram's
FLAT_AT = TRAM_L / 2 - FLAT_HALF
GATE_Y = TRAM_W + 0.05                      # its gates' plane, off the track
GATE_HALF = 1.6                             # half a tram gate's frame (lifts.py), along the way
GATE_TOP = 2.75
ARM_Y = 6.8                                 # the arm's sides
WALK = GATE_Y + 0.05                        # its walkways, either side of the track, from here to the side
DOCK = 26.0                                 # a berth, at either end: the tram stands 0.5 m in from its inner end
TRAM_IN = 0.5 + TRAM_L / 2                  # ... so its middle is this far in
TERMINAL = 4.0                              # the room at the hatch


def cap(z, y=0.0):
    """How far beyond the cylinder's end the cap is, at altitude z and y off the strip's middle."""
    return math.sqrt(R * R - (R - z) ** 2 - y * y)


ARM = gc.STATION_Y0 - MAST_AT + cap(DECK_Z)         # from the mast's middle to the cap
assert abs((MAP_H - gc.STATION_Y0 - gc.STATION_PITCH * (gc.STATIONS - 1)) - gc.STATION_Y0) < 1e-6   # both ends alike
_run = ARM - MAST_X - 2 * DOCK - TERMINAL
ARM_BAYS = int(round(_run / 32.0))
ARM_BAY = _run / ARM_BAYS
FAR_DOCK = MAST_X + DOCK + ARM_BAYS * ARM_BAY       # where the far berth starts, from the mast's middle
HATCH_AT = gc.STATION_Y0 - MAST_AT + cap(DECK_Z + HATCH_Z)

STATION = ["bay", "gap", "roof", "leg_ring", "leg_axis", "end", "stair", "ramp_a", "ramp_b",
           "island", "island_roof", "island_end", "hall", "hall_mast"]
SCAFFOLD = ["foot", "mast", "head", "arm", "dock", "terminal", "hatch"]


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
    """Module name -> (boxes, triangles), of both sets."""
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
    for name, mast in (("hall", False), ("hall_mast", True)):
        box[name] = [(x0, yy0, SLAB, x1, yy1, TOP) for x0, yy0, x1, yy1 in hall_floors(mast)]
        box[name] += [(x0, yy0, TOP, x1, yy1, TOP + z) for x0, yy0, x1, yy1, z in hall_walls(mast)]
        box[name] += [(x - 0.45, y - 0.7, -gc.AXIS_Z - 1.0, x + 0.45, y + 0.7, SLAB) for x, y in hall_legs(mast)]

    # -- The scaffold ------------------------------------------------------------------
    leg = 0.4
    corners = [(sx * MAST_X, sy * MAST_Y) for sx in (-1, 1) for sy in (-1, 1)]
    box["foot"] = [(x - 1.6, y - 1.6, -2.0, x + 1.6, y + 1.6, 1.2) for x, y in corners]
    B = MAST_BAY
    box["mast"] = [(x - leg, y - leg, 0.0, x + leg, y + leg, B) for x, y in corners]
    box["mast"] += [(sx * MAST_X - 0.25, sy * SLOT - 0.25, 0.0, sx * MAST_X + 0.25, sy * SLOT + 0.25, B)
                    for sx in (-1, 1) for sy in (-1, 1)]
    for z in (0.0, B / 2):
        box["mast"] += [(-MAST_X, sy * MAST_Y - 0.3, z - 0.3, MAST_X, sy * MAST_Y + 0.3, z + 0.3) for sy in (-1, 1)]
        box["mast"] += [(sx * MAST_X - 0.3, -MAST_Y, z - 0.3, sx * MAST_X + 0.3, MAST_Y, z + 0.3) for sx in (-1, 1)]

    box["head"] = [(x0, yy0, -0.4, x1, yy1, 0.0) for x0, yy0, x1, yy1 in head_floors()]
    box["head"] += [(x0, yy0, z0, x1, yy1, z1) for x0, yy0, z0, x1, yy1, z1 in head_walls()]
    box["head"] += [(-MAST_X - 0.4, -MAST_Y - 0.4, ROOF_UNDER, MAST_X + 0.4, MAST_Y + 0.4, DECK_H)]

    def cage(half, rail=None):
        out = [(-half, -ARM_Y, -0.95, half, ARM_Y, -0.80), (-half, -1.2, -0.80, half, 1.2, -CAR_FLOOR - 0.2),
               (-half, -ARM_Y, ROOF_UNDER, half, ARM_Y, DECK_H)]
        for sg in (-1, 1):
            a, b = sorted((sg * GATE_Y, sg * (ARM_Y - 0.1)))
            out.append((-half, a, -0.4, half, b, 0.0))
            a, b = sorted((sg * (ARM_Y - 0.1), sg * (ARM_Y + 0.1)))
            out.append((-half, a, -0.95, half, b, ROOF_UNDER))
            if rail:
                a, b = sorted((sg * GATE_Y, sg * WALK))
                out.append((-half, a, 0.0, half, b, rail))
        return out
    box["arm"] = cage(ARM_BAY / 2, 1.1)
    # At a berth the walkways are screened from the track up to the roof but for the gates.
    d = DOCK / 2
    box["dock"] = cage(d)
    for sg in (-1, 1):
        a, b = sorted((sg * GATE_Y, sg * WALK))
        g0, g1 = DOCK_GATE - GATE_HALF, DOCK_GATE + GATE_HALF
        box["dock"] += [(-d, a, 0.0, g0, b, ROOF_UNDER), (g1, a, 0.0, d, b, ROOF_UNDER), (g0, a, GATE_TOP, g1, b, ROOF_UNDER)]
    # Local x runs from the berth's end to the cap, and a little into it.
    L = TERMINAL + 0.6
    box["terminal"] = [(0.0, -ARM_Y, -0.95, L, ARM_Y, 0.0), (0.0, -ARM_Y, ROOF_UNDER, L, ARM_Y, DECK_H),
                       (0.0, -TRAM_W, 0.0, 0.3, TRAM_W, BUFFER)]     # a buffer beam at the end of the track
    for sg in (-1, 1):
        a, b = sorted((sg * (ARM_Y - 0.1), sg * (ARM_Y + 0.1)))
        box["terminal"].append((0.0, a, 0.0, L, b, ROOF_UNDER))
    # The hatch: x into the cap, z about its middle.
    box["hatch"] = []
    for k in range(6):
        a0, a1 = (math.radians(90.0 * q / 6) for q in (k, k + 1))
        hy, hz0, hz1 = HATCH_FRAME * math.cos(a0), HATCH_FRAME * math.sin(a0), HATCH_FRAME * math.sin(a1)
        box["hatch"] += [(-0.45, -hy, min(sg * hz0, sg * hz1), 0.4, hy, max(sg * hz0, sg * hz1)) for sg in (-1, 1)]
    assert list(box) == STATION + SCAFFOLD
    return {name: (box[name], tri.get(name, [])) for name in box}


DOCK_GATE = -DOCK / 2 + 0.5 + CAB_HALF      # the gates' middle along a berth, at the cab's doors
BUFFER = 0.3                                # the buffer beam at the end of the track: low, under a capsule


def ramp_legs():
    return (-RAMP_L * 0.28, 0.0, RAMP_L * 0.28)


def hall_floors(mast):
    """The concourse's floor, round the elevator's shaft if `mast`: x0, y0, x1, y1 from HALL_X outward."""
    a, b, c = TRACK_END - HALL_X, END - HALL_X, HALL - HALL_X
    w = AXIS_X + WIDTH
    if not mast:
        return [(a, -AXIS_X, b, AXIS_X), (b, -w, c, w)]
    m = MAST_AT - HALL_X
    s0, s1 = m - SHAFT, m + SHAFT
    return [(a, -AXIS_X, b, AXIS_X), (b, -w, s0, w), (s1, -w, c, w), (s0, SHAFT, s1, w), (s0, -w, s1, -SHAFT)]


def hall_walls(mast):
    """Its parapets, and the walls round the shaft: x0, y0, x1, y1, height."""
    a, b, c = TRACK_END - HALL_X, END - HALL_X, HALL - HALL_X
    w, h = AXIS_X + WIDTH, RAIL[2]
    out = [(c - 0.2, -w, c, w, h), (a, -1.4, a + 0.2, 1.4, h)]
    m = MAST_AT - HALL_X
    s0, s1, o = m - SHAFT, m + SHAFT, SHAFT
    g = m - GATE_X - 0.1                    # the gate's plane
    for sg in (-1, 1):
        def side(x0, y0, x1, y1, z, sg=sg):
            p, q = sorted((sg * y0, sg * y1))
            out.append((x0, p, x1, q, z))
        side(b, w - 0.2, c, w, h)
        # Where the tracks end.
        side(a, gc.AXIS_TRACKS[-1][0] - 1.4, a + 0.2, gc.AXIS_TRACKS[-1][0] + 1.4, h)
        if mast:
            side(s0, o, s1 + 0.2, o + 0.2, SHAFT_WALL)
            side(g, E_GATE_HALF, g + 0.1, o + 0.2, SHAFT_WALL)      # beside the gate, in its plane
    if mast:
        out.append((s1, -o, s1 + 0.2, o, SHAFT_WALL))
    return out


SHAFT_WALL = 3.0


def hall_legs(mast):
    a, b, c = TRACK_END - HALL_X, END - HALL_X, HALL - HALL_X
    at = [(a + 7.0, 6.0), (b + 2.0, 13.8), (c - 1.5, 13.8)] + ([] if mast else [(c - 1.5, 5.0)])
    return [(x, sg * y) for sg in (-1, 1) for x, y in at]


def head_floors():
    """The landing in front of the elevator's gate, which the arm's walkways start from."""
    return [(SHAFT, -MAST_Y, MAST_X, MAST_Y)]


def head_walls():
    """(x0, y0, z0, x1, y1, z1): beside and over the gate, the landing's sides, and a rail across the
    end of the track."""
    out = [(GATE_X, -E_GATE_HALF, E_GATE_TOP, GATE_X + 0.1, E_GATE_HALF, ROOF_UNDER),
           (MAST_X - 0.2, -GATE_Y, 0.0, MAST_X, GATE_Y, 1.1)]
    for sg in (-1, 1):
        def side(x0, y0, z0, x1, y1, z1, sg=sg):
            p, q = sorted((sg * y0, sg * y1))
            out.append((x0, p, z0, x1, q, z1))
        side(GATE_X, E_GATE_HALF, 0.0, GATE_X + 0.1, MAST_Y, ROOF_UNDER)
        side(GATE_X, MAST_Y - 0.1, 0.0, MAST_X, MAST_Y + 0.1, ROOF_UNDER)
    return out


def shade():
    """As maglev_shapes.shade(): what the platforms keep the light off."""
    b2 = BAY / 2
    a, b, c = TRACK_END - HALL_X, END - HALL_X, HALL - HALL_X
    w = AXIS_X + WIDTH
    out = {k: [(-b2, 0.0, b2, WIDTH, BEAM[2], BEAM[2])] for k in ("bay", "gap")}
    out["island"] = [(-b2, -ISLAND, b2, ISLAND, BEAM[2], BEAM[2])]
    out["hall"] = out["hall_mast"] = [(a, -AXIS_X, b, AXIS_X, SLAB, SLAB), (b, -w, c, w, SLAB, SLAB)]
    _, _, s0, s1 = ramp_plan()
    v = RAMP_HALF + RAMP_WALL
    for k in ("ramp_a", "ramp_b"):
        out[k] = [(s0, -v, s1, v, TOP - 0.4, TOP + RISE - 0.4)]
    return out


# --------------------------------------------------------------------------- #
# Where everything goes
# --------------------------------------------------------------------------- #
def plan(zones):
    """(station rows, scaffold rows), as export_chunks.write_modules takes them: module, number,
    x, y, z, heading, stretch, slope."""
    st, sc = [], []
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
            for b in range(-BAYS, BAYS + 1):
                put("leg_ring", b * BAY, sg * RING_Y, ring, turn)
            for way in (-1, 1):
                put("stair", way * END, sg * (RING_Y + STAIR_Y), ring, 0.0 if way > 0 else math.pi)
            # Above, outside either local track. Away from the track is +x or -x.
            turn = -sg * quarter
            for s in bays:
                put("gap" if abs(abs(s) - RAMP_AT) < 0.1 else "bay", sg * AXIS_X, s, axis, turn)
                put("roof", sg * AXIS_X, s, axis, turn)
            for b in range(-BAYS, BAYS + 1):
                if b:                                       # the lower line is in the way of the middle one
                    put("leg_axis", sg * AXIS_X, b * BAY, axis, turn)
            for way in (-1, 1):
                if way != out:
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
                put("island_roof", sg * ISLAND_Y, s, axis, quarter)
            put("island_end", sg * ISLAND_Y, -out * (4 * BAY - 0.1), axis, quarter)
        heading = out * quarter
        put("hall_mast" if k == NORTH else "hall", 0.0, out * HALL_X, axis, heading)
        if k != NORTH:
            continue

        def rig(kind, d, alt):
            sc.append((kind, n, xc, yc + out * d, alt, heading, 1.0, 0.0))
        rig("foot", MAST_AT, 0.0)
        for q in range(MAST_BAYS):
            rig("mast", MAST_AT, q * MAST_BAY)
        rig("head", MAST_AT, DECK_Z)
        rig("dock", MAST_AT + MAST_X + DOCK / 2, DECK_Z)
        for q in range(ARM_BAYS):
            rig("arm", MAST_AT + MAST_X + DOCK + (q + 0.5) * ARM_BAY, DECK_Z)
        rig("dock", MAST_AT + FAR_DOCK + DOCK / 2, DECK_Z)
        rig("terminal", MAST_AT + FAR_DOCK + DOCK, DECK_Z)
        rig("hatch", MAST_AT + HATCH_AT, DECK_Z + HATCH_Z)
    return st, sc


def masts(zones):
    """The manifest's list of masts, for the elevators and trams (game/trains.cpp): where each stands,
    and its tracks. `across` is off the strip's middle, true metres toward +x; altitudes are the
    structure's; a car's datum is CAR_FLOOR under its floor, a tram's y its middle at either stop."""
    out = []
    for z in zones:
        xc, yc = z.stations()[NORTH]
        m = yc + MAST_AT
        out.append(dict(
            x=round(xc, 4), y=round(m, 4), outward=1, top=round(SCAFFOLD_TOP, 3), floor=round(DECK_Z, 3),
            hatch=dict(y=round(m + HATCH_AT, 3), z=round(DECK_Z + HATCH_Z, 3), width=2 * HATCH_R),
            elevators=[dict(across=0.0, y=round(m, 4), z=[round(gc.AXIS_Z + TOP - CAR_FLOOR, 4), round(DECK_Z - CAR_FLOOR, 4)])],
            trams=[dict(across=0.0, z=round(DECK_Z - CAR_FLOOR, 4),
                        y=[round(m + MAST_X + TRAM_IN, 4), round(m + FAR_DOCK + TRAM_IN, 4)])]))
    return out


if __name__ == "__main__":
    c = collision()
    print(f"ramp {RAMP_L:.1f} m, 1 in {1 / RAMP_SLOPE:.1f}; scaffold's top {SCAFFOLD_TOP:.1f} m, floor {DECK_Z:.1f}; "
          f"arm {ARM:.0f} m of {ARM_BAYS} bays of {ARM_BAY:.3f}; mast bays {MAST_BAY:.3f}")
    print({k: 12 * len(b) + len(t) for k, (b, t) in c.items()})
    print(f"tram {TRAM_L:.1f} m; hatch {2 * HATCH_R:.0f} m at {HATCH_AT:.1f} m out, {HATCH_Z:.2f} m up")
