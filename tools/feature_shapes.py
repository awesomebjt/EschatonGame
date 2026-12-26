"""
feature_shapes.py  --  what fills the strips' features (grid_city.plan_features): their layout, ground and
the size and collision of every module in them.

Shared by forma_features.py (the models), paris_city.py (the ground: green, car parks) and export_chunks.py
(which places the modules, into world/features.bin, and lists the sites in the manifest's `features` block).
These are sketches of the places, not the places: enough to read as a stadium, a fair or a zoo.

    stadium   a football stadium, 230 x 180 m and 36 m to its roof, in the column nearer the mall; across the
              avenue its car park, asphalt, which street_life.py fills with cars
    park      nothing but ground: 2 km of green, which hills.py raises, paths.py threads with paths and
              benches and place_trees.py plants from bare meadow to thick wood (`park` in the block)
    fair      an amusement park on paving: a Ferris wheel, a roller coaster, a drop tower, carousels, a swing
              ride and teacups, the rest booths and low halls in bright colours along the midways, a gate at
              either end. The wheel, carousels, swings and teacups turn (`spin` in the manifest)
    zoo       twelve enclosures behind fences on paving: lawn, a pond or rocks, elephants, giraffes or zebras;
              animal houses, kiosks and a gate at either end. The enclosures are green (paths.py keeps out of
              them; place_trees.py plants them more thickly than a park)

Module-local axes: x and y level, z up from the ground; a building faces -y. A fence runs along x for
FENCE_RUN and is stretched to its length.
"""

import math
import random

import grid_city as gc
import paris_city as pc

FEATURES = ["stadium", "wheel", "wheel_frame", "wheel_car", "carousel", "swing_ride", "teacups", "drop_tower",
            "coaster", "booth_a", "booth_b", "booth_c", "booth_d", "hall_a", "hall_b", "gate_fair",
            "fence", "animal_house", "pond", "rocks", "elephant", "giraffe", "zebra", "gate_zoo", "kiosk"]

# The stadium: a rounded rectangle, the pitch along y.
STADIUM_L, STADIUM_W = 230.0, 180.0     # outside its facade
STADIUM_CORNER = 55.0                   # the facade's corner radius
STADIUM_H = 30.0                        # the facade's top
STADIUM_ROOF = (31.0, 34.0)             # the roof's underside and top
PITCH = (105.0, 68.0)
FIELD = (125.0, 88.0)                   # the pitch and its surround: where the stands start
FIELD_CORNER = 14.0
MAST_H = 55.0                           # the floodlights

# The fair's rides.
WHEEL_R = 24.0                          # to the cars' pivots
WHEEL_AXLE = 28.0
WHEEL_CARS = 16
WHEEL_SPIN = 2 * math.pi / 150.0        # a turn in two and a half minutes
CAROUSEL_R = 9.0
CAROUSEL_SPIN = 0.45
SWING_R = 12.0
SWING_SPIN = 0.9
TEACUPS_R = 11.0
TEACUPS_SPIN = 0.5
DROP_H = 58.0
COASTER = (130.0, 56.0)                 # its footprint

# The zoo.
FENCE_RUN = 10.0
FENCE_H = 2.2
ENCLOSURES = (3, 4)                     # across the site, along it
PATH = 16.0                             # the paths between the enclosures
POND_R = 16.0


def site_frame(site):
    """(to map, heading of the site's +b) for a site: local (a, b) is metres out from the site's inner edge
    (the mall's side) and along the strip from its j0 end."""
    x0, y0, x1, y1 = site.rect()
    W, L = x1 - x0, y1 - y0
    sg = site.sg

    def to_map(a, b):
        u = site.u0 + a
        return site.xc + sg * u, gc.STATION_Y0 + site.v0 + b

    return to_map, W, L


def _row(name, number, at, z, heading):
    return (name, number, at[0], at[1], z, heading, 1.0, 0.0)


