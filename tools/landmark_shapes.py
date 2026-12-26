"""
landmark_shapes.py  --  what stands on the roundabouts' platforms: bronze statues and domed halls.

Shared by forma_landmarks.py (the models) and export_chunks.py (which places them, into world/landmarks.bin,
and lists them with their collision in the manifest's `landmarks` block).

    statues    on every S and M roundabout, one of five bronze figures on a stone pedestal, picked by a hash
               of the roundabout's place and the seed: Goddard holding a rocket, Edison a light bulb, Einstein
               a model atom, an astronaut of the 1960s holding his helmet, an engineer in a jacket holding a
               GPU. An S statue is 5.3 m to the crown of its head, an M one 10.1 m: the gold columns' heights,
               which the monuments' lights and the pigeons' roofs go by
    dome_hall  on every L roundabout, a domed hall in the old domes' off-white stone and on their footprint:
               a drum 65 m round and 40 m high, buttressed, with lancet windows, under a pointed ribbed dome
               and a lantern, 105 m to its finial

Module-local axes: x and y level, z up from the platform; a statue faces -y.
"""

import math
import zlib

STATUES = ["goddard", "edison", "einstein", "astronaut", "engineer"]
# Per platform size: the figure's scale (life is a 1.80 m man), the pedestal's height and half-width and
# its plinth's half-width.
SIZES = {
    "s": dict(k=1.85, ped=2.0, half=1.05, plinth=1.45),
    "m": dict(k=3.6, ped=3.6, half=2.0, plinth=2.7),
}
LANDMARKS = [f"{s}_{z}" for z in ("s", "m") for s in STATUES] + ["dome_hall", "steps"]

# The steps up to a platform: a flight out over the roadway's edge, clear of the inmost lane. y = 0 is the platform's edge.
STEPS_W, STEPS_N, STEPS_TREAD = 6.0, 6, 0.34
STEPS_Z = (-0.12, 1.5)      # the road, and the platform (paris_city.PLATFORM_HEIGHT)
STEPS_IN = 0.8              # how far the flight's back is let into the platform, whose edge is a polygon
FLIGHTS = {0: 4, 1: 4, 2: 8}

FIGURE_H = 1.80             # a life-size figure, crown of the head
PLINTH = 0.35               # the plinth's height, as a fraction of the pedestal's

# The hall.
HALL_R = 65.0               # its footprint: the old drum's radius
DRUM_R = 60.0               # the wall, inside the buttresses
DRUM_H = 40.0
BAYS = 24
DOME_R = 58.0               # the dome's springing
DOME_Z = 41.5
DOME_TOP = 97.0             # the dome's crown; the lantern stands on it
LANTERN_R = 5.0
TOP = 105.0                 # the finial


def top(size):
    """A statue's height over the platform, to the crown of its head."""
    z = SIZES[size]
    return z["ped"] + FIGURE_H * z["k"]


def pick(x, y, seed):
    """Which figure stands on the roundabout at (x, y)."""
    h = zlib.crc32(f"statue|{seed}|{round(x, 1)}|{round(y, 1)}".encode())
    return STATUES[h % len(STATUES)], (h >> 8) % 3600 / 3600.0 * 2.0 * math.pi


def _box(x0, y0, z0, x1, y1, z1):
    return (x0, y0, z0, x1, y1, z1)


def _quad(a, b, c, d):
    return [(a, b, c), (a, c, d)]


def _ring(r, z):
    return [(r * math.cos(2 * math.pi * k / BAYS), r * math.sin(2 * math.pi * k / BAYS), z) for k in range(BAYS)]


