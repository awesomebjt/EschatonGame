"""
street_life.py  --  people in the streets and on the platforms, parked and moving cars, flocks of pigeons.

    python3 street_life.py --world ../world [--jobs N] [--report]

Runs on a finished export (after paths.py, which places the benches, and road_markings.py, whose crossings the
parked cars keep off; export_chunks.py runs it last). Writes:

world/people.bin    everyone and everything that stands still: people on the pavements, the station
                    platforms and some of the parks' benches, and cars parked at the curbs
world/walks.bin     the ways of those who walk (walkers.py, which it runs at the end)
world/traffic.bin   the moving cars' lanes and where on them each car starts: every 30 m road (the
                    boulevards, and the avenues round the skyscraper strips, the factories and the forests)
                    has two closed lanes, out on the right and back on the left, turning round its
                    roundabouts (or across the road where it ends at another), and cars on them at one speed
                    for ever, so that no two on a lane ever meet: a pure function of the clock, as the trains
the manifest's "people", "traffic" and "pigeons" blocks; "pigeons" is the flocks: where each roams and
                    how high, kept over the roofs and under 200 m

The pavements come from the chunks themselves: a curb is a vertical face along every road's edge (material 8,
its normal toward the road), so each one gives the edge's line and which side is road. People stand on the
pavement behind it, cars park in front of it, never near a corner, a bend or a roundabout.

Formats (little-endian; docs/WORLD_PIPELINE.md -> "Street Life"):

people.bin  "LIFE", u32 version 1, u32 columns, u32 rows, u32 count; u32 offsets[columns * rows + 1], a
            chunk's records from offsets[j * columns + i]; then count x 10 bytes:
                u16 x, y    in the chunk, 0..65535 across it
                i16 z       cm over the map's floor
                u16 yaw     0..65535 a full turn, 0 facing +y, a quarter facing +x
                u8  kind    the figure (FIGURES: 0 standing, 1 sitting on a bench, 4 car, 5 van)
                u8  seed    its colours, and whether a parked car has anyone in it
traffic.bin "TRAF", u32 version 1, u32 lanes, u32 cars; per lane: u32 points, f32 speed, then points x
            (f32 x, f32 y, f32 z), a closed loop (the last point joins the first), x in map metres (it may
            run past the wrap: the engine wraps it); then cars x 12 bytes: u32 lane, f32 s0 (m along it at
            time 0), u8 kind (4 car, 5 van), u8 seed, u16 0.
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
from shapely.geometry import Polygon

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cylinder  # noqa: E402
import place_trees  # noqa: E402

VERTEX = place_trees.VERTEX
SEED_SALT = 0x51FE

FIGURES = ["person_stand", "person_sit", "person_drive", "pigeon", "car", "van"]
STAND, SIT, CAR, VAN = 0, 1, 4, 5
INDOORS = 0x80                    # added to the kind of whoever is in a lit room

# The pavements
POST_CLEAR = 0.4                # m from a street sign's post that nobody stands
PERSON_PITCH = 16.0             # m of curb per person standing behind it, on average
PAVEMENT = (0.55, 1.20)         # m behind the curb they stand: the old city's pavement is 3 m, and the rest is
                                # for those who walk (walkers.py)
COMPANY = 0.30                  # share who stand with someone, facing them
# Parking
SLOT = 5.8                      # m of curb a parked car takes
PARKED = 0.55                   # share of slots taken
PARK_OFF = 1.15                 # m from the curb to a car's middle
CORNER = 7.0                    # m of curb left clear at a corner or the end of a run
STRAIGHT = math.radians(2.0)    # a curb turning more than this is a corner (a roundabout's is ~6 degrees a piece)
CAR_REACH = 2.7                 # m from a car's middle to its end, with a little to spare
VAN_SHARE = 0.18
PARKED_RIDERS = 0.08            # share of parked cars with someone in them (seed < this x 256)
# Platforms and benches
PLATFORM_PEOPLE = 14            # on each platform of a station, on average
BENCH_SITTERS = 0.25            # share of benches someone sits on
EATERY_GUESTS = 0.36              # share of the seats taken in the skyscrapers' restaurants, tables outside included
HALL_SITTERS, HALL_VISITORS = 0.35, 0.55    # in the office buildings' halls: of the sofas' seats, of those on foot
DINER_GUESTS = dict(diner_room=0.38, diner_terrace=0.30)    # share of a diner's seats taken

# Traffic
ROAD_HALF = 15.0                # the 30 m roads'
LANES = (2.25, 5.75)            # their two inner lanes' middles off the road's middle; the parking lane is outside
SPEED = 12.0                    # m/s
GAP = (35.0, 170.0)             # m between cars on a lane
STEP = 3.0                      # m between a lane's points
# The strips' features
STADIUM_FANS = 0.09             # share of the stands' places taken
FENCE_PITCH = 7.0               # m of the zoo's fences to a knot of people looking in
FAIR_PITCH, ZOO_PITCH = 210.0, 700.0    # m² to a knot of people in the fair, and on the zoo's paths
# Pigeons
FLOCK_PITCH = 450.0             # m between candidate homes: one is nearly always in sight (450 m, FigureRenderer::far)
FLOCK_ALT = (45.0, 190.0)       # within 200 m of the ground, over the trees on the hills, the maglev and stations
ROOF_CLEAR = 15.0               # m over the tallest roof where a flock roams
WANDER = 160.0                  # m a flock's middle wanders from its home
LOOP = (50.0, 140.0)            # m, the radius of the circles it flies
BIRDS = (10, 36)


def rgb_bytes(c):
    return np.array([int(round(v * 255)) for v in c])


def read_chunk(path):
    data = open(path, "rb").read()
    _, ver, ci, cj, ox, oy, nv, ni, nb, nm = struct.unpack_from("<4sI2i2f4I", data, 0)
    v = np.frombuffer(data, VERTEX, nv, 40)
    idx = np.frombuffer(data, "<u4", ni, 40 + nv * VERTEX.itemsize).reshape(-1, 3)
    return ci, cj, ox, oy, v, idx


def surface(v, idx, rgb, zmax=0.05, zmin=-0.2):
    """The union of the flat faces of one colour near the floor, chunk-local."""
    c = v["c"][idx[:, 0], :3].astype(int)
    sel = np.all(np.abs(c - rgb) <= 1, axis=1)
    p = v["p"][idx[sel]]
    keep = (p[:, :, 2].max(1) <= zmax) & (p[:, :, 2].min(1) >= zmin)
    polys = [Polygon(t[:, :2]) for t in p[keep]]
    polys = [q for q in polys if q.area > 1e-6]
    return shapely.union_all(polys) if polys else shapely.Polygon()


def curbs(v, idx, rgb):
    """The curbs' top edges: (a, b, n) chunk-local, n the unit normal toward the road."""
    c = v["c"][idx[:, 0], :3].astype(int)
    sel = np.all(np.abs(c - rgb) <= 1, axis=1)
    out, seen = [], set()
    for t in idx[sel]:
        p = v["p"][t]
        n = v["n"][t[0]]
        if abs(n[2]) > 0.1 or p[:, 2].min() < -0.14 or p[:, 2].max() > 0.02:
            continue        # a bridge's, or not a curb's face
        top = [q[:2] for q in p if q[2] > -0.06]
        if len(top) != 2:
            continue
        a, b = (np.array(q, float) for q in top)
        if np.hypot(*(b - a)) < 0.05:
            continue
        key = tuple(sorted((tuple(np.round(a, 2)), tuple(np.round(b, 2)))))
        if key in seen:
            continue
        seen.add(key)
        nn = np.array(n[:2], float)
        out.append((a, b, nn / np.linalg.norm(nn)))
    return out


