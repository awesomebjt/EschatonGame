"""
ground_shapes.py  --  the skyscrapers' ground floors: shops, restaurants, lobbies.

Shared by towers.py (the shell leaves its ground storey's bays open), ground_floors.py (what goes where),
forma_shops.py, forma_eateries.py and forma_lobbies.py (the models) and street_life.py (who is there). A
tower's ground storey is a row of bays on each of its four sides (towers.TowerPlan.layout); every bay is
filled by a unit, one to five bays wide, that brings its own glass, room, sign and collision:

    shops      a shopfront with a room behind it, which one looks into and can't enter: 1, 2 or 3 bays.
               `show_*` are only a window deep, for the bays by a corner, where the room round the corner
               is; `dock` and `service` are the blind back of a tower that has another right behind it
    eateries   restaurants one can walk into, 2, 3 or 5 bays, at a corner of the front
    lobbies    `lobby_2` and `lobby_3` behind the front doors, with the lifts; or a `hall_<tower>`, which
               is the whole ground floor of an office building

A unit's own coordinates: x along the wall, left to right as seen from the street, 0 in its middle; y into
the building from the face of the piers; z up from the pavement. A hall's: the building's, but from the
middle of its floor.
"""

import math

import paris_city as pc
import towers as tw

BAY, PIER = tw.BAY, tw.PIER
HEAD = tw.GROUND - 0.8              # of the shell's openings
OPEN = (BAY - PIER) / 2.0           # half an opening
GLASS_Y = 0.30                      # the shopfronts' glass
FRONT = 0.42                        # the back of the front: rooms start here
TOP = HEAD + 0.25                   # how high a front goes, behind the wall over the opening
DOOR_W, DOOR_H = 2.0, 3.0           # clear, both leaves open

SHOP_DEPTH, SHOP_CEILING = 5.6, 4.4
SHOW_DEPTH = 1.45                   # less than any wall's margin before its first bay
EAT_DEPTH, EAT_CEILING = 8.9, 4.4
LOBBY_DEPTH, LOBBY_CEILING = 13.0, 6.6
SIGN = (4.52, 5.68)                 # a shop's signboard, z

SHOPS = {1: ["watches", "news", "sweets", "tobacco"],
         2: ["books", "shoes", "records", "flowers", "bakery", "pharmacy", "hats", "jewels", "barber"],
         3: ["fashion", "market", "toys", "radio", "furniture", "bank"]}
SHOWS = ["show_dress", "show_poster", "show_goods"]
BACKS = ["dock", "service"]
SHOP_BAYS = {k: n for n, v in SHOPS.items() for k in v} | {k: 1 for k in SHOWS + BACKS}
SHOP_MODULES = list(SHOP_BAYS)
ACCENTS = 8                         # colours a shop's sign and wares may take (forma_shops.ACCENTS)

EATERIES = {"cafe": 2, "bar": 2, "diner": 3, "grill": 3, "bistro": 5}
LOBBIES = {"lobby_2": 2, "lobby_3": 3}
HALLS = {f"hall_{T.name.lower()}": T for T in pc.TOWER_TYPES}
LOBBY_MODULES = list(LOBBIES) + list(HALLS)

# What a tower's ground floor is: shops round a lobby, the same with a restaurant at a front corner, or offices.
SHARES = dict(shops=0.64, eatery=0.22, offices=0.14)


def turn(p, heading, at):
    c, s = math.cos(math.radians(heading)), math.sin(math.radians(heading))
    return (at[0] + c * p[0] - s * p[1], at[1] + s * p[0] + c * p[1])


