"""
paris_city.py  --  Procedural Haussmann-style city generator for Blender (4.x)

Map: 25.1 km (X, tiles seamlessly) x 32 km (Y, open ends with a 1 km green border).
A river helixes from one short edge to the other in 5 laps; boulevards bridge it,
minor streets stop at the quay.

Run in Blender's Text Editor, or:  blender --background --python paris_city.py

The full map is ~800 km^2 (roughly 375k buildings), so REGION controls how much geometry
is actually built. Hubs, boulevards and the river are always computed for the whole map
and are deterministic per SEED, so regions generated separately line up with each other.

    REGION = "river"            5 km window on the river at mid-length (default)
    REGION = (x0, y0, x1, y1)   explicit window in metres
    REGION = None               the entire map (very slow, very heavy)

Measured on the default seed: a 5.5 x 5 km region takes about 80 s and yields ~12.5k
buildings; the whole map is ~160x that area, so expect the better part of an hour and a
scene of roughly ten million triangles. Generating a few regions is usually the better move.

Output, inside a collection named "ParisCity":
    Chunk_XXX_YYY                    Empty per chunk (502 x 500 m)
      Chunk_XXX_YYY_Terrain          ground, river, islands, parks, roads, roundabouts
      Chunk_XXX_YYY_Buildings        Empty (LOD group parent)
        ..._Buildings_LOD0           full detail (courtyards + street passages)
        ..._Buildings_LOD1           solid prisms (hidden in viewport/render)
      Monument_NNN                   Empty on top of each roundabout platform
"""

import math
import os
import random
import sys
import time
import zlib

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cylinder  # noqa: E402
from cylinder import setting  # noqa: E402

try:
    import bpy
except ImportError:          # the geometry stages also run in plain CPython for testing
    bpy = None

# --------------------------------------------------------------------------- #
# CONFIG
# `setting`s can differ from cylinder to cylinder (cylinders/*.toml); the values here are the first's.
# --------------------------------------------------------------------------- #
SEED = setting("cylinder.seed", 7, 0, 2 ** 31)

MAP_W = 25100.0             # X, periodic: x and x + MAP_W are the same place
MAP_H = 32000.0             # Y, open ends
GREEN_BORDER = 1000.0       # green band along both 25.1 km edges (river passes through)
REGION = None            # "river" | None | (x0, y0, x1, y1)
REGION_SIZE = 5000.0        # size of the "river" sample window
WORK_MARGIN = 3000.0        # network context generated around the region (more with lakes: see LAKE_R)

CHUNK_X = 502.0             # 25100 / 502 = 50 chunks, so chunks tile with the map
CHUNK_Y = 500.0             # 32000 / 500 = 64 chunks
CYL_RADIUS = MAP_W / (2 * math.pi)   # 3,994.8 m; also the radius of the hemispherical end caps

# Mountains and end caps
# A hemispherical cap closes each end of the cylinder (the habitat is a gas-tank
# shape). A steep mountain range stands across each end in front of the cap: its foot
# is MOUNTAIN_DEPTH in from the end (the outer half of the green border), its front
# climbs from foothills to cliffs and a crest line MOUNTAIN_CREST further out (~850 m
# peaks within about 1 km of the green strip), and its back falls over MOUNTAIN_BACK
# until it passes under the cap ~1 km beyond the end. Behind the range the cap's bowl is
# empty, lined only by the cap. The terrain beyond the ends lives in END_ROWS extra
# chunk rows at each end (j < 0, j >= rows), enough to reach the cap's pole.
# The cap itself is built by the engine at load.
MOUNTAIN_DEPTH = GREEN_BORDER / 2
MOUNTAIN_CREST = 800.0          # foot to crest line, on average
MOUNTAIN_CREST_WANDER = 100.0   # the crest line wanders this far either way around the ring
MOUNTAIN_CREST_WAVELENGTH = 3000.0
MOUNTAIN_BACK = 855.0           # crest line to where the back's envelope reaches the floor
MOUNTAIN_FRONT_POWER = 1.8      # front envelope ~ (t / crest)^p: foothills, then cliffs
MOUNTAIN_HEIGHT = 850.0         # median crest, for the manifest (follows from the tuning below)
MOUNTAIN_GRID_Y = 12.5      # heightfield rows; columns follow the engine's ~23.9 m strips
MOUNTAIN_WAVELENGTH = 1600.0   # main ridge spacing
# Envelope scale at the crest and the valley-floor / crest fractions of it. Tuned on
# the default seed for a median crest of ~850 m (passes ~0.7 km, peaks ~1.1 km).
MOUNTAIN_ENVELOPE = 940.0
MOUNTAIN_FLOOR, MOUNTAIN_RELIEF = 0.50, 0.70
END_ROWS = int(math.ceil(CYL_RADIUS / CHUNK_Y))   # 8
GORGE_BANK = 8.0            # flat bank between the water and the gorge walls
GORGE_HEAD = 80.0           # beyond the end, the gorge closes over this much axial run

# Hubs / boulevards
# Hub spacing is 500 m / 1 km scaled by √2, which halves the roundabout density.
# _lattice_basis's lattice integers are scaled to match.
HUB_MIN_DIST = 707.0
HUB_NEAR_DIST = 1414.0
HUB_LINKS_WANTED = 5
HUB_LINKS_MIN = 3           # soft floor: 3 or 4 links is acceptable
CARDINAL_EXCLUSION = 20.0   # degrees
HUB_SWEEPS = 14             # random-walk sweeps over all hubs (more = less lattice-like)
HUB_JITTER = 78.0

# River
RIVER_LAPS = setting("river.laps", 5, -9, 9)    # complete laps round the cylinder between the two short edges;
                            # negative: the other way round
RIVER_START_X = setting("river.start_x", 4000.0, -1.0, MAP_W)   # where it meets the y = 0 edge. -1: wherever the
                            # strips' stations, ends and avenues are best clear of it (grid_city.place_river)
RIVER_DRIFT = setting("river.drift", 12000.0, -MAP_W, MAP_W)    # how much further round it leaves, laps apart
RIVER_MEANDER = setting("river.meander", 1.0, 0.0, 1.6)         # how far it swings about its helix
RIVER_END_TAPER = 3000.0    # meanders fade out over this much arc at each end
RIVER_STEP = 20.0           # centreline sampling
RIVER_W_MIN = setting("river.width_min", 50.0, 30.0, 300.0)
RIVER_W_MAX = setting("river.width_max", 300.0, 60.0, 450.0)
RIVER_ISLANDS = setting("river.islands", True)
ISLAND_WIDTH = 50.0         # middle 50 m where the river is widest
ISLAND_MIN_WIDTH = 0.9 * RIVER_W_MAX   # river width at which an island starts to appear
ISLAND_MIN_LENGTH = 120.0
RIVER_SETBACK = 12.0        # quay: nothing is built within this of the bank
# The water lies RIVER_DROP below the ground, in a channel with sloped concrete banks.
# The river's width is the water's: the banks rise outside it, inside the setback, 1 in
# RIVER_BANK_RUN / RIVER_DROP (27 degrees, which the player can climb), to a flat coping.
RIVER_DROP = 3.0
RIVER_BANK_RUN = 6.0        # horizontal run of the slope, water's edge to the top
RIVER_COPING = 0.8          # flat concrete edge at the top of the slope
RIVER_TUCK = 0.2            # the slope runs on this far (horizontally) under the water
CHANNEL_MARGIN = RIVER_BANK_RUN + RIVER_COPING   # water's edge to where the ground starts
CHANNEL_SKIRT = 0.06        # the concrete's outer edge turns down this far into the ground
QUAI_ROADS = True           # minor street following each bank (never crosses, only follows)
QUAI_STEP = 40.0
BRIDGE_HEIGHT = 6.0         # deck above the ground; the water is RIVER_DROP further down
BRIDGE_RAMP = 80.0          # the ramp starts this far from the bank (less by a close roundabout)
BRIDGE_GRADE_MAX = 0.12     # where a roundabout leaves less room the deck climbs at this
                            # grade and is still rising over the water
BRIDGE_EASE = 8.0           # half-length of the curves at the foot and the crest of a ramp
# Stonework. A bridge is a row of modules (tools/forma_bridges.py), each fitted to its place
# by a small stretch along the road and a shear to the ramp's grade.
BRIDGE_SPAN = 24.0          # nominal arch, pier to pier
BRIDGE_WALL = 12.0          # nominal length of a solid approach wall
BRIDGE_STONE_FROM = 0.35    # parapets start where the deck is a step above the ground
BRIDGE_ABUTMENT_FROM = 3.3  # the arches start where the deck is at least this high...
BRIDGE_QUAY_CLEAR = 22.0    # ...and far enough from the bank for the quay street to pass
BRIDGE_MODULES = ["span", "pier", "abutment", "wall", "pylon"]
MAX_BRIDGE_SPAN = 3.0 * RIVER_W_MAX     # boulevards that would graze the river for longer are dropped

# Lakes (lakes.py), each in a park of its own: no roundabout, boulevard or street comes near.
LAKE_COUNT = setting("lakes.count", 0, 0, 40)
LAKE_R = setting("lakes.radius", [250.0, 700.0], 120.0, 1000.0)     # mean radius, from the least to the most
LAKE_ROAD_CLEAR = 60.0      # m from a lake's water to a boulevard's middle, at least
LAKE_ISLANDS = setting("lakes.islands", 0.5, 0.0, 1.0)              # the share that have one
if LAKE_COUNT:
    WORK_MARGIN += 2.0 * max(LAKE_R)        # the park round a lake must fit in the window whole

# Roads
MAJOR_WIDTH = 30.0
MINOR_WIDTH = 8.0
CURB = 3.0
BLOCK_DEPTH = 90.0          # street edge to street edge: 3 + 40 + 4 (alley) + 40 + 3
STREET_PITCH = BLOCK_DEPTH + MINOR_WIDTH
MIN_BEND = 50.0
MAX_BEND_ANGLE = 60.0
STREET_END_MARGIN = 70.0
SUPERBLOCK_SPLIT_AREA = 1.2e6   # m²; larger superblocks are halved by a minor street

# Roundabouts / monuments
#   name, roadway radius, platform radius, share out of ROUNDABOUT_MULTIPLE
ROUNDABOUT_TYPES = [("S", 45.0, 15.0, 31),
                    ("M", 70.0, 40.0, 17),
                    ("L", 100.0, 70.0, 2)]
ROUNDABOUT_MULTIPLE = 50    # hub count is trimmed to a multiple of this so the ratio is exact
ROUNDABOUT_RADIUS = 45.0    # smallest type; used for hub placement clearance
PLATFORM_HEIGHT = 1.5
LARGE_MIN_SEPARATION = 2500.0
# What stands on the platforms is landmark_shapes.py's, placed as modules (landmarks.bin), not baked into the
# terrain: a bronze statue on a pedestal (S and M), a domed hall (L). Their reach and height, for what keeps
# clear of them (the pigeons, the lights, the backdrop's height map):
MONUMENT_S = (1.45, 5.3)    # radius, height
MONUMENT_M = (2.7, 10.1)
MONUMENT_L = (65.0, 40.0)   # the hall's drum, plus its pointed dome (105 m to the finial)

# Green zones
GREEN_ZONE_SHARE = setting("green.share", 0.075, 0.0, 0.6)    # fraction of superblocks left entirely as parkland, mid-map
GREEN_END_RAMP = setting("green.end_ramp", 3000.0, 1200.0, 14000.0)     # from this far from an end the share rises, until every
                            # superblock is parkland at the forest strip (GREEN_BORDER)

# Buildings
TALL = setting("city.tall", 0.0, -4.0, 4.0)     # over 0 the old city has more of its taller types (20-40 m), under 0 more of the lower
COURTYARD_THRESHOLD = 60.0
COURTYARD_WALL = 10.0
PASSAGE_WIDTH = 2.0
PASSAGE_HEIGHT = 3.0

# A BType's footprint is its *plot*: what the frontage walk packs side by side, tests for
# overlap and exports. The building stands this far inside its plot's sides and back
# (prototypes.built_footprint), so neighbours are twice this apart, wall to wall, and
# their cornices and balconies (up to 0.75 m out) clear each other. The street front
# stays on the building line. Changing it needs prototypes.py and forma_buildings.py
# rerun, not a new export: the plots, and so the placement, don't move.
BUILDING_INSET = 1.25

# Parks
PARK_CELL = 2.5
PARK_MIN_AREA = 500.0
PARK_OPENING = 5.0

# Z layering
# Ground and parks are one surface at Z_GROUND (pavement level: buildings stand on it).
# Every road - streets, boulevards, roundabout roadways - is cut out of it and laid
# ROAD_DEPTH lower, with a vertical curb along the cut. The river's channel is cut out too:
# water at Z_WATER between concrete slopes. Island tops stand a little above the ground;
# place_trees.py and hills.py tell them from the other green by that height.
Z_GROUND, Z_WATER, Z_ISLAND = 0.0, -RIVER_DROP, 0.15
Z_PARK = Z_GROUND
ROAD_DEPTH = 0.12
Z_ROAD = Z_GROUND - ROAD_DEPTH

COL_GROUND = (0.71, 0.70, 0.67)     # pavements and plots: light concrete (it was a brown, 0.60, 0.52, 0.39)
COL_BUILDING = (0.87, 0.81, 0.68)
COL_ROAD = (0.33, 0.33, 0.34)
COL_PARK = (0.30, 0.52, 0.20)
COL_PLATFORM = (0.78, 0.76, 0.72)
COL_WATER = (0.16, 0.27, 0.34)
MAT_GROUND, MAT_PARK, MAT_ROAD, MAT_PLATFORM, MAT_WATER, MAT_GOLD, MAT_MONUMENT = range(7)
MAT_BUILDING = 7
# What the walls are finished in. The engine gives every city block (buildings whose plots
# are within an alley of each other, src/world/facades.cpp) one of these, drawn by share.
# finish picks the surface pattern in fs_building.sc; trim is the dressed stone of the
# LOD0 models. The first is COL_BUILDING, the colour of anything without a block.
# Colours may pass 1: the column is overhead, so a wall gets only ~0.4-0.6 of its light,
# and plaster at 0.93 would look grey. vs_building.sc has room for twelve (world::k_max_facades).
FACADES = [
    dict(name="regolith", finish="regolith", share=0.30, color=COL_BUILDING, trim=(0.88, 0.84, 0.75)),
    dict(name="plaster", finish="plaster", share=0.27, color=(1.34, 1.32, 1.26), trim=(1.08, 1.06, 1.00)),
    dict(name="brick", finish="brick", share=0.25, color=(0.90, 0.39, 0.29), trim=(1.02, 0.96, 0.84)),
    dict(name="concrete", finish="concrete", share=0.18, color=(0.83, 0.83, 0.82), trim=(0.94, 0.94, 0.93)),
    # The factories' corrugated steel, each shed its own: these have a use, and shares apart.
    dict(name="galvanized", finish="steel", use="factory", share=0.40, color=(0.70, 0.74, 0.78), trim=(0.80, 0.79, 0.76)),
    dict(name="blue steel", finish="steel", use="factory", share=0.22, color=(0.38, 0.51, 0.64), trim=(0.80, 0.79, 0.76)),
    dict(name="red oxide", finish="steel", use="factory", share=0.20, color=(0.62, 0.30, 0.22), trim=(0.80, 0.79, 0.76)),
    dict(name="green steel", finish="steel", use="factory", share=0.18, color=(0.42, 0.55, 0.45), trim=(0.80, 0.79, 0.76)),
    # The skyscrapers' fins and ground storeys (their glass is tinted in fs_building's tower_strip):
    # pale limestone, white stone, silver and bronze metal.
    dict(name="limestone", finish="regolith", use="tower", share=0.30, color=(1.12, 1.08, 0.98), trim=(1.06, 1.02, 0.93)),
    dict(name="white stone", finish="plaster", use="tower", share=0.25, color=(1.36, 1.35, 1.32), trim=(1.12, 1.10, 1.05)),
    dict(name="silver", finish="concrete", use="tower", share=0.27, color=(0.86, 0.90, 0.95), trim=(0.92, 0.93, 0.94)),
    dict(name="bronze", finish="concrete", use="tower", share=0.18, color=(0.52, 0.42, 0.31), trim=(0.88, 0.84, 0.76)),
]
for _f, _share in zip(FACADES, setting("city.facades", [f["share"] for f in FACADES[:4]], 0.0, 1.0)):
    _f["share"] = _share        # of the old city's blocks: regolith, plaster, brick, concrete
MAT_CURB = 8
COL_CURB = (0.58, 0.57, 0.54)
MAT_MOUNTAIN = 9
COL_MOUNTAIN = (0.40, 0.43, 0.47)   # slate grey; vertices vary it by +/- 10%
MAT_BANK = 10
COL_BANK = (0.62, 0.62, 0.60)       # the river's banks; the engine draws cast concrete
# Their vertices carry the slab pattern instead of that colour (export_chunks marks them by
# alpha): how far along its RIVER_STEP section of bank a vertex is, and the section's own
# number. This is what a face without sections has: the middle of one of its slabs.
BANK_PLAIN = (0.125, 0.0, 0.0)
MAT_SHORE = 11
COL_SHORE = (0.72, 0.64, 0.48)      # the lakes' beaches: sand (lakes.py)
COL_BRIDGE = (0.98, 0.91, 0.76)     # the bridges' limestone (past the walls' beige: see FACADES)

COL_GOLD = (0.83, 0.66, 0.20)
COL_MONUMENT = (0.93, 0.91, 0.86)