def chunk_life(args):
    """People on the pavements and cars at the curbs of one chunk: (kind, x, y, z, yaw, seed) in map metres."""
    path, materials, half, seed = args
    ci, cj, ox, oy, v, idx = read_chunk(path)
    if cj < 0 or not len(idx):
        return []
    rng = np.random.default_rng([seed, SEED_SALT, ci, cj + 100])
    road = surface(v, idx, rgb_bytes(materials["2"]))
    ground = surface(v, idx, rgb_bytes(materials["0"]), zmax=0.02, zmin=-0.02)
    segs = curbs(v, idx, rgb_bytes(materials["8"]))
    if not segs or road.is_empty:
        return []
    shapely.prepare(road)
    shapely.prepare(ground)
    # Which ends of a curb piece are corners: where it doesn't carry straight on into another piece.
    ends = {}
    for k, (a, b, n) in enumerate(segs):
        for e, p in ((0, a), (1, b)):
            ends.setdefault(tuple(np.round(p, 1)), []).append((k, e))

    def corner(k, e):
        a, b, n = segs[k]
        p = a if e == 0 else b
        if abs(abs(p[0]) - half[0]) < 0.05 or abs(abs(p[1]) - half[1]) < 0.05:
            return False        # the chunk's edge: it goes on in the next
        meet = [m for m in ends[tuple(np.round(p, 1))] if m[0] != k]
        if len(meet) != 1:
            return True
        a2, b2, _ = segs[meet[0][0]]
        d1, d2 = (b - a) / np.hypot(*(b - a)), (b2 - a2) / np.hypot(*(b2 - a2))
        return abs(d1[0] * d2[1] - d1[1] * d2[0]) > math.sin(STRAIGHT) or d1 @ d2 * (1 if meet[0][1] != e else -1) < 0

    out = []
    for k, (a, b, n) in enumerate(segs):
        L = float(np.hypot(*(b - a)))
        d = (b - a) / L
        # People on the pavement behind it.
        count = rng.poisson(L / PERSON_PITCH)
        for _ in range(count):
            t = rng.uniform(0, L)
            u = rng.uniform(*PAVEMENT)
            p = a + d * t - n * u
            if not shapely.contains_xy(ground, p[0], p[1]):
                continue
            yaw = rng.uniform(0, 2 * math.pi) if rng.random() < 0.5 else math.atan2(*(d * rng.choice([-1, 1])))
            company = rng.random() < COMPANY
            if company:         # they talk along the curb, out of the way of those who walk
                yaw = math.atan2(*(d * rng.choice([-1, 1]))) + rng.uniform(-0.25, 0.25)
            out.append((STAND, p[0] + ox, p[1] + oy, 0.0, yaw, int(rng.integers(256))))
            if company:
                q = p + 0.65 * np.array([math.sin(yaw), math.cos(yaw)])
                if shapely.contains_xy(ground, q[0], q[1]):
                    out.append((STAND, q[0] + ox, q[1] + oy, 0.0, yaw + math.pi, int(rng.integers(256))))
        # Cars parked in front of it, facing the way the traffic goes on that side: keep right, so the curb
        # is on a car's right, right = (fwd.y, -fwd.x) = -n.
        t0 = CORNER if corner(k, 0) else 0.0
        t1 = L - (CORNER if corner(k, 1) else 0.0)
        fwd = np.array([n[1], -n[0]])
        yaw = math.atan2(fwd[0], fwd[1])
        t = t0 + SLOT / 2 + rng.uniform(0, SLOT)
        while t <= t1 - SLOT / 2:
            if rng.random() < PARKED:
                c = a + d * t + n * PARK_OFF
                probe = [c + d * s + n * w for s in (-2.4, 0.0, 2.4) for w in (-0.95, 0.0, 1.15)]
                if all(shapely.contains_xy(road, q[0], q[1]) for q in probe):
                    kind = VAN if rng.random() < VAN_SHARE else CAR
                    out.append((kind, c[0] + ox, c[1] + oy, -0.12, yaw, int(rng.integers(256))))
            t += SLOT
    return out


def platform_people(manifest, rng):
    """People standing on the stations' platforms: outside every track, clear of the edge and the posts."""
    import grid_city as gc
    import station_shapes as ss
    out = []
    lo_z, hi_z = gc.LATERAL_Z + ss.TOP, gc.AXIS_Z + ss.TOP
    n_st = gc.STATIONS
    for st in manifest["maglev"]["stations"]:
        cx, cy, k = st["x"], st["y"], st["index"]
        out_dir = {0: -1, n_st - 1: 1}.get(k, 0)
        spots = []
        for s in (-1, 1):
            for _ in range(rng.poisson(PLATFORM_PEOPLE)):      # the line round the cylinder's, along x
                x = rng.uniform(-ss.END + 1, ss.END - 1)
                if abs(x) < ss.AXIS_X + ss.WIDTH + 1.5:
                    continue
                spots.append((cx + x, cy + s * rng.uniform(ss.RING_Y + 0.9, ss.RING_Y + 4.8), lo_z))
            for _ in range(rng.poisson(PLATFORM_PEOPLE)):      # the strip's, along y
                y = rng.uniform(-ss.END + 1, ss.END - 1)
                if abs(y) < ss.RING_Y + ss.WIDTH + 1.5 or (out_dir and y * out_dir > ss.TRACK_END - ss.HS_L - 2):
                    continue        # at the ends, the stairs up to the concourse
                spots.append((cx + s * rng.uniform(ss.AXIS_X + 0.9, ss.AXIS_X + 4.8), cy + y, hi_z))
        if out_dir:                 # on the concourse over the tracks' ends, off the pad
            pad = k in ss.ENDS
            for _ in range(rng.poisson(PLATFORM_PEOPLE)):
                x, y = rng.uniform(-ss.HALL_W + 1, ss.HALL_W - 1), rng.uniform(ss.TRACK_END + 2, ss.HALL - 1)
                if pad and math.hypot(x, y - ss.PAD_AT) < ss.PAD_R + 2:
                    continue
                if abs(x) < ss.SIGN_HALL[0] + 0.6 and abs(y - ss.SIGN_HALL_AT) < 0.9:
                    continue        # the departures board
                spots.append((cx + x, cy + out_dir * y, gc.AXIS_Z + ss.HALL_TOP))
        for x, y, z in spots:
            out.append((STAND, x % manifest["map"]["width"], y, z, rng.uniform(0, 2 * math.pi), int(rng.integers(256))))
    return out