# --------------------------------------------------------------------------- #
# Which unit goes where
# --------------------------------------------------------------------------- #
class Floor:
    """The bays of a tower type's ground storey."""

    def __init__(self, T):
        self.plan = p = tw.TowerPlan(pc.ALL_TYPES.index(T), T)
        x0, y0, x1, y1 = self.rect = p.tiers[0][0]
        W, D = x1 - x0, y1 - y0
        # Per wall (front, right, back, left, as towers._walls): where it starts, its heading, bays, margin.
        self.walls = [((x0, y0), 0.0, *p.layout(W)), ((x1, y0), 90.0, *p.layout(D)),
                      ((x1, y1), 180.0, *p.layout(W)), ((x0, y1), 270.0, *p.layout(D))]
        n, m = p.layout(W)
        self.doors = [round((u - m) / BAY - 0.5) for u in p.doors]
        assert self.doors == list(range(self.doors[0], self.doors[-1] + 1))
        for _, _, _, m in self.walls:
            assert m > SHOW_DEPTH + 0.2, f"{T.name}: a corner's margin is too narrow for its window"
        assert D - SHOP_DEPTH > LOBBY_DEPTH + 0.3, f"{T.name}: the lobby reaches the shops behind it"

    def place(self, wall, k, n):
        """(x, y, heading in degrees) of a unit on bays k .. k + n - 1 of a wall, building-local."""
        at, h, _, m = self.walls[wall]
        return (*turn((m + BAY * (k + n / 2.0), 0.0), h, at), h)

    def shallow(self, wall, k, depth0, depth1):
        """Whether bay k's room would run into the rooms of the walls round its corners, `depth0` deep at the
        wall's start and `depth1` at its end."""
        _, _, n, m = self.walls[wall]
        return m + BAY * k < depth0 + 0.1 or m + BAY * (n - 1 - k) < depth1 + 0.1


def runs(n, rng):
    """n bays as shops of 2 and 3, or a single where nothing else fits."""
    out = []
    while n:
        k = n if n <= 3 else 2 if n == 4 else rng.choice((2, 3, 3))
        if k == 3 and n == 3 and rng.random() < 0.2:
            k = rng.choice((1, 2))
        out.append(k)
        n -= k
    rng.shuffle(out)
    return out


def layout(floor, use, blocked, rng):
    """[(set, module, wall, first bay, bays)] round a tower. `blocked`: per wall, whether something stands
    right before it (then it is the back of the house)."""
    if use == "offices":
        return [("lobbies", f"hall_{floor.plan.name.lower()}", None, 0, 0)]
    decks = {n: rng.sample(v, len(v)) for n, v in SHOPS.items()}
    dealt = {n: 0 for n in SHOPS}

    def shops(wall, a, b):
        k = a
        for n in runs(b - a, rng):
            out.append(("shops", decks[n][dealt[n] % len(decks[n])], wall, k, n))
            dealt[n] += 1
            k += n

    out = []
    d0, d1 = floor.doors[0], floor.doors[-1] + 1
    out.append(("lobbies", f"lobby_{d1 - d0}", 0, d0, d1 - d0))
    front = floor.walls[0][2]
    deep = {0: SHOP_DEPTH, 1: SHOP_DEPTH}       # of the front's rooms at its left and right end
    sides = [(0, d0), (d1, front)]
    if use == "eatery":
        s = rng.randrange(2)
        a, b = sides[s]
        fits = [k for k, n in EATERIES.items() if n <= b - a and (n == b - a or b - a - n != 1)]
        big = max(EATERIES[k] for k in fits)
        fits = [k for k in fits if EATERIES[k] == big or rng.random() < 0.35]
        kind = rng.choice(fits)
        n = EATERIES[kind]
        k = a if s == 0 else b - n              # at the corner
        out.append(("eateries", kind, 0, k, n))
        sides[s] = (a + n, b) if s == 0 else (a, b - n)
        deep[s] = EAT_DEPTH
    for a, b in sides:
        shops(0, a, b)
    for wall in (1, 2, 3):
        n = floor.walls[wall][2]
        if blocked[wall]:
            for k in range(n):
                out.append(("shops", BACKS[0 if rng.random() < 0.3 else 1], wall, k, 1))
            continue
        # The rooms round the corner: the right wall starts at the front's right end, the left wall ends at
        # its left. Behind, the back has shops of its own, or a blind wall as shallow as a window.
        back = SHOW_DEPTH if blocked[2] else SHOP_DEPTH
        start, end = {1: (deep[1], back), 2: (0.0, 0.0), 3: (back, deep[0])}[wall]
        if wall == 2:                           # the back gives way to nobody: the sides do, to it
            start = end = 0.0
        flat = [k for k in range(n) if floor.shallow(wall, k, start, end)] if wall != 2 else []
        for k in flat:
            out.append(("shops", rng.choice(SHOWS), wall, k, 1))
        rest = [k for k in range(n) if k not in flat]
        if rest:
            assert rest == list(range(rest[0], rest[-1] + 1))
            shops(wall, rest[0], rest[-1] + 1)
    return out


