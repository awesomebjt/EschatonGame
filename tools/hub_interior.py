"""
hub_interior.py  --  what stands on the drums' floors (hub_shapes.py), and what one walks into there.

    python3 hub_interior.py            # the layout's summary

forma_hub.py models the furniture (PROPS) and writes interior.json beside the hub models; the engine
lays the furniture on the drum's floor and collides with these boxes (world/hub_interior.h).

Everything here is in a drum's own map space ("drum map"), the habitat's map space shrunk to the
drum: x metres round its floor in the direction it spins (wrapping at WRAP), y along the axis the way
map y runs, up from its floor toward the axis. At the north end, where going in is going down map y,
y is minus the depth in from the apex; `depth` below is that depth, the same at both ends.

Only the north hub has a drum: at the south end are the Heat Works (docs/decisions/0032), with nothing here.

Every prop is modelled with its front, the side one uses it from, toward its local -y, standing on its
local z = 0 at its middle.
"""

import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hub_shapes as hs  # noqa: E402

WRAP = 2 * math.pi * hs.FLOOR_R                 # the floor's circumference, 301.6 m
SECTOR = WRAP / hs.DOORS                        # one doorway in the bulkhead to each
NEAR = hs.STEEL_Z[1]                            # the Control Can's near end, the steel wall's face
BULK = (hs.BULKHEAD_Z - hs.BULKHEAD_T / 2, hs.BULKHEAD_Z + hs.BULKHEAD_T / 2)
FAR = hs.END_Z - hs.GLASS_T / 2                 # the hangar's glass
AISLE = 2.2                                     # kept clear either side of each sector's middle line
DOOR_HALF = hs.DOOR_W / 2
GATE = (hs.GATE_Z - hs.GLASS_T / 2, hs.GATE_Z + hs.GLASS_T / 2)     # the gates' glass wall

