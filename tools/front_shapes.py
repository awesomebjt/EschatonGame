"""
front_shapes.py  --  the old city's ground floors: shops, offices, the doors and windows of flats.

Shared by prototypes.py and forma_buildings.py (the shells' openings), forma_fronts.py (the models), fronts.py
(which goes where) and street_life.py (who is in them). It is the towers' ground_shapes.py for the old city's own
buildings: the street wall's ground storey is a row of bays of 5 m, each an opening that a unit fills with its own
front, glass, room and collision. The kinds are the towers' shops, on a bay a metre wider and under a lower head, and:

    offices    behind glass; `reception` can be walked into
    flats      `hall`, the way up to the flats, with a stair and a lift, open; `window`, somebody's ground floor;
               `gate`, a coach door, shut

A unit's coordinates are as in ground_shapes.py: x along the wall from its middle, y into the building from the wall's
face, z up.
"""

import math

import diner_shapes as ds
import ground_shapes as gs

BAY = 5.0
OPEN = 2.1                          # half an opening
HEAD = 4.05                         # clear of the facade's rustication (0.8 + 0.5 k m), or the booleans leave slivers
CORNER = 0.35                       # the least wall between a front and the building's corner
DEPTH, CEILING = gs.SHOP_DEPTH, gs.SHOP_CEILING
FAR_UV = 5000.0                     # added to u on the far LODs' fronts, where fs_building draws them (FRONT_UV there)

OFFICES = {1: ["notary", "accounts", "travel"], 2: ["architects", "insurance", "agency"]}
OPEN_ROOMS = ["hall", "reception"]
SHALLOW = gs.SHOWS + ["window", "gate"]                 # no room behind to speak of
BAYS = {k: n for d in (gs.SHOPS, OFFICES) for n, v in d.items() for k in v} | {k: 1 for k in OPEN_ROOMS + SHALLOW}
MODULES = list(BAYS)

# What a building's ground floor is, by the road it stands on: a boulevard or avenue, or a minor street.
SHARES = {True: dict(shops=0.74, offices=0.18, flats=0.08), False: dict(shops=0.40, offices=0.18, flats=0.42)}


def slots(btype, footprint):
    """[(x of the middle, whether a room fits behind it)] of a type's bays, along its street wall. `footprint`: the
    walls' outline (prototypes.built_footprint)."""
    import shapely
    (x0, _), (x1, _) = footprint[0], footprint[1]
    n = int((x1 - x0 - 2 * CORNER) / BAY + 1e-6)
    mid = (x0 + x1) / 2.0
    if btype.courtyard and n % 2 == 0:                  # the carriage passage is in the middle
        n -= 1
    poly = shapely.Polygon(footprint).buffer(-0.10)
    out = []
    for k in range(n):
        x = mid + (k - (n - 1) / 2.0) * BAY
        if btype.courtyard and abs(x - mid) < 0.1:
            continue
        if btype.name == ds.NAME and x - BAY / 2 < ds.X1 + ds.BACKING:
            continue                                    # the diner's
        out.append((x, poly.contains(shapely.box(x - BAY / 2 + 0.02, 0.2, x + BAY / 2 - 0.02, DEPTH))))
    return out


def openings(btype, footprint):
    """As prototypes.BuildingPlan.shopfronts."""
    x0 = footprint[0][0]
    return [dict(wall=0, u=x - x0, width=2 * OPEN, sill=0.0, height=HEAD, door=(2 * OPEN, HEAD)) for x, _ in slots(btype, footprint)]