# --------------------------------------------------------------------------- #
# The eateries' furniture, unit-local
# --------------------------------------------------------------------------- #
CHAIR_SEAT, STOOL_SEAT, BOOTH_SEAT = 0.46, 0.76, 0.46
CHAIR_OFF = 0.72
STOOL_BACK = 0.45                   # the stools' row before the counter's edge
CAFE_TABLES = 0.62                  # how far out the tables on the pavement stand
DOOR_BAY = dict(cafe=-2.0, bar=-2.0, diner=0.0, grill=0.0, bistro=0.0)      # its middle

# counter (x0, y0, x1, y1), stools' x, booths' x (at the windows), tables (x, y, whether its chairs stand
# along y rather than x), tables on the pavement.
_PAIR = dict(counter=(-1.4, 6.1, 3.7, 6.7), stools=[-0.8, 0.2, 1.2, 2.2, 3.2], booths=[],
             tables=[(0.75, 1.5, False), (2.95, 1.5, False), (1.85, 3.6, False), (-3.25, 3.0, True), (-3.25, 5.6, True)],
             outside=[1.0, 2.9])
_TRIO = dict(counter=(-4.6, 6.1, 5.2, 6.7), stools=[-4.0 + 1.0 * k for k in range(9)], booths=[-4.84, -2.90, 2.90, 4.84],
             tables=[(-4.7, 3.7, False), (-2.3, 3.7, False), (2.3, 3.7, False), (4.7, 3.7, False)],
             outside=[-4.9, -3.1, 3.1, 4.9])
ROOMS = dict(
    cafe=_PAIR, bar=_PAIR, diner=_TRIO, grill=_TRIO,
    bistro=dict(counter=(1.6, 6.1, 9.3, 6.7), stools=[2.2 + 1.0 * k for k in range(7)], booths=[],
                tables=[(s * x, y, False) for s in (-1, 1) for x in (2.75, 5.05, 7.35) for y in (1.55, 3.75)]
                + [(-9.2, y, True) for y in (1.9, 4.6)] + [(9.2, y, True) for y in (1.9, 4.4)]
                + [(x, 7.2, False) for x in (-8.4, -6.0, -3.6)],
                outside=[-8.9, -7.1, -4.9, -3.1, 3.1, 4.9, 7.1, 8.9]))
BOOTH_HALF, BOOTH_OUT = 1.04, 1.50


def eatery_seats(kind):
    """[(x, y, z of the cushion, the way one faces in degrees from x)]"""
    r, out = ROOMS[kind], []
    for x in r["booths"]:
        for sx in (-1, 1):
            for y in (0.68, 1.24):
                out.append((x + sx * 0.68, FRONT - 0.12 + y, BOOTH_SEAT, 0.0 if sx < 0 else 180.0))
    out += [(x, r["counter"][1] - STOOL_BACK, STOOL_SEAT, 90.0) for x in r["stools"]]
    for x, y, along in r["tables"]:
        h = 90.0 if along else 0.0
        for s in (0.0, 180.0):
            out.append((*turn((-CHAIR_OFF, 0.0), h + s, (x, y)), CHAIR_SEAT, h + s))
    for x in r["outside"]:
        out += [(x - 0.55, -CAFE_TABLES, CHAIR_SEAT, 0.0), (x + 0.55, -CAFE_TABLES, CHAIR_SEAT, 180.0)]
    return out


def eatery_staff(kind):
    x0, _, x1, y1 = ROOMS[kind]["counter"]
    return [(x0 + (x1 - x0) * k, y1 + 0.55) for k in (0.3, 0.75)]


# --------------------------------------------------------------------------- #
# The halls' furniture, hall-local
# --------------------------------------------------------------------------- #
SOFA_SEAT = 0.44