# -- Props: name -> collision boxes (x0, x1, y0, y1, z0, z1), local ------------------------------
# As few as hold one off what one can't pass: nobody fits under a desk or a table, so each is a block.
# Half the depth of the boards' cases, which hold the cards' drums; the signs' stand out only from their front.
BOARD_T, DEPARTURES_T, SIGN_T = 0.17, 0.20, 0.18
PROPS = {
    "bench":        [(-1.2, 1.2, -0.32, 0.30, 0.0, 0.47), (-1.2, 1.2, 0.18, 0.30, 0.47, 0.95)],
    "vending":      [(-0.5, 0.5, -0.40, 0.40, 0.0, 1.90)],
    "table":        [(-0.4, 0.4, -0.40, 0.40, 0.0, 0.75)],
    "chair":        [(-0.22, 0.22, -0.22, 0.22, 0.0, 0.46), (-0.22, 0.22, 0.17, 0.23, 0.46, 0.88)],
    "counter":      [(-2.0, 2.0, -0.40, 0.40, 0.0, 1.05)],
    "desk":         [(-0.8, 0.8, -0.40, 0.40, 0.0, 0.75), (-0.26, 0.26, -0.03, 0.38, 0.75, 1.22)],
    "office_chair": [(-0.30, 0.30, -0.30, 0.30, 0.0, 0.52), (-0.25, 0.25, 0.20, 0.30, 0.52, 1.08)],
    "partition":    [(-0.8, 0.8, -0.03, 0.03, 0.0, 1.40)],
    "console":      [(-1.5, 1.5, -0.50, 0.50, 0.0, 0.80), (-1.5, 1.5, 0.05, 0.50, 0.80, 1.10),
                     (-1.27, 1.27, 0.07, 0.52, 1.10, 1.62)],
    "display":      [(-1.55, 1.55, -0.02, 0.45, 0.0, 2.92)],
    "planter":      [(-0.5, 0.5, -0.5, 0.5, 0.0, 0.60), (-0.4, 0.4, -0.4, 0.4, 0.60, 1.70)],
    "wall":         [(-1.0, 1.0, -0.10, 0.10, 0.0, 3.0)],
    "wall_door":    [(-1.0, -0.6, -0.10, 0.10, 0.0, 3.0), (0.6, 1.0, -0.10, 0.10, 0.0, 3.0),
                     (-0.6, 0.6, -0.10, 0.10, 2.30, 3.0)],
    "glass_wall":   [(-1.0, 1.0, -0.05, 0.05, 0.0, 3.0)],
    "reception":    [(-1.8, 1.8, -0.35, 0.35, 0.0, 1.10)],
    "board":        [(-1.64, -1.49, -0.10, 0.10, 0.0, 3.2), (1.49, 1.64, -0.10, 0.10, 0.0, 3.2),
                     (-1.5, 1.5, -BOARD_T, BOARD_T, 2.0, 3.2)],
    "departures":   [(-2.45, -2.25, -0.12, 0.12, 0.0, 3.55), (2.25, 2.45, -0.12, 0.12, 0.0, 3.55),
                     (-2.45, 2.45, -DEPARTURES_T, DEPARTURES_T, 1.25, 3.55)],
    "door_sign":    [(-1.75, 1.75, -SIGN_T, 0.05, 3.30, 4.10)],
    "gate_sign":    [(-1.45, 1.45, -SIGN_T, 0.05, 2.92, 3.52)],
    "cabinet":      [(-0.6, 0.6, -0.25, 0.25, 0.0, 1.90)],
    "gate":         [(-0.6, 0.6, -0.30, 0.30, 0.0, 1.10)],
}
# The faces of the boards among them (game::SignSystem): each (x, y, z) of its middle, its width
# and height, and which way it faces, in degrees from local +x.
SCREENS = {
    "board":        [(0.0, s * (BOARD_T + 0.01), 2.6, 2.84, 1.04, s * 90.0) for s in (-1, 1)],
    "departures":   [(0.0, s * (DEPARTURES_T + 0.01), 2.4, 4.44, 2.14, s * 90.0) for s in (-1, 1)],
    "door_sign":    [(0.0, -SIGN_T - 0.01, 3.7, 3.4, 0.70, -90.0)],
    "gate_sign":    [(0.0, -SIGN_T - 0.01, 3.22, 2.8, 0.50, -90.0), (0.0, 0.06, 3.22, 2.8, 0.50, 90.0)],
}
PROP_NAMES = list(PROPS)
CURVED = set()      # bent onto the floor vertex by vertex (paint); the rest stand on it rigidly, as buildings do


def bounds(name):
    """A prop's extent."""
    boxes = PROPS[name]
    return tuple(f(b[k] for b in boxes) for k, f in zip(range(6), (min, max) * 3))


# -- The layout (north) ---------------------------------------------------------------------------
class Layout:
    def __init__(self, inward):
        self.inward = inward
        self.props = []             # [name, x, y, heading radians]

    def put(self, name, x, depth, face=(0.0, -1.0)):
        """A prop at x round the floor and `depth` in from the apex, its front toward `face`, a
        direction in (x, depth)."""
        assert name in PROPS, name
        fx, fy = face[0], self.inward * face[1]         # in drum map
        heading = math.atan2(fx, -fy)                   # local -y onto (fx, fy)
        self.props.append([name, round(x % WRAP, 3), round(self.inward * depth, 3), round(heading, 5)])

    # facing directions in (x, depth)
    IN, OUT, SPIN, BACK = (0.0, 1.0), (0.0, -1.0), (1.0, 0.0), (-1.0, 0.0)


def office(lay, xc, d0, d1, pods=(6.0, 13.0, 20.0), pitch=6.0):
    """Desk pods either side of a sector's middle line: two desks side by side facing two more
    across a low partition, each with its chair."""
    d = d0
    while d <= d1:
        for side in (-1, 1):
            for off in pods:
                px = xc + side * off
                for k in (-0.8, 0.8):
                    lay.put("desk", px + k, d - 0.42, Layout.OUT)
                    lay.put("office_chair", px + k, d - 1.30, Layout.IN)
                    lay.put("desk", px + k, d + 0.42, Layout.IN)
                    lay.put("office_chair", px + k, d + 1.30, Layout.OUT)
                    lay.put("partition", px + k, d)
        d += pitch


