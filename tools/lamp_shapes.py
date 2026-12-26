"""
lamp_shapes.py  --  the street lamps: what each is, how big, what collides, and where its light comes from.

Shared by forma_lamps.py (the models) and street_lamps.py (which places them, into world/lamps.bin). The
engine draws the light itself (src/render/lamp_lights.*): a glow at each lamp's `glow` point, and a pool
of light on the ground and the walls round it, `reach` metres across at its edge.

Module-local axes, as the benches' (prop_shapes.py): x along the kerb or path, y across it, z up from the
ground. A street lamp's arm reaches toward -y, which street_lamps.py turns to face the road; a park lamp
is round, its heading only varies it.

    street_lamp   a tapering iron column 7.5 m tall on a fluted base, a swan-neck arm 1.6 m out over the
                  road and a lantern hanging from it: the old city's and the strips' streets
    park_lamp     a slimmer column 3.8 m tall with a four-sided lantern on top: the parks' paved paths, and the
                  concourses of the stations at the strips' ends
    station_lamp  a long glass trough under a roof of the stations' platforms; its z = 0 is the roof's underside
    dock_lamp     a bollard 1 m tall with a lit head, along the marinas' docks (riverwalk.py)
"""

LAMPS = ["street_lamp", "park_lamp", "station_lamp", "dock_lamp"]

STREET_H = 7.5              # the arm's top
STREET_ARM = 1.6            # how far it reaches over the road
STREET_HEAD_Z = 6.85        # the lantern's middle
POST_R = (0.14, 0.08)       # the column's radius at its foot and its top
BASE = (0.22, 1.1)          # the base's half-width and height

PARK_H = 3.8
PARK_HEAD_Z = 3.45
PARK_POST_R = (0.09, 0.06)

# Where the light is, module-local, and how far it reaches (the pool's radius, m) and how bright it is
# at its middle (the engine's units: 1 is about the column's light by day on the floor). A street lamp
# lights its stretch of road and pavement and the walls behind; a park lamp a smaller pool round itself.
LIGHT = {
    "street_lamp": dict(glow=(0.0, -STREET_ARM, STREET_HEAD_Z), reach=16.0, power=1.0),
    "park_lamp": dict(glow=(0.0, 0.0, PARK_HEAD_Z), reach=10.0, power=0.8),
    "station_lamp": dict(glow=(0.0, 0.0, -0.12), reach=11.0, power=0.8),
    "dock_lamp": dict(glow=(0.0, 0.0, 0.92), reach=6.0, power=0.5),
}


def collision():
    """Name -> boxes (x0, y0, z0, x1, y1, z1): the column and its base; the arm and lantern are out of
    reach overhead."""
    b, h = BASE
    r = POST_R[0]
    pb = 0.16
    return {"street_lamp": [(-b, -b, 0.0, b, b, h), (-r, -r, h, r, r, STREET_H - 0.5)],
            "park_lamp": [(-pb, -pb, 0.0, pb, pb, 0.6), (-PARK_POST_R[0], -PARK_POST_R[0], 0.6,
                                                         PARK_POST_R[0], PARK_POST_R[0], PARK_H - 0.6)],
            "station_lamp": [], "dock_lamp": [(-0.09, -0.09, 0.0, 0.09, 0.09, 1.05)]}
