"""
prop_shapes.py  --  the small things set about the parks: what each is, how big, what collides.

Shared by forma_props.py (the models) and paths.py (which places them, into world/props.bin). For
now the one prop is a park bench.

Module-local axes, as the stations' (station_shapes.py): x along the bench, y across it with the
seat's front at y = 0 facing -y, z up from the ground. paths.py turns each so -y faces its path.
"""

PROPS = ["bench"]

BENCH_HALF = 0.9            # m: half its length
SEAT_Z = 0.45               # the seat's top
SEAT_DEPTH = 0.44           # front edge to back
BACK_TOP = 0.86             # the backrest's top
BACK_Y = (0.40, 0.50)       # where the backrest stands, front to back (it leans back a little)
ARM_Z = 0.66                # the armrests' top
FOOT = 0.56                 # the iron sides' footprint, front to back


def collision():
    """Name -> boxes (x0, y0, z0, x1, y1, z1): the seat, solid to the ground so nothing is under it
    to catch on, and the backrest."""
    h = BENCH_HALF
    return {"bench": [(-h, 0.0, 0.0, h, SEAT_DEPTH, SEAT_Z),
                      (-h, BACK_Y[0], SEAT_Z, h, BACK_Y[1] + 0.04, BACK_TOP)]}
