"""
diner_shapes.py  --  the corner diner: its place in the building, and everything in and before it.

Shared by prototypes.py (the shell's openings), forma_diner.py (the models), diners.py (which corners
get one) and street_life.py (who sits there). A diner takes the left front corner of a Court65 on the
ground floor, seen from the street; the type with it is Court65Diner (paris_city.DINER_TYPES), the
same building otherwise, so a corner can be one or the other.

All coordinates here are the building's own: x along the street, y into the block, z up, the origin
at the middle of the street front. The modules' own origin is AT, so that their LODs go by the
distance to the diner and not to the building's middle, 20 m off.
"""

import math

HOST, NAME = "Court65", "Court65Diner"
MODULES = ["diner_room", "diner_front", "diner_terrace"]
AT = (-21.0, 0.0)

# The room: inside the outer walls, short of the arcade's pillars round the courtyard (y = 9.7).
WALL_X, WALL_Y = -31.25, 0.0            # the outer faces of the side and street walls
X0, X1 = -31.12, -10.20                 # its inside, wall to wall
Y0, Y1 = 0.12, 8.50
CEILING = 3.90                          # a dropped one, under the storey's 4.5
BACKING = 0.22                          # the partitions' thickness, on the building's side

# The shopfronts, in place of the ground floor's arched windows: which wall (prototypes.BuildingPlan:
# 0 the street's, 3 the left side), the bay's middle along it, and the opening. Its head clears the
# facade's rustication channels (0.8 + 0.5 k m) by over 20 cm, or the booleans leave slivers.
HEAD, SILL = 3.55, 0.55
DOOR_W, DOOR_H = 1.6, 3.0
SHOPFRONTS = [
    dict(wall=0, u=3.75, width=4.0, sill=SILL, height=HEAD - SILL),
    dict(wall=0, u=8.75, width=4.0, sill=0.0, height=HEAD, door=(DOOR_W, DOOR_H)),
    dict(wall=0, u=13.75, width=4.0, sill=SILL, height=HEAD - SILL),
    dict(wall=0, u=18.75, width=4.0, sill=SILL, height=HEAD - SILL),
    dict(wall=3, u=34.375, width=4.2, sill=SILL, height=HEAD - SILL),
]
FRONT_BAYS = [WALL_X + s["u"] for s in SHOPFRONTS if s["wall"] == 0]
DOOR_X = FRONT_BAYS[1]
SIDE_BAY, SIDE_HALF = 38.75 - 34.375, 2.1     # the side window's middle, y, and half its width

# Furniture
BOOTH_HALF, BOOTH_OUT = 1.05, 1.55      # half a booth's length; how far it stands out from the wall
BOOTH_SEAT = 0.46
FRONT_BOOTHS = [-28.55, -26.45, -18.55, -16.45, -14.35, -12.25]    # x
SIDE_BOOTHS = [3.10, 5.20]                                           # y
TABLES = [(-27.3, 3.35), (-18.7, 3.35), (-16.2, 3.35), (-13.7, 3.35)]
CHAIR_OFF, CHAIR_SEAT = 0.62, 0.45
COUNTER = (-27.0, 5.65, -14.0, 6.25)
COUNTER_TOP = 1.06
STOOLS = [round(-26.5 + 0.8 * k, 2) for k in range(16)]
STOOL_Y, STOOL_SEAT = 5.15, 0.76
BACKBAR = (-27.0, 7.85, -14.0, 8.46)
JUKEBOX = (-29.8, 8.05)
STAFF = [(-24.0, 7.05), (-17.5, 7.05)]  # behind the counter

# The terrace. In front the pavement is 3 m: one row of small tables against the wall leaves 2 m to
# walk. At the side the wall stands 1.25 m inside the plot, so there is room for tables for four.
CAFE = [(-28.6, -0.62), (-26.6, -0.62), (-18.6, -0.62), (-16.6, -0.62), (-14.4, -0.62), (-12.4, -0.62)]
CAFE_OFF = 0.55
PARASOLS = [(-33.10, y) for y in (1.3, 4.0, 6.7, 9.4)]
PARASOL_OFF = 0.70
PLANTERS = [(-34.52, y) for y in (2.65, 5.35, 8.05)]
PLANTER = (0.18, 0.75, 0.55)            # half x, half y, height
# What it takes of the pavement (x0, y0, x1, y1): clear of the road, and of people standing about.
FOOTPRINT = [(-34.80, -1.05, -31.25, 10.6), (-31.25, -1.05, -10.2, 0.0)]


def turn(p, heading, at):
    c, s = math.cos(math.radians(heading)), math.sin(math.radians(heading))
    return (at[0] + c * p[0] - s * p[1], at[1] + s * p[0] + c * p[1])


def booths():
    """(where on its wall, heading): a booth's own y runs out from the wall."""
    return ([((x, 0.0), 0.0) for x in FRONT_BOOTHS] + [((WALL_X, y), -90.0) for y in SIDE_BOOTHS])