def control_room(lay, xc):
    """Against the steel wall, round the portholes: rows of consoles facing it, a glass front with a
    door on the middle line, two big displays on the side walls."""
    front = NEAR + 18.5
    for k in range(-9, 10):
        lay.put("wall_door" if k == 0 else "glass_wall", xc + 2.0 * k, front, Layout.IN)
    for side in (-1, 1):
        for k in range(9):
            lay.put("wall", xc + side * 20.1, NEAR + 0.4 + 2.0 * k + 1.0, (side * -1.0, 0.0))
        lay.put("display", xc + side * 19.2, NEAR + 7.0, (-side * 1.0, 0.0))
    rows = [(NEAR + 5.0, 4), (NEAR + 9.5, 5), (NEAR + 14.0, 5)]
    for d, n in rows:
        for k in range(n):
            x = xc + 3.0 * (k - (n - 1) / 2)
            lay.put("console", x, d, Layout.IN)          # its operator on the far side from the wall
            lay.put("office_chair", x, d + 0.95, Layout.OUT)
    lay.put("desk", xc + 12.0, NEAR + 16.0, Layout.IN)
    lay.put("office_chair", xc + 12.0, NEAR + 16.9, Layout.OUT)
    lay.put("cabinet", xc - 15.0, front - 0.6, Layout.OUT)
    lay.put("cabinet", xc - 13.6, front - 0.6, Layout.OUT)


def lounge(lay, xc, d0, d1, reception=False):
    """Rows of benches facing the bulkhead's doorway, vending machines along the sector's sides,
    planters, the departures board beside the doorway; at the reception lounge a desk too."""
    d = d0
    while d <= d1:
        for side in (-1, 1):
            for off in (3.7, 6.2, 8.7, 11.2):
                lay.put("bench", xc + side * off, d, Layout.IN)
        d += 3.4
    for side in (-1, 1):
        for k in range(6):
            lay.put("vending", xc + side * 22.5, d0 + 2.0 + 1.1 * k, (-side * 1.0, 0.0))
        for k in range(3):
            lay.put("planter", xc + side * 16.0, d0 + 4.0 * k, Layout.IN)
    if reception:
        lay.put("reception", xc + 5.5, BULK[0] - 9.0, Layout.BACK)
        lay.put("office_chair", xc + 6.3, BULK[0] - 9.0, Layout.BACK)
    lay.put("departures", xc - 5.5, BULK[0] - 6.0, Layout.OUT)
    if reception:
        lay.put("door_sign", xc, NEAR + 0.12, Layout.IN)        # over the ferry's doorway (hub_shapes.FERRY_SECTOR)


def cafe(lay, xc):
    """A counter across the sector near the steel wall, cabinets behind it, tables beyond."""
    for k in (-1.5, -0.5, 0.5, 1.5):
        lay.put("counter", xc + 4.0 * k, NEAR + 11.0, Layout.IN)
    for k in range(-3, 4):
        lay.put("cabinet", xc + 1.3 * k, NEAR + 1.0, Layout.IN)
    d = NEAR + 18.0
    row = 0
    while d <= BULK[0] - 12.0:
        for side in (-1, 1):
            for off in (5.0, 10.0, 15.0, 20.0):
                x = xc + side * (off + (1.2 if row % 2 else 0.0))
                lay.put("table", x, d)
                lay.put("chair", x - 0.75, d, Layout.SPIN)
                lay.put("chair", x + 0.75, d, Layout.BACK)
        d += 4.5
        row += 1
    for side in (-1, 1):
        lay.put("vending", xc + side * 23.0, NEAR + 14.0, (-side * 1.0, 0.0))
        lay.put("planter", xc + side * 3.4, NEAR + 15.0)


