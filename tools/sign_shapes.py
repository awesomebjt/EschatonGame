"""
sign_shapes.py  --  the street signs: what they are, how big, and what the game writes on them.

Shared by forma_signs.py (the models) and street_signs.py (which places them, into world/street_signs.bin).
On a corner stands a post with two blades, one over the other, each along the way it names, the broader way's
on top. A kind of way has a colour and a length of its own.

    corner       a post with both its blades, for the skyscraper grid, where all is square: an avenue's over
                 a street's. Placed with heading 0, x across the strips and y along them
    post         a post alone, for the old city. Its heading is away from both roads
    avenue, street, boulevard, road     a blade alone, at z = 0, along module-local x: placed at LOW or HIGH
"""

BLADES = ["avenue", "street", "boulevard", "road"]
SIGNS = ["corner", "post", *BLADES]

POST_R = 0.05
BLADE_T = 0.02                      # half a blade's thickness
BLADE_H = 0.34
LOW, HIGH = 2.70, 3.42              # the blades' feet: the upper clear of the lower, seen from the pavement below
TOP = 3.92
HALF = {"avenue": 1.05, "street": 0.80, "boulevard": 1.25, "road": 0.95}       # half a blade's length


def collision():
    """The post as a box; the blades are out of reach."""
    r = POST_R
    post = [(-r, -r, 0.0, r, r, LOW + BLADE_H)]
    return {"corner": post, "post": post, **{k: [] for k in BLADES}}


def _faces(kind, z, along_y=False):
    d, w = BLADE_T + 0.012, 2 * HALF[kind] - 0.08
    if along_y:
        return [(sg * d, 0.0, z + BLADE_H / 2, w, BLADE_H - 0.06, 0.0 if sg > 0 else 180.0) for sg in (1, -1)]
    return [(0.0, sg * d, z + BLADE_H / 2, w, BLADE_H - 0.06, 90.0 * sg) for sg in (1, -1)]


def screens():
    """As station_shapes.screens(): x, y, z, width, height, degrees it faces. Of a corner's, those that face along
    x are the avenue's: game::SignSystem tells the two by that."""
    return {"corner": _faces("avenue", HIGH, True) + _faces("street", LOW), **{k: _faces(k, 0.0) for k in BLADES}}