RAMP_FOOT = 9.0         # m of a bridge's ramp before its stonework begins, where it is under 0.6 m high


def under_bridge(world, manifest, pts, margin=0.35):
    """Which of `pts` (n, 2) lie under a bridge or in the stonework of its ramps, where the ground is still the
    street's: whatever stands there would come up through the roadway."""
    block, pts = manifest.get("bridges"), np.asarray(pts, float).reshape(-1, 2)
    hit = np.zeros(len(pts), bool)
    if not block or not len(pts):
        return hit
    m, data = manifest["map"], open(os.path.join(world, block["file"]), "rb").read()
    rec = np.frombuffer(data, np.dtype([("t", "<u2"), ("num", "<u2"), ("i", "<i2"), ("j", "<i2"), ("x", "<f4"), ("y", "<f4"),
                                        ("z", "<f4"), ("h", "<f4"), ("s", "<f4"), ("sl", "<f4")]), struct.unpack_from("<4s2I", data)[2], 12)
    # Each module's outline, from its collision boxes.
    lo = np.array([[min(b[k] for b in t["collision"]) for k in (0, 1)] for t in block["types"]])[rec["t"]] - margin
    hi = np.array([[max(b[k] for b in t["collision"]) for k in (3, 4)] for t in block["types"]])[rec["t"]] + margin
    foot = np.array([RAMP_FOOT if t["name"] == "wall" else 0.0 for t in block["types"]])[rec["t"]]
    lo[:, 0] = lo[:, 0] * rec["s"] - foot
    hi[:, 0] = hi[:, 0] * rec["s"] + foot
    at = np.c_[(rec["i"] + 0.5) * m["chunk_x"] + rec["x"], (rec["j"] + 0.5) * m["chunk_y"] + rec["y"]]
    c, s = np.cos(rec["h"].astype(float)), np.sin(rec["h"].astype(float))
    tree = shapely.STRtree(shapely.points(at))
    reach = float(np.hypot(np.maximum(-lo, hi)[:, 0], np.maximum(-lo, hi)[:, 1]).max())
    for shift in (-m["width"], 0.0, m["width"]):
        who, k = tree.query(shapely.points(pts + (shift, 0.0)), "dwithin", reach)
        d = pts[who] + (shift, 0.0) - at[k]
        u, v = d[:, 0] * c[k] + d[:, 1] * s[k], -d[:, 0] * s[k] + d[:, 1] * c[k]
        hit[who[(u > lo[k, 0]) & (u < hi[k, 0]) & (v > lo[k, 1]) & (v < hi[k, 1])]] = True
    return hit


def bench_people(world, manifest, rng):
    """Someone on a share of the benches: on the seat, facing the way it does (prop_shapes: the seat's front on
    module y = 0, facing -y)."""
    import prop_shapes as ps
    path = os.path.join(world, "props.bin")
    if not os.path.exists(path):
        return []
    data = open(path, "rb").read()
    n = struct.unpack_from("<2I", data, 4)[1]
    rec = np.frombuffer(data, np.dtype([("t", "<u2"), ("num", "<u2"), ("i", "<i2"), ("j", "<i2"), ("x", "<f4"), ("y", "<f4"),
                                        ("z", "<f4"), ("h", "<f4"), ("s", "<f4"), ("sl", "<f4")]), n, 12)
    m = manifest["map"]
    out = []
    for r in rec[rec["t"] == 0]:
        if rng.random() >= BENCH_SITTERS:
            continue
        th = float(r["h"])
        bx, by = (r["i"] + 0.5) * m["chunk_x"] + r["x"], (r["j"] + 0.5) * m["chunk_y"] + r["y"]
        yaw = math.atan2(math.sin(th), -math.cos(th))           # module -y
        for u in ([-0.45], [0.42], [0.0], [-0.45, 0.45])[int(rng.integers(4))]:
            lx, ly = u, ps.SEAT_DEPTH * 0.5
            x = bx + lx * math.cos(th) - ly * math.sin(th)
            y = by + lx * math.sin(th) + ly * math.cos(th)
            out.append((SIT, x % m["width"], y, float(r["z"]) + ps.SEAT_Z, yaw, int(rng.integers(256))))
    return out


def diner_people(world, manifest, rows, rng):
    """The diners' guests and the two behind the counter; and `rows` without whoever stood where the
    tables are. Drawn from a generator of its own, so that nobody else in the world moves."""
    import diner_shapes as ds
    import diners
    places = diners.find(world)
    if not places:
        return rows, []
    W = manifest["map"]["width"]
    at = np.array([(p[0], p[1]) for p in places])
    tree = shapely.STRtree(shapely.points(at))
    a = np.array([(r[1], r[2]) if r[0] == STAND else (-1e6, -1e6) for r in rows])
    gone = np.zeros(len(rows), bool)
    # A point in a building's own axes, for every person within reach of its diner.
    for shift in (-W, 0.0, W):
        who, which = tree.query(shapely.points(a + (shift, 0.0)), "dwithin", 50.0)
        rot = np.array([places[k][2] for k in which])
        d = a[who] + (shift, 0.0) - at[which]
        x, y = d[:, 0] * np.cos(rot) + d[:, 1] * np.sin(rot), -d[:, 0] * np.sin(rot) + d[:, 1] * np.cos(rot)
        for x0, y0, x1, y1 in ds.FOOTPRINT:
            gone[who[(x > x0 - 0.3) & (x < x1 + 0.3) & (y > y0 - 0.3) & (y < y1 + 0.3)]] = True
    out = []
    for px, py, rot in places:
        deg = math.degrees(rot)
        for module, seats in ds.seats().items():
            for x, y, z, h in seats:
                if rng.random() < DINER_GUESTS[module]:
                    p = ds.turn((x, y), deg, (px, py))
                    # A figure's yaw is its forward's angle from y toward x.
                    out.append((SIT | (INDOORS if module == "diner_room" else 0), p[0] % W, p[1], z, math.radians(90.0 - h - deg), int(rng.integers(256))))
        for x, y in ds.STAFF:
            p = ds.turn((x + rng.uniform(-1.5, 1.5), y), deg, (px, py))
            out.append((STAND | INDOORS, p[0] % W, p[1], 0.02, math.radians(180.0 - deg), int(rng.integers(256))))
    return [r for r, g in zip(rows, gone) if not g], out