def plan(zones):
    """features.bin's rows: (module, site's number, x, y, z, heading, stretch, slope); a wheel car's slope is
    its angle round the wheel."""
    rows = []
    for number, site in enumerate(s for z in zones for s in z.features):
        rng = random.Random(f"feature|{pc.SEED}|{site.zone}|{site.j0}|{site.sg}")
        to_map, W, L = site_frame(site)
        if site.kind == "stadium":
            x0, y0, x1, y1 = site.column_rect(site.c0)
            rows.append(_row("stadium", number, ((x0 + x1) / 2, (y0 + y1) / 2), 0.0, 0.0))
        elif site.kind == "fair":
            rows += _fair(site, number, rng, to_map, W, L)
        elif site.kind == "zoo":
            rows += _zoo(site, number, rng, to_map, W, L)
    return rows


def _fair(site, number, rng, to_map, W, L):
    rows = []
    # Nine slots for the big rides, three across and three along; the midways run between them.
    rides = ["wheel", "coaster", "drop_tower", "carousel", "swing_ride", "teacups", "carousel", "halls", "teacups"]
    rng.shuffle(rides)
    cols = [W * (k + 0.5) / 3 for k in range(3)]
    lines = [L * (k + 0.5) / 3 for k in range(3)]
    turn = 0.0 if site.sg > 0 else math.pi
    for k, ride in enumerate(rides):
        a, b = cols[k % 3] + rng.uniform(-8, 8), lines[k // 3] + rng.uniform(-6, 6)
        at = to_map(a, b)
        if ride == "wheel":
            # The wheel's plane is its module y-z: it stands across the strip, seen broadside from the street.
            heading = rng.choice([0.0, math.pi / 2])
            rows.append(_row("wheel_frame", number, at, 0.0, heading))
            rows.append(_row("wheel", number, at, 0.0, heading))
            for c in range(WHEEL_CARS):
                rows.append(("wheel_car", number, at[0], at[1], 0.0, heading, 1.0, 2 * math.pi * c / WHEEL_CARS))
        elif ride == "coaster":
            rows.append(_row("coaster", number, at, 0.0, math.pi / 2 + turn))
        elif ride == "halls":
            for da, db, name in ((-30, -25, "hall_a"), (28, -20, "hall_b"), (-25, 28, "hall_b"), (30, 30, "hall_a")):
                rows.append(_row(name, number, to_map(a + da, b + db), 0.0, rng.uniform(0, 2 * math.pi)))
        else:
            rows.append(_row(ride, number, at, 0.0, rng.uniform(0, 2 * math.pi)))
            # Booths in a ring round the smaller rides.
            for q in range(5):
                ang = 2 * math.pi * (q + rng.random() * 0.5) / 5
                r = 30.0 if ride != "drop_tower" else 18.0
                p = to_map(a + r * math.cos(ang), b + r * math.sin(ang))
                # Facing the ride: a booth's front is its -y, which `heading` turns to (sin h, -cos h).
                rows.append(_row(f"booth_{'abcd'[rng.randrange(4)]}", number, p, 0.0,
                                 math.atan2(-site.sg * math.cos(ang), math.sin(ang))))
    # Booths along the midways (between the slots, along the strip), facing them.
    for a in (W / 3, 2 * W / 3):
        for side in (-1, 1):
            b = 14.0
            while b < L - 14.0:
                p = to_map(a + side * 9.0, b)
                # facing -y toward the midway: turn so local -y points across (to -side in a, i.e. map x)
                heading = (-math.pi / 2 if side * site.sg > 0 else math.pi / 2)
                if rng.random() < 0.8:
                    rows.append(_row(f"booth_{'abcd'[rng.randrange(4)]}", number, p, 0.0, heading))
                b += rng.uniform(12.0, 20.0)
    # A gate at either end, facing out along the strip.
    rows.append(_row("gate_fair", number, to_map(W / 2, 6.0), 0.0, 0.0))
    rows.append(_row("gate_fair", number, to_map(W / 2, L - 6.0), 0.0, math.pi))
    return rows


def enclosures(site):
    """The zoo's enclosures as map rectangles, with what each holds."""
    to_map, W, L = site_frame(site)
    na, nb = ENCLOSURES
    rng = random.Random(f"zoo|{pc.SEED}|{site.zone}|{site.j0}|{site.sg}")
    holds = ["elephant", "giraffe", "zebra", "rocks", "pond", "house"] * 2
    rng.shuffle(holds)
    out = []
    cw, cl = (W - PATH) / na, (L - PATH) / nb
    for i in range(na):
        for j in range(nb):
            a0, b0 = PATH + i * cw, PATH + j * cl
            a1, b1 = a0 + cw - PATH, b0 + cl - PATH
            (xa, ya), (xb, yb) = to_map(a0, b0), to_map(a1, b1)
            out.append(((min(xa, xb), min(ya, yb), max(xa, xb), max(ya, yb)), holds[(i * nb + j) % len(holds)]))
    return out


def _zoo(site, number, rng, to_map, W, L):
    rows = []
    for (x0, y0, x1, y1), what in enclosures(site):
        cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
        # The fence, a run a side, stretched (FENCE_RUN long as modelled).
        for (ax, ay), (bx, by) in (((x0, y0), (x1, y0)), ((x1, y0), (x1, y1)), ((x1, y1), (x0, y1)), ((x0, y1), (x0, y0))):
            length = math.hypot(bx - ax, by - ay)
            rows.append(("fence", number, (ax + bx) / 2, (ay + by) / 2, 0.0, math.atan2(by - ay, bx - ax),
                         length / FENCE_RUN, 0.0))
        w, h = x1 - x0, y1 - y0

        def somewhere(margin=12.0):
            return x0 + margin + rng.random() * (w - 2 * margin), y0 + margin + rng.random() * (h - 2 * margin)

        if what in ("elephant", "pond"):
            rows.append(_row("pond", number, (cx + rng.uniform(-w / 6, w / 6), cy + rng.uniform(-h / 6, h / 6)), 0.0, 0.0))
        if what in ("rocks", "giraffe", "elephant"):
            for _ in range(2 if what == "rocks" else 1):
                rows.append(_row("rocks", number, somewhere(20.0), 0.0, rng.uniform(0, 2 * math.pi)))
        if what == "house":
            rows.append(_row("animal_house", number, (cx, cy), 0.0, rng.choice([0.0, math.pi / 2, math.pi, -math.pi / 2])))
        n = {"elephant": 4, "giraffe": 5, "zebra": 8}.get(what, 0)
        for _ in range(n):
            rows.append(_row(what, number, somewhere(), 0.0, rng.uniform(0, 2 * math.pi)))
    # Kiosks where the paths cross, and the gates.
    na, nb = ENCLOSURES
    cw, cl = (W - PATH) / na, (L - PATH) / nb
    for i in range(1, na):
        for j in range(1, nb):
            if rng.random() < 0.5:
                rows.append(_row("kiosk", number, to_map(PATH / 2 + i * cw + 4.0, PATH / 2 + j * cl + 4.0), 0.0,
                                 rng.uniform(0, 2 * math.pi)))
    rows.append(_row("gate_zoo", number, to_map(W / 2, 5.0), 0.0, 0.0))
    rows.append(_row("gate_zoo", number, to_map(W / 2, L - 5.0), 0.0, math.pi))
    return rows


def green(zone):
    """The features' green, as map rectangles in the strip's own x: the park whole, the zoo's enclosures."""
    out = []
    for f in zone.features:
        if f.kind == "park":
            out.append(f.rect())
        elif f.kind == "zoo":
            out += [r for r, _ in enclosures(f)]
    return out


def paving(zone):
    """Asphalt, as roads (a, b, half width): the stadiums' car parks."""
    out = []
    for f in zone.features:
        if f.kind == "stadium":
            x0, y0, x1, y1 = f.column_rect(f.c1)
            x0, x1, y0, y1 = x0 + 4.0, x1 - 4.0, y0 + 4.0, y1 - 4.0
            out.append((((x0 + x1) / 2, y0), ((x0 + x1) / 2, y1), (x1 - x0) / 2))
    return out


def stadium_outline(n=8):
    """The facade's outline, counter-clockwise: a rounded rectangle, the pitch along y."""
    hx, hy, r = STADIUM_W / 2, STADIUM_L / 2, STADIUM_CORNER
    pts = []
    for cx, cy, a0 in ((hx - r, hy - r, 0.0), (-hx + r, hy - r, 90.0), (-hx + r, -hy + r, 180.0), (hx - r, -hy + r, 270.0)):
        for k in range(n + 1):
            a = math.radians(a0 + 90.0 * k / n)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


# The bowl of the stadium: ROWS steps to sit on, from the field's edge up to the back of the stands, and a tunnel
# through it from the street to the field in the middle of either long side.
ROWS = 48
STAND = (1.2, 26.6)                     # the slope under them, at the front and the back
STAND_BACK = 4.0                        # m from the facade's face to the last row
TUNNEL = (2.0, 3.0)                     # half its width, and its height


def rrect(hx, hy, r, n=6):
    """A rounded rectangle, counter-clockwise from (hx, hy - r)."""
    pts = []
    for cx, cy, a0 in ((hx - r, hy - r, 0.0), (-hx + r, hy - r, 90.0), (-hx + r, -hy + r, 180.0), (hx - r, -hy + r, 270.0)):
        for k in range(n + 1):
            a = math.radians(a0 + 90.0 * k / n)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def stand_ring(t, n=6):
    """The stands' outline a share t of the way from the field to the back."""
    a = rrect(FIELD[1] / 2, FIELD[0] / 2, FIELD_CORNER, n)
    b = rrect(STADIUM_W / 2 - STAND_BACK, STADIUM_L / 2 - STAND_BACK, STADIUM_CORNER - STAND_BACK, n)
    return [(p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t) for p, q in zip(a, b)]


def stand_z(t):
    return STAND[0] + (STAND[1] - STAND[0]) * t


def stadium_seats(pitch=0.62):
    """Every place on the stands, module-local: (x, y, z of the step one sits on, the way one faces in degrees from x)."""
    out = []
    rise = (STAND[1] - STAND[0]) / ROWS
    for k in range(1, ROWS):
        ring = stand_ring((k + 0.3) / ROWS)
        for a, b in zip(ring, ring[1:] + ring[:1]):
            L = math.hypot(b[0] - a[0], b[1] - a[1])
            face = math.degrees(math.atan2(b[0] - a[0], -(b[1] - a[1])))       # in, to the left of the way round
            for q in range(int(L / pitch)):
                u = (q + 0.5) * pitch / L
                x, y = a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u
                z = stand_z(k / ROWS) + rise
                if not (abs(y) < TUNNEL[0] + 0.4 and z < TUNNEL[1] + 1.0):
                    out.append((x, y, z, face))
    return out


def _stadium_collision():
    """The facade with a doorway in the middle of either long side, the tunnels in from them, and the stands: a slope
    a little under the steps' edges, which one can walk up."""
    hx, (tw, th), H = STADIUM_W / 2, TUNNEL, STADIUM_H
    boxes = []
    pts = stadium_outline(4)
    for a, b in zip(pts, pts[1:] + pts[:1]):
        x0, x1, y0, y1 = min(a[0], b[0]) - 0.6, max(a[0], b[0]) + 0.6, min(a[1], b[1]) - 0.6, max(a[1], b[1]) + 0.6
        if x1 - x0 < 1.5 and y0 < 0 < y1:
            boxes += [_box(x0, y0, 0.0, x1, -tw, H), _box(x0, tw, 0.0, x1, y1, H), _box(x0, -tw, th, x1, tw, H)]
        else:
            boxes.append(_box(x0, y0, 0.0, x1, y1, H))
    tris = []

    def quad(a, b, c, d):
        tris.extend([(a, b, c), (a, c, d)])

    def split(ring):                    # the long sides, cut at the tunnel's edges
        out = []
        for a, b in zip(ring, ring[1:] + ring[:1]):
            out.append(a)
            if abs(a[0] - b[0]) < 0.01 and a[1] * b[1] < 0:
                s = 1.0 if b[1] > a[1] else -1.0
                out += [(a[0], -s * tw), (a[0], s * tw)]
        return out
    low = 0.12
    t_over = (th + 0.35 - STAND[0]) / (STAND[1] - STAND[0])
    r0, r1, rm = (split(stand_ring(t, 5)) for t in (0.0, 1.0, t_over))
    back = split(rrect(hx - 0.6, STADIUM_L / 2 - 0.6, STADIUM_CORNER - 0.6, 5))
    z0, z1, zm = stand_z(0.0) - low, stand_z(1.0) - low, stand_z(t_over) - low
    n = len(r0)
    for k in range(n):
        q = (k + 1) % n
        mid = abs(r0[k][1]) < tw + 0.01 and abs(r0[q][1]) < tw + 0.01
        a, za = (rm, zm) if mid else (r0, z0)
        quad((*a[k], za), (*r1[k], z1), (*r1[q], z1), (*a[q], za))
        quad((*r1[k], z1), (*back[k], z1), (*back[q], z1), (*r1[q], z1))
        if not mid:                     # the wall round the field
            quad((*r0[k], 0.0), (*r0[k], z0), (*r0[q], z0), (*r0[q], 0.0))
    xf, xm = FIELD[1] / 2, abs(rm[[abs(p[1]) < tw + 0.01 for p in rm].index(True)][0])
    for s in (-1, 1):
        boxes.append(_box(*sorted((s * xm, s * hx))[:1], -tw, th, sorted((s * xm, s * hx))[1], tw, th + 0.2))
        for w in (-tw, tw):
            p = [(s * xf, w, 0.0), (s * hx, w, 0.0), (s * hx, w, th + 0.2), (s * xm, w, th + 0.2), (s * xf, w, z0)]
            tris += [(p[0], p[1], p[2]), (p[0], p[2], p[3]), (p[0], p[3], p[4])]
    return boxes, tris


def _box(x0, y0, z0, x1, y1, z1):
    return (x0, y0, z0, x1, y1, z1)


def collision():
    """Name -> boxes (x0, y0, z0, x1, y1, z1), module-local. Turning rides collide only where they don't
    turn (a carousel's floor is round enough), and the wheel's cars and the coaster's track not at all."""
    out = {n: [] for n in FEATURES}
    out["stadium"] = _stadium_collision()
    out["wheel_frame"] = [_box(-4.0, -1.0, 0.0, 4.0, 1.0, 1.0)]
    out["carousel"] = [_box(-CAROUSEL_R * 0.7, -CAROUSEL_R * 0.7, 0.0, CAROUSEL_R * 0.7, CAROUSEL_R * 0.7, 0.4)]
    out["swing_ride"] = [_box(-1.6, -1.6, 0.0, 1.6, 1.6, 20.0)]
    out["teacups"] = [_box(-TEACUPS_R * 0.7, -TEACUPS_R * 0.7, 0.0, TEACUPS_R * 0.7, TEACUPS_R * 0.7, 0.3)]
    out["drop_tower"] = [_box(-2.5, -2.5, 0.0, 2.5, 2.5, DROP_H)]
    for n, (w, d, h) in (("booth_a", (6, 4, 3.4)), ("booth_b", (6, 4, 3.4)), ("booth_c", (6, 4, 3.4)),
                         ("booth_d", (6, 4, 3.4)), ("hall_a", (24, 14, 7)), ("hall_b", (30, 16, 8)),
                         ("animal_house", (32, 18, 9)), ("kiosk", (4, 4, 3))):
        out[n] = [_box(-w / 2, 0.0, 0.0, w / 2, d, h)]
    for n in ("gate_fair", "gate_zoo"):
        out[n] = [_box(-12.0, -1.5, 0.0, -8.0, 1.5, 12.0), _box(8.0, -1.5, 0.0, 12.0, 1.5, 12.0)]
    out["fence"] = [_box(-FENCE_RUN / 2, -0.1, 0.0, FENCE_RUN / 2, 0.1, FENCE_H)]
    out["rocks"] = [_box(-5.0, -4.0, 0.0, 5.0, 4.0, 3.5)]
    out["elephant"] = [_box(-1.2, -2.6, 0.0, 1.2, 2.6, 3.0)]
    out["giraffe"] = [_box(-0.7, -1.6, 0.0, 0.7, 1.6, 2.4)]
    out["zebra"] = [_box(-0.4, -1.1, 0.0, 0.4, 1.1, 1.4)]
    return out


def spin():
    """Name -> the manifest's `spin`: how each turning ride turns."""
    return {
        "wheel": dict(axis="x", rate=WHEEL_SPIN, z=WHEEL_AXLE),
        "wheel_car": dict(axis="x", rate=WHEEL_SPIN, z=WHEEL_AXLE, orbit=WHEEL_R),
        "carousel": dict(axis="z", rate=CAROUSEL_SPIN),
        "swing_ride": dict(axis="z", rate=SWING_SPIN),
        "teacups": dict(axis="z", rate=TEACUPS_SPIN),
    }