# --------------------------------------------------------------------------- #
# 2D helpers (X is periodic: use wrapdx for any x difference)
# --------------------------------------------------------------------------- #
def sub(a, b): return (a[0] - b[0], a[1] - b[1])
def add(a, b): return (a[0] + b[0], a[1] + b[1])
def mul(a, s): return (a[0] * s, a[1] * s)
def dot(a, b): return a[0] * b[0] + a[1] * b[1]
def cross(a, b): return a[0] * b[1] - a[1] * b[0]
def length(a): return math.hypot(a[0], a[1])
def shift_x(p, dx): return (p[0] + dx, p[1])
def left(a): return (-a[1], a[0])


def wrapdx(dx):
    return dx - MAP_W * round(dx / MAP_W)


def wrap_near(x, ref):
    """The image of x (which may be many laps out, as river coordinates are) nearest ref."""
    return x - MAP_W * round((x - ref) / MAP_W)


def unit(a):
    l = length(a)
    return (a[0] / l, a[1] / l) if l > 1e-12 else (0.0, 0.0)


def poly_area(p):
    return 0.5 * sum(cross(p[i], p[(i + 1) % len(p)]) for i in range(len(p)))


def point_in_poly(p, poly):
    inside = False
    n = len(poly)
    for k in range(n):
        ax, ay = poly[k]
        bx, by = poly[(k + 1) % n]
        if (ay > p[1]) != (by > p[1]) and p[0] < ax + (p[1] - ay) / (by - ay) * (bx - ax):
            inside = not inside
    return inside


def bearing_ok(dx, dy):
    a = math.degrees(math.atan2(dy, dx)) % 90.0
    return CARDINAL_EXCLUSION < a < 90.0 - CARDINAL_EXCLUSION


def rect_poly(a, b, half):
    n = mul(left(unit(sub(b, a))), half)
    return [sub(a, n), sub(b, n), add(b, n), add(a, n)]


def circle_poly(c, r, n=16):
    return [(c[0] + r * math.cos(2 * math.pi * i / n), c[1] + r * math.sin(2 * math.pi * i / n))
            for i in range(n)]


def seg_intersect(p, p2, q, q2, eps=1e-9):
    r, s = sub(p2, p), sub(q2, q)
    den = cross(r, s)
    if abs(den) < eps:
        return None
    qp = sub(q, p)
    return cross(qp, s) / den, cross(qp, r) / den


def clip_segment(a, b, x0, y0, x1, y1):
    dx, dy = b[0] - a[0], b[1] - a[1]
    t0, t1 = 0.0, 1.0
    for p, q in ((-dx, a[0] - x0), (dx, x1 - a[0]), (-dy, a[1] - y0), (dy, y1 - a[1])):
        if abs(p) < 1e-12:
            if q < 0:
                return None
        else:
            t = q / p
            if p < 0:
                t0 = max(t0, t)
            else:
                t1 = min(t1, t)
    if t0 > t1 - 1e-9:
        return None
    return ((a[0] + t0 * dx, a[1] + t0 * dy), (a[0] + t1 * dx, a[1] + t1 * dy))


def convex_overlap(A, B, eps=0.05):
    for poly in (A, B):
        n = len(poly)
        for i in range(n):
            x1, y1 = poly[i]
            x2, y2 = poly[(i + 1) % n]
            ax, ay = y1 - y2, x2 - x1
            l = math.hypot(ax, ay)
            if l < 1e-9:
                continue
            ax, ay = ax / l, ay / l
            pa = [ax * x + ay * y for x, y in A]
            pb = [ax * x + ay * y for x, y in B]
            if max(pa) <= min(pb) + eps or max(pb) <= min(pa) + eps:
                return False
    return True


def sub_rng(*key):
    s = "|".join(f"{v:.1f}" if isinstance(v, float) else str(v) for v in key)
    return random.Random(zlib.crc32(s.encode()) ^ (SEED * 2654435761 & 0xFFFFFFFF))


class SpatialHash:
    def __init__(self, cell=100.0):
        self.cell = cell
        self.grid = {}
        self.polys = []
        self.boxes = []

    @staticmethod
    def bbox(poly):
        xs = [p[0] for p in poly]
        ys = [p[1] for p in poly]
        return min(xs), min(ys), max(xs), max(ys)

    def _cells(self, box):
        c = self.cell
        for i in range(int(math.floor(box[0] / c)), int(math.floor(box[2] / c)) + 1):
            for j in range(int(math.floor(box[1] / c)), int(math.floor(box[3] / c)) + 1):
                yield i, j

    def add(self, poly):
        box = self.bbox(poly)
        idx = len(self.polys)
        self.polys.append(poly)
        self.boxes.append(box)
        for k in self._cells(box):
            self.grid.setdefault(k, []).append(idx)

    def hits(self, poly):
        box = self.bbox(poly)
        seen = set()
        for k in self._cells(box):
            for idx in self.grid.get(k, ()):
                if idx in seen:
                    continue
                seen.add(idx)
                b = self.boxes[idx]
                if b[0] >= box[2] or b[2] <= box[0] or b[1] >= box[3] or b[3] <= box[1]:
                    continue
                if convex_overlap(poly, self.polys[idx]):
                    return True
        return False