def ground_people(world, manifest, rows, rng):
    """Who is in the skyscrapers' ground floors: the restaurants' guests and staff, the visitors of the office
    buildings' halls, the shopkeepers and their customers, and the lobbies' porters; and `rows` without whoever
    stood on the pavement where the restaurants' tables are."""
    import ground_floors as gf
    import ground_shapes as gs
    W, out = manifest["map"]["width"], []

    def add(kind, x, y, z, h, at):
        px, py, pz, rot = at
        p = gs.turn((x, y), math.degrees(rot), (px, py))
        out.append((kind | (INDOORS if y > gs.FRONT else 0), p[0] % W, p[1], pz + z, math.radians(90.0 - h) - rot, int(rng.integers(256))))
    places = gf.find(world, manifest, "eateries")
    who = [k for k, r in enumerate(rows) if r[0] == STAND]
    tree = shapely.STRtree(shapely.points(np.array([(rows[k][1] % W, rows[k][2]) for k in who])))
    gone = set()
    for name, x, y, _, rot in places:
        hw, back = gs.BAY * gs.EATERIES[name] / 2 + 0.3, 0.5
        spot = shapely.Polygon([gs.turn(p, math.degrees(rot), (x, y)) for p in
                                ((-hw, -gs.CAFE_TABLES - 0.65), (hw, -gs.CAFE_TABLES - 0.65), (hw, back), (-hw, back))])
        gone.update(who[k] for k in tree.query(spot, "intersects"))
    seats = {k: gs.eatery_seats(k) for k in gs.EATERIES}
    for name, *at in places:
        for (x, y, z, h), u in zip(seats[name], rng.random(len(seats[name]))):
            if u < EATERY_GUESTS:
                add(SIT, x, y, z, h, at)
        for x, y in gs.eatery_staff(name):
            add(STAND, x + rng.uniform(-0.6, 0.6), y, 0.02, -90.0, at)
    halls = {k: gs.hall_people(T) for k, T in gs.HALLS.items()}
    for name, *at in gf.find(world, manifest, "lobbies"):
        if name not in halls:
            continue
        sit, stand = halls[name]
        for (x, y, z, h), u in zip(sit, rng.random(len(sit))):
            if u < HALL_SITTERS:
                add(SIT, x, y, z, h, at)
        for k, ((x, y, h), u) in enumerate(zip(stand, rng.random(len(stand)))):
            if k == 0 or u < HALL_VISITORS:
                add(STAND, x, y, 0.02, h + rng.uniform(-25.0, 25.0), at)
    # The shops' and lobbies' own, where their models leave room for them.
    import forma_cathedrals
    import forma_fronts
    import forma_lobbies
    import forma_shops
    for which, model in (("shops", forma_shops.Shop), ("lobbies", forma_lobbies.Lobby), ("fronts", forma_fronts.Front),
                         ("cathedrals", forma_cathedrals.Cathedral)):
        stand = {}
        for name, *at in gf.find(world, manifest, which):
            if name not in stand:
                stand[name] = model(name, 0).people
            for x, y, h, seat in stand[name]:
                add(STAND if seat is None else SIT, x, y, seat or 0.02, h + (rng.uniform(-20.0, 20.0) if seat is None else 0.0), at)
    return [r for k, r in enumerate(rows) if k not in gone], out


def river_people(world, manifest, rng):
    """Who is on the riverwalks: at the restaurants' tables, inside and on the roofs, behind the counters, on the seating
    steps and benches, and standing at the edge looking at the water."""
    import forma_riverwalk
    import ground_floors as gf
    import ground_shapes as gs
    import riverwalk
    import riverwalk_shapes as rs
    W, out = manifest["map"]["width"], []
    share = {**{k: 0.45 for k in rs.EATERIES}, "amphi": 0.35, "quay_bench": 0.18, "garden": 0.18, "landing": 0.4}
    for name, x, y, z, rot in gf.find(world, manifest, "riverwalk"):
        piece = forma_riverwalk.piece(name) if name in share or name in rs.PAVILIONS else None
        if piece is None:
            continue

        def add(kind, px, py, pz, h):
            p = gs.turn((px, py), math.degrees(rot), (x, y))
            inside = name in rs.PAVILIONS and py > -rs.PAVILION_D and pz < 3.0
            out.append((kind | (INDOORS if inside else 0), p[0] % W, p[1], z + pz, math.radians(90.0 - h) - rot, int(rng.integers(256))))
        for (px, py, pz, h), u in zip(piece.seats, rng.random(len(piece.seats))):
            if u < share.get(name, 0.0):
                add(SIT, px, py, pz, h)
        for px, py, h, seat in piece.people:
            add(STAND if seat is None else SIT, px, py, seat or 0.02, h + (rng.uniform(-20.0, 20.0) if seat is None else 0.0))
    for x, y, z, yaw in riverwalk.left(world, "stand"):
        out.append((STAND, x % W, y, z, yaw, int(rng.integers(256))))
    return out


def off_crossings(world, manifest, rows):
    """`rows` without the cars parked on a crossing (road_markings.py) or so close that they reach over it."""
    import road_markings
    z = road_markings.zebras(world, manifest)
    if not len(z):
        return rows
    W = manifest["map"]["width"]
    cars = [k for k, r in enumerate(rows) if r[0] in (CAR, VAN)]
    at = np.array([(rows[k][1] % W, rows[k][2]) for k in cars])
    gone = set()
    for shift in (-W, 0.0, W):
        who, which = shapely.STRtree(shapely.points(z[:, 0:2])).query(shapely.points(at + (shift, 0.0)), "dwithin", 20.0)
        d, c, s = at[who] + (shift, 0.0) - z[which, 0:2], np.cos(z[which, 2]), np.sin(z[which, 2])
        u, v = d[:, 0] * c + d[:, 1] * s, d[:, 1] * c - d[:, 0] * s
        on = (np.abs(u) < z[which, 3] / 2 + 0.5) & (np.abs(v) < z[which, 4] / 2 + CAR_REACH)
        gone.update(cars[k] for k in who[on])
    print(f"  {len(gone)} parked cars moved off the crossings")
    return [r for k, r in enumerate(rows) if k not in gone]