def hall(T):
    """A hall's parts: half its width and depth, the lift core, columns, desk, groups of sofas, all about
    the middle of the floor."""
    plan = tw.TowerPlan(pc.ALL_TYPES.index(T), T)
    x0, y0, x1, y1 = plan.tiers[0][0]
    cy = (y0 + y1) / 2.0
    core = tw._core(plan)
    core = (core[0], core[1] - cy, core[2], core[3] - cy)
    hx, hy = (x1 - x0) / 2.0, (y1 - y0) / 2.0
    columns = [(x, y - cy) for x, y in tw._columns(plan)]
    room = core[1] + hy                         # from the doors to the core
    desk = (core[0] + 1.9, -hy + 0.60 * room)
    # Sofas round a low table, wherever a side of the core has the room.
    groups = [(s * (hx - 3.4), y) for s in (-1, 1) for y in (-hy + 0.50 * room, (core[1] + core[3]) / 2.0)]
    groups = [g for g in groups if all(math.dist(g, c) > 2.3 for c in columns) and math.dist(g, desk) > 4.2
              and (abs(g[0]) - 2.0 > core[2] or g[1] + 1.6 < core[1])]
    return dict(plan=plan, hx=hx, hy=hy, core=core, columns=columns, desk=desk, groups=groups)


DESK = (1.9, 0.42, 1.08)                        # half its length and depth, and its height


def lifts(name):
    """(x0, x1, y, n): the n lifts of a lobby or of a hall's front, evenly between x0 and x1 in a wall whose face is at y.
    The first goes down to the cellar (cellar_shapes.py)."""
    if name in LOBBIES:
        hw = BAY * LOBBIES[name] / 2.0
        return -hw + 1.0, hw - 1.0, LOBBY_DEPTH - 0.08, LOBBIES[name]
    c = hall(HALLS[name])["core"]
    return c[0] + 0.4, c[2] - 0.4, c[1], max(2, min(8, int((c[2] - c[0] - 1.0) / 2.3)))


def hall_people(T):
    """([seats on the sofas], [(x, y, the way they face) standing: the first is behind the desk])"""
    h = hall(T)
    seats = [(gx + dx, gy + s * 1.05, SOFA_SEAT, -s * 90.0) for gx, gy in h["groups"] for s in (-1, 1) for dx in (-0.55, 0.55)]
    c = h["core"]
    stand = [(h["desk"][0], h["desk"][1] + 0.85, -90.0), (h["desk"][0] + 0.4, h["desk"][1] - 1.0, 90.0)]
    stand += [(c[0] + (c[2] - c[0]) * k, c[1] - d, 90.0) for k, d in ((0.35, 1.3), (0.62, 1.0), (0.70, 1.8))]
    stand += [(c[0] + (c[2] - c[0]) * 0.5, c[3] + 1.4, -90.0), (0.4, -h["hy"] + 3.2, 80.0), (-0.9, -h["hy"] + 5.0, -95.0)]
    return seats, stand


# --------------------------------------------------------------------------- #
# Collision: boxes (x0, y0, z0, x1, y1, z1)
# --------------------------------------------------------------------------- #
def _around(x, y, hx, hy, z):
    return (x - hx, y - hy, 0.0, x + hx, y + hy, z)


def _doorway(x, y0=0.0, inward=1.0):
    """A door bay about x: solid but for the doorway, and the open leaves behind it."""
    d = DOOR_W / 2.0
    return ([(x + s * d if s > 0 else x - BAY / 2, y0, 0.0, x + BAY / 2 if s > 0 else x - d, y0 + FRONT, HEAD) for s in (-1, 1)]
            + [(x + s * d - 0.03, y0 + FRONT, 0.0, x + s * d + 0.03, y0 + FRONT + 0.9, DOOR_H) for s in (-1, 1)])


def shop_collision():
    return {k: [(-BAY * n / 2, 0.0, 0.0, BAY * n / 2, FRONT, HEAD)] for k, n in SHOP_BAYS.items()}


def _shut(hw, depth):
    """The walls beside and behind a room one can enter."""
    return [(-hw, 0.0, 0.0, -hw + 0.08, depth, HEAD), (hw - 0.08, 0.0, 0.0, hw, depth, HEAD), (-hw, depth - 0.08, 0.0, hw, depth, HEAD)]


