"""
prop_shapes.py  --  the small things set about the parks: what each is, how big, what collides.

Shared by forma_props.py (the models) and paths.py (which places them, into world/props.bin): benches by the paths, and in
the forests' clearings logs to sit on round a ring of stones, boulders and patches of flowers.

Module-local axes, as the stations' (station_shapes.py): x along the bench, y across it with the
seat's front at y = 0 facing -y, z up from the ground. paths.py turns each so -y faces its path.
"""

PROPS = ["bench", "log", "hearth", "boulders", "flowers"]

BENCH_HALF = 0.9            # m: half its length
SEAT_Z = 0.45               # the seat's top
SEAT_DEPTH = 0.44           # front edge to back
BACK_TOP = 0.86             # the backrest's top
BACK_Y = (0.40, 0.50)       # where the backrest stands, front to back (it leans back a little)
ARM_Z = 0.66                # the armrests' top
FOOT = 0.56                 # the iron sides' footprint, front to back

LOG_HALF, LOG_R = 1.5, 0.27 # a felled trunk, bedded in a little; its middle line on y = LOG_R, its front at y = 0
LOG_Z = 0.46                # its top, hewn flat
HEARTH_R = 0.75             # the ring of stones
BOULDERS = [(-0.75, 0.1, 0.75, 0.95), (0.55, 0.45, 0.55, 0.60), (0.35, -0.65, 0.38, 0.36)]     # x, y, radius, height
FLOWERS_R = 1.3             # a patch


def collision():
    """Name -> boxes (x0, y0, z0, x1, y1, z1): the seat, solid to the ground so nothing is under it
    to catch on, and the backrest."""
    h = BENCH_HALF
    return {"bench": [(-h, 0.0, 0.0, h, SEAT_DEPTH, SEAT_Z),
                      (-h, BACK_Y[0], SEAT_Z, h, BACK_Y[1] + 0.04, BACK_TOP)],
            "log": [(-LOG_HALF, 0.0, 0.0, LOG_HALF, 2 * LOG_R, LOG_Z)],
            "hearth": [(-HEARTH_R * 0.8, -HEARTH_R * 0.8, 0.0, HEARTH_R * 0.8, HEARTH_R * 0.8, 0.18)],
            "boulders": [(x - 0.75 * r, y - 0.75 * r, 0.0, x + 0.75 * r, y + 0.75 * r, h) for x, y, r, h in BOULDERS],
            "flowers": []}