def feature_people(world, manifest, rng):
    """The strips' features' visitors: on the stadium's stands in knots, about the fair's midways in twos and threes, and
    along the zoo's fences looking in."""
    import feature_shapes as fs
    block = manifest.get("features")
    if not block:
        return []
    W, cx, cy = manifest["map"]["width"], manifest["map"]["chunk_x"], manifest["map"]["chunk_y"]
    data = open(os.path.join(world, block["file"]), "rb").read()
    n = struct.unpack_from("<4s2I", data, 0)[2]
    types = block["types"]
    by_site = {}
    for k in range(n):
        mod, num, i, j, x, y, z, h, stretch, _ = struct.unpack_from("<2H2h6f", data, 12 + 32 * k)
        by_site.setdefault(num, []).append((types[mod]["name"], (i + 0.5) * cx + x, (j + 0.5) * cy + y, h, stretch))
    # What one can't stand in: the modules' boxes, and the ground the turning rides sweep.
    round_ = dict(carousel=fs.CAROUSEL_R + 0.8, swing_ride=fs.SWING_R + 3.0, teacups=fs.TEACUPS_R + 0.8, pond=fs.POND_R)
    flat = dict(coaster=(fs.COASTER[0] / 2, fs.COASTER[1] / 2), wheel=(4.5, 15.0))
    boxes = {t["name"]: t["collision"] for t in types}
    out = []

    def add(kind, x, y, z, yaw):
        out.append((kind, x % W, y, z, yaw, int(rng.integers(256))))

    for num, mods in by_site.items():
        solid = []
        for name, x, y, h, stretch in mods:
            c, s = math.cos(h), math.sin(h)
            if name in round_:
                solid.append(shapely.Point(x, y).buffer(round_[name]))
            for x0, y0, x1, y1 in ([(-flat[name][0], -flat[name][1], *flat[name])] if name in flat
                                   else [(b[0], b[1], b[3], b[4]) for b in boxes[name]] if name != "stadium" else []):
                solid.append(Polygon([(x + c * u - s * v, y + s * u + c * v) for u, v in
                                      ((x0 * stretch, y0), (x1 * stretch, y0), (x1 * stretch, y1), (x0 * stretch, y1))]).buffer(0.45))
        names = {m[0] for m in mods}
        if "stadium" in names:
            _, x, y, h, _ = next(m for m in mods if m[0] == "stadium")
            assert abs(h) < 1e-6
            seats = np.array(fs.stadium_seats())
            # Fuller toward the halfway line, in knots of a few seats.
            wave = np.sin(seats[:, 0] * 0.9 + seats[:, 1] * 0.7) * np.sin(seats[:, 1] * 0.31 - seats[:, 2])
            share = STADIUM_FANS * (1.0 + 0.9 * wave) * (1.4 - np.abs(seats[:, 1]) / 100.0)
            for (sx, sy, sz, face), u, r in zip(seats, rng.random(len(seats)), share):
                if u < r:
                    add(SIT, x + sx, y + sy, sz, math.radians(90.0 - face))
            continue
        fences = [m for m in mods if m[0] == "fence"]
        for a in range(0, len(fences) - 3, 4):      # four round each enclosure (feature_shapes._zoo)
            solid.append(shapely.box(*shapely.MultiPoint([(m[1], m[2]) for m in fences[a:a + 4]]).bounds))
        solid = shapely.union_all(solid)
        shapely.prepare(solid)

        def free(x, y):
            return not shapely.contains_xy(solid, x, y)
        for _, x, y, h, stretch in fences:
            half = fs.FENCE_RUN * stretch / 2 - 1.0
            for _ in range(rng.poisson(2 * half / FENCE_PITCH)):
                u = rng.uniform(-half, half)
                for q in range(int(rng.integers(1, 4))):
                    d = 0.75 + rng.uniform(0.0, 0.5)
                    px, py = x + (u + 0.7 * q) * math.cos(h) + d * math.sin(h), y + (u + 0.7 * q) * math.sin(h) - d * math.cos(h)
                    if free(px, py):
                        add(STAND, px, py, 0.0, math.atan2(-math.sin(h), math.cos(h)) + rng.uniform(-0.4, 0.4))
        x0, y0, x1, y1 = block["sites"][num]["rect"]
        for _ in range(int((x1 - x0) * (y1 - y0) / (FAIR_PITCH if not fences else ZOO_PITCH))):
            x, y, yaw = rng.uniform(x0 + 3, x1 - 3), rng.uniform(y0 + 3, y1 - 3), rng.uniform(0, 2 * math.pi)
            for q in range(int(rng.integers(1, 4))):        # facing one another
                a = yaw + 2.1 * q
                px, py = x - 0.55 * math.sin(a), y - 0.55 * math.cos(a)
                if free(px, py):
                    add(STAND, px, py, 0.0, a)
    return out


def off_lamps(world, manifest, rows):
    """`rows` without whoever would stand with a lamp's post through them (street_lamps.py)."""
    block = manifest.get("lamps")
    if not block:
        return rows
    data = open(os.path.join(world, block["file"]), "rb").read()
    n = struct.unpack_from("<4s2I", data, 0)[2]
    r = np.frombuffer(data, np.dtype([("t", "<u2"), ("num", "<u2"), ("i", "<i2"), ("j", "<i2"), ("x", "<f4"), ("y", "<f4"),
                                      ("z", "<f4"), ("h", "<f4"), ("s", "<f4"), ("sl", "<f4")]), n, 12)
    m = manifest["map"]
    post = np.array([bool(t["collision"]) for t in block["types"]])[r["t"]]
    at = np.stack([np.mod((r["i"] + 0.5) * m["chunk_x"] + r["x"], m["width"]), (r["j"] + 0.5) * m["chunk_y"] + r["y"]], 1)[post]
    alt = r["z"][post]
    who = [k for k, q in enumerate(rows) if q[0] == STAND]
    tree = shapely.STRtree(shapely.points(at))
    a, b = tree.query(shapely.points([(rows[k][1] % m["width"], rows[k][2]) for k in who]), "dwithin", POST_CLEAR + 0.1)
    gone = {who[p] for p, q in zip(a, b) if abs(rows[who[p]][3] - alt[q]) < 2.0}
    print(f"  {len(gone)} people fewer, for the lamps' posts")
    return [q for k, q in enumerate(rows) if k not in gone]


def off_signs(world, manifest, rows):
    """`rows` without whoever would stand with a street sign's post through them (street_signs.py)."""
    import street_signs
    at = street_signs.posts(world, manifest)
    if not len(at):
        return rows
    W = manifest["map"]["width"]
    who = [k for k, r in enumerate(rows) if r[0] == STAND]
    tree = shapely.STRtree(shapely.points(at))
    gone = {who[k] for k in tree.query(shapely.points([(rows[k][1] % W, rows[k][2]) for k in who]), "dwithin", POST_CLEAR)[0]}
    print(f"  {len(gone)} people fewer, for the street signs' posts")
    return [r for k, r in enumerate(rows) if k not in gone]


def write_people(world, manifest, rows_all):
    m = manifest["map"]
    cx, cy, cols, rows = m["chunk_x"], m["chunk_y"], m["columns"], m["rows"]
    a = np.array(rows_all, dtype=float)
    px, py = np.mod(a[:, 1], m["width"]), a[:, 2]
    i = np.floor(px / cx).astype(np.int64) % cols
    j = np.clip(np.floor(py / cy).astype(np.int64), 0, rows - 1)
    chunk = j * cols + i
    order = np.argsort(chunk, kind="stable")
    a, px, py, i, j, chunk = a[order], px[order], py[order], i[order], j[order], chunk[order]
    offsets = np.zeros(cols * rows + 1, np.uint32)
    np.add.at(offsets, chunk + 1, 1)
    offsets = np.cumsum(offsets).astype(np.uint32)
    rec = np.zeros(len(a), np.dtype([("x", "<u2"), ("y", "<u2"), ("z", "<i2"), ("yaw", "<u2"), ("kind", "u1"), ("seed", "u1")]))
    rec["x"] = np.clip(np.round((px / cx - i) * 65535), 0, 65535)
    rec["y"] = np.clip(np.round((py / cy - j) * 65535), 0, 65535)
    rec["z"] = np.clip(np.round(a[:, 3] * 100), -32768, 32767)
    rec["yaw"] = np.round(np.mod(a[:, 4], 2 * math.pi) / (2 * math.pi) * 65536).astype(np.int64) % 65536
    rec["kind"] = a[:, 0].astype(np.uint8)
    rec["seed"] = a[:, 5].astype(np.uint8)
    with open(os.path.join(world, "people.bin.tmp"), "wb") as f:
        f.write(b"LIFE" + struct.pack("<4I", 2, cols, rows, len(a)))
        f.write(offsets.astype("<u4").tobytes())
        f.write(rec.tobytes())
    os.replace(os.path.join(world, "people.bin.tmp"), os.path.join(world, "people.bin"))
    return np.bincount(rec["kind"] & 0x7F, minlength=len(FIGURES))