def seats():
    """Module -> (x, y, z of the cushion, the way one faces in degrees from x)."""
    room, terrace = [], []
    for at, h in booths():
        for sx in (-1, 1):
            for y in (0.68, 1.24):
                room.append((*turn((sx * 0.68, y), h, at), BOOTH_SEAT, h + (0.0 if sx < 0 else 180.0)))
    for x in STOOLS:
        room.append((x, STOOL_Y, STOOL_SEAT, 90.0))
    for (x, y), off, out in [(t, CHAIR_OFF, room) for t in TABLES] + [(t, CAFE_OFF, terrace) for t in CAFE]:
        out += [(x - off, y, CHAIR_SEAT, 0.0), (x + off, y, CHAIR_SEAT, 180.0)]
    for x, y in PARASOLS:
        for h in (0.0, 90.0, 180.0, 270.0):
            terrace.append((*turn((-PARASOL_OFF, 0.0), h, (x, y)), CHAIR_SEAT, h))
    return dict(diner_room=room, diner_terrace=terrace)


def collision():
    """Module -> boxes (x0, y0, z0, x1, y1, z1), module-local. The shell has the outer walls and the
    door (prototypes.emit_collision)."""
    def around(x, y, hx, hy, z):
        return (x - hx, y - hy, 0.0, x + hx, y + hy, z)

    def turned(b, h, at):
        p, q = turn(b[:2], h, at), turn(b[3:5], h, at)
        return (min(p[0], q[0]), min(p[1], q[1]), b[2], max(p[0], q[0]), max(p[1], q[1]), b[5])

    room = [(X0, Y1, 0.0, X1 + BACKING, Y1 + BACKING, 4.5), (X1, Y0, 0.0, X1 + BACKING, Y1, 4.5),
            (X0, Y0, CEILING, X1, Y1, CEILING + 0.08)]
    x0, y0, x1, y1 = COUNTER
    room += [(x0, y0 - 0.12, 0.0, x1, y1 + 0.08, COUNTER_TOP), (*BACKBAR[:2], 0.0, *BACKBAR[2:], 1.0)]
    for at, h in booths():
        for b in ((-BOOTH_HALF, 0.12, 0.0, -0.45, BOOTH_OUT, BOOTH_SEAT), (0.45, 0.12, 0.0, BOOTH_HALF, BOOTH_OUT, BOOTH_SEAT),
                  (-BOOTH_HALF, 0.12, 0.0, -0.90, BOOTH_OUT, 1.12), (0.90, 0.12, 0.0, BOOTH_HALF, BOOTH_OUT, 1.12),
                  (-0.35, 0.12, 0.0, 0.35, 1.45, 0.76)):
            room.append(turned(b, h, at))
    room += [around(x, STOOL_Y, 0.17, 0.17, STOOL_SEAT) for x in STOOLS]
    for x, y in TABLES:
        room += [around(x, y, 0.36, 0.36, 0.76)] + [around(x + s * CHAIR_OFF, y, 0.21, 0.21, CHAIR_SEAT) for s in (-1, 1)]
    room.append(around(*JUKEBOX, 0.45, 0.35, 1.5))

    front = [(DOOR_X + s * DOOR_W / 2 - 0.03, 0.12, 0.0, DOOR_X + s * DOOR_W / 2 + 0.03, 0.90, DOOR_H) for s in (-1, 1)]

    terrace = []
    for x, y in CAFE:
        terrace += [around(x, y, 0.28, 0.28, 0.74)] + [around(x + s * CAFE_OFF, y, 0.20, 0.21, CHAIR_SEAT) for s in (-1, 1)]
    for x, y in PARASOLS:
        terrace.append(around(x, y, 0.40, 0.40, 0.74))
        terrace += [around(x + a * PARASOL_OFF, y + b * PARASOL_OFF, 0.21, 0.21, CHAIR_SEAT)
                    for a, b in ((-1, 0), (1, 0), (0, -1), (0, 1))]
    terrace += [around(x, y, PLANTER[0], PLANTER[1], 1.0) for x, y in PLANTERS]

    def local(boxes):
        return [(b[0] - AT[0], b[1] - AT[1], b[2], b[3] - AT[0], b[4] - AT[1], b[5]) for b in boxes]
    return dict(diner_room=local(room), diner_front=local(front), diner_terrace=local(terrace))


def shade():
    """What keeps the column's light off the floor below it (BridgeType::shade): the ceiling, and
    the awnings."""
    r = [WALL_X - AT[0], 0.0, X1 - AT[0], Y1, CEILING - 0.1, CEILING - 0.1]
    return dict(diner_room=[r])


# The light that falls out of the windows on the pavement at night, as a street lamp's pool
# (LampLights::pools): the point, how far it reaches and how strong.
GLOW = dict(diner_front=dict(at=(-19.0, -2.2, 1.0), reach=14.0, power=0.60),
            diner_terrace=dict(at=(-34.0, 4.4, 1.0), reach=10.0, power=0.50))