def layout(bays, use, rng):
    """[(module, x of its middle)] for a building's `slots`."""
    n, out = len(bays), []
    if not n:
        return out
    way_in = "reception" if use == "offices" else "hall"
    # The way in: in the middle, two in a long front. A single bay may be all shop.
    if n == 1:
        doors = {0} if rng.random() < (0.45 if use == "shops" else 1.0) else set()
    elif n < 9:
        doors = {n // 2 if n % 2 or rng.random() < 0.5 else n // 2 - 1}
    else:
        doors = {n // 4, n - 1 - n // 4}
    doors = {k if bays[k][1] else min((q for q in range(n) if bays[q][1]), key=lambda q: abs(q - k), default=-1) for k in doors}
    decks = {}

    def deal(kinds, m):
        d = decks.setdefault((id(kinds), m), [])
        if not d:
            d += rng.sample(kinds[m], len(kinds[m]))
        return d.pop()

    run = []

    def fill():
        """The bays of `run`, side by side, all with rooms."""
        k = 0
        while k < len(run):
            left = len(run) - k
            if use == "flats":
                u = rng.random()
                one = "window" if u < 0.86 else "gate" if u < 0.91 else deal(gs.SHOPS, 1)
                m = 1
            else:
                table = OFFICES if (use == "offices") == (rng.random() < 0.85) else gs.SHOPS
                m = min(left, rng.choice((1, 1, 2, 2, 2, 3)), max(table))
                one = deal(table, m)
            out.append((one, sum(run[k:k + m]) / m))
            k += m
        run.clear()

    for k, (x, deep) in enumerate(bays):
        if run and abs(x - run[-1] - BAY) > 0.1:
            fill()
        if k in doors:
            fill()
            out.append((way_in, x))
        elif not deep:
            fill()
            out.append(("window" if use == "flats" else rng.choice(gs.SHOWS), x))
        else:
            run.append(x)
    fill()
    return out


# ------------------------------------------------------------------------------------------------------------------ #
# The rooms one can walk into
# ------------------------------------------------------------------------------------------------------------------ #
DOOR_W, DOOR_H = 1.9, 2.9
STAIR = (1.15, 1.9, BAY / 2 - 0.08, 5.0)                # of the hall: x0, y0, x1, y1
STEPS = 14
LIFT = (-2.05, DEPTH - 0.95, -0.75, DEPTH - 0.06)
BOXES = (-BAY / 2 + 0.08, 1.4, -BAY / 2 + 0.26, 3.2)    # the letter boxes on the wall
DESK = (0.95, 3.3, 1.55, 5.0, 1.08)                     # the reception's
SOFA = (-2.35, 1.6, -1.6, 3.4, 0.44)


def collision():
    """Module -> boxes (x0, y0, z0, x1, y1, z1)."""
    out = {k: [(-BAY * n / 2, 0.0, 0.0, BAY * n / 2, gs.FRONT, HEAD)] for k, n in BAYS.items()}
    hw, d = BAY / 2, DOOR_W / 2
    room = [(-hw, 0.0, 0.0, -hw + 0.08, DEPTH, HEAD), (hw - 0.08, 0.0, 0.0, hw, DEPTH, HEAD), (-hw, DEPTH - 0.08, 0.0, hw, DEPTH, HEAD),
            (-hw, 0.0, 0.0, -d, gs.FRONT, HEAD), (d, 0.0, 0.0, hw, gs.FRONT, HEAD), (-d, 0.0, DOOR_H, d, gs.FRONT, HEAD)]
    room += [(s * d - 0.03, gs.FRONT, 0.0, s * d + 0.03, gs.FRONT + 0.9, DOOR_H) for s in (-1, 1)]
    sx0, sy0, sx1, sy1 = STAIR
    # The stair is shut at its foot by a rope, so it is a block.
    out["hall"] = room + [(sx0, sy0, 0.0, sx1, sy1, HEAD), (LIFT[0], LIFT[1], 0.0, LIFT[2], LIFT[3], 2.5)]
    out["reception"] = room + [(DESK[0], DESK[1], 0.0, DESK[2], DESK[3], DESK[4]), (SOFA[0], SOFA[1], 0.0, SOFA[2], SOFA[3], SOFA[4])]
    return out


def seats(name):
    """[(x, y, z of the cushion, the way one faces in degrees from x)] that can be sat on."""
    x0, y0, x1, y1, z = SOFA
    return [((x0 + x1) / 2 + 0.05, y0 + (y1 - y0) * k, z, 0.0) for k in (0.27, 0.73)] if name == "reception" else []