# --------------------------------------------------------------------------- #
# Traffic
# --------------------------------------------------------------------------- #
class Heights:
    """The road's height under a point: the highest terrain face over it below 10 m (a bridge's deck where
    there is one), from the chunks, each read once when first asked for."""

    def __init__(self, world, manifest):
        self.world, self.m = world, manifest
        self.files = {(c["i"], c["j"]): c["file"] for c in manifest["chunks"]}
        self.cache = {}

    def chunk(self, i, j):
        if (i, j) not in self.cache:
            f = self.files.get((i, j))
            if f is None:
                self.cache[(i, j)] = None
            else:
                ci, cj, ox, oy, v, idx = read_chunk(os.path.join(self.world, f))
                p = v["p"][idx].astype(float)
                keep = p[:, :, 2].max(1) < 10.0
                p = p[keep]
                p[:, :, 0] += ox
                p[:, :, 1] += oy
                lo, hi = p[:, :, :2].min(1), p[:, :, :2].max(1)
                self.cache[(i, j)] = (p, lo, hi)
        return self.cache[(i, j)]

    def bridges(self):
        """100 m cells within a cell of a bridge module: only there is a lane off the road's level."""
        if not hasattr(self, "_near"):
            m = self.m["map"]
            self._near = set()
            path = os.path.join(self.world, "bridges.bin")
            if os.path.exists(path):
                data = open(path, "rb").read()
                n = struct.unpack_from("<2I", data, 4)[1]
                rec = np.frombuffer(data, np.dtype([("t", "<u2"), ("num", "<u2"), ("i", "<i2"), ("j", "<i2"), ("x", "<f4"),
                                                    ("y", "<f4"), ("z", "<f4"), ("h", "<f4"), ("s", "<f4"), ("sl", "<f4")]), n, 12)
                bx = ((rec["i"] + 0.5) * m["chunk_x"] + rec["x"]) % m["width"]
                by = (rec["j"] + 0.5) * m["chunk_y"] + rec["y"]
                nx = int(m["width"] / 100.0)
                for x, y in zip((bx / 100.0).astype(int), (by / 100.0).astype(int)):
                    for dx in (-2, -1, 0, 1, 2):
                        for dy in (-2, -1, 0, 1, 2):
                            self._near.add(((x + dx) % nx, y + dy))
        return self._near

    def z_many(self, P):
        """The road's height under each of P (n, 2): -0.12 away from the bridges, the highest face below 10 m
        near them."""
        m = self.m["map"]
        out = np.full(len(P), -0.12)
        x = np.mod(P[:, 0], m["width"])
        y = P[:, 1]
        near = self.bridges()
        nx = int(m["width"] / 100.0)
        cand = np.array([((int(a / 100.0)) % nx, int(b / 100.0)) in near for a, b in zip(x, y)], bool)
        if not cand.any():
            return out
        ci = (x // m["chunk_x"]).astype(int) % m["columns"]
        cj = (y // m["chunk_y"]).astype(int)
        best = np.full(len(P), np.nan)
        for key in set(zip(ci[cand], cj[cand])):
            sel = np.nonzero(cand & (ci == key[0]) & (cj == key[1]))[0]
            # A bridge's deck isn't cut at chunk edges: it belongs whole to one chunk, maybe the next.
            for di in (-1, 0, 1):
                for dj in (-1, 0, 1):
                    ni = (key[0] + di) % m["columns"]
                    c = self.chunk(ni, key[1] + dj)
                    if c is None:
                        continue
                    p, lo, hi = c
                    W = m["width"]
                    # The chunk's faces are in map metres from its own origin's side of the wrap.
                    sx = x[sel] - W * np.round((x[sel] - (ni + 0.5) * m["chunk_x"]) / W)
                    qx, qy = sx[:, None], y[sel][:, None]
                    inbox = (lo[None, :, 0] <= qx) & (hi[None, :, 0] >= qx) & (lo[None, :, 1] <= qy) & (hi[None, :, 1] >= qy)
                    for r, k in zip(*np.nonzero(inbox)):
                        a, b, cc = p[k]
                        d = (b[1] - cc[1]) * (a[0] - cc[0]) + (cc[0] - b[0]) * (a[1] - cc[1])
                        if abs(d) < 1e-9:
                            continue
                        px, py = sx[r], y[sel[r]]
                        w0 = ((b[1] - cc[1]) * (px - cc[0]) + (cc[0] - b[0]) * (py - cc[1])) / d
                        w1 = ((cc[1] - a[1]) * (px - cc[0]) + (a[0] - cc[0]) * (py - cc[1])) / d
                        w2 = 1 - w0 - w1
                        if min(w0, w1, w2) < -1e-6:
                            continue
                        best[sel[r]] = np.fmax(best[sel[r]], w0 * a[2] + w1 * b[2] + w2 * cc[2])
        out = np.where(np.isnan(best), out, best)
        return out


def merge_roads(roads, W):
    """Pieces of one straight road laid end to end, joined: the avenues are cut at the river and at every
    crossing. Ends are matched through a dictionary of rounded points (x wrapped)."""
    segs = [(np.array(r.a, float), np.array(r.b, float)) for r in roads]

    def key(p):
        return (int(round((p[0] % W) / 0.5)) % int(W / 0.5), int(round(p[1] / 0.5)))

    ends = {}
    for k, (a, b) in enumerate(segs):
        ends.setdefault(key(a), []).append(k)
        ends.setdefault(key(b), []).append(k)

    def unit(a, b):
        d = b - a
        return d / np.linalg.norm(d)

    used = [False] * len(segs)
    out = []
    for k in range(len(segs)):
        if used[k]:
            continue
        used[k] = True
        a, b = segs[k]
        d = unit(a, b)
        # Grow forward from b, then backward from a, through any unused piece that carries straight on.
        for forward in (True, False):
            while True:
                tip = b if forward else a
                nxt = None
                for q in ends.get(key(tip), []):
                    if used[q]:
                        continue
                    a2, b2 = segs[q]
                    g0, g1 = a2 - tip, b2 - tip
                    g0[0] -= W * round(g0[0] / W)
                    g1[0] -= W * round(g1[0] / W)
                    far = g1 if np.hypot(*g0) < np.hypot(*g1) else g0
                    if np.hypot(*far) < 1e-6:
                        continue
                    if (far / np.linalg.norm(far)) @ (d if forward else -d) > 0.9998:
                        nxt = (q, tip + far)
                        break
                if nxt is None:
                    break
                used[nxt[0]] = True
                if forward:
                    b = nxt[1]
                else:
                    a = nxt[1]
        out.append((a, b))
    return out


def lanes(net, heights, W, rng):
    """Closed lanes, each [(x, y, z)], along every 30 m road and round its roundabouts."""
    import paris_city as pc
    hubs = [np.array(h, float) for h in net["hubs"]]
    sizes = net["sizes"]
    # Boulevards run hub to hub; the avenues are cut where they cross the river, and are joined again.
    roads = ([(np.array(r.a, float), np.array(r.b, float)) for r in net["roads"] if r.kind == "boulevard"]
             + merge_roads([r for r in net["roads"] if r.kind in ("avenue", "edge", "works")], W))
    at_hub = {}      # how many lanes already turn round each hub, so that each gets its own ring

    def hub_at(p):
        for h, c in enumerate(hubs):
            g = p - c
            g[0] -= W * round(g[0] / W)
            if np.hypot(*g) < 1.0:
                return h
        return None

    def arc(c, r0, r1, ring, th0, sweep):
        """Round a hub's ring from radius r0 at th0 by `sweep`, out to `ring` and back in to r1."""
        n = max(4, int(abs(sweep) * ring / STEP))
        pts = []
        for q in range(1, n):
            u = q / n
            w = math.sin(math.pi * u)            # 0 at the ends, 1 in the middle
            r = (r0 * (1 - u) + r1 * u) * (1 - w) + ring * w
            th = th0 + sweep * u
            pts.append(c + r * np.array([math.cos(th), math.sin(th)]))
        return pts

    out = []
    for a, b in roads:
        L = float(np.linalg.norm(b - a))
        d = (b - a) / L
        right = np.array([d[1], -d[0]])
        ha, hb = hub_at(a), hub_at(b)
        for off in LANES:
            def trim(h):
                return pc.ROUNDABOUT_TYPES[sizes[h]][1] + 4.0 if h is not None else 4.0
            ta, tb = trim(ha), trim(hb)
            if L - ta - tb < 40.0:
                continue
            pts = []
            # Out on the right, from A to B.
            n = max(2, int((L - ta - tb) / STEP))
            out_lane = [a + d * (ta + (L - ta - tb) * q / n) + right * off for q in range(n + 1)]
            back_lane = [b - d * (tb + (L - ta - tb) * q / n) - right * off for q in range(n + 1)]

            def turn(h, end, frm, to):
                """From the end of one lane round to the start of the other: round the hub's ring the way
                traffic goes (counter-clockwise, keeping right), or across the road where there is none."""
                if h is None:
                    mid = (frm + to) / 2
                    r = np.linalg.norm(to - frm) / 2
                    ax = (to - frm) / (2 * r)
                    pts = []
                    for q in range(1, 8):       # a half circle beyond the lane's end
                        th = math.pi * q / 8
                        pts.append(mid - ax * r * math.cos(th) + end * r * math.sin(th))
                    return pts
                c = hubs[h].copy()
                g0, g1 = frm - c, to - c
                g0[0] -= W * round(g0[0] / W)
                g1[0] -= W * round(g1[0] / W)
                c = frm - g0
                # In on the right, counter-clockwise round, out on the other side of the same road: nearly a
                # whole turn.
                th0, th1 = math.atan2(g0[1], g0[0]), math.atan2(g1[1], g1[0])
                sweep = (th1 - th0) % (2 * math.pi)
                _, road_r, plat_r, _ = pc.ROUNDABOUT_TYPES[sizes[h]]
                k = at_hub.get(h, 0)
                at_hub[h] = k + 1
                ring = plat_r + 5.0 + (k % 4) * ((road_r - plat_r - 9.0) / 4.0)
                return arc(c, np.hypot(*g0), np.hypot(*g1), ring, th0, sweep)

            pts = out_lane + turn(hb, d, out_lane[-1], back_lane[0]) + back_lane + turn(ha, -d, back_lane[-1], out_lane[0])
            P = np.array(pts)
            z = heights.z_many(P)
            out.append([(float(q[0]), float(q[1]), float(h)) for q, h in zip(P, z)])
    return out


def traffic(world, manifest, rng):
    import paris_city as pc
    W = manifest["map"]["width"]
    print("  the road network (paris_city.generate_network)...")
    net = pc.generate_network()
    heights = Heights(world, manifest)
    loops = lanes(net, heights, W, rng)
    cars = []
    for k, loop in enumerate(loops):
        p = np.array(loop)
        seg = np.hypot(np.diff(np.vstack([p, p[:1]])[:, 0]), np.diff(np.vstack([p, p[:1]])[:, 1]))
        L = float(seg.sum())
        s = rng.uniform(0, GAP[1])
        while s < L - GAP[0]:
            cars.append((k, s, VAN if rng.random() < VAN_SHARE else CAR, int(rng.integers(256))))
            s += rng.uniform(*GAP)
    with open(os.path.join(world, "traffic.bin.tmp"), "wb") as f:
        f.write(b"TRAF" + struct.pack("<3I", 1, len(loops), len(cars)))
        for loop in loops:
            f.write(struct.pack("<If", len(loop), SPEED))
            f.write(np.array(loop, "<f4").tobytes())
        for lane, s0, kind, seed in cars:
            f.write(struct.pack("<If2BH", lane, s0, kind, seed, 0))
    os.replace(os.path.join(world, "traffic.bin.tmp"), os.path.join(world, "traffic.bin"))
    km = sum(float(np.hypot(*np.diff(np.array(l)[:, :2], axis=0).T).sum()) for l in loops) / 1000
    return len(loops), len(cars), km


# --------------------------------------------------------------------------- #
# Pigeons
# --------------------------------------------------------------------------- #
def flocks(world, manifest, rng):
    """Flocks' homes, and how high each may fly: over the tallest roof within its reach by ROOF_CLEAR, and
    under FLOCK_ALT[1]. Homes under the end caps, or with less than 40 m between the two (among the
    taller towers), are dropped."""
    m = manifest["map"]
    types = manifest["building_types"]
    W, H = m["width"], m["height"]
    # Every building's top, in cells of 100 m.
    cell = 100.0
    nx, ny = int(W / cell), int(H / cell)
    top = np.zeros((ny, nx), np.float32)
    mo = manifest["monuments"]
    mon_top = [mo["S"]["height"], mo["M"]["height"], mo["L"]["drum_height"] + mo["L"]["dome_radius"]]
    mon_r = [mo["S"]["radius"], mo["M"]["radius"], mo["L"]["radius"]]
    for c in manifest["chunks"]:
        if not 0 <= c["j"] < m["rows"] or not c.get("buildings", 1):
            continue
        data = open(os.path.join(world, c["file"]), "rb").read()
        _, ver, ci, cj, ox, oy, nv, ni, nb, nm = struct.unpack_from("<4sI2i2f4I", data, 0)
        off = 40 + nv * VERTEX.itemsize + ni * 4
        b = np.frombuffer(data, np.dtype([("t", "<u2"), ("lod", "<u2"), ("x", "<f4"), ("y", "<f4"), ("z", "<f4"), ("r", "<f4")]),
                          nb, off)
        h = np.array([types[t]["height"] for t in b["t"]], np.float32) + b["z"]
        ix = (np.mod(b["x"] + ox, W) / cell).astype(int) % nx
        iy = np.clip(((b["y"] + oy) / cell).astype(int), 0, ny - 1)
        np.maximum.at(top, (iy, ix), h)
        # And the monuments: an L roundabout's dome is 106 m, its drum 65 m round.
        mon = np.frombuffer(data, np.dtype([("s", "<u2"), ("pad", "<u2"), ("x", "<f4"), ("y", "<f4"), ("z", "<f4")]), nm,
                            off + nb * 20)
        for r in mon:
            mx, my = (r["x"] + ox) % W, r["y"] + oy
            mh = r["z"] + mon_top[int(r["s"])]
            reach_m = 1 + int(mon_r[int(r["s"])] / cell)
            for ddx in range(-reach_m, reach_m + 1):
                for ddy in range(-reach_m, reach_m + 1):
                    jy = int(my / cell) + ddy
                    if 0 <= jy < ny:
                        jx = (int(mx / cell) + ddx) % nx
                        top[jy, jx] = max(top[jy, jx], mh)
    # And the cathedrals, spires and all, over the cells their naves cross.
    import forma_cathedrals
    import ground_floors
    for name, x, y, _, rot in ground_floors.find(world, manifest, "cathedrals"):
        for d in np.arange(0.0, forma_cathedrals.extent(name)[3], 40.0):
            jx, jy = int(((x - math.sin(rot) * d) % W) / cell) % nx, int((y + math.cos(rot) * d) / cell)
            top[jy, jx] = max(top[jy, jx], forma_cathedrals.HEIGHTS[name])
    reach = int(math.ceil((WANDER + LOOP[1] + 30.0) / cell))
    out = []
    for y in np.arange(1500.0, H - 1500.0, FLOCK_PITCH):
        for x in np.arange(0.0, W, FLOCK_PITCH):
            hx, hy = x + rng.uniform(0, FLOCK_PITCH), y + rng.uniform(0, FLOCK_PITCH)
            if hy > H - 1500.0:
                continue
            ix, iy = int(hx / cell), int(hy / cell)
            ys = np.arange(iy - reach, iy + reach + 1)
            xs = np.arange(ix - reach, ix + reach + 1) % nx
            ys = ys[(ys >= 0) & (ys < ny)]
            roof = float(top[np.ix_(ys, xs)].max()) if len(ys) else 0.0
            lo = max(FLOCK_ALT[0], roof + ROOF_CLEAR)
            if FLOCK_ALT[1] - lo < 40.0:
                continue
            out.append(dict(x=round(hx % W, 1), y=round(hy, 1), wander=WANDER, loop=round(float(rng.uniform(*LOOP)), 1),
                            alt=[round(lo, 1), FLOCK_ALT[1]], birds=int(rng.integers(BIRDS[0], BIRDS[1] + 1)),
                            seed=int(rng.integers(1 << 30))))
    return out


def car_parks(manifest, rng):
    """The stadiums' car parks (the manifest's features block), in double rows across them, nose to nose:
    bays 2.6 m wide and 5.2 deep, 7 m aisles between, two cars in three taken. The curbs round the edge
    have their own, from chunk_life."""
    out = []
    for site in manifest.get("features", {}).get("sites", ()):
        if "parking" not in site:
            continue
        x0, y0, x1, y1 = site["parking"]
        x0, x1, y0, y1 = x0 + 14.0, x1 - 14.0, y0 + 14.0, y1 - 14.0
        x = x0
        while x + 2 * 5.2 <= x1:
            for side, yaw in ((0, math.pi / 2), (1, -math.pi / 2)):     # facing the double row's middle
                cx = x + 2.6 + side * 5.2
                y = y0 + 1.3
                while y <= y1 - 1.3:
                    if rng.random() < 2 / 3:
                        kind = VAN if rng.random() < VAN_SHARE else CAR
                        out.append((kind, cx, y, 0.0, yaw, int(rng.integers(256))))
                    y += 2.6
            x += 2 * 5.2 + 7.0
    return out


# --------------------------------------------------------------------------- #
def run(world, jobs, report=False, seed=None):
    t0 = time.time()
    manifest_path = os.path.join(world, "manifest.json")
    manifest = json.load(open(manifest_path))
    if seed is None:
        import paris_city as pc
        seed = pc.SEED
    rng = np.random.default_rng([seed, SEED_SALT])
    m = manifest["map"]
    half = (m["chunk_x"] / 2, m["chunk_y"] / 2)
    tasks = [(os.path.join(world, c["file"]), manifest["materials"], half, seed) for c in manifest["chunks"] if c["j"] >= 0]
    rows = []
    with Pool(jobs) as pool:
        for part in pool.imap_unordered(chunk_life, tasks, chunksize=8):
            rows += part
    t1 = time.time()
    rows += platform_people(manifest, rng)
    rows += bench_people(world, manifest, rng)
    rows += car_parks(manifest, rng)
    rows, guests = diner_people(world, manifest, rows, np.random.default_rng([seed, SEED_SALT, 0xD1E]))
    rows += guests
    rows, guests = ground_people(world, manifest, rows, np.random.default_rng([seed, SEED_SALT, 0x10B]))
    rows += guests
    rows = off_crossings(world, manifest, rows)
    rows += feature_people(world, manifest, np.random.default_rng([seed, SEED_SALT, 0xFEA]))
    rows += river_people(world, manifest, np.random.default_rng([seed, SEED_SALT, 0x81F]))
    rows = off_signs(world, manifest, rows)
    rows = off_lamps(world, manifest, rows)
    counts = write_people(world, manifest, rows)
    lanes_n, cars_n, km = traffic(world, manifest, rng)
    t2 = time.time()
    fl = flocks(world, manifest, rng)
    t3 = time.time()

    manifest["people"] = dict(file="people.bin", count=int(counts.sum()), figures=FIGURES,
                              kinds={FIGURES[k]: int(counts[k]) for k in range(len(FIGURES)) if counts[k]},
                              parked_riders=PARKED_RIDERS)
    manifest["traffic"] = dict(file="traffic.bin", lanes=lanes_n, cars=cars_n, km=round(km, 1), speed=SPEED)
    manifest["pigeons"] = dict(flocks=fl, birds=int(sum(f["birds"] for f in fl)))
    tmp = manifest_path + ".tmp"
    with open(tmp, "w") as fh:
        json.dump(manifest, fh, indent=1)
    os.replace(tmp, manifest_path)
    print(f"street life: {counts[STAND]} standing, {counts[SIT]} on benches, in diners, restaurants and lobbies, {counts[CAR] + counts[VAN]} parked cars; "
          f"{cars_n} cars moving on {lanes_n} lanes ({km:.0f} km); {len(fl)} flocks of pigeons, "
          f"{manifest['pigeons']['birds']} birds ({t3 - t0:.0f} s: pavements {t1 - t0:.0f}, traffic {t2 - t1:.0f}, "
          f"flocks {t3 - t2:.0f})")
    import walkers
    walkers.run(world, jobs)
    return manifest["people"]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[1])
    ap.add_argument("--world", default=cylinder.world_dir())
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4) // 4),
                    help="worker processes (default: a quarter of the logical CPUs; more than half is clamped)")
    ap.add_argument("--report", action="store_true")
    a = ap.parse_args()
    run(a.world, min(max(1, a.jobs), max(1, (os.cpu_count() or 2) // 2)), a.report)


if __name__ == "__main__":
    main()