def eatery_collision():
    out = {}
    for kind, n in EATERIES.items():
        r, hw = ROOMS[kind], BAY * n / 2.0
        b = _shut(hw, EAT_DEPTH)
        for k in range(n):
            x = -hw + BAY * (k + 0.5)
            b += _doorway(x) if abs(x - DOOR_BAY[kind]) < 0.1 else [(x - BAY / 2, 0.0, 0.0, x + BAY / 2, FRONT, HEAD)]
        x0, y0, x1, y1 = r["counter"]
        b += [(x0, y0 - 0.1, 0.0, x1, y1 + 0.05, 1.05), (x0, EAT_DEPTH - 0.6, 0.0, x1, EAT_DEPTH, 1.0)]
        for x in r["booths"]:
            y = FRONT - 0.12
            b += [(x - BOOTH_HALF, y, 0.0, x - 0.90, y + BOOTH_OUT, 1.12), (x + 0.90, y, 0.0, x + BOOTH_HALF, y + BOOTH_OUT, 1.12),
                  (x - 0.90, y, 0.0, x - 0.45, y + BOOTH_OUT, BOOTH_SEAT), (x + 0.45, y, 0.0, x + 0.90, y + BOOTH_OUT, BOOTH_SEAT),
                  (x - 0.35, y, 0.0, x + 0.35, y + 1.45, 0.76)]
        b += [_around(x, y0 - STOOL_BACK, 0.17, 0.17, STOOL_SEAT) for x in r["stools"]]
        for x, y, along in r["tables"]:
            b.append(_around(x, y, 0.36, 0.36, 0.76))
            for s in (-1, 1):
                b.append(_around(x + (0 if along else s * CHAIR_OFF), y + (s * CHAIR_OFF if along else 0), 0.21, 0.21, CHAIR_SEAT))
        for x in r["outside"]:
            b += [_around(x, -CAFE_TABLES, 0.28, 0.28, 0.74)] + [_around(x + s * 0.55, -CAFE_TABLES, 0.20, 0.21, CHAIR_SEAT) for s in (-1, 1)]
        out[kind] = b
    return out


LOBBY_DESK = (0.55, 6.6)                        # x from the left wall, y: a desk along the wall


def lobby_collision():
    out = {}
    for name, n in LOBBIES.items():
        hw = BAY * n / 2.0
        b = _shut(hw, LOBBY_DEPTH)
        for k in range(n):
            b += _doorway(-hw + BAY * (k + 0.5))
        b += [(-hw + 0.75, 4.6, 0.0, -hw + 1.35, 8.0, DESK[2]), (hw - 0.95, 4.4, 0.0, hw - 0.1, 6.6, SOFA_SEAT),
              (hw - 0.35, 4.4, 0.0, hw - 0.1, 6.6, 0.80)]
        b += [_around(s * (hw - 0.6), LOBBY_DEPTH - 0.7, 0.32, 0.32, 1.6) for s in (-1, 1)]
        out[name] = b
    for name, T in HALLS.items():
        h = hall(T)
        hx, hy, c = h["hx"], h["hy"], h["core"]
        floor = Floor(T)
        b = [(-hx, hy - FRONT, 0.0, hx, hy, HEAD), (-hx, -hy, 0.0, -hx + FRONT, hy, HEAD), (hx - FRONT, -hy, 0.0, hx, hy, HEAD)]
        nb, m = floor.walls[0][2:]
        d0, d1 = floor.doors[0], floor.doors[-1] + 1
        b += [(-hx, -hy, 0.0, -hx + m + BAY * d0, -hy + FRONT, HEAD), (-hx + m + BAY * d1, -hy, 0.0, hx, -hy + FRONT, HEAD)]
        for k in floor.doors:
            b += _doorway(-hx + m + BAY * (k + 0.5), -hy)
        b.append((c[0], c[1], 0.0, c[2], c[3], HEAD))
        b += [_around(x, y, tw.COLUMN, tw.COLUMN, HEAD) for x, y in h["columns"]]
        b.append(_around(*h["desk"], *DESK))
        for gx, gy in h["groups"]:
            b.append(_around(gx, gy, 0.6, 0.35, 0.42))
            for s in (-1, 1):                   # a seat, and its back on the far side from the table
                b += [_around(gx, gy + s * 1.15, 1.15, 0.42, SOFA_SEAT), _around(gx, gy + s * 1.46, 1.15, 0.11, 0.80)]
        out[name] = b
    return out


# The light that falls out on the pavement at night, as the street lamps' pools (LampLights::pools_of).
def glow():
    out = {k: dict(at=(0.0, -2.0, 1.0), reach=6.0 + 2.0 * n, power=0.45) for k, n in EATERIES.items()}
    out |= {k: dict(at=(0.0, -2.0, 1.0), reach=10.0, power=0.45) for k in LOBBIES}
    out |= {k: dict(at=(0.0, -hall(T)["hy"] - 2.0, 1.0), reach=16.0, power=0.45) for k, T in HALLS.items()}
    return out