def dome_profile(n=8):
    """The dome's outline from its springing to its crown, (r, z): a pointed (two-centred) arch, each arc
    centred 0.35 of the span in from the far side."""
    c = 0.35 * DOME_R                       # the arc's centre, out from the axis on the far side
    rad = DOME_R + c                        # its radius
    z_c = DOME_Z
    zt = z_c + math.sqrt(rad * rad - c * c)
    sc = (DOME_TOP - DOME_Z) / (zt - z_c)  # squashed to the crown's height
    out = []
    for k in range(n + 1):
        a = math.acos(c / rad) * k / n      # from the springing up
        x = rad * math.cos(a) - c
        out.append((max(x, 0.0), z_c + rad * math.sin(a) * sc))
    out[-1] = (0.0, DOME_TOP)
    return out


def steps():
    """(front edge, height) of each step, the lowest first; the last is level with the platform."""
    rise = (STEPS_Z[1] - STEPS_Z[0]) / STEPS_N
    return [(-STEPS_TREAD * (STEPS_N - 1 - k), STEPS_Z[0] + rise * (k + 1) + (0.01 if k == STEPS_N - 1 else 0.0)) for k in range(STEPS_N)]


def collision():
    """Name -> boxes, or (boxes, triangles). A statue: its plinth, pedestal and the figure's bulk. The hall:
    its drum and dome as triangles, nobody being able to go in."""
    out = {"steps": [_box(-STEPS_W / 2, y, STEPS_Z[0] - 0.2, STEPS_W / 2, STEPS_IN, z) for y, z in steps()]}
    for size, z in SIZES.items():
        p, h, k = z["ped"], z["half"], z["k"]
        boxes = [_box(-z["plinth"], -z["plinth"], 0.0, z["plinth"], z["plinth"], p * PLINTH),
                 _box(-h, -h, 0.0, h, h, p),
                 _box(-0.32 * k, -0.22 * k, p, 0.32 * k, 0.22 * k, p + FIGURE_H * k)]
        for s in STATUES:
            out[f"{s}_{size}"] = boxes
    tris = []
    lo, hi = _ring(HALL_R, 0.0), _ring(DRUM_R + 0.5, DRUM_H)
    ring_lo = _ring(DRUM_R + 0.5, 0.0)
    for k in range(BAYS):
        n = (k + 1) % BAYS
        # The wall, at the buttresses' faces low down, and up to the cornice.
        tris += _quad(ring_lo[k], ring_lo[n], hi[n], hi[k])
        tris += _quad(lo[k], lo[n], (*lo[n][:2], 1.5), (*lo[k][:2], 1.5))
    prof = dome_profile(6)
    rings = [_ring(r, z) for r, z in [(DRUM_R + 0.5, DRUM_H)] + prof[:-1]]
    for a, b in zip(rings, rings[1:]):
        for k in range(BAYS):
            n = (k + 1) % BAYS
            tris += _quad(a[k], a[n], b[n], b[k])
    apex = (0.0, 0.0, DOME_TOP)
    for k in range(BAYS):
        tris.append((rings[-1][k], rings[-1][(k + 1) % BAYS], apex))
    out["dome_hall"] = ([_box(-LANTERN_R, -LANTERN_R, DOME_TOP - 2.0, LANTERN_R, LANTERN_R, DOME_TOP + 5.0)], tris)
    return out


def plan(hubs, sizes, platform_height, seed, radii=(15.0, 40.0, 70.0)):
    """landmarks.bin's rows: (module, roundabout's number, x, y, z, heading, stretch, slope)."""
    rows = []
    for i, h in enumerate(hubs):
        size = sizes[i]
        for k in range(FLIGHTS[size]):
            a = 2.0 * math.pi * (k + 0.5) / FLIGHTS[size]
            rows.append(("steps", i, h[0] + radii[size] * math.cos(a), h[1] + radii[size] * math.sin(a), 0.0, a + math.pi / 2, 1.0, 0.0))
        if size == 2:
            rows.append(("dome_hall", i, h[0], h[1], platform_height, 0.0, 1.0, 0.0))
            continue
        who, heading = pick(h[0], h[1], seed)
        rows.append((f"{who}_{'s' if size == 0 else 'm'}", i, h[0], h[1], platform_height, heading, 1.0, 0.0))
    return rows