def gates(lay, xc):
    """The gates, between the bulkhead and the glass wall before the bays: through each doorway a
    gate in the glass to its bay's craft, a desk beside it, benches along the glass looking out at
    the bays, and between the gates a departures board and vending machines against the bulkhead. Over
    the doorway and over the gate a sign with the pad's number, where its craft goes and when."""
    lay.put("door_sign", xc, BULK[0] - 0.12, Layout.OUT)
    lay.put("gate_sign", xc, GATE[0] - 0.24, Layout.OUT)
    lay.put("gate", xc + 3.2, GATE[0] - 1.2, Layout.OUT)
    for side in (-1, 1):
        for k in range(6):
            lay.put("bench", xc + side * (6.0 + 3.0 * k), GATE[0] - 1.6, Layout.IN)
    mid = xc + SECTOR / 2
    lay.put("board", mid, BULK[1] + 0.4, Layout.IN)
    for side in (-1, 1):
        lay.put("vending", mid + side * 3.0, BULK[1] + 0.6, Layout.IN)


def north():
    lay = Layout(-1)
    xs = [SECTOR * k for k in range(hs.DOORS)]
    control_room(lay, xs[0])
    office(lay, xs[0], NEAR + 25.0, BULK[0] - 8.0)
    lounge(lay, xs[1], NEAR + 30.0, BULK[0] - 12.0, reception=True)
    cafe(lay, xs[2])
    office(lay, xs[3], NEAR + 8.0, BULK[0] - 8.0)
    lounge(lay, xs[4], NEAR + 20.0, BULK[0] - 12.0)
    office(lay, xs[5], NEAR + 12.0, BULK[0] - 8.0, pods=(6.0, 13.0))
    for k in range(-3, 4):
        lay.put("cabinet", xs[5] + 1.3 * k + 16.0, NEAR + 1.0, Layout.IN)
    for x in xs:
        gates(lay, x)
        for side in (-1, 1):
            lay.put("planter", x + side * 3.6, BULK[0] - 1.5)
    return lay


# Where one starts: the reception lounge, on its middle line, looking at the doorway to the hangar.
SPAWN_SECTOR, SPAWN_DEPTH = 1, BULK[0] - 14.0


# -- The people one can talk to (docs/story/00-the-arrival.md) ---------------------------------------
# The first of them meets the player off the ferry. Each is called what the scenes in assets/story call them; the look is one of
# tools/figure_people.py's, and the seed picks its colours (shaders/vs_figure.sc).
BENCH_SIT = (0.45, 0.02, 0.47)      # on a bench: across it, in from its middle toward its front, and the cushion's height


def people_north():
    """[name, look, seed, sits, x, y, z, yaw]: in the drum's map, the yaw as the view's (0 along +y, a quarter turn along +x)."""
    xc, out = SECTOR * SPAWN_SECTOR, []

    def put(name, look, seed, x, depth, face, sits=False, z=0.0):
        out.append([name, look, seed, sits, round(x % WRAP, 3), round(-depth, 3), z, round(math.atan2(face[0], -face[1]), 5)])

    def on_bench(name, look, seed, off, row, across):
        put(name, look, seed, xc + off + across * BENCH_SIT[0], NEAR + 30.0 + 3.4 * row + BENCH_SIT[1], Layout.IN, True, BENCH_SIT[2])

    put("ruth", "blouse", 118, xc + 1.3, NEAR + 7.0, (-0.2, -1.0))              # before the ferry's doorway, a little aside
    on_bench("hanne", "bob", 94, -3.7, 6, 1)
    on_bench("amparo", "blouse", 121, 3.7, 7, 1)
    put("piet", "jacket", 172, xc - 4.7, BULK[0] - 7.9, Layout.IN)              # reading the departures board
    put("colin", "suit", 114, xc + 4.4, BULK[1] + 2.2, (-1.0, -0.35))           # at the gates
    put("julian", "hoodie", 191, xc - 3.4, GATE[0] - 0.9, Layout.IN)            # looking out at the craft
    return out