# --------------------------------------------------------------------------- #
# RIVER
# --------------------------------------------------------------------------- #
class River:
    """Helical centreline: enters at (start_x, 0), leaves `drift` further round at MAP_H,
    and makes exactly RIVER_LAPS crossings of the x seam on the way. Meanders are applied
    perpendicular to that base direction, so they read as meanders whatever the drift angle.
    Width varies 50-300 m; where it is widest a tapered island takes the middle 50 m."""

    def __init__(self, rng, start_x=RIVER_START_X, drift=RIVER_DRIFT):
        self.lakes = []             # lakes.Lake: water as well, for signed() and whatever asks that
        drift = RIVER_LAPS * MAP_W + drift
        base_len = math.hypot(drift, MAP_H)
        ux, uy = drift / base_len, MAP_H / base_len       # along the helix
        nx, ny = -uy, ux                                  # perpendicular to it
        t = np.arange(0.0, base_len, 10.0)

        env = np.clip(np.minimum(t, base_len - t) / RIVER_END_TAPER, 0.0, 1.0)
        env = env * env * (3 - 2 * env)                   # meanders vanish at both mouths
        meanders = [(amp * RIVER_MEANDER, lam, rng.uniform(0, 2 * np.pi))
                    for amp, lam in ((620.0, 7300.0), (260.0, 2600.0), (95.0, 880.0), (40.0, 360.0))]

        w = np.zeros_like(t)
        for amp, lam in ((1.0, 5200.0), (0.55, 1700.0), (0.3, 640.0)):
            w = w + amp * np.sin(2 * np.pi * t / lam + rng.uniform(0, 2 * np.pi))
        w = (w - w.min()) / max(1e-6, float(w.max() - w.min()))
        w = RIVER_W_MIN + (RIVER_W_MAX - RIVER_W_MIN) * w

        # A bank offset by more than the bend radius folds over itself (bow-tie water
        # quads, holes in the occupancy raster). Where the river is wide, damp the short
        # meanders so the worst-case curvature, every term peaking at once, stays under
        # 1 / (half-width + setback + margin). Narrow stretches keep the full wiggle.
        def kappa(terms):
            return sum(amp * (2 * np.pi / lam) ** 2 for amp, lam, _ in terms)
        long_m = [m for m in meanders if m[1] >= 2000.0]
        short_m = [m for m in meanders if m[1] < 2000.0]
        k_ok = 1.0 / (w / 2.0 + RIVER_SETBACK + 10.0)
        if kappa(long_m) > 0.95 * k_ok.min():
            sys.exit(f"{cylinder.PATH}: a river {RIVER_W_MAX:.0f} m wide can't meander that much: its bends would fold")
        damp = np.clip((k_ok - kappa(long_m)) / max(1e-12, kappa(short_m)), 0.0, 1.0)
        off = np.zeros_like(t)
        for amp, lam, ph in meanders:
            a = amp * damp if lam < 2000.0 else amp
            off = off + a * env * np.sin(2 * np.pi * t / lam + ph)
        xs = start_x + ux * t + nx * off
        ys = uy * t + ny * off

        seg = np.hypot(np.diff(xs), np.diff(ys))          # resample at uniform arclength
        s = np.concatenate([[0.0], np.cumsum(seg)])
        su = np.append(np.arange(0.0, s[-1], RIVER_STEP), s[-1])   # keep the exact mouth
        self.x = np.interp(su, s, xs)
        y = np.interp(su, s, ys)
        # Metres of it that a bend would take past an end, where it is held to the map's edge instead. A river of
        # many laps runs nearly along the ends, so its meanders can.
        self.over = RIVER_STEP * int(np.count_nonzero((y < -1.0) | (y > MAP_H + 1.0)))
        self.y = np.clip(y, 0.0, MAP_H)
        self.w = np.interp(su, s, w)

        f = np.clip((self.w - ISLAND_MIN_WIDTH) / (RIVER_W_MAX - ISLAND_MIN_WIDTH), 0.0, 1.0)
        self.ih = (ISLAND_WIDTH / 2.0) * (f * f * (3 - 2 * f)) * (1.0 if RIVER_ISLANDS else 0.0)    # smooth taper
        self._drop_short_islands()

        tx, ty = np.gradient(self.x), np.gradient(self.y)
        tl = np.hypot(tx, ty)
        self.nx, self.ny = -ty / tl, tx / tl
        self._banks = None                                # bank_crossings' edge segments

        # nearest() searches one cell around the query, so a cell must cover the widest
        # half-width plus the farthest bank distance anyone asks about (~250 m).
        self.cell = RIVER_W_MAX / 2.0 + 250.0
        self.ncx = int(math.ceil(MAP_W / self.cell))
        self.grid = {}
        self._near = {}                                   # nearest()'s samples around each cell
        for i, (px, py) in enumerate(zip(self.x % MAP_W, self.y)):
            self.grid.setdefault((int(px // self.cell) % self.ncx,
                                  int(py // self.cell)), []).append(i)

    def _drop_short_islands(self):
        on = self.ih > 0.5
        i = 0
        while i < len(on):
            if on[i]:
                j = i
                while j < len(on) and on[j]:
                    j += 1
                if (j - i) * RIVER_STEP < ISLAND_MIN_LENGTH:
                    self.ih[i:j] = 0.0
                i = j
            else:
                i += 1

    def nearest(self, p):
        """(distance to the centreline, sample index), periodic in X."""
        cx = int((p[0] % MAP_W) // self.cell)
        cy = int(p[1] // self.cell)
        near = self._near.get((cx, cy))
        if near is None:
            k = [k for i in range(cx - 1, cx + 2) for j in range(cy - 1, cy + 2)
                 for k in self.grid.get((i % self.ncx, j), ())]
            near = self._near[(cx, cy)] = (k, self.x[k], self.y[k]) if k else ((), None, None)
        idx, x, y = near
        if not idx:
            return 1e18, -1
        dx = p[0] - x
        dx = dx - MAP_W * np.round(dx / MAP_W)
        dy = p[1] - y
        k = idx[int(np.argmin(dx * dx + dy * dy))]
        return math.hypot(wrapdx(p[0] - self.x[k]), p[1] - self.y[k]), k

    def signed(self, p):
        """Distance outside the bank; negative means in the water (or on an island)."""
        d, k = self.nearest(p)
        d = 1e6 if k < 0 else d - self.w[k] / 2.0
        return min([d] + [lake.signed(p) for lake in self.lakes]) if self.lakes else d

    def in_lake(self, a, b, clear):
        """Whether the straight road a -> b comes within `clear` of a lake."""
        return any(lake.near(a, b, clear) for lake in self.lakes)

    def blocks(self, p, extra=RIVER_SETBACK):
        return self.signed(p) < extra

    def bank_points(self, i, half):
        c = (float(self.x[i]), float(self.y[i]))
        n = (float(self.nx[i]), float(self.ny[i]))
        return sub(c, mul(n, half)), add(c, mul(n, half))

    def bank_crossings(self, a, b):
        """Where the straight line a -> b crosses the water's edges: sorted (metres from a,
        sine of the angle between the line and the bank). Islands don't count."""
        if self._banks is None:
            parts = []
            for sg in (-1.0, 1.0):
                x, y = self.x + sg * self.nx * self.w / 2, self.y + sg * self.ny * self.w / 2
                lap = np.floor(x[:-1] / MAP_W) * MAP_W
                parts.append((x[:-1] - lap, y[:-1], np.diff(x), np.diff(y)))
            self._banks = [np.concatenate(c) for c in zip(*parts)]
        bx, by, dx, dy = self._banks
        L, t = math.dist(a, b), unit(sub(b, a))
        out = []
        den = t[0] * dy - t[1] * dx
        den = np.where(np.abs(den) < 1e-12, 1e-12, den)
        for sh in (-MAP_W, 0.0, MAP_W):
            px, py = bx + sh - a[0], by - a[1]
            s = (px * dy - py * dx) / den
            u = (px * t[1] - py * t[0]) / den
            for k in np.nonzero((u >= 0) & (u < 1) & (s >= 0) & (s <= L))[0]:
                out.append((float(s[k]), abs(float(den[k])) / math.hypot(dx[k], dy[k])))
        return sorted(out)


# --------------------------------------------------------------------------- #
# HUBS  (sheared lattice on the X-cylinder, then a constraint-preserving walk)
# --------------------------------------------------------------------------- #
def _lattice_basis(rng):
    """Bases whose integer span contains (MAP_W, 0), so the layout tiles in X."""
    for _ in range(200):
        nn = rng.choice([13, 14])
        mm = rng.choice([18, 19])
        L = 2 * MAP_W / (nn * (1 + math.sqrt(3)))
        d = math.sqrt(2) * nn * L / (2 * mm)
        e1 = (d / math.sqrt(2), -d / math.sqrt(2))
        e2 = (L * math.cos(math.radians(30)), L * math.sin(math.radians(30)))
        k = rng.uniform(-0.05, 0.05)
        sy = rng.uniform(0.97, 1.03)
        e1 = (e1[0] + k * e1[1] * sy, e1[1] * sy)
        e2 = (e2[0] + k * e2[1] * sy, e2[1] * sy)
        ok, links = True, 0
        for i in range(-3, 4):
            for j in range(-3, 4):
                if i == j == 0:
                    continue
                v = add(mul(e1, i), mul(e2, j))
                l = length(v)
                if l < HUB_MIN_DIST + 3:
                    ok = False
                elif l <= HUB_NEAR_DIST:
                    if bearing_ok(v[0], v[1]):
                        links += 1
                    else:
                        ok = False
        if ok and links >= HUB_LINKS_WANTED:
            return e1, e2
    raise RuntimeError("no valid lattice basis found")


def generate_hubs(rng, river):
    e1, e2 = _lattice_basis(rng)
    det = cross(e1, e2)
    ylo, yhi = GREEN_BORDER + 80.0, MAP_H - GREEN_BORDER - 80.0
    idx = [(cross(c, e2) / det, cross(e1, c) / det)
           for c in ((0, ylo), (MAP_W, ylo), (0, yhi), (MAP_W, yhi))]
    i0 = int(min(a for a, _ in idx)) - 2
    i1 = int(max(a for a, _ in idx)) + 2
    j0 = int(min(b for _, b in idx)) - 2
    j1 = int(max(b for _, b in idx)) + 2
    seen, pts = set(), []
    for i in range(i0, i1 + 1):
        for j in range(j0, j1 + 1):
            p = add(mul(e1, i), mul(e2, j))
            if not (ylo <= p[1] <= yhi):
                continue
            q = (p[0] % MAP_W, p[1])
            key = (round(q[0] / 5), round(q[1] / 5))
            if key in seen:
                continue
            seen.add(key)
            pts.append([q[0], q[1]])

    ncx = int(MAP_W // HUB_NEAR_DIST)    # cells at least one link long
    cw = MAP_W / ncx
    grid = {}

    def cell(p):
        return int(p[0] // cw) % ncx, int(p[1] // cw)

    for i, p in enumerate(pts):
        grid.setdefault(cell(p), []).append(i)

    def neighbours(p, skip=-1):
        ci, cj = cell(p)
        out = []
        for a in range(ci - 1, ci + 2):
            for b in range(cj - 1, cj + 2):
                for k in grid.get((a % ncx, b), ()):
                    if k != skip:
                        out.append(k)
        return out

    def cost(i, pos=None):
        p = pos if pos is not None else pts[i]
        c, e = 0, 0.0
        for j in neighbours(p, i):
            dx, dy = wrapdx(p[0] - pts[j][0]), p[1] - pts[j][1]
            d = math.hypot(dx, dy)
            if d < HUB_MIN_DIST:
                e += (HUB_MIN_DIST - d) ** 2 / 200.0
            if d <= HUB_NEAR_DIST and bearing_ok(dx, dy):
                c += 1
        e += 40.0 * max(0, HUB_LINKS_MIN - c) + 4.0 * max(0, HUB_LINKS_WANTED - c)
        clearance = river.signed(p) - (ROUNDABOUT_RADIUS + 30.0)
        if clearance < 0:
            e += 2.0 * (-clearance)
        return e

    walk = random.Random(SEED * 7919 + 13)
    for _ in range(HUB_SWEEPS):
        order = list(range(len(pts)))
        walk.shuffle(order)
        for i in order:
            old = list(pts[i])
            new = [(old[0] + walk.gauss(0, HUB_JITTER)) % MAP_W,
                   min(yhi, max(ylo, old[1] + walk.gauss(0, HUB_JITTER)))]
            if any(math.hypot(wrapdx(new[0] - pts[j][0]), new[1] - pts[j][1]) < HUB_MIN_DIST
                   for j in neighbours(new, i)):
                continue                      # 500 m separation is a hard rule
            affected = set(neighbours(old, i)) | set(neighbours(new, i)) | {i}
            before = sum(cost(k) for k in affected)
            oc = cell(old)
            grid[oc].remove(i)
            pts[i] = new
            grid.setdefault(cell(new), []).append(i)
            if sum(cost(k) for k in affected) > before:
                grid[cell(new)].remove(i)
                pts[i] = old
                grid.setdefault(oc, []).append(i)

    return [tuple(p) for p in pts if river.signed(p) > ROUNDABOUT_RADIUS + 10.0]


def water_span(river, a, b):
    """Metres of a straight segment that lie in the water."""
    L = math.dist(a, b)
    if L < 1e-6:
        return 0.0
    t = unit(sub(b, a))
    if min(river.signed(a), river.signed(b),
           river.signed(add(a, mul(t, L / 2)))) > 600.0:
        return 0.0
    n = max(2, int(L / 15.0))
    inside = sum(1 for k in range(n + 1)
                 if river.signed(add(a, mul(t, L * k / n))) < 0.0)
    return inside * L / n


def build_edges(hubs, banned=()):
    ncx = int(MAP_W // HUB_NEAR_DIST)    # cells at least one link long
    cw = MAP_W / ncx
    grid = {}
    for i, p in enumerate(hubs):
        grid.setdefault((int(p[0] // cw) % ncx, int(p[1] // cw)), []).append(i)
    edges, counts = set(), []
    for i, p in enumerate(hubs):
        ci, cj = int(p[0] // cw) % ncx, int(p[1] // cw)
        cand = []
        for a in range(ci - 1, ci + 2):
            for b in range(cj - 1, cj + 2):
                for j in grid.get((a % ncx, b), ()):
                    if j == i:
                        continue
                    dx, dy = wrapdx(hubs[j][0] - p[0]), hubs[j][1] - p[1]
                    d = math.hypot(dx, dy)
                    if d <= HUB_NEAR_DIST and bearing_ok(dx, dy):
                        cand.append((d, j))
        cand.sort()
        cand = [(d, j) for d, j in cand if (min(i, j), max(i, j)) not in banned]
        counts.append(min(len(cand), HUB_LINKS_WANTED))
        for _, j in cand[:HUB_LINKS_WANTED]:
            edges.add((min(i, j), max(i, j)))
    return sorted(edges), counts


def finalize_network(hubs, river):
    """Cull unbridgeable boulevards and under-connected hubs, trim the hub count to a
    multiple of ROUNDABOUT_MULTIPLE, then size every roundabout. Shared by the generator
    and the whole-map preview so both see the same network."""
    # Under-connected hubs are culled until none remain, and only then is the count
    # trimmed. Trimming inside the cull loop wastes up to ROUNDABOUT_MULTIPLE - 1 hubs
    # per pass, because each trim can leave a neighbour short and restart the cascade.
    # Trim candidates are hubs whose loss leaves every neighbour at or above the floor,
    # picked one at a time so two picks can't both draw down a shared neighbour.
    while True:
        long_bridge = {e for e in build_edges(hubs)[0]
                       if water_span(river, *edge_segment(hubs, e)) > MAX_BRIDGE_SPAN
                       or river.in_lake(*edge_segment(hubs, e), LAKE_ROAD_CLEAR)}
        edges, counts = build_edges(hubs, banned=long_bridge)
        drop = {i for i, c in enumerate(counts) if c < HUB_LINKS_MIN}
        if not drop:
            extra = len(hubs) % ROUNDABOUT_MULTIPLE
            if not extra:
                break
            adj = [[] for _ in hubs]
            for a, b in edges:
                adj[a].append(b)
                adj[b].append(a)
            left = list(counts)
            rank = sorted((c, round(hubs[i][0], 1), round(hubs[i][1], 1), i)
                          for i, c in enumerate(counts))
            drop = set()
            for *_, i in rank:
                if len(drop) == extra:
                    break
                if any(left[j] <= HUB_LINKS_MIN for j in adj[i] if j not in drop):
                    continue
                drop.add(i)
                for j in adj[i]:
                    left[j] -= 1
            for *_, i in rank:              # nothing safe left: fall back to weakest
                if len(drop) == extra:
                    break
                drop.add(i)
        hubs = [h for i, h in enumerate(hubs) if i not in drop]
    return hubs, edges, counts, assign_roundabout_sizes(hubs, river), len(long_bridge)


def assign_roundabout_sizes(hubs, river):
    """Deterministic S/M/L assignment in exactly the configured ratio. Larger types need
    room from the water, and the large ones are spread out rather than clustered."""
    n = len(hubs)
    per = n // ROUNDABOUT_MULTIPLE
    want = [per * share for _, _, _, share in ROUNDABOUT_TYPES]
    want[0] = n - want[1] - want[2]                     # remainder goes to the small type
    rng = sub_rng("roundabout-sizes", n)
    order = list(range(n))
    rng.shuffle(order)
    sizes = [0] * n
    taken = []
    for t in (2, 1):                                    # large first, then medium
        _, road_r, _, _ = ROUNDABOUT_TYPES[t]
        need = want[t]
        sep = LARGE_MIN_SEPARATION if t == 2 else 0.0
        while need > 0:
            for i in order:
                if need == 0:
                    break
                if sizes[i] != 0 or river.signed(hubs[i]) < road_r + 20.0:
                    continue
                if sep > 0 and any(math.hypot(wrapdx(hubs[i][0] - hubs[j][0]),
                                              hubs[i][1] - hubs[j][1]) < sep for j in taken):
                    continue
                sizes[i] = t
                need -= 1
                if t == 2:
                    taken.append(i)
            if sep > 0:
                sep *= 0.6                              # relax until the quota is met
                if sep < 200:
                    sep = 0.0
            elif need > 0:
                break                                   # no room left near the water
    return sizes


def hub_radius(sizes, i):
    return ROUNDABOUT_TYPES[sizes[i]][1]


def edge_segment(hubs, e):
    a, b = hubs[e[0]], hubs[e[1]]
    return a, (a[0] + wrapdx(b[0] - a[0]), b[1])


# --------------------------------------------------------------------------- #
# BRIDGES
# --------------------------------------------------------------------------- #
class Bridge:
    """One boulevard's crossing of the river, planned along the boulevard: s is metres from
    its first hub, whatever chunk or tile asks, so every tile builds the same bridge.

    The deck climbs from the road's level to BRIDGE_HEIGHT over a ramp on each side and
    runs level between. It is at the ground by the edge of either roundabout; where that
    is too close to the bank, it climbs at BRIDGE_GRADE_MAX and tops out over the water.

    nodes: where the deck bends. Between two of them it is straight, and so are the
           modules, which end at nodes: parapet and roadway stay together.
    modules: (type, s of its middle, z of the deck there, stretch, slope, turned round)."""

    def __init__(self, a, b, road_a, road_b, crossings, river):
        self.a = a
        self.length = math.dist(a, b)
        self.t = unit(sub(b, a))
        (s0, sin0), (s1, sin1) = crossings[0], crossings[-1]
        self.bank0, self.bank1 = s0, s1
        lo, self.grade0 = self._ramp(river, s0, sin0, road_a, -1.0)
        hi, self.grade1 = self._ramp(river, s1, sin1, self.length - road_b, 1.0)
        self.foot0, self.foot1 = lo, hi
        s_mid = (s0 + s1) / 2
        self.start, self.end = lo - BRIDGE_EASE, hi + BRIDGE_EASE     # deck at road level here

        # Solve for the stations the stonework hangs on, on each side's rising ramp.
        ground = [self._station(Z_GROUND, self.start, s_mid), self._station(Z_GROUND, self.end, s_mid)]
        stone = [self._station(BRIDGE_STONE_FROM, self.start, s_mid),
                 self._station(BRIDGE_STONE_FROM, self.end, s_mid)]
        self.stone0, self.stone1 = stone
        u0 = self._abutment(s0, sin0, stone[0], s_mid, 1.0)
        u1 = self._abutment(s1, sin1, stone[1], s_mid, -1.0)
        self.abut0, self.abut1 = u0, u1

        nodes = []
        for s_from, s_to in ((self.start, ground[0]), (ground[0], stone[0])):
            nodes += self._split(s_from, s_to, 6.0)[:-1]
        self.modules = []
        n_wall = 0 if u0 == stone[0] else max(1, round((u0 - stone[0]) / BRIDGE_WALL))
        walls0 = self._row(stone[0], u0, n_wall)
        n_span = max(1, round((u1 - u0) / BRIDGE_SPAN))
        spans = self._row(u0, u1, n_span)
        n_wall = 0 if u1 == stone[1] else max(1, round((stone[1] - u1) / BRIDGE_WALL))
        walls1 = self._row(u1, stone[1], n_wall)
        for row, kind, nominal in ((walls0, "wall", BRIDGE_WALL), (spans, "span", BRIDGE_SPAN),
                                   (walls1, "wall", BRIDGE_WALL)):
            for sa, sb in zip(row, row[1:]):
                za, zb = self.z(sa), self.z(sb)
                self._add(kind, (sa + sb) / 2, (za + zb) / 2, (sb - sa) / nominal, (zb - za) / (sb - sa))
        for s in spans[1:-1]:
            self._add("pier", s)
        self._add("abutment", u0)
        self._add("abutment", u1, turned=True)
        if len(walls0) > 1:
            self._add("pylon", stone[0])
        if len(walls1) > 1:
            self._add("pylon", stone[1], turned=True)
        nodes += walls0[:-1] + spans[:-1] + walls1
        for s_from, s_to in ((stone[1], ground[1]), (ground[1], self.end)):
            nodes += self._split(s_from, s_to, 6.0)[1:]
        self.nodes = [(s, self.z(s)) for s in nodes]

    @staticmethod
    def _split(sa, sb, step):
        n = max(1, math.ceil((sb - sa) / step))
        return [sa + (sb - sa) * k / n for k in range(n + 1)]

    @staticmethod
    def _row(sa, sb, n):
        return [sa + (sb - sa) * k / n for k in range(n + 1)] if n else [sa]

    def _add(self, kind, s, z=None, stretch=1.0, slope=0.0, turned=False):
        self.modules.append((kind, s, self.z(s) if z is None else z, stretch, slope, turned))

    def _ramp(self, river, bank, sin_a, road_edge, out):
        """(foot, grade) of one side's ramp; `out` is the way from the bank to the hub."""
        room = (road_edge - bank) * out - BRIDGE_EASE / 2
        run = BRIDGE_RAMP / max(sin_a, 0.35)          # BRIDGE_RAMP measured square to the bank
        # On a very oblique approach the river stays close beside the road: hold the deck
        # up until the whole width of the road is clear of the channel.
        clear = MAJOR_WIDTH / 2 * math.sqrt(1.0 - min(1.0, sin_a) ** 2) + CHANNEL_MARGIN + 1.0
        while run < room and river.signed(self.at(bank + out * run)) < clear:
            run += 10.0
        run = max(min(run, room), 1.0)
        return bank + out * run, min(BRIDGE_GRADE_MAX, (BRIDGE_HEIGHT - Z_ROAD) / run)

    def _raw(self, s):
        return min(BRIDGE_HEIGHT - Z_ROAD, max(0.0, self.grade0 * (s - self.foot0)),
                   max(0.0, self.grade1 * (self.foot1 - s)))

    def z(self, s):
        """Deck height: the ramps and the level, averaged over BRIDGE_EASE either way, which
        rounds the bends into parabolas."""
        n = 32
        return Z_ROAD + sum(self._raw(s + BRIDGE_EASE * (2.0 * k / n - 1.0)) * (0.5 if k in (0, n) else 1.0)
                            for k in range(n + 1)) / n

    def _station(self, z, s_low, s_high):
        """Where the deck passes height z between s_low (below it) and s_high (above)."""
        for _ in range(40):
            m = (s_low + s_high) / 2
            if self.z(m) < z:
                s_low = m
            else:
                s_high = m
        return s_high

    def _abutment(self, bank, sin_a, stone, s_mid, inward):
        """Where the solid approach ends and the arches begin. Square to the river it stands
        just behind the quay street; crossing at an angle, further back, so that its near
        corner clears the street too. Never where the deck is too low to pass under."""
        sin_a = max(sin_a, 0.35)
        back = BRIDGE_QUAY_CLEAR + MAJOR_WIDTH / 2 * math.sqrt(1.0 - min(1.0, sin_a) ** 2)
        s = bank - inward * back / sin_a
        if self.z(s) < BRIDGE_ABUTMENT_FROM and self.z(s_mid) > BRIDGE_ABUTMENT_FROM:
            s = self._station(BRIDGE_ABUTMENT_FROM, s, s_mid)
        top = bank - inward * CHANNEL_MARGIN / sin_a       # the slope's top: go no further
        s = min(s, top) if inward > 0 else max(s, top)
        # An approach wall shorter than this isn't worth having: arches from the start.
        return stone if (s - stone) * inward < BRIDGE_WALL / 3 else s

    def at(self, s):
        return add(self.a, mul(self.t, s))


# --------------------------------------------------------------------------- #
# PLANAR ARRANGEMENT -> SUPERBLOCKS
# --------------------------------------------------------------------------- #
def build_faces(segments):
    """segments: [(a, b, road_id)], road_id < 0 = boundary. Returns [(pts CCW, [rid])]."""
    cell = 1000.0
    buckets = {}
    for i, (a, b, _) in enumerate(segments):
        x0, x1 = sorted((a[0], b[0]))
        y0, y1 = sorted((a[1], b[1]))
        for ci in range(int(x0 // cell), int(x1 // cell) + 1):
            for cj in range(int(y0 // cell), int(y1 // cell) + 1):
                buckets.setdefault((ci, cj), []).append(i)
    pairs = set()
    for ids in buckets.values():
        for a_ in range(len(ids)):
            for b_ in range(a_ + 1, len(ids)):
                pairs.add((ids[a_], ids[b_]))

    params = [[0.0, 1.0] for _ in segments]
    for i, j in pairs:
        a, b, _ = segments[i]
        c, d, _ = segments[j]
        r = seg_intersect(a, b, c, d)
        if r is None:
            continue
        t, u = r
        if -1e-6 <= t <= 1 + 1e-6 and -1e-6 <= u <= 1 + 1e-6:
            params[i].append(min(max(t, 0.0), 1.0))
            params[j].append(min(max(u, 0.0), 1.0))

    nodes, node_of = [], {}

    def node_id(p):
        k = (round(p[0] * 20), round(p[1] * 20))
        if k not in node_of:
            node_of[k] = len(nodes)
            nodes.append(p)
        return node_of[k]

    half = {}
    for (a, b, rid), ts in zip(segments, params):
        ts = sorted(set(round(t, 9) for t in ts))
        ids = [node_id((a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]))) for t in ts]
        for u, v in zip(ids, ids[1:]):
            if u != v:
                half[(u, v)] = rid
                half[(v, u)] = rid

    out = {}
    for (u, v) in half:
        out.setdefault(u, []).append(v)
    for u in out:
        pu = nodes[u]
        out[u].sort(key=lambda w: math.atan2(nodes[w][1] - pu[1], nodes[w][0] - pu[0]))

    used, faces = set(), []
    for start in half:
        if start in used:
            continue
        loop, e = [], start
        while e not in used:
            used.add(e)
            loop.append(e)
            u, v = e
            nb = out[v]
            e = (v, nb[nb.index(u) - 1])
        pts = [nodes[a] for a, _ in loop]
        if len(pts) >= 3 and poly_area(pts) > 1.0:
            faces.append((pts, [half[x] for x in loop]))
    return faces


# --------------------------------------------------------------------------- #
# MINOR STREETS
# --------------------------------------------------------------------------- #
class GreenZones:
    """Superblocks set aside as parkland: no minor streets, no buildings on their frontage."""

    def __init__(self, faces):
        self.cell = 500.0
        self.grid = {}
        self.polys = []
        for pts in faces:
            idx = len(self.polys)
            self.polys.append(pts)
            xs = [p[0] for p in pts]
            ys = [p[1] for p in pts]
            for i in range(int(min(xs) // self.cell), int(max(xs) // self.cell) + 1):
                for j in range(int(min(ys) // self.cell), int(max(ys) // self.cell) + 1):
                    self.grid.setdefault((i, j), []).append(idx)

    def contains(self, p):
        return any(point_in_poly(p, self.polys[idx])
                   for idx in self.grid.get((int(p[0] // self.cell), int(p[1] // self.cell)), ()))


def green_share(y):
    """Share of superblocks set aside as parkland at axial position y: GREEN_ZONE_SHARE
    mid-map, rising smoothly over the last GREEN_END_RAMP before each end to all of
    them at the forest strip, so the city gives way to parkland and then forest."""
    d = min(y, MAP_H - y)
    t = min(1.0, max(0.0, (GREEN_END_RAMP - d) / (GREEN_END_RAMP - GREEN_BORDER)))
    return GREEN_ZONE_SHARE + (1.0 - GREEN_ZONE_SHARE) * t * t * (3.0 - 2.0 * t)


def is_green_face(pts, river=None):
    if river is not None and any(lake.within(pts) for lake in river.lakes):
        return True                 # a lake's own park
    cx = sum(p[0] for p in pts) / len(pts)
    cy = sum(p[1] for p in pts) / len(pts)
    # The same draw as ever, against a share that rises toward the ends: superblocks
    # mid-map are chosen exactly as before.
    return sub_rng("green-zone", round(cx % MAP_W, 1), round(cy, 1)).random() < green_share(cy)


def ray_face(p, d, pts):
    best = None
    n = len(pts)
    for i in range(n):
        r = seg_intersect(p, add(p, d), pts[i], pts[(i + 1) % n])
        if r is None:
            continue
        t, u = r
        if t > 1e-3 and -1e-9 <= u <= 1 + 1e-9 and (best is None or t < best[0]):
            best = (t, i)
    return best


def segs_cross(a, b, c, d):
    r = seg_intersect(a, b, c, d)
    return r is not None and 1e-6 < r[0] < 1 - 1e-6 and 1e-6 < r[1] < 1 - 1e-6


def cut_at_obstacles(line, river, discs=()):
    """Minor streets never bridge and never cross a roundabout: truncate them. A street
    cut by the river resumes on the far bank (that piece starts at the quay), so land
    beyond the river still gets streets. Returns the pieces, each a polyline."""
    def in_disc(p):
        return any(math.hypot(wrapdx(p[0] - c[0]), p[1] - c[1]) < r for c, r in discs)

    if river.blocks(line[0]) or in_disc(line[0]):
        return []
    pieces, out = [], [line[0]]     # out is None while crossing the river
    for a, b in zip(line, line[1:]):
        L = math.dist(a, b)
        steps = max(1, int(L / 10.0))
        t = unit(sub(b, a))
        for k in range(1, steps + 1):
            p = add(a, mul(t, L * k / steps))
            wet = river.blocks(p)
            if out is not None and (wet or in_disc(p)):
                hit = add(a, mul(t, max(0.0, L * (k - 1) / steps - 10.0)))
                if math.dist(out[-1], hit) > 30.0:
                    out.append(hit)
                if len(out) > 1:
                    pieces.append(out)
                if not wet:
                    return pieces               # roundabout: the street ends here
                out = None
            elif out is None and not wet:
                if in_disc(p):
                    return pieces
                out = [p]
        if out is not None and math.dist(out[-1], b) > 1e-6:
            out.append(b)
    if out is not None and len(out) > 1:
        pieces.append(out)
    return pieces


def build_quais(river, box):
    """A minor street along each bank, so the riverside gets frontage instead of dead ends."""
    off = RIVER_SETBACK + MINOR_WIDTH / 2 + 1.0
    step = max(1, int(QUAI_STEP / RIVER_STEP))
    ref = (box[0] + box[2]) / 2
    out = []
    for side in (0, 1):
        for sh in (-MAP_W, 0.0, MAP_W):
            run = []
            for i in range(0, len(river.x), step):
                p = river.bank_points(i, river.w[i] / 2 + off)[side]
                p = (wrap_near(p[0], ref) + sh, p[1])
                inside = (box[0] - 250 < p[0] < box[2] + 250 and box[1] - 250 < p[1] < box[3] + 250
                          and GREEN_BORDER < p[1] < MAP_H - GREEN_BORDER)
                if inside:
                    run.append(p)
                elif run:
                    if len(run) > 2:
                        out.append(run)
                    run = []
            if len(run) > 2:
                out.append(run)
    return out


def streets_for_face(face, river, discs=()):
    pts, rids = face
    n = len(pts)
    sides, start = [], 0
    while start < n and rids[start] == rids[start - 1]:
        start += 1
    start %= n
    cur = [start]
    for k in range(1, n):
        i = (start + k) % n
        if rids[i] == rids[cur[-1]]:
            cur.append(i)
        else:
            sides.append(cur)
            cur = [i]
    sides.append(cur)
    cand = [s for s in sides if rids[s[0]] >= 0]
    if not cand:
        return []
    spine = max(cand, key=lambda s: math.dist(pts[s[0]], pts[(s[-1] + 1) % n]))
    P0, P1 = pts[spine[0]], pts[(spine[-1] + 1) % n]
    L = math.dist(P0, P1)
    if L < 2 * STREET_END_MARGIN:
        return []
    t = unit(sub(P1, P0))
    nrm = left(t)
    count = int((L - 2 * STREET_END_MARGIN) // STREET_PITCH) + 1
    s0 = (L - (count - 1) * STREET_PITCH) / 2
    result = []
    for k in range(count):
        p = add(P0, mul(t, s0 + k * STREET_PITCH))
        hit = ray_face(add(p, mul(nrm, 0.5)), nrm, pts)
        if hit is None:
            continue
        thit, ei = hit
        thit += 0.5
        straight = [p, add(p, mul(nrm, thit))]
        line = straight
        if rids[ei] >= 0 and thit > 2 * MIN_BEND:
            e_dir = unit(sub(pts[(ei + 1) % n], pts[ei]))
            d2 = mul(left(e_dir), -1.0)
            ang = math.degrees(math.acos(max(-1, min(1, dot(nrm, d2)))))
            if 3.0 < ang < MAX_BEND_ANGLE:
                b = add(p, mul(nrm, max(MIN_BEND, thit * 0.5)))
                h2 = ray_face(b, d2, pts)
                if h2 is not None and rids[h2[1]] == rids[ei]:
                    line = [p, b, add(b, mul(d2, h2[0]))]
        ok = all(not segs_cross(a1, b1, a2, b2)
                 for a1, b1 in zip(line, line[1:])
                 for o in result for a2, b2 in zip(o, o[1:]))
        if not ok and len(line) == 3:
            line = straight
            ok = all(not segs_cross(line[0], line[1], a2, b2)
                     for o in result for a2, b2 in zip(o, o[1:]))
        if not ok:
            continue
        result.extend(piece for piece in cut_at_obstacles(line, river, discs)
                      if math.dist(piece[0], piece[-1]) > 40.0)
    return result


def split_face(pts, rids, c, a, cut_rid):
    """Clip a superblock to the half-plane dot(p - c, a) >= 0. rids[i] names the edge
    leaving pts[i]; edges along the cut get cut_rid."""
    n = len(pts)
    side = [dot(sub(p, c), a) for p in pts]
    out, out_r = [], []
    for i in range(n):
        j = (i + 1) % n
        S, E = pts[i], pts[j]
        if side[j] >= 0:
            if side[i] < 0:
                out.append(add(S, mul(sub(E, S), side[i] / (side[i] - side[j]))))
                out_r.append(rids[i])
            out.append(E)
            out_r.append(rids[j])
        elif side[i] >= 0:
            out.append(add(S, mul(sub(E, S), side[i] / (side[i] - side[j]))))
            out_r.append(cut_rid)
    return out, out_r


def streets_for_superblock(face, river, discs=(), depth=0):
    """streets_for_face fans streets from one side only, so it leaves most of an
    oversized superblock empty (and the park pass turns that into lawn). The wide river
    makes these common: hubs keep clear of it, so the boulevards around it enclose
    blocks several times the usual size. Halve those along a minor street across
    their long axis until every piece is a normal size."""
    pts, rids = face
    area = abs(poly_area(pts))
    if area <= SUPERBLOCK_SPLIT_AREA or depth >= 4:
        return streets_for_face(face, river, discs)
    n = len(pts)
    c = (sum(p[0] for p in pts) / n, sum(p[1] for p in pts) / n)
    sxx = sum((p[0] - c[0]) ** 2 for p in pts)
    syy = sum((p[1] - c[1]) ** 2 for p in pts)
    sxy = sum((p[0] - c[0]) * (p[1] - c[1]) for p in pts)
    ang = 0.5 * math.atan2(2 * sxy, sxx - syy)          # principal (long) axis
    a = (math.cos(ang), math.sin(ang))
    cut_rid = 10 ** 6 + depth                           # any id >= 0 that isn't a boulevard
    halves = [split_face(pts, rids, c, a, cut_rid),
              split_face(pts, rids, c, mul(a, -1.0), cut_rid)]
    # The cut street: the parts of the line through c, across the long axis, that lie
    # inside the superblock (more than one if the block is concave).
    d = left(a)
    ts = sorted(r[0] for i in range(n)
                for r in [seg_intersect(c, add(c, d), pts[i], pts[(i + 1) % n])]
                if r is not None and 0.0 <= r[1] < 1.0)
    result = []
    for t0, t1 in zip(ts, ts[1:]):
        m = add(c, mul(d, (t0 + t1) / 2))
        if t1 - t0 > 40.0 and point_in_poly(m, pts):
            result.extend(cut_at_obstacles([add(c, mul(d, t0)), add(c, mul(d, t1))], river, discs))
    for hp, hr in halves:
        if len(hp) >= 3 and abs(poly_area(hp)) > 1e4:
            result.extend(streets_for_superblock((hp, hr), river, discs, depth + 1))
    return result


# --------------------------------------------------------------------------- #
# BUILDINGS
# --------------------------------------------------------------------------- #
class BType:
    def __init__(self, name, front, back, depth, height, align="center", weight=1.0):
        self.name, self.F, self.B, self.D, self.H = name, front, back, depth, height
        self.weight = weight * (self.H / 30.0) ** TALL
        bx = {"center": (front - back) / 2, "left": 0.0, "right": front - back}[align]
        self.local = [(0.0, 0.0), (front, 0.0), (bx + back, depth), (bx, depth)]
        sides = [math.dist(self.local[i], self.local[(i + 1) % 4]) for i in range(4)]
        self.courtyard = max(front, back, depth, max(sides)) > COURTYARD_THRESHOLD

    def world(self, origin, t, n):
        return [(origin[0] + t[0] * x + n[0] * y, origin[1] + t[1] * x + n[1] * y)
                for x, y in self.local]


BUILDING_TYPES = [
    BType("Cube",            40, 40, 40, 40, weight=3),
    BType("Townhouse",       20, 20, 40, 25, weight=3),
    BType("Slim",            15, 15, 40, 30, weight=2),
    BType("Sliver",          10, 10, 35, 20, weight=1),
    BType("Wide",            50, 50, 40, 30, weight=2),
    BType("LongBlock",       60, 60, 40, 35, weight=2),
    BType("Court65",         65, 65, 40, 30, weight=1.5),
    BType("Court80",         80, 80, 40, 35, weight=1.5),
    BType("Court100",       100, 100, 40, 25, weight=1),
    BType("Shallow",         30, 30, 30, 20, weight=1.5),
    BType("TaperedCube",     40, 25, 40, 35, weight=1),
    BType("Wedge",           40,  5, 40, 30, weight=0.7),
    BType("SmallWedge",      25,  5, 35, 25, weight=0.7),
    BType("InverseWedge",     5, 30, 40, 20, weight=0.5),
    BType("CornerL",         40, 20, 40, 30, align="left", weight=1),
    BType("CornerR",         40, 20, 40, 30, align="right", weight=1),
    BType("TaperedCourt",    70, 45, 40, 30, weight=1),
    BType("TaperedTall",     55, 35, 40, 40, weight=1),
    BType("NarrowCornerL",   30, 10, 40, 25, align="left", weight=0.7),
    BType("Flared",          30, 45, 40, 35, weight=0.7),
]
assert len(BUILDING_TYPES) == 20

# The strips' towers (grid_city.py), shortest first. The least is twice the old city's usual
# 30 m. Depths: 36 m or less stands back to back with another in a 78 m block, 56 m or less
# still fits the shallower blocks along a mall. Heights are whole 4 m floors; the shapes are in
# towers.py: Slab* thin slabs on a podium, Round* glass drums on a square base, the rest stepped
# back in tiers, mixed through the heights so every part of the skyline has all three. The last
# two carry a light, as monuments do.
TOWER_TYPES = [
    BType("Loft60",       36, 36, 36,  60),
    BType("Slab72",       60, 60, 30,  72),
    BType("Block80",      48, 48, 36,  80),
    BType("Round92",      30, 30, 30,  92),
    BType("Slab104",      72, 72, 36, 104),
    BType("Round120",     36, 36, 36, 120),
    BType("Slab136",      54, 54, 36, 136),
    BType("Office152",    60, 60, 48, 152),
    BType("Round164",     42, 42, 36, 164),
    BType("Slab180",      78, 78, 42, 180),
    BType("Round196",     42, 42, 42, 196),
    BType("Ziggurat212",  66, 66, 54, 212),
    BType("Tower224",     48, 48, 48, 224),
    BType("Slab240",      78, 78, 48, 240),
    BType("Round260",     54, 54, 54, 260),
    BType("Block280",     72, 72, 54, 280),
    BType("Tower300",     54, 54, 54, 300),
    BType("Round332",     66, 66, 54, 332),
    BType("Spire364",     54, 54, 54, 364),
    BType("Spire400",     72, 72, 72, 400),
]
TOWERS_LIT = 2              # the tallest types with a light on top
assert len(TOWER_TYPES) == 20 and all(a.H < b.H for a, b in zip(TOWER_TYPES, TOWER_TYPES[1:]))
for _T in TOWER_TYPES:
    _T.courtyard = False    # a tower is solid, however wide

# The factories along the lateral maglev lines (factory_city.py): sheds of corrugated steel,
# front to the line, their depth along the cylinder's axis. Heights are to the very top, vents
# included. The shapes are in factories.py.
FACTORY_TYPES = [
    BType("Shed20x100",    20, 20, 100,  8),
    BType("Shed20x160",    20, 20, 160,  9),
    BType("Shed20x240",    20, 20, 240,  9),
    BType("Works32x110",   32, 32, 110, 10),
    BType("Works32x180",   32, 32, 180, 11),
    BType("Works32x260",   32, 32, 260, 11),
    BType("Mill45x130",    45, 45, 130, 11),
    BType("Mill45x200",    45, 45, 200, 12),
    BType("Mill45x300",    45, 45, 300, 12),
    BType("Plant60x100",   60, 60, 100, 12),
    BType("Plant60x170",   60, 60, 170, 13),
    BType("Plant60x240",   60, 60, 240, 13),
    BType("Plant60x300",   60, 60, 300, 14),
    BType("Hall80x140",    80, 80, 140, 13),
    BType("Hall80x220",    80, 80, 220, 14),
    BType("Hall80x300",    80, 80, 300, 15),
    BType("Depot100x120", 100, 100, 120, 14),
    BType("Depot100x180", 100, 100, 180, 14),
    BType("Depot100x240", 100, 100, 240, 15),
    BType("Depot100x300", 100, 100, 300, 15),
]
for _T in FACTORY_TYPES:
    assert 20 <= _T.F <= 100 <= _T.D <= 300 and _T.H <= 15
    _T.courtyard = False

# Old-city types with a shop built into them. The generator never places these: diners.py turns some of
# the type each is made from into it, after the export (diner_shapes.py). At the end of the catalogue,
# so that the others keep their numbers.
DINER_TYPES = [
    BType("Court65Diner",  65, 65,  40, 30),
]

ALL_TYPES = BUILDING_TYPES + TOWER_TYPES + FACTORY_TYPES + DINER_TYPES    # the catalogue: instance records index this


def weighted_order(rng, boost_courtyard=1.0):
    keyed = []
    for T in BUILDING_TYPES:
        w = T.weight * (boost_courtyard if T.courtyard else 1.0)
        keyed.append((rng.random() ** (1.0 / w), T))
    keyed.sort(key=lambda kv: -kv[0])
    return [T for _, T in keyed]


def in_map(poly):
    return all(GREEN_BORDER <= y <= MAP_H - GREEN_BORDER for _, y in poly)


def fill_frontage(a, b, offset, hsh, river, rng, out, boost_courtyard=1.0, green=None):
    t = unit(sub(b, a))
    n = left(t)
    L = math.dist(a, b)
    s = 0.0
    while s < L - 4.99:
        rem = L - s
        origin = add(add(a, mul(t, s)), mul(n, offset))
        placed = False
        for T in weighted_order(rng, boost_courtyard):
            if T.F > rem + 0.01:
                continue
            poly = T.world(origin, t, n)
            if not in_map(poly) or any(river.blocks(p) for p in poly) or hsh.hits(poly):
                continue
            if green is not None and green.contains((sum(q[0] for q in poly) / 4,
                                                     sum(q[1] for q in poly) / 4)):
                continue
            hsh.add(poly)
            out.append((T, poly))
            s += T.F
            placed = True
            break
        if not placed:
            s += 5.0


# --------------------------------------------------------------------------- #
# PARKS
# --------------------------------------------------------------------------- #
def raster_convex(grid, poly, cell, ox, oy):
    H, W = grid.shape
    xs = [p[0] - ox for p in poly]
    ys = [p[1] - oy for p in poly]
    i0, i1 = max(0, int(min(xs) // cell)), min(W - 1, int(max(xs) // cell))
    j0, j1 = max(0, int(min(ys) // cell)), min(H - 1, int(max(ys) // cell))
    if i0 > i1 or j0 > j1:
        return
    cx = (np.arange(i0, i1 + 1) + 0.5) * cell
    cy = (np.arange(j0, j1 + 1) + 0.5) * cell
    X, Y = np.meshgrid(cx, cy, indexing="xy")
    inside = np.ones_like(X, dtype=bool)
    for k in range(len(poly)):
        ax, ay = xs[k], ys[k]
        bx, by = xs[(k + 1) % len(poly)], ys[(k + 1) % len(poly)]
        inside &= (bx - ax) * (Y - ay) - (by - ay) * (X - ax) >= 0
    grid[j0:j1 + 1, i0:i1 + 1] |= inside


def shift(a, dj, di, fill):
    out = np.full_like(a, fill)
    H, W = a.shape
    out[max(0, dj):H + min(0, dj), max(0, di):W + min(0, di)] = \
        a[max(0, -dj):H + min(0, -dj), max(0, -di):W + min(0, -di)]
    return out


def find_parks(occupied):
    empty = ~occupied
    steps = max(1, int(round(PARK_OPENING / PARK_CELL)))
    eroded = empty.copy()
    for _ in range(steps):
        src = eroded.copy()
        for dj in (-1, 0, 1):
            for di in (-1, 0, 1):
                eroded &= shift(src, dj, di, False)
    H, W = eroded.shape
    labels = np.zeros((H, W), dtype=np.int32)
    flat, lab, cur = eroded.ravel(), labels.ravel(), 0
    for start in np.flatnonzero(flat):
        if lab[start]:
            continue
        cur += 1
        stack = [start]
        lab[start] = cur
        while stack:
            k = stack.pop()
            j, i = divmod(k, W)
            for nk, ok in ((k - 1, i > 0), (k + 1, i < W - 1), (k - W, j > 0), (k + W, j < H - 1)):
                if ok and flat[nk] and not lab[nk]:
                    lab[nk] = cur
                    stack.append(nk)
    for _ in range(steps):
        src = labels.copy()
        for dj in (-1, 0, 1):
            for di in (-1, 0, 1):
                s = shift(src, dj, di, 0)
                labels = np.where((labels == 0) & empty & (s > 0), s, labels)
    counts = np.bincount(labels.ravel())
    keep = counts * PARK_CELL * PARK_CELL >= PARK_MIN_AREA
    keep[0] = False
    return keep[labels]


def mask_to_rects(mask, x_off, y_off, cell):
    rects, active = [], {}
    H, W = mask.shape
    for j in range(H + 1):
        runs = set()
        if j < H:
            row = mask[j]
            i = 0
            while i < W:
                if row[i]:
                    i0 = i
                    while i < W and row[i]:
                        i += 1
                    runs.add((i0, i))
                else:
                    i += 1
        new_active = {}
        for rr, j0 in active.items():
            if rr in runs:
                new_active[rr] = j0
            else:
                rects.append((x_off + rr[0] * cell, y_off + j0 * cell,
                              x_off + rr[1] * cell, y_off + j * cell))
        for rr in runs:
            if rr not in new_active:
                new_active[rr] = j
        active = new_active
    return rects


# --------------------------------------------------------------------------- #
# MESHES
# --------------------------------------------------------------------------- #
class MeshAcc:
    def __init__(self):
        self.verts, self.faces, self.mats = [], [], []
        self.vnormals, self.vcolors = {}, {}     # optional, by vertex index

    def vert(self, x, y, z, n=None, c=None):
        """Add a vertex. By default the exporter gives it its face's flat normal and its
        material's colour; `n` (unit, map space) and `c` (rgb 0..1) override them."""
        self.verts.append((x, y, z))
        k = len(self.verts) - 1
        if n is not None:
            self.vnormals[k] = n
        if c is not None:
            self.vcolors[k] = c
        return k

    def face(self, idx, mat=0):
        self.faces.append(tuple(idx))
        self.mats.append(mat)

    def quad_xy(self, pts, z, mat):
        self.face([self.vert(x, y, z) for x, y in pts], mat)


def add_prism(acc, poly, h, mat=0, z0=0.0):
    b = [acc.vert(x, y, z0) for x, y in poly]
    t = [acc.vert(x, y, z0 + h) for x, y in poly]
    for i in range(len(poly)):
        j = (i + 1) % len(poly)
        acc.face([b[i], b[j], t[j], t[i]], mat)
    acc.face(t, mat)


def add_dome(acc, c, r, z0, mat=0, segs=24, rings=6):
    """Hemisphere sitting on z0, open at the bottom."""
    prev = [acc.vert(c[0] + r * math.cos(2 * math.pi * k / segs),
                     c[1] + r * math.sin(2 * math.pi * k / segs), z0) for k in range(segs)]
    for ri in range(1, rings + 1):
        phi = (math.pi / 2) * ri / rings
        rr, zz = r * math.cos(phi), z0 + r * math.sin(phi)
        if ri == rings:
            top = acc.vert(c[0], c[1], z0 + r)
            for k in range(segs):
                acc.face([prev[k], prev[(k + 1) % segs], top], mat)
            break
        cur = [acc.vert(c[0] + rr * math.cos(2 * math.pi * k / segs),
                        c[1] + rr * math.sin(2 * math.pi * k / segs), zz) for k in range(segs)]
        for k in range(segs):
            j = (k + 1) % segs
            acc.face([prev[k], prev[j], cur[j], cur[k]], mat)
        prev = cur


def inset_quad(q, w):
    """The quad with each edge (i to i + 1) moved inward by w, a number or one per edge."""
    ws = w if isinstance(w, (tuple, list)) else (w,) * 4
    lines = []
    for i in range(4):
        a, b = q[i], q[(i + 1) % 4]
        nn = mul(left(unit(sub(b, a))), ws[i])
        lines.append((add(a, nn), add(b, nn)))
    out = []
    for i in range(4):
        (a1, b1), (a2, b2) = lines[i - 1], lines[i]
        r = seg_intersect(a1, b1, a2, b2)
        if r is None:
            return None
        out.append(add(a1, mul(sub(b1, a1), r[0])))
    return out


def add_courtyard_building(acc, O, h, mat=0):
    I = inset_quad(O, COURTYARD_WALL)
    if I is None or poly_area(I) < 25.0 or \
            min(math.dist(I[k], I[(k + 1) % 4]) for k in range(4)) < 5.0:
        add_prism(acc, O, h, mat)
        return
    t = unit(sub(O[1], O[0]))
    n = left(t)
    mid = mul(add(O[0], O[1]), 0.5)
    Pa, Pb = sub(mid, mul(t, PASSAGE_WIDTH / 2)), add(mid, mul(t, PASSAGE_WIDTH / 2))
    Qa, Qb = add(Pa, mul(n, COURTYARD_WALL)), add(Pb, mul(n, COURTYARD_WALL))
    outer = [O[0], Pa, Pb, O[1], O[2], O[3]]
    inner = [I[0], Qa, Qb, I[1], I[2], I[3]]
    ob = [acc.vert(x, y, 0) for x, y in outer]
    ot = [acc.vert(x, y, h) for x, y in outer]
    ib = [acc.vert(x, y, 0) for x, y in inner]
    it = [acc.vert(x, y, h) for x, y in inner]
    pa_p, pb_p = acc.vert(*Pa, PASSAGE_HEIGHT), acc.vert(*Pb, PASSAGE_HEIGHT)
    qa_p, qb_p = acc.vert(*Qa, PASSAGE_HEIGHT), acc.vert(*Qb, PASSAGE_HEIGHT)
    acc.face([ob[0], ob[1], pa_p, ot[1], ot[0]], mat)
    acc.face([pa_p, pb_p, ot[2], ot[1]], mat)
    acc.face([ob[2], ob[3], ot[3], ot[2], pb_p], mat)
    for i in (3, 4, 5):
        j = (i + 1) % 6
        acc.face([ob[i], ob[j], ot[j], ot[i]], mat)
    acc.face([ib[0], it[0], it[1], qa_p, ib[1]], mat)
    acc.face([qa_p, it[1], it[2], qb_p], mat)
    acc.face([ib[2], qb_p, it[2], it[3], ib[3]], mat)
    for i in (3, 4, 5):
        j = (i + 1) % 6
        acc.face([ib[i], it[i], it[j], ib[j]], mat)
    for i in range(6):
        j = (i + 1) % 6
        acc.face([ot[i], ot[j], it[j], it[i]], mat)
    acc.face([ob[1], ib[1], qa_p, pa_p], mat)
    acc.face([ob[2], pb_p, qb_p, ib[2]], mat)
    acc.face([pa_p, qa_p, qb_p, pb_p], mat)


def srgb_to_linear(c):
    return tuple(((x + 0.055) / 1.055) ** 2.4 if x > 0.04045 else x / 12.92 for x in c)


def get_material(name, col):
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.diffuse_color = (*col, 1.0)
    m.use_nodes = True
    bsdf = m.node_tree.nodes.get("Principled BSDF")
    if bsdf:
        bsdf.inputs["Base Color"].default_value = (*srgb_to_linear(col), 1.0)
        bsdf.inputs["Roughness"].default_value = 0.9
    return m


def make_object(name, acc, mats, coll, parent=None, origin=(0.0, 0.0)):
    mesh = bpy.data.meshes.new(name)
    ox, oy = origin
    mesh.from_pydata([(x - ox, y - oy, z) for x, y, z in acc.verts], [], acc.faces)
    for m in mats:
        mesh.materials.append(m)
    mesh.polygons.foreach_set("material_index", acc.mats)
    mesh.update()
    mesh.validate()
    obj = bpy.data.objects.new(name, mesh)
    coll.objects.link(obj)
    obj.parent = parent
    return obj


def make_empty(name, coll, loc=(0, 0, 0), parent=None, size=5.0):
    e = bpy.data.objects.new(name, None)
    e.empty_display_size = size
    e.location = loc
    coll.objects.link(e)
    e.parent = parent
    return e


# --------------------------------------------------------------------------- #
# MAIN
# --------------------------------------------------------------------------- #
def resolve_region(region, river):
    if region is None:
        box = (0.0, 0.0, MAP_W, MAP_H)
    elif region == "river":
        y = MAP_H / 2
        k = int(np.argmin(np.abs(river.y - y)))
        cx = float(river.x[k]) % MAP_W
        box = (cx - REGION_SIZE / 2, y - REGION_SIZE / 2, cx + REGION_SIZE / 2, y + REGION_SIZE / 2)
    else:
        box = tuple(float(v) for v in region)
    if box[2] - box[0] <= MAP_W:            # keep the window inside one tile of the cylinder
        shiftx = min(0.0, MAP_W - box[2]) if box[2] > MAP_W else max(0.0, -box[0])
        box = (box[0] + shiftx, box[1], box[2] + shiftx, box[3])
    x0 = math.floor(box[0] / CHUNK_X) * CHUNK_X
    y0 = math.floor(box[1] / CHUNK_Y) * CHUNK_Y
    x1 = math.ceil(box[2] / CHUNK_X) * CHUNK_X
    y1 = math.ceil(box[3] / CHUNK_Y) * CHUNK_Y
    return (x0, max(0.0, y0), x1, min(MAP_H, y1))


def generate_network(seed=SEED):
    """The whole-map passes: river, hubs and the boulevard graph. They don't depend on
    the region, so a tiled export computes them once and passes the result to every
    tile via generate(network=...). Later passes draw from sub_rng, never from these
    generators, so skipping this step leaves a tile's output unchanged."""
    rng = np.random.default_rng(seed)
    base_rng = random.Random(seed)

    import grid_city
    print("[1/8] river")
    river = grid_city.place_river(rng) if RIVER_START_X < 0.0 else River(rng)
    if river.over > 0.0:
        sys.exit(f"{cylinder.PATH}: the river runs along the map's end for {river.over:.0f} m; try another seed or river.start_x = -1")
    print(f"  {len(river.x) * RIVER_STEP / 1000:.1f} km of channel, "
          f"{float((river.ih > 0.5).sum()) * RIVER_STEP / 1000:.1f} km of it with islands")

    if LAKE_COUNT:
        import lakes
        river.lakes = lakes.plan(river, grid_city.plan_zones(river))
        print(f"  {len(river.lakes)} lakes, {sum(l.area for l in river.lakes) / 1e6:.1f} km2")

    print("[2/8] hubs")
    hubs, edges, counts, sizes, dropped_bridges = finalize_network(
        generate_hubs(base_rng, river), river)
    hist = {k: counts.count(k) for k in sorted(set(counts))}
    smlh = {ROUNDABOUT_TYPES[t][0]: sizes.count(t) for t in (0, 1, 2)}
    print(f"  {len(hubs)} hubs, {len(edges)} boulevards, links per hub {hist}")
    print(f"  {dropped_bridges} river-grazing boulevards dropped; roundabouts {smlh}")

    net = dict(river=river, **grid_city.join_network(river, hubs, edges, sizes))
    kinds = [r.kind for r in net["roads"]]
    smlh = {ROUNDABOUT_TYPES[t][0]: net["sizes"].count(t) for t in (0, 1, 2)}
    print(f"  with the skyscraper strips: {len(net['hubs'])} hubs {smlh}, "
          f"{kinds.count('boulevard')} boulevards ({net['dropped']} dropped, their bridges in another road's way)")
    print(f"  {len(net['bridges'])} bridges, {sum(len(b.modules) for b in net['bridges'].values())} modules")
    net["lines"] = grid_city.plan_lines(net)
    print(f"  {len(net['lines'])} maglev lines, {sum(len(l.modules) for l in net['lines'])} modules")
    return net


def plan_streets(net, reg):
    """Everything between the network and the buildings for a box of map: boulevards and
    avenues in a window around it, superblocks, parkland and minor streets. Does not depend
    on the box beyond what it leaves out, so two boxes agree where they meet.
    Returns dict(majors [(a, b, road index)], faces, green, streets, quays: the first of them that is one)."""
    import factory_city
    import grid_city
    river, zones = net["river"], net["zones"]
    wx0, wy0 = reg[0] - WORK_MARGIN, max(GREEN_BORDER, reg[1] - WORK_MARGIN)
    wx1, wy1 = reg[2] + WORK_MARGIN, min(MAP_H - GREEN_BORDER, reg[3] + WORK_MARGIN)
    ylo, yhi = GREEN_BORDER, MAP_H - GREEN_BORDER
    majors, sides = [], []
    for ri, rd in enumerate(net["roads"]):
        for sh in (-MAP_W, 0.0, MAP_W):
            aa, bb = (rd.a[0] + sh, rd.a[1]), (rd.b[0] + sh, rd.b[1])
            if max(aa[0], bb[0]) < wx0 - 1200 or min(aa[0], bb[0]) > wx1 + 1200:
                continue
            if max(aa[1], bb[1]) < wy0 - 1200 or min(aa[1], bb[1]) > wy1 + 1200:
                continue
            c = clip_segment(aa, bb, -1e9, ylo, 1e9, yhi)
            if c and math.dist(*c) > 1.0:
                majors.append((c[0], c[1], ri))
                # Avenues run inside a strip, where there are no superblocks. The factories'
                # and forests' outlines have gaps at the river, so they are added whole below.
                if rd.kind not in ("avenue", "works"):
                    sides.append((c[0], c[1], ri if rd.side is None else rd.side))

    belt_reg = (wx0 - 1200, wy0 - 1200, wx1 + 1200, wy1 + 1200)
    for f, sh in factory_city.works_images(zones, belt_reg) + factory_city.forest_images(zones, belt_reg):
        for a, b, side in f.outline():
            c = clip_segment(shift_x(a, sh), shift_x(b, sh), -1e9, ylo, 1e9, yhi)
            if c and math.dist(*c) > 1.0:
                sides.append((c[0], c[1], side))

    bnd = [((wx0, wy0), (wx1, wy0), -1), ((wx1, wy0), (wx1, wy1), -1),
           ((wx1, wy1), (wx0, wy1), -1), ((wx0, wy1), (wx0, wy0), -1)]
    faces = []
    for pts, rids in build_faces(sides + bnd):
        bx0, bx1 = min(p[0] for p in pts), max(p[0] for p in pts)
        by0, by1 = min(p[1] for p in pts), max(p[1] for p in pts)
        if bx0 <= wx0 + 1 or bx1 >= wx1 - 1:
            continue                                   # truncated by the work window
        if (by0 <= wy0 + 1 and wy0 > ylo + 1) or (by1 >= wy1 - 1 and wy1 < yhi - 1):
            continue
        if bx1 < reg[0] - 200 or bx0 > reg[2] + 200 or by1 < reg[1] - 200 or by0 > reg[3] + 200:
            continue
        if grid_city.is_strip(zones, pts):
            continue
        faces.append((pts, rids))

    is_green = [is_green_face(pts, river) for pts, _ in faces]
    green = GreenZones([pts for (pts, _), g in zip(faces, is_green) if g])
    discs = []
    for i, h in enumerate(net["hubs"]):
        for sh in (-MAP_W, 0.0, MAP_W):
            p = (h[0] + sh, h[1])
            if reg[0] - 400 < p[0] < reg[2] + 400 and reg[1] - 400 < p[1] < reg[3] + 400:
                discs.append((p, hub_radius(net["sizes"], i) + 15.0))
    streets = []
    for face, g in zip(faces, is_green):
        if not g:
            streets.extend(streets_for_superblock(face, river, discs))
    quays = len(streets)                               # the streets from here on
    if QUAI_ROADS:
        streets.extend(factory_city.outside_forests(zones, build_quais(river, reg), reg))
    return dict(majors=majors, faces=faces, green=green, streets=streets, quays=quays)


def generate(seed=SEED, region=REGION, network=None):
    t0 = time.time()
    net = network if network is not None else generate_network(seed)
    river, hubs, sizes, zones = net["river"], net["hubs"], net["sizes"], net["zones"]
    import factory_city
    import grid_city

    reg = resolve_region(region, river)
    print(f"  region {reg[0]:.0f},{reg[1]:.0f} .. {reg[2]:.0f},{reg[3]:.0f}  "
          f"({(reg[2] - reg[0]) / 1000:.1f} x {(reg[3] - reg[1]) / 1000:.1f} km)")

    print("[3-5/8] boulevards, superblocks, minor streets")
    plan = plan_streets(net, reg)
    majors, faces, green, streets = plan["majors"], plan["faces"], plan["green"], plan["streets"]
    strips = grid_city.zone_images(zones, (reg[0] - 400, reg[1] - 400, reg[2] + 400, reg[3] + 400))
    grid_streets = [(shift_x(a, sh), shift_x(b, sh), half) for z, sh in strips
                    for a, b, half in grid_city.streets(river, z, reg[1] - 300, reg[3] + 300)]
    near_reg = (reg[0] - 400, reg[1] - 400, reg[2] + 400, reg[3] + 400)
    works_near, forests = factory_city.works_images(zones, near_reg), factory_city.forest_images(zones, near_reg)
    grid_streets += [(shift_x(a, sh), shift_x(b, sh), half) for f, sh in works_near
                     for a, b, half in factory_city.streets(river, f)]
    print(f"  {len(majors)} boulevard segments, {len(faces)} superblocks ({len(green.polys)} parkland), "
          f"{len(streets)} streets, {len(grid_streets)} more in {len(strips)} strips and {len(works_near)} factory districts; "
          f"{len(forests)} forests")

    print("[6/8] buildings")
    near = [m for m in majors
            if not (max(m[0][0], m[1][0]) < reg[0] - 300 or min(m[0][0], m[1][0]) > reg[2] + 300
                    or max(m[0][1], m[1][1]) < reg[1] - 300 or min(m[0][1], m[1][1]) > reg[3] + 300)]
    hsh = SpatialHash(100.0)
    for a, b, _ in near:
        hsh.add(rect_poly(a, b, MAJOR_WIDTH / 2 + CURB - 0.1))
    for i, h in enumerate(hubs):
        for sh in (-MAP_W, 0.0, MAP_W):
            p = (h[0] + sh, h[1])
            if reg[0] - 400 < p[0] < reg[2] + 400 and reg[1] - 400 < p[1] < reg[3] + 400:
                hsh.add(circle_poly(p, hub_radius(sizes, i) + CURB, 20))
    for s in streets:
        for a, b in zip(s, s[1:]):
            hsh.add(rect_poly(a, b, MINOR_WIDTH / 2 + CURB - 0.1))
        for p in s[1:-1]:
            hsh.add(circle_poly(p, MINOR_WIDTH / 2 + CURB, 12))

    # A strip is no place for the old city, and nor are the factories and forests between them.
    for z, sh in strips:
        x0, y0, x1, y1 = z.rect
        x0, y0, x1, y1 = (max(x0 + sh, reg[0] - 400), max(y0, reg[1] - 400),
                          min(x1 + sh, reg[2] + 400), min(y1, reg[3] + 400))
        if x1 > x0 and y1 > y0:
            hsh.add([(x0, y0), (x1, y0), (x1, y1), (x0, y1)])
    for f, sh in works_near + forests:
        hsh.add([shift_x(q, sh) for q in f.polygon()])

    buildings = []
    for a, b, ri in sorted(near, key=lambda m: (round(m[0][0] % MAP_W, 1), round(m[0][1], 1))):
        # keys are wrapped so a road's two seam copies generate the identical frontage
        r = sub_rng("major", round(a[0] % MAP_W, 1), round(a[1], 1), round((b[0] - a[0]), 1))
        kind = net["roads"][ri].kind
        if kind == "boulevard":
            fill_frontage(a, b, MAJOR_WIDTH / 2 + CURB, hsh, river, r, buildings, 2.5, green)
        if kind != "avenue":                    # an edge avenue has its strip on the left, works theirs
            fill_frontage(b, a, MAJOR_WIDTH / 2 + CURB, hsh, river, r, buildings, 2.5, green)
    for s in sorted(streets, key=lambda s: (round(s[0][0] % MAP_W, 1), round(s[0][1], 1))):
        r = sub_rng("street", round(s[0][0] % MAP_W, 1), round(s[0][1], 1))
        for a, b in zip(s, s[1:]):
            if grid_city.inside(zones, a, 20.0) and grid_city.inside(zones, b, 20.0):
                continue                        # a quay street within a strip
            fill_frontage(a, b, MINOR_WIDTH / 2 + CURB, hsh, river, r, buildings, 1.0, green)
            fill_frontage(b, a, MINOR_WIDTH / 2 + CURB, hsh, river, r, buildings, 1.0, green)
    buildings = [(T, p) for T, p in buildings
                 if reg[0] <= sum(q[0] for q in p) / 4 < reg[2]
                 and reg[1] <= sum(q[1] for q in p) / 4 < reg[3]]
    towers, grid_parks = grid_city.fill_region(river, zones, reg)
    towers = [(T, p) for T, p in towers
              if reg[0] <= sum(q[0] for q in p) / 4 < reg[2]
              and reg[1] <= sum(q[1] for q in p) / 4 < reg[3]]
    print(f"  {len(buildings)} buildings, "
          f"{sum(1 for T, _ in buildings if T.courtyard)} with courtyards; {len(towers)} towers")
    buildings += towers
    works = [(T, p) for T, p in factory_city.fill_region(river, zones, reg)
             if reg[0] <= sum(q[0] for q in p) / 4 < reg[2]
             and reg[1] <= sum(q[1] for q in p) / 4 < reg[3]]
    print(f"  {len(works)} factories")
    buildings += works
    import feature_shapes
    for z, sh in strips:
        grid_parks += [(x0 + sh, y0, x1 + sh, y1) for x0, y0, x1, y1 in grid_city.lawns(z)]
        # The features' green (a park, a zoo's enclosures); their car parks are asphalt, laid as roads.
        grid_parks += [(x0 + sh, y0, x1 + sh, y1) for x0, y0, x1, y1 in feature_shapes.green(z)]
        grid_streets.extend((shift_x(a, sh), shift_x(b, sh), half) for a, b, half in feature_shapes.paving(z))
    for f, sh in forests:
        x0, y0, x1, y1 = f.ground()
        grid_parks.append((x0 + sh, y0, x1 + sh, y1))

    print("[7/8] parks")
    pad = 200.0
    px0 = math.floor((reg[0] - pad) / PARK_CELL) * PARK_CELL
    py0 = math.floor((reg[1] - pad) / PARK_CELL) * PARK_CELL
    nx = int((reg[2] + pad - px0) / PARK_CELL)
    ny = int((reg[3] + pad - py0) / PARK_CELL)
    occ = np.zeros((ny, nx), dtype=bool)
    for poly in hsh.polys:
        raster_convex(occ, poly, PARK_CELL, px0, py0)
    for i in range(len(river.x) - 1):
        if not (py0 - 300 < river.y[i] < py0 + ny * PARK_CELL + 300):
            continue
        base = wrap_near(river.x[i], px0 + nx * PARK_CELL / 2) - river.x[i]
        for sh in (base - MAP_W, base, base + MAP_W):
            if not (px0 - 300 < river.x[i] + sh < px0 + nx * PARK_CELL + 300):
                continue
            l0, r0 = river.bank_points(i, river.w[i] / 2 + RIVER_SETBACK)
            l1, r1 = river.bank_points(i + 1, river.w[i + 1] / 2 + RIVER_SETBACK)
            quad = [(l0[0] + sh, l0[1]), (l1[0] + sh, l1[1]),
                    (r1[0] + sh, r1[1]), (r0[0] + sh, r0[1])]
            if poly_area(quad) < 0:
                quad.reverse()
            raster_convex(occ, quad, PARK_CELL, px0, py0)
    ys = py0 + (np.arange(ny) + 0.5) * PARK_CELL
    occ[(ys < GREEN_BORDER) | (ys > MAP_H - GREEN_BORDER), :] = True    # band is green anyway
    parks = find_parks(occ)
    print(f"  park area {parks.sum() * PARK_CELL ** 2 / 1e4:.1f} ha")

    result = dict(river=river, hubs=hubs, sizes=sizes, majors=majors, faces=faces,
                  bridges=net["bridges"], zones=zones, lines=net["lines"],
                  streets=streets, grid_streets=grid_streets, grid_parks=grid_parks,
                  buildings=buildings, parks=parks,
                  park_origin=(px0, py0), region=reg)
    if bpy is not None:
        print("[8/8] meshes")
        build_blender(result)
    print(f"done in {time.time() - t0:.1f} s")
    return result


def _polygons(geom):
    """Every Polygon in a shapely geometry, whatever collection it came back as."""
    if geom.is_empty:
        return []
    if geom.geom_type == "Polygon":
        return [geom]
    return [p for g in getattr(geom, "geoms", ()) for p in _polygons(g)]


# The engine cuts terrain faces along global map-X lines this far apart so they follow
# the curvature (src/world/CLAUDE.md). Areas are cut on the same lines before they are
# triangulated: a Delaunay triangle spanning many strips would otherwise be chopped into
# a fan per strip, tripling the loaded triangle count.
CURVE_STRIP = CHUNK_X / math.ceil(CHUNK_X / 25.0)


# --------------------------------------------------------------------------- #
# MOUNTAINS  (a heightfield over each end, from the foot of the range to the cap)
# --------------------------------------------------------------------------- #
MOUNTAIN_COLUMNS = int(round(MAP_W / CURVE_STRIP))     # 1050: one per engine strip
_GRAD3 = np.array([(1, 1, 0), (-1, 1, 0), (1, -1, 0), (-1, -1, 0), (1, 0, 1), (-1, 0, 1),
                   (1, 0, -1), (-1, 0, -1), (0, 1, 1), (0, -1, 1), (0, 1, -1), (0, -1, -1)], float)


def smoothstep_np(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def _hash3(ix, iy, iz, seed):
    """Integer lattice hash (uint32 maths in uint64, so overflow just wraps)."""
    m = np.uint64(0xffffffff)
    h = (ix.astype(np.uint64) * np.uint64(73856093)) ^ (iy.astype(np.uint64) * np.uint64(19349663)) \
        ^ (iz.astype(np.uint64) * np.uint64(83492791)) ^ np.uint64((seed * 2654435761) & 0xffffffff)
    h &= m
    h ^= h >> np.uint64(16)
    h = (h * np.uint64(0x7feb352d)) & m
    h ^= h >> np.uint64(15)
    h = (h * np.uint64(0x846ca68b)) & m
    h ^= h >> np.uint64(16)
    return h


def gradient_noise3(p, seed):
    """3-D gradient (Perlin) noise, roughly in [-1, 1], for points p (..., 3)."""
    base = np.floor(p)
    f = p - base
    ii = base.astype(np.int64)
    u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0)
    out = np.zeros(p.shape[:-1])
    for dx in (0, 1):
        for dy in (0, 1):
            for dz in (0, 1):
                g = _GRAD3[(_hash3(ii[..., 0] + dx, ii[..., 1] + dy, ii[..., 2] + dz, seed)
                            % np.uint64(12)).astype(np.int64)]
                d = f - np.array([dx, dy, dz], float)
                w = ((u[..., 0] if dx else 1.0 - u[..., 0]) * (u[..., 1] if dy else 1.0 - u[..., 1])
                     * (u[..., 2] if dz else 1.0 - u[..., 2]))
                out += w * (g * d).sum(-1)
    return out


def ridged_noise3(p, seed, octaves=6):
    """Ridged multifractal in [0, 1]: sharp crests, smooth valleys, detail on the crests."""
    warp = np.stack([gradient_noise3(p * 0.5 + 17.3 * k, seed + 101 + k) for k in range(3)], -1)
    p = p + 0.35 * warp
    total, norm, amp, weight = np.zeros(p.shape[:-1]), 0.0, 1.0, np.ones(p.shape[:-1])
    for o in range(octaves):
        n = gradient_noise3(p * (2.0 ** o), seed + o)
        sig = (1.0 - np.abs(n)) ** 2 * weight
        weight = np.clip(sig * 2.0, 0.0, 1.0)
        total += sig * amp
        norm += amp
        amp *= 0.5
    return total / norm


def cap_height(u):
    """Altitude of the end cap's inner surface `u` metres beyond the end (numpy).
    Zero inside the cylinder; infinite past the pole, where there is no hull."""
    u = np.asarray(u, float)
    h = CYL_RADIUS - np.sqrt(np.clip(CYL_RADIUS ** 2 - u * u, 0.0, None))
    return np.where(u < 0.0, 0.0, np.where(u > CYL_RADIUS, np.inf, h))


def mountain_domain(side):
    """Axial extent of one end's heightfield: from the far edge of its outermost end
    row to the foot of the range."""
    if side == 0:
        return -END_ROWS * CHUNK_Y, MOUNTAIN_DEPTH
    return MAP_H - MOUNTAIN_DEPTH, MAP_H + END_ROWS * CHUNK_Y


def _river_distance(px, py, river, side):
    """Distance from each point to the river centreline near one end, and the river's
    width there. x wraps; only river samples near that end are considered."""
    if side == 0:
        sel = river.y < MOUNTAIN_DEPTH + 400.0
    else:
        sel = river.y > MAP_H - MOUNTAIN_DEPTH - 400.0
    idx = np.nonzero(sel)[0]
    idx = idx[idx < len(river.x) - 1]
    ax, ay = river.x[idx], river.y[idx]
    bx, by = river.x[idx + 1], river.y[idx + 1]
    wa = 0.5 * (river.w[idx] + river.w[idx + 1])
    best = np.full(px.shape, np.inf)
    width = np.zeros(px.shape)
    for s in range(0, len(idx), 64):
        e = slice(s, s + 64)
        apx = px[:, None] - ax[None, e]
        apx -= MAP_W * np.round(apx / MAP_W)
        apy = py[:, None] - ay[None, e]
        abx, aby = (bx - ax)[None, e], (by - ay)[None, e]
        t = np.clip((apx * abx + apy * aby) / np.maximum(abx * abx + aby * aby, 1e-9), 0.0, 1.0)
        d = np.hypot(apx - t * abx, apy - t * aby)
        k = np.argmin(d, axis=1)
        dk = d[np.arange(len(px)), k]
        better = dk < best
        best = np.where(better, dk, best)
        width = np.where(better, wa[e][k], width)
    return best, width


def mountain_height(X, Y, side, river):
    """Height and rock shade of the range at map points (X, Y) near one end.

    The envelope rises from 0 at the foot (MOUNTAIN_DEPTH in from the end), gently at
    first and then ever more steeply, to MOUNTAIN_ENVELOPE at the crest line, then falls
    in a straight run of MOUNTAIN_BACK until the back passes under the cap. Ridged noise carves peaks, spurs and gullies into it. Noise
    is sampled on a cylinder of the envelope's radius, so it wraps exactly around the
    circumference and features are about as wide around as they are long at any
    altitude (map x shrinks by (R - h) / R up there)."""
    if side == 0:
        t, u = MOUNTAIN_DEPTH - Y, -Y
    else:
        t, u = Y - (MAP_H - MOUNTAIN_DEPTH), Y - MAP_H
    t = np.maximum(t, 0.0)
    theta = X / CYL_RADIUS
    # The crest line wanders around the ring, so the summits don't stand in a row.
    q = np.stack([np.cos(theta), np.sin(theta), np.full_like(theta, 7.0 * side)], -1) \
        * (CYL_RADIUS / MOUNTAIN_CREST_WAVELENGTH)
    crest = MOUNTAIN_CREST + MOUNTAIN_CREST_WANDER * np.clip(
        2.0 * gradient_noise3(q, SEED * 31 + side), -1.0, 1.0)
    front = (np.minimum(t, crest) / crest) ** MOUNTAIN_FRONT_POWER
    back = np.clip(1.0 - (t - crest) / MOUNTAIN_BACK, 0.0, 1.0)
    env = MOUNTAIN_ENVELOPE * np.where(t <= crest, front, back)
    rho = CYL_RADIUS - np.minimum(env, 0.8 * CYL_RADIUS)
    p = np.stack([rho * np.cos(theta), rho * np.sin(theta), u], -1) / MOUNTAIN_WAVELENGTH
    ridge = ridged_noise3(p, SEED * 7919 + side * 131)
    h = env * (MOUNTAIN_FLOOR + MOUNTAIN_RELIEF * ridge)
    shade = np.clip(0.90 + 0.30 * (ridge - 0.5), 0.82, 1.08)

    # The river's gorge: a flat floor at Z_GROUND under the water and its banks, walls
    # widening with the height they climb, closing into a headwall just past the end
    # (the water stops at the end of the floor).
    near = (u > -MOUNTAIN_DEPTH - 1.0) & (u < GORGE_HEAD + 1.0)
    if river is not None and near.any():
        d, w = _river_distance(X[near], Y[near], river, side)
        floor = 0.5 * w + GORGE_BANK
        c = smoothstep_np(floor, floor + 40.0 + 1.0 * env[near], d)
        head = 1.0 - smoothstep_np(0.0, GORGE_HEAD, u[near])
        hn = h[near]
        h[near] = hn * (1.0 - (1.0 - c) * head)
    return h, shade


class MountainField:
    """One end's heightfield on the global lattice: columns every CURVE_STRIP around
    (so cells never straddle the engine's curvature cuts), rows every MOUNTAIN_GRID_Y,
    plus a ring of extra rows for the normals."""

    def __init__(self, side, river):
        y0, y1 = mountain_domain(side)
        self.side = side
        self.l0 = int(round(y0 / MOUNTAIN_GRID_Y)) - 1
        rows = int(round((y1 - y0) / MOUNTAIN_GRID_Y)) + 3
        ys = (self.l0 + np.arange(rows)) * MOUNTAIN_GRID_Y
        xs = np.arange(MOUNTAIN_COLUMNS) * CURVE_STRIP
        X, Y = np.meshgrid(xs, ys)
        self.h, self.shade = mountain_height(X, Y, side, river)
        h = self.h
        dhdx = (np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) / (2.0 * CURVE_STRIP)
        dhdy = np.gradient(h, MOUNTAIN_GRID_Y, axis=0)
        # Map x shrinks to (R - h) / R real metres up the range; the normal wants the
        # real slope, because the vertex shader rotates it without rescaling.
        scale = CYL_RADIUS / np.maximum(CYL_RADIUS - h, 1.0)
        n = np.stack([-dhdx * scale, -dhdy, np.ones_like(h)], -1)
        self.n = n / np.linalg.norm(n, axis=-1, keepdims=True)
        u = -ys if side == 0 else ys - MAP_H
        self.cap = cap_height(u)[:, None] * np.ones((1, MOUNTAIN_COLUMNS))


_MOUNTAIN_FIELDS = {}


def mountain_field(side, river):
    key = (side, id(river))
    if key not in _MOUNTAIN_FIELDS:
        _MOUNTAIN_FIELDS[key] = MountainField(side, river)
    return _MOUNTAIN_FIELDS[key]


def _cut_mountain_face(acc, corners, wet):
    """A mountain triangle ((position, normal, shade) per corner) less the river's channel,
    with a concrete wall from the channel's edge up to the rock where that is higher."""
    import shapely
    from shapely.geometry import Polygon
    P = np.array([c[0] for c in corners])
    attr = np.array([[*c[0], *c[1], c[2]] for c in corners])
    M = np.linalg.inv(np.column_stack([P[:, :2], np.ones(3)]))

    def at(x, y):
        v = np.array([x, y, 1.0]) @ M @ attr
        n = v[3:6] / np.linalg.norm(v[3:6])
        return (x, y, float(v[2])), tuple(float(q) for q in n), float(v[6])

    rest = Polygon(P[:, :2]).difference(wet)
    for tri in (t for poly in _polygons(rest) for t in _polygons(shapely.constrained_delaunay_triangles(poly))):
        pts = list(tri.exterior.coords)[:3]
        if abs(poly_area(pts)) < 1e-6:
            continue
        if poly_area(pts) < 0:
            pts.reverse()
        vs = []
        for x, y in pts:
            q, n, s = at(x, y)
            vs.append(acc.vert(*q, n=n, c=tuple(v * s for v in COL_MOUNTAIN)))
        acc.face(vs, MAT_MOUNTAIN)
    edge = wet.boundary.intersection(Polygon(P[:, :2]))
    for line in getattr(edge, "geoms", [edge]):
        if line.geom_type != "LineString":
            continue
        for a, b in zip(line.coords, line.coords[1:]):
            za, zb = at(*a)[0][2], at(*b)[0][2]
            if max(za, zb) < 0.01 or math.dist(a, b) < 1e-4:
                continue
            mid = (np.add(a, b)) / 2
            n = left(unit(sub(b, a)))
            if not wet.contains(shapely.Point(*(mid + 1e-3 * np.array(n)))):
                a, b, za, zb = b, a, zb, za               # the wall faces the channel
            acc.face([acc.vert(*b, Z_GROUND), acc.vert(*a, Z_GROUND), acc.vert(*a, max(za, 0.0)),
                      acc.vert(*b, max(zb, 0.0))], MAT_BANK)


def add_mountains(terrain, river, channel):
    """Emit the range into every chunk that overlaps it: a triangle pair per lattice
    cell, split on the flatter diagonal, with smooth normals and a per-vertex rock
    shade. Triangles wholly outside the hull (behind the range, where its back passes
    under the cap) are dropped; the cap hides them anyway. The river's channel is cut out
    of the gorge floor."""
    import shapely
    from shapely.geometry import Polygon, box
    per_chunk = int(round(CHUNK_X / CURVE_STRIP))
    for (i, j), acc in terrain.items():
        y0, y1 = j * CHUNK_Y, (j + 1) * CHUNK_Y
        for side in (0, 1):
            lo, hi = mountain_domain(side)
            a, b = max(y0, lo), min(y1, hi)
            if b <= a:
                continue
            F = mountain_field(side, river)
            wet = channel.within(i * CHUNK_X, a, (i + 1) * CHUNK_X, b)
            if not wet.is_empty:
                shapely.prepare(wet)
                # Where the channel meets the end of the map a wall closes it.
                end_y, inward = (0.0, 1.0) if side == 0 else (MAP_H, -1.0)
                cut = wet.boundary.intersection(box(i * CHUNK_X, end_y - 1e-6, (i + 1) * CHUNK_X, end_y + 1e-6))
                for line in getattr(cut, "geoms", [cut]):
                    xs = [p[0] for p in line.coords] if line.geom_type == "LineString" else []
                    if xs and max(xs) - min(xs) > 0.01:
                        x0, x1 = (max(xs), min(xs)) if inward > 0 else (min(xs), max(xs))
                        acc.face([acc.vert(x, end_y, z) for x, z in
                                  ((x0, Z_WATER - 0.5), (x1, Z_WATER - 0.5), (x1, Z_GROUND), (x0, Z_GROUND))],
                                 MAT_BANK)
            la, lb = int(round(a / MOUNTAIN_GRID_Y)), int(round(b / MOUNTAIN_GRID_Y))
            for l in range(la, lb):
                r0, r1 = l - F.l0, l + 1 - F.l0
                for kk in range(per_chunk):
                    k = i * per_chunk + kk
                    k0, k1 = k % MOUNTAIN_COLUMNS, (k + 1) % MOUNTAIN_COLUMNS
                    x0 = i * CHUNK_X + kk * CURVE_STRIP
                    x1 = i * CHUNK_X + (kk + 1) * CURVE_STRIP if kk + 1 < per_chunk else (i + 1) * CHUNK_X
                    ya, yb = l * MOUNTAIN_GRID_Y, (l + 1) * MOUNTAIN_GRID_Y
                    c = {(0, 0): (x0, ya, r0, k0), (1, 0): (x1, ya, r0, k1),
                         (1, 1): (x1, yb, r1, k1), (0, 1): (x0, yb, r1, k0)}
                    hh = {q: F.h[v[2], v[3]] for q, v in c.items()}
                    if abs(hh[(0, 0)] - hh[(1, 1)]) <= abs(hh[(1, 0)] - hh[(0, 1)]):
                        tris = (((0, 0), (1, 0), (1, 1)), ((0, 0), (1, 1), (0, 1)))
                    else:
                        tris = (((0, 0), (1, 0), (0, 1)), ((1, 0), (1, 1), (0, 1)))
                    for tri in tris:
                        if all(hh[q] < F.cap[c[q][2], c[q][3]] - 1.0 for q in tri):
                            continue
                        if not wet.is_empty and wet.intersects(Polygon([c[q][:2] for q in tri])):
                            _cut_mountain_face(acc, [((c[q][0], c[q][1], float(hh[q])),
                                                      tuple(F.n[c[q][2], c[q][3]]),
                                                      float(F.shade[c[q][2], c[q][3]])) for q in tri], wet)
                            continue
                        vs = []
                        for q in tri:
                            x, y, r, kc = c[q]
                            s = float(F.shade[r, kc])
                            vs.append(acc.vert(x, y, float(hh[q]), n=tuple(F.n[r, kc]),
                                               c=tuple(v * s for v in COL_MOUNTAIN)))
                        acc.face(vs, MAT_MOUNTAIN)


def _clip_face(pts, axis, value, above):
    """The part of a convex 3-D polygon where its coordinate `axis` is over (or under) value."""
    out = []
    for p, q in zip(pts, pts[1:] + pts[:1]):
        dp, dq = p[axis] - value, q[axis] - value
        if not above:
            dp, dq = -dp, -dq
        if dp >= 0:
            out.append(p)
        if (dp > 0 > dq) or (dp < 0 < dq):
            t = dp / (dp - dq)
            out.append(tuple(a + (b - a) * t for a, b in zip(p, q)))
    return out


class Channel:
    """The river's channel in one region: a concrete slope down to the water on each side,
    the water, and the islands with slopes of their own.

    The outline (the coping's outer edge) is cut out of the ground, the green and the
    foot of the mountains; faces belong to the chunk that holds their river sample. At
    either end of the map the channel stops at the end plane, under the mountains."""

    def __init__(self, river, reg):
        self.river, self.reg = river, reg
        self.steps = []                 # (sample, x shift) near the region
        self.outlines = []              # shapely, one per step
        from shapely.geometry import Polygon, box
        inside = box(-1e6, 0.0, 1e6, MAP_H)
        for i in range(len(river.x) - 1):
            if not (reg[1] - 200 < river.y[i] < reg[3] + 200):
                continue
            base = wrap_near(river.x[i], (reg[0] + reg[2]) / 2) - river.x[i]
            for sh in (base - MAP_W, base, base + MAP_W):
                if not (reg[0] - 200 < river.x[i] + sh < reg[2] + 200):
                    continue
                self.steps.append((i, sh))
                q = [self._p(i, -1, CHANNEL_MARGIN, sh), self._p(i + 1, -1, CHANNEL_MARGIN, sh),
                     self._p(i + 1, 1, CHANNEL_MARGIN, sh), self._p(i, 1, CHANNEL_MARGIN, sh)]
                self.outlines.append(Polygon([p[:2] for p in q]).intersection(inside))
        self.lakes = [(lake, sh) for lake in river.lakes for sh in (-MAP_W, 0.0, MAP_W) if lake.touches(reg, sh)]
        self.outlines += [lake.outline(sh) for lake, sh in self.lakes]

    def _p(self, i, side, out, sh, z=0.0):
        """A point `out` metres outside the water's edge at river sample i."""
        r = self.river
        d = side * (r.w[i] / 2 + out)
        return (float(r.x[i] + r.nx[i] * d) + sh, float(r.y[i] + r.ny[i] * d), z)

    def within(self, x0, y0, x1, y1):
        import shapely
        from shapely.geometry import box
        if not self.outlines:
            return shapely.Polygon()
        if not hasattr(self, "_tree"):
            self._tree = shapely.STRtree(self.outlines)
        cell = box(x0, y0, x1, y1)
        near = [self.outlines[k] for k in self._tree.query(cell)]
        return shapely.union_all(near).intersection(cell) if near else shapely.Polygon()

    def emit(self, acc_at, decks):
        """`decks`: the bridges' road footprints near the region, which keep the islands'
        lawn (and so the trees) from under them."""
        for lake, sh in self.lakes:
            lake.emit(acc_at, sh)
        import shapely
        from shapely.geometry import Polygon
        last = len(self.river.x) - 2
        bottom = Z_WATER - RIVER_TUCK * RIVER_DROP / RIVER_BANK_RUN
        for i, sh in self.steps:
            acc = acc_at(float(self.river.x[i]) + sh, min(float(self.river.y[i]), MAP_H - 1e-3))
            if acc is None:
                continue

            def face(pts, mat, normal=None, seed=None):
                # Upward, whichever way round, and nothing past the ends of the map. With a
                # `seed`, points have a fourth coordinate, 0..1 along the section.
                for axis_value, above in ((0.0, True), (MAP_H, False)):
                    if pts:
                        pts = _clip_face(pts, 1, axis_value, above)
                if len(pts) < 3 or abs(poly_area(pts)) < 1e-4:
                    return
                if poly_area(pts) < 0:
                    pts = pts[::-1]
                acc.face([acc.vert(*p[:3], n=normal, c=None if seed is None else (p[3], seed, 0.0))
                          for p in pts], mat)

            def slope(p0, p1, q1, q0, seed):
                """Foot p0 -> p1, top q0 -> q1: two triangles with the quad's mean normal, so
                a bank that changes width doesn't crease along the diagonal."""
                n = np.cross(np.subtract(q1, p0), np.subtract(q0, p1))
                n = n / max(1e-9, float(np.linalg.norm(n)))
                n = tuple(float(v) for v in (n if n[2] > 0 else -n))
                p0, q0, p1, q1 = (*p0, 0.0), (*q0, 0.0), (*p1, 1.0), (*q1, 1.0)
                face([p0, p1, q1], MAT_BANK, n, seed)
                face([p0, q1, q0], MAT_BANK, n, seed)

            def skirt(q0, q1, river_point):
                """Turns the concrete's edge q0 -> q1 down into the ground, on the side away
                from river_point. The ground has more vertices along that edge than the
                concrete does, and between them the curvature lifts the concrete's straight
                edge up to 2 cm off it."""
                if math.dist(q0, q1) < 0.01:
                    return
                quad = [(q0[0], q0[1], q0[2] - CHANNEL_SKIRT), (q1[0], q1[1], q1[2] - CHANNEL_SKIRT), q1, q0]
                if dot(sub(river_point, q0), left(sub(q1, q0))) < 0:     # faces right of q0 -> q1
                    quad.reverse()
                for axis_value, above in ((0.0, True), (MAP_H, False)):
                    quad = _clip_face(quad, 1, axis_value, above) if quad else quad
                if len(quad) >= 3:
                    acc.face([acc.vert(*v) for v in quad], MAT_BANK)

            # A little wider than the water shows, so its edge is under the slope.
            face([self._p(i, -1, RIVER_TUCK, sh, Z_WATER), self._p(i + 1, -1, RIVER_TUCK, sh, Z_WATER),
                  self._p(i + 1, 1, RIVER_TUCK, sh, Z_WATER), self._p(i, 1, RIVER_TUCK, sh, Z_WATER)], MAT_WATER)
            for side in (-1, 1):
                seed = self._seed(i, side)
                slope(self._p(i, side, -RIVER_TUCK, sh, bottom), self._p(i + 1, side, -RIVER_TUCK, sh, bottom),
                      self._p(i + 1, side, RIVER_BANK_RUN, sh, Z_GROUND),
                      self._p(i, side, RIVER_BANK_RUN, sh, Z_GROUND), seed)
                face([(*self._p(i, side, RIVER_BANK_RUN, sh, Z_GROUND), 0.0),
                      (*self._p(i + 1, side, RIVER_BANK_RUN, sh, Z_GROUND), 1.0),
                      (*self._p(i + 1, side, CHANNEL_MARGIN, sh, Z_GROUND), 1.0),
                      (*self._p(i, side, CHANNEL_MARGIN, sh, Z_GROUND), 0.0)], MAT_BANK, None, seed)
                skirt(self._p(i, side, CHANNEL_MARGIN, sh, Z_GROUND),
                      self._p(i + 1, side, CHANNEL_MARGIN, sh, Z_GROUND), self._p(i, side, 0.0, sh))
            if i == 0:                         # headwalls across the mouths' last sections
                self._headwall(acc, 0, sh, bottom, 1)
            if i == last:
                self._headwall(acc, last + 1, sh, bottom, -1)
            self._island(acc, i, sh, face, slope, skirt, decks, bottom)

    @staticmethod
    def _seed(i, side):
        """A section of bank's own number, 0..1 in 1/255 steps."""
        return ((i * 151 + (77 if side > 0 else 0)) % 256) / 255.0

    def _headwall(self, acc, i, sh, bottom, facing):
        """A wall across the channel at sample i, facing downstream (1) or upstream (-1)."""
        a = self._p(i, -facing, CHANNEL_MARGIN, sh, bottom)       # nx, ny is the river's left
        b = self._p(i, facing, CHANNEL_MARGIN, sh, bottom)
        pts = [a, b, (b[0], b[1], Z_GROUND), (a[0], a[1], Z_GROUND)]
        pts = _clip_face(_clip_face(pts, 1, 0.0, True), 1, MAP_H, False)
        if len(pts) >= 3:
            acc.face([acc.vert(*p) for p in pts], MAT_BANK)

    def _island(self, acc, i, sh, face, slope, skirt, decks, bottom):
        """Slopes from the waterline (ih from the centreline) up to the lawn. Toward its ends
        the island is too narrow to reach full height and becomes a concrete prow."""
        import shapely
        from shapely.geometry import Polygon
        r = self.river
        if max(r.ih[i], r.ih[i + 1]) < 0.5:
            return
        rise = RIVER_DROP / RIVER_BANK_RUN
        full = (Z_ISLAND - bottom) / rise          # run of a slope that reaches the top

        def section(k):
            foot = (float(r.ih[k]) if r.ih[k] >= 0.5 else 0.0) + RIVER_TUCK
            top = max(0.0, foot - full)
            return foot, top, bottom + min(foot, full) * rise

        def p(k, d, z):
            return (float(r.x[k] + r.nx[k] * d) + sh, float(r.y[k] + r.ny[k] * d), z)

        (f0, t0, z0), (f1, t1, z1) = section(i), section(i + 1)
        for side in (-1, 1):
            slope(p(i, side * f0, bottom), p(i + 1, side * f1, bottom),
                  p(i + 1, side * t1, z1), p(i, side * t0, z0), self._seed(i + 7919, side))
        top = [p(i, -t0, z0), p(i + 1, -t1, z1), p(i + 1, t1, z1), p(i, t0, z0)]
        if t0 <= 0.0 or t1 <= 0.0:
            if t0 > 0.0 or t1 > 0.0:
                face([v for k, v in enumerate(top) if v != top[k - 1]], MAT_BANK)
            return
        lawn = Polygon([v[:2] for v in top])
        under = [d for d in decks if d.intersects(lawn)]
        if not under:
            face(top, MAT_PARK)
            return
        for side in (-1, 1):
            skirt(p(i, side * t0, z0), p(i + 1, side * t1, z1), p(i, side * f0, bottom))
        shade = shapely.union_all(under)
        _emit_area(acc, lawn.difference(shade), Z_ISLAND, MAT_PARK)
        _emit_area(acc, lawn.intersection(shade), Z_ISLAND, MAT_BANK)


def _emit_area(acc, geom, z, mat):
    """Triangulate a flat (multi)polygon, holes included, into counter-clockwise faces."""
    import shapely
    from shapely.geometry import box
    pieces = []
    for poly in _polygons(geom):
        x0, y0, x1, y1 = poly.bounds
        k0, k1 = math.floor(x0 / CURVE_STRIP + 1e-9), math.ceil(x1 / CURVE_STRIP - 1e-9)
        if k1 - k0 <= 1:
            pieces.append(poly)
            continue
        for k in range(k0, k1):
            strip = box(k * CURVE_STRIP, y0 - 1.0, (k + 1) * CURVE_STRIP, y1 + 1.0)
            pieces += _polygons(poly.intersection(strip))
    for poly in pieces:
        if poly.area < 1e-3:
            continue
        for tri in _polygons(shapely.constrained_delaunay_triangles(poly)):
            pts = list(tri.exterior.coords)[:3]
            a = poly_area(pts)
            if abs(a) < 1e-6:
                continue
            if a < 0:
                pts.reverse()
            acc.face([acc.vert(x, y, z) for x, y in pts], mat)


def cut_terrain(terrain, park_rects, flat_polys, sloped, channel):
    """Partition every chunk into ground, park and road, with curbs on the road edges, all
    outside the river's channel.

    The road area is the union of every footprint touching the chunk, so a road
    overhanging a chunk edge is cut from both chunks. It is laid at Z_ROAD, except under
    the sloped ramp pieces, which carry their own deck. Curbs are the vertical faces from
    the road surface up to Z_GROUND along the road area's outline, facing the road;
    outline that runs along the chunk edge is the seam with a neighbour, not a curb."""
    import shapely
    import shapely.affinity
    from shapely.geometry import Polygon, box
    from shapely.geometry.polygon import orient

    flat = [Polygon(q) for q in flat_polys]
    ramps = [(Polygon(q), pa, pb, za, zb) for q, pa, pb, za, zb in sloped]
    tree = shapely.STRtree(flat + [rp[0] for rp in ramps])
    nflat = len(flat)
    eps = 1e-6

    for (i, j), acc in terrain.items():
        # Ground, parks and roads stop at the foot of the mountains; add_mountains
        # covers the rest (all of rows 0 and 63, and every row beyond the ends).
        x0, y0 = i * CHUNK_X, max(j * CHUNK_Y, MOUNTAIN_DEPTH)
        x1, y1 = x0 + CHUNK_X, min((j + 1) * CHUNK_Y, MAP_H - MOUNTAIN_DEPTH)
        if y1 - y0 < 1e-6:
            continue
        cell = box(x0, y0, x1, y1)

        here, ramps_here = [], []
        for sh in (0.0, MAP_W, -MAP_W):         # either image of a road across the X seam
            for k in tree.query(box(x0 + sh, y0, x1 + sh, y1)):
                if k < nflat:
                    here.append(flat[k] if sh == 0.0 else shapely.affinity.translate(flat[k], -sh))
                elif sh == 0.0:                 # ramps are drawn in their own image only
                    ramps_here.append(ramps[k - nflat])
        roads = shapely.union_all(here + [rp[0] for rp in ramps_here]).intersection(cell)
        wet = channel.within(x0, y0, x1, y1)
        roads = roads.difference(wet)
        parks = shapely.union_all([box(*b) for b in park_rects[(i, j)]]).difference(roads).difference(wet)
        ground = cell.difference(roads).difference(parks).difference(wet)

        _emit_area(acc, ground, Z_GROUND, MAT_GROUND)
        _emit_area(acc, parks, Z_GROUND, MAT_PARK)
        ramp_area = shapely.union_all([rp[0] for rp in ramps_here])
        _emit_area(acc, roads.difference(ramp_area), Z_ROAD, MAT_ROAD)

        def floor_z(x, y):
            for poly, pa, pb, za, zb in ramps_here:
                if poly.distance(shapely.Point(x, y)) < 1e-3:
                    dx, dy = pb[0] - pa[0], pb[1] - pa[1]
                    t = ((x - pa[0]) * dx + (y - pa[1]) * dy) / (dx * dx + dy * dy)
                    return za + (zb - za) * min(1.0, max(0.0, t))
            return Z_ROAD

        def on_cell_edge(ax, ay, bx, by):
            return ((abs(ax - x0) < eps and abs(bx - x0) < eps) or
                    (abs(ax - x1) < eps and abs(bx - x1) < eps) or
                    (abs(ay - y0) < eps and abs(by - y0) < eps) or
                    (abs(ay - y1) < eps and abs(by - y1) < eps))

        for poly in _polygons(roads):
            poly = orient(poly, 1.0)            # road on the left of every ring
            for ring in (poly.exterior, *poly.interiors):
                pts = list(ring.coords)
                for (ax, ay), (bx, by) in zip(pts, pts[1:]):
                    if on_cell_edge(ax, ay, bx, by) or math.hypot(bx - ax, by - ay) < 1e-4:
                        continue
                    za, zb = floor_z(ax, ay), floor_z(bx, by)
                    if Z_GROUND - za < 1e-4 and Z_GROUND - zb < 1e-4:
                        continue
                    quad = [(bx, by, zb), (ax, ay, za), (ax, ay, Z_GROUND), (bx, by, Z_GROUND)]
                    quad = [v for k, v in enumerate(quad) if v != quad[k - 1]]
                    acc.face([acc.vert(*v) for v in quad], MAT_CURB)


def _deck_shadows(bridges, margin=2.0):
    """What lies under each bridge, and `margin` either side, as shapely polygons."""
    from shapely.geometry import Polygon
    return [Polygon([(x + sh, y) for x, y in
                     rect_poly(br.at(br.stone0), br.at(br.stone1), MAJOR_WIDTH / 2 + margin)])
            for br, sh in bridges]


def build_chunk_meshes(r, include_buildings=True):
    """Bin everything into per-chunk MeshAccs. Pure Python - no Blender needed, so the
    exporter can call it too. Returns (terrain, lod0, lod1, monuments, bridge_count)."""
    reg = r["region"]
    river = r["river"]
    R, PL = MAT_ROAD, MAT_PLATFORM

    ci0, cj0 = int(reg[0] // CHUNK_X), int(reg[1] // CHUNK_Y)
    ci1, cj1 = int(math.ceil(reg[2] / CHUNK_X)), int(math.ceil(reg[3] / CHUNK_Y))
    # A region touching an end also owns the rows beyond it, where the mountains
    # stand under the cap.
    if reg[1] <= 0.0:
        cj0 = -END_ROWS
    if reg[3] >= MAP_H:
        cj1 = int(round(MAP_H / CHUNK_Y)) + END_ROWS
    terrain, lod0, lod1 = {}, {}, {}
    for i in range(ci0, ci1):
        for j in range(cj0, cj1):
            terrain[(i, j)] = MeshAcc()
            lod0[(i, j)] = MeshAcc()
            lod1[(i, j)] = MeshAcc()

    def chunk_of(x, y):
        return int(math.floor(x / CHUNK_X)), int(math.floor(y / CHUNK_Y))

    def acc_at(store, x, y):
        return store.get(chunk_of(x, y))

    # Ground, parks and roads are a partition of each chunk rather than stacked layers,
    # because the roads sit below the ground: the ground needs real holes. The park
    # rectangles are only collected here; the partition is cut once the roads are known.
    park_rects = {k: [] for k in terrain}
    for (i, j) in terrain:                                   # green border band
        x0, y0 = i * CHUNK_X, j * CHUNK_Y
        x1, y1 = x0 + CHUNK_X, min(MAP_H, y0 + CHUNK_Y)
        for by0, by1 in ((MOUNTAIN_DEPTH, GREEN_BORDER),       # the outer half is mountain
                         (MAP_H - GREEN_BORDER, MAP_H - MOUNTAIN_DEPTH)):
            gy0, gy1 = max(y0, by0), min(y1, by1)
            if gy1 > gy0:
                park_rects[(i, j)].append((x0, gy0, x1, gy1))

    px0, py0 = r["park_origin"]                              # parks
    pmask = r["parks"]
    for (i, j) in terrain:
        # CHUNK_X is not a whole number of cells (502 / 2.5 = 200.8), so chunk edges
        # fall mid-cell. Take every cell the chunk overlaps, keep the rects at their
        # true raster position, and clip them to the chunk: neighbours then meet
        # exactly at the shared edge instead of leaving a gap or drifting by a
        # fraction of a cell.
        x0, y0 = i * CHUNK_X, j * CHUNK_Y
        x1, y1 = x0 + CHUNK_X, min(MAP_H, y0 + CHUNK_Y)
        ix0 = max(0, int(math.floor((x0 - px0) / PARK_CELL)))
        jy0 = max(0, int(math.floor((y0 - py0) / PARK_CELL)))
        ix1 = min(pmask.shape[1], int(math.ceil((x1 - px0) / PARK_CELL)))
        jy1 = min(pmask.shape[0], int(math.ceil((y1 - py0) / PARK_CELL)))
        if ix1 <= ix0 or jy1 <= jy0:
            continue
        sub_mask = pmask[jy0:jy1, ix0:ix1]
        for rx0, ry0, rx1, ry1 in mask_to_rects(sub_mask, px0 + ix0 * PARK_CELL,
                                                py0 + jy0 * PARK_CELL, PARK_CELL):
            rx0, ry0 = max(rx0, x0), max(ry0, y0)
            rx1, ry1 = min(rx1, x1), min(ry1, y1)
            if rx1 - rx0 > 1e-6 and ry1 - ry0 > 1e-6:
                park_rects[(i, j)].append((rx0, ry0, rx1, ry1))

    for gx0, gy0, gx1, gy1 in r["grid_parks"]:               # the strips' lawns and riverside green, and the forests
        for i in range(max(ci0, int(gx0 // CHUNK_X)), min(ci1, int(gx1 // CHUNK_X) + 1)):
            for j in range(max(cj0, int(gy0 // CHUNK_Y)), min(cj1, int(gy1 // CHUNK_Y) + 1)):
                rx0, ry0 = max(gx0, i * CHUNK_X), max(gy0, j * CHUNK_Y)
                rx1, ry1 = min(gx1, (i + 1) * CHUNK_X), min(gy1, (j + 1) * CHUNK_Y)
                if rx1 - rx0 > 1e-6 and ry1 - ry0 > 1e-6:
                    park_rects[(i, j)].append((rx0, ry0, rx1, ry1))

    bridges = []                                             # (bridge, x shift) near the region
    for br in r["bridges"].values():
        a, b = br.at(0.0), br.at(br.length)
        for sh in (-MAP_W, 0.0, MAP_W):
            if (max(a[0], b[0]) + sh > reg[0] - 200 and min(a[0], b[0]) + sh < reg[2] + 200
                    and max(a[1], b[1]) > reg[1] - 200 and min(a[1], b[1]) < reg[3] + 200):
                bridges.append((br, sh))
    shift = shift_x

    channel = Channel(river, reg)
    channel.emit(lambda x, y: acc_at(terrain, x, y), _deck_shadows(bridges))

    # Roads. Everything at grade is collected as 2-D footprints; their union is cut out
    # of the ground and laid at Z_ROAD. A bridge's roadway is emitted directly: its ramp
    # rises out of the cut, and the stone under and beside it is instanced modules
    # (bridges.bin), not terrain.
    flat_polys = []      # at-grade footprints: road surface at Z_ROAD
    sloped = []          # ramp pieces still below ground: (quad, pa, pb, za, zb)

    def emit_deck(pa, pb, za, zb, half):
        seg_len = max(1e-6, math.dist(pa, pb))
        for (i, j), acc in terrain.items():
            c = clip_segment(pa, pb, i * CHUNK_X, j * CHUNK_Y,
                             (i + 1) * CHUNK_X, (j + 1) * CHUNK_Y)
            if not c or math.dist(*c) < 0.01:
                continue
            # In two halves: where the roadway leaves the flat road, that has a vertex on
            # the centreline, and without one here the curvature would open a crack.
            q = rect_poly(c[0], c[1], half)       # q0, q1 right side; q2, q3 left side
            z0 = za + (zb - za) * math.dist(pa, c[0]) / seg_len
            z1 = za + (zb - za) * math.dist(pa, c[1]) / seg_len
            for a, b, cc, d in ((q[0], q[1], c[1], c[0]), (c[0], c[1], q[2], q[3])):
                acc.face([acc.vert(a[0], a[1], z0), acc.vert(b[0], b[1], z1),
                          acc.vert(cc[0], cc[1], z1), acc.vert(d[0], d[1], z0)], R)

    for br, sh in bridges:
        half = MAJOR_WIDTH / 2
        for s0, s1 in ((0.0, br.start), (br.end, br.length)):
            if s1 - s0 > 0.01:
                flat_polys.append(rect_poly(shift(br.at(s0), sh), shift(br.at(s1), sh), half))
        for (s0, z0), (s1, z1) in zip(br.nodes, br.nodes[1:]):
            pa, pb = shift(br.at(s0), sh), shift(br.at(s1), sh)
            if max(z0, z1) <= Z_GROUND + 1e-4:
                sloped.append((rect_poly(pa, pb, half), pa, pb, z0, z1))
            emit_deck(pa, pb, z0, z1, half)
    for a, b, ei in r["majors"]:
        if ei in r["bridges"]:
            continue
        if max(a[0], b[0]) < reg[0] - 200 or min(a[0], b[0]) > reg[2] + 200:
            continue
        if max(a[1], b[1]) < reg[1] - 200 or min(a[1], b[1]) > reg[3] + 200:
            continue
        flat_polys.append(rect_poly(a, b, MAJOR_WIDTH / 2))
    for s in r["streets"]:
        for a, b in zip(s, s[1:]):
            flat_polys.append(rect_poly(a, b, MINOR_WIDTH / 2))
        for p in s[1:-1]:
            flat_polys.append(circle_poly(p, MINOR_WIDTH / 2, 12))

    for a, b, half in r["grid_streets"]:
        flat_polys.append(rect_poly(a, b, half))

    monuments = []
    for i, h in enumerate(r["hubs"]):
        size = r["sizes"][i]
        _, road_r, plat_r, _ = ROUNDABOUT_TYPES[size]
        for sh in (-MAP_W, 0.0, MAP_W):
            p = (h[0] + sh, h[1])
            if not (reg[0] - 200 < p[0] < reg[2] + 200 and reg[1] - 200 < p[1] < reg[3] + 200):
                continue
            flat_polys.append(circle_poly(p, road_r, 32))
            acc = acc_at(terrain, *p)
            if acc is None:
                continue
            # the platform stands on the sunken roadway, so its kerb starts at Z_ROAD
            add_prism(acc, circle_poly(p, plat_r, 32), PLATFORM_HEIGHT - Z_ROAD, PL, z0=Z_ROAD)
            monuments.append((p, size))

    cut_terrain(terrain, park_rects, flat_polys, sloped, channel)
    add_mountains(terrain, river, channel)

    if include_buildings:
        for T, poly in r["buildings"]:
            k = chunk_of(sum(p[0] for p in poly) / 4, sum(p[1] for p in poly) / 4)
            if k not in lod0:
                continue
            if T.courtyard:
                add_courtyard_building(lod0[k], poly, T.H)
            else:
                add_prism(lod0[k], poly, T.H)
            add_prism(lod1[k], poly, T.H)
    return terrain, lod0, lod1, monuments, len(bridges)


def build_blender(r):
    old = bpy.data.collections.get("ParisCity")
    if old:
        for o in list(old.objects):
            bpy.data.objects.remove(o, do_unlink=True)
        bpy.data.collections.remove(old)
    for m in list(bpy.data.meshes):
        if m.users == 0:
            bpy.data.meshes.remove(m)
    coll = bpy.data.collections.new("ParisCity")
    bpy.context.scene.collection.children.link(coll)
    mats = [get_material("City_Ground", COL_GROUND), get_material("City_Park", COL_PARK),
            get_material("City_Road", COL_ROAD), get_material("City_Platform", COL_PLATFORM),
            get_material("City_Water", COL_WATER), get_material("City_Gold", COL_GOLD),
            get_material("City_Monument", COL_MONUMENT)]
    m_bld = get_material("City_Building", COL_BUILDING)
    mats += [m_bld, get_material("City_Curb", COL_CURB),       # indices 7 to 10
             get_material("City_Mountain", COL_MOUNTAIN), get_material("City_Bank", COL_BANK)]
    terrain, lod0, lod1, monuments, bridges = build_chunk_meshes(r)

    def chunk_of(x, y):
        return int(math.floor(x / CHUNK_X)), int(math.floor(y / CHUNK_Y))

    roots = {}
    for (i, j) in terrain:
        base = f"Chunk_{i:03d}_{j:03d}"
        centre = ((i + 0.5) * CHUNK_X, (j + 0.5) * CHUNK_Y)
        root = make_empty(base, coll, (*centre, 0), size=25)
        roots[(i, j)] = (root, centre)
        make_object(base + "_Terrain", terrain[(i, j)], mats, coll, parent=root, origin=centre)
        if lod0[(i, j)].faces:
            grp = make_empty(base + "_Buildings", coll, parent=root, size=10)
            for lod, acc in (("LOD0", lod0[(i, j)]), ("LOD1", lod1[(i, j)])):
                o = make_object(f"{base}_Buildings_{lod}", acc, [m_bld], coll,
                                parent=grp, origin=centre)
                if lod == "LOD1":
                    o.hide_set(True)
                    o.hide_render = True

    for n_, (p, size) in enumerate(monuments):
        root, centre = roots[chunk_of(*p)]
        make_empty(f"Monument_{ROUNDABOUT_TYPES[size][0]}_{n_:03d}", coll,
                   (p[0] - centre[0], p[1] - centre[1], PLATFORM_HEIGHT), parent=root, size=8)
    smlh = {ROUNDABOUT_TYPES[t][0]: sum(1 for _, s_ in monuments if s_ == t) for t in (0, 1, 2)}
    print(f"  {len(terrain)} chunks, {len(monuments)} roundabouts {smlh}, "
          f"{bridges} bridges (roadways only: the stonework is the engine's)")


if __name__ == "__main__":
    generate()
