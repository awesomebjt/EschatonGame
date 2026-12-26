"""
riverwalk_shapes.py  --  the riverwalks' and marinas' cross-section and what stands on them.

Shared by riverwalk.py (which lays them along the banks), forma_riverwalk.py and forma_marina.py (the models).

Across the bank, `u` runs from the water's old edge out into the river (negative: up the bank). From the street:

    -6.8 .. -6.0    the bank's coping, as it was
    -6.0 .. WALL    the street's level (z = 0) carried on over the concrete slope: the upper quay
    WALL            a wall down to the walk
    WALL .. out     the walk, WALK_Z, out to OUT where the river is wide, less where it is narrow
    out             its edge, a kerb KERB high, and a wall down through the bed

Module-local axes: x along the bank, y away from the river, so that -y looks out over it. The riverwalk's modules have
their origin on the wall's line at the walk's level; the rail's on the wall's line at the street's level. The marinas'
have theirs on the water (z = 0), a dock's x running out along it, a boat's toward its bow.
"""

LID = -6.0              # the coping's inner edge (paris_city.RIVER_BANK_RUN)
WALL = 0.3              # clear of the slope, whose foot is at 0
WALK_Z = -2.3           # 0.7 m over the water
RISE = -WALK_Z
OUT, OUT_NARROW = 12.3, 5.0
WIDE, NARROW = 100.0, 75.0      # the river's width from which the walk is OUT, and at which it is OUT_NARROW
KERB, KERB_W = 0.10, 0.35
FOOT = -8.4             # its outer wall goes down to here: the bed is at most 5 m under the water
RAMP_W = 2.3            # the ramps', along the wall
LANE = 9.6              # u of the middle of where people walk
CLEAR = 3.3             # m under anything one may walk beneath

PAVILION_D = 5.5        # a pavilion's depth
ROOF = 4.0              # its roof over the walk, 1.7 m over the street
TERRACE = 2.6           # how far its tables stand out before it

# What stands against the wall: how much of it each takes, m.
EATERIES = {"quay_grill": 12, "quay_oysters": 12, "quay_trattoria": 12, "quay_brasserie": 12, "quay_cafe": 8, "quay_gelato": 8,
            "quay_wine_bar": 8, "quay_tea_house": 8}
SHOPS = {"quay_books": 8, "quay_flowers": 8, "quay_records": 8, "quay_gallery": 8, "quay_prints": 8, "quay_kayaks": 12}
PAVILIONS = EATERIES | SHOPS
PLACES = {"stair": 4, "amphi": 12, "garden": 8}
HARBOUR = {"harbour": 12}
LOOSE = ["quay_bench", "planter", "lifebuoy", "rail", "landing"]
RIVERWALK = list(PAVILIONS) + list(PLACES) + list(HARBOUR) + LOOSE
ACCENTS = 8

RAIL = 4.0              # m of railing in a module
LANDING = (14.0, 4.0)   # the floating stage, along the walk and out from it
DOCK_Z = 0.5            # a dock's top over the water

DOCK, DOCK_W = 6.0, 2.4         # a length of dock
FINGER, FINGER_W = 8.0, 0.9     # and of the fingers between the boats
DOCKS = ["dock", "finger", "pile", "head"]
# Boats: length, beam.
BOATS = {"cruiser": (10.4, 3.4), "yacht": (10.0, 3.2), "runabout": (6.6, 2.2), "launch": (8.4, 2.6), "rowboat": (4.0, 1.4),
         "taxi": (13.6, 3.8), "houseboat": (15.0, 4.2)}
MARINA = DOCKS + list(BOATS)

# -- who is out on the river (boats.py) --------------------------------------------------------------
CRUISE = 4.2        # m/s: every boat on a lane goes at the lane's speed, so none meets another
# How many of each go by, and who is aboard: (x, y, their feet or the cushion, degrees they face from the bow, sitting,
# how often there is somebody).
TAXI_ROWS = (-3.55, -2.6, -1.65, -0.7, 0.25, 1.2)
AFLOAT = {
    "taxi": (4, [(2.65, 0.0, 0.88, 0.0, False, 1.0), (-5.2, -0.9, 0.88, 200.0, False, 0.6), (-5.9, 0.7, 0.88, 160.0, False, 0.5)]
             + [(x, s * 0.94, 1.33, 0.0, True, 0.65) for x in TAXI_ROWS for s in (-1, 1)]),
    "launch": (4, [(1.7, 0.0, 0.71, 0.0, False, 1.0)] + [(x, s * 0.76, 0.95, -90.0 * s, True, 0.7) for x in (-2.3, -1.4, -0.5, 0.4) for s in (-1, 1)]),
    "runabout": (3, [(-0.55, 0.4, 0.88, 0.0, True, 1.0), (-0.55, -0.4, 0.88, 0.0, True, 0.7), (-1.6, 0.4, 0.88, 0.0, True, 0.4), (-1.6, -0.4, 0.88, 0.0, True, 0.4)]),
    "cruiser": (3, [(-0.35, 0.35, 2.6, 0.0, False, 1.0), (-1.25, -0.4, 2.95, 0.0, True, 0.5), (-4.6, 0.5, 1.45, 0.0, True, 0.6), (-3.2, -0.8, 1.06, 60.0, False, 0.4)]),
}
LIT = ("taxi", "launch")       # with lamps under their roofs
# Their lights at night: the masthead's height, and how far out, up and forward the red and green are.
LIGHTS = {"taxi": (3.2, 1.75, 2.6, 3.2), "launch": (2.95, 1.2, 2.4, 1.9), "runabout": (1.55, 0.8, 0.95, 0.4), "cruiser": (4.05, 1.2, 2.2, 0.4)}