# -- The drums' walls, floor and ceiling ----------------------------------------------------------
def walls(inward):
    """Boxes (x0, x1, y0, y1, z0, z1) in a drum's map, closing what one can walk in: the floor, with a
    hole for each bay's trap door, the ceiling over the Control Can and the gates, the steel wall, the
    bulkhead with its doorways, the gates' glass wall with a doorway to each bay, and the hangar's glass.
    The bays have no ceiling: the craft come down from the axis there. The trap
    doors' leaves and the gates' leaves move, so the engine adds them (game::CraftSystem)."""
    def at(d0, d1):
        y0, y1 = inward * d0, inward * d1
        return min(y0, y1), max(y0, y1)
    out = []
    lo, hi = NEAR - 1.0, FAR + 1.0
    t0, t1 = hs.TRAPDOOR_Z
    half, gate = hs.TRAPDOOR_HALF, hs.GATE_W / 2
    out.append((0.0, WRAP, *at(lo, t0), -1.0, 0.0))                     # the floor, round the trap doors
    out.append((0.0, WRAP, *at(t1, hi), -1.0, 0.0))
    out.append((0.0, WRAP, *at(lo, GATE[1]), hs.CEILING - 0.35, hs.CEILING + 1.0))  # the ceiling, its ribs
    ferry, fw = SECTOR * hs.FERRY_SECTOR, hs.FERRY_GATE[0] / 2           # the steel wall, with the ferry's doorway in it
    wall = (hs.STEEL_Z[0], NEAR)
    out.append((ferry + fw, ferry + WRAP - fw, *at(*wall), -1.0, hs.CEILING + 1.0))
    out.append((ferry - fw, ferry + fw, *at(*wall), hs.FERRY_GATE[1], hs.CEILING + 1.0))
    out.append((0.0, WRAP, *at(FAR, hi), -1.0, hs.CEILING + 1.0))        # the hangar's glass
    for k in range(hs.DOORS):
        x = SECTOR * k
        out.append((x + DOOR_HALF, x + SECTOR - DOOR_HALF, *at(*BULK), -1.0, hs.CEILING + 1.0))
        out.append((x - DOOR_HALF, x + DOOR_HALF, *at(*BULK), hs.DOOR_H, hs.CEILING + 1.0))
        out.append((x + half, x + SECTOR - half, *at(t0, t1), -1.0, 0.0))
        out.append((x + gate, x + SECTOR - gate, *at(*GATE), -1.0, hs.CEILING + 1.0))
        out.append((x - gate, x + gate, *at(*GATE), hs.GATE_H, hs.CEILING + 1.0))
    return [tuple(round(v, 4) for v in b) for b in out]


def document():
    """interior.json, without the glbs, which index.json lists by prop name."""
    ends = []
    for e in hs.ENDS:
        end = dict(name=e["name"], lit=bool(e["cargo"]), walls=[] if e.get("works") else walls(e["inward"]), props=[])
        if e["cargo"]:
            lay = north()
            end["props"] = lay.props
            end["spawn"] = [round(SECTOR * SPAWN_SECTOR, 3), round(e["inward"] * SPAWN_DEPTH, 3),
                            round(0.0 if e["inward"] > 0 else math.pi, 5)]
            end["people"] = people_north()
        ends.append(end)
    return dict(version=1, generator="tools/forma_hub.py",
                note="What stands on the hubs' drums' floors and what one walks into there, in each drum's "
                     "map (x round its floor spinward, y along map y, z up toward the axis); "
                     "tools/hub_interior.py.",
                floor_radius=hs.FLOOR_R, wrap=round(WRAP, 6), ceiling=hs.CEILING,
                depth=[NEAR, FAR], light_from=hs.CAP_Z[1],
                props=[dict(name=n, boxes=[list(b) for b in PROPS[n]], curve=n in CURVED,
                            screens=[list(q) for q in SCREENS.get(n, [])]) for n in PROP_NAMES],
                ends=ends)


def write(out_dir):
    path = os.path.join(out_dir, "interior.json")
    with open(path + ".tmp", "w") as fh:
        json.dump(document(), fh, indent=1)
    os.replace(path + ".tmp", path)
    return path


if __name__ == "__main__":
    doc = document()
    for e in doc["ends"]:
        counts = {}
        for p in e["props"]:
            counts[p[0]] = counts.get(p[0], 0) + 1
        print(f"{e['name']}: {len(e['props'])} props {counts}, {len(e['walls'])} wall boxes")
