"""
forma_riverwalk.py  --  what stands on the riverwalks, modelled in Forma at four LODs.

    python3 forma_riverwalk.py [--jobs 6] [--types quay_grill,stair]        writes assets/models/riverwalk/

Pavilions against the quay's wall, restaurants with a terrace on the roof and shops, all open to walk into; stairs,
seating steps and planted beds between them; railings, benches and the stages boats land at. riverwalk_shapes.py has
the dimensions, riverwalk.py lays them out. Each model says for itself what of it is solid, where one can sit, who is
in it and what it keeps the light off (`piece`), so none of that can part from what is drawn.

    LOD0   to 30 m    LOD1   to 90 m    LOD2   to 280 m   the room as blocks    LOD3   beyond   lit panes, no room

p0 is the pavilion's own colour, one of ACCENTS, picked per instance (vs_bridge's u_accents).
"""

import functools
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma_bridges as fbr  # noqa: E402
import forma_diner as fd  # noqa: E402
import forma_kit as kit  # noqa: E402
import riverwalk_shapes as rs  # noqa: E402
from forma_bridges import upright  # noqa: E402

IN = 0.50
PALETTE = [
    (0.60, 0.10, 0.08, 0.05),    # p0 the pavilion's colour (replaced by the instance's)
    (0.60, 0.10, 0.08, 0.05),    # p1 likewise
    (0.07, 0.08, 0.09, IN),      # p2 dark slate, indoors
    (0.92, 0.91, 0.87, IN),      # p3 white, table tops
    (0.70, 0.73, 0.76, IN),      # p4 metal, indoors
    (0.90, 0.82, 0.66, IN),      # p5 plaster
    (0.46, 0.28, 0.15, IN),      # p6 timber, indoors
    (1.00, 0.84, 0.58, 1.25),    # p7 lamps
    (1.00, 0.93, 0.80, 1.40),    # p8 lit letters
    (0.90, 0.87, 0.78, 0.0),     # p9 canvas
    (0.50, 0.37, 0.24, 0.0),     # p10 decking and slats, outdoors
    (0.62, 0.64, 0.66, 0.0),     # p11 steel, outdoors
    (0.16, 0.34, 0.12, 0.0),     # p12 planting
    (0.80, 0.32, 0.14, IN),      # p13 wares: warm
    (0.16, 0.42, 0.46, IN),      # p14 wares: cool
    (0.84, 0.62, 0.38, 0.85),    # p15 a window seen from far off
]
ACCENTS = [(0.50, 0.07, 0.06), (0.06, 0.16, 0.34), (0.05, 0.27, 0.18), (0.70, 0.42, 0.07),
           (0.10, 0.36, 0.40), (0.38, 0.09, 0.26), (0.72, 0.26, 0.08), (0.12, 0.13, 0.15)]
assert len(ACCENTS) == rs.ACCENTS
COL_STONE = (0.86, 0.80, 0.68)
COL_IRON = (0.12, 0.13, 0.14)
LOD_BANDS = [30.0, 90.0, 280.0]
kit.materials(PALETTE)

D, ROOF = rs.PAVILION_D, rs.ROOF
CEIL, HEAD = 3.45, 2.75         # the room's, and the openings'
FRONT = -D
# Floor, seats, table tops and counter of each restaurant.
STYLE = dict(grill=("p6", "p13", "p6", "p2"), oysters=("p3", "p14", "p3", "p14"), trattoria=("p13", "p6", "p3", "p6"),
             brasserie=("p2", "p6", "p3", "p6"), cafe=("p6", "p14", "p3", "p5"), gelato=("p3", "p13", "p3", "p3"),
             wine_bar=("p6", "p2", "p6", "p2"), tea_house=("p6", "p5", "p6", "p6"))
WARES = ["p13", "p14", "p3", "p6", "p2", "p5"]


class Piece(kit.Kit, fd.Diner):
    """A module, with what is solid (x0, y0, z0, x1, y1, z1), the seats (x, y, z, the way one faces in degrees from x), who is
    there (Kit.people), what shades the ground, and the light that falls out of it at night."""

    def __init__(self, name, lod):
        super().__init__(lod)
        self.name = name
        self.kind = name.removeprefix("quay_")
        self.hard, self.seats, self.shade, self.glow = [], [], [], None

    def solid(self, x0, x1, y0, y1, z0, z1):
        self.hard.append((min(x0, x1), min(y0, y1), z0, max(x0, x1), max(y0, y1), z1))

    def sb(self, mat, x0, x1, y0, y1, z0, z1):
        """A box that is solid as well."""
        self.flat(mat, x0, x1, y0, y1, z0, z1)
        self.solid(x0, x1, y0, y1, z0, z1)

    def seat(self, x, y, z, h):
        self.seats.append((x, y, z, h))

    def shrub(self, x, y, z, r, h):
        """A clump of leaves: cones leaning on one another."""
        if self.lod >= 2:
            self.put(f"bush{self.lod}_{kit._n(r)}_{kit._n(h)}", f"cone({r * 0.95:.3f}, {r * 0.5:.3f}, {h:.3f}, segs=5, z0=0)", "p12", (x, y, z))
            return
        n = 5 if self.lod == 0 else 3
        for k in range(n):
            a = 2.4 * k + 3.0 * x
            q = 0.0 if k == 0 else 0.5 * r
            s = 1.0 - 0.12 * k
            self.put(f"leaf{self.lod}_{kit._n(r)}_{kit._n(h)}_{k}", f"cone({r * 0.62 * s:.3f}, {r * 0.16:.3f}, {h * s:.3f}, segs={7 if self.lod == 0 else 5}, z0=0)",
                     "p12", (x + q * math.cos(a), y + q * math.sin(a), z), 25.0 * k)

    def parasol(self, x, y, z, canvas):
        lod = self.lod
        self.put(f"canopy{lod}_{canvas}", f"cone(1.35, 0.05, 0.42, segs={(12, 8, 6, 4)[lod]}, z0=0)", canvas, (x, y, z + 2.15))
        if lod < 3:
            self.put("mast", f"cyl(0.03, 2.3, segs={6 if lod == 0 else 4}, z0=0)", "p11", (x, y, z))

    def table(self, x, y, z, chairs, seat, metal="p11", top="p9"):
        """A round table with chairs round it at the headings given, at height z, outdoors or in."""
        self.solid(x - 0.3, x + 0.3, y - 0.3, y + 0.3, z, z + 0.74)
        for h in chairs:
            cx, cy = kit.turn((0.62, 0.0), h, (x, y))
            self.seat(cx, cy, z + 0.46, h + 180.0)
            self.solid(cx - 0.2, cx + 0.2, cy - 0.2, cy + 0.2, z, z + 0.46)
        if self.lod == 3:
            return
        old, self.lift = getattr(self, "lift", 0.0), z
        if self.lod == 2:
            self.put(f"t2_{top}", "cyl(0.36, 0.06, segs=5, z0=0.69)", top, (x, y))
        else:
            self.round_table(x, y, 0.36, top, metal)
        for h in chairs:
            cx, cy = kit.turn((0.62, 0.0), h, (x, y))
            if self.lod == 2:
                self.put(f"c2_{seat}", "cyl(0.2, 0.42, segs=4, z0=0.04)", seat, (cx, cy))
            else:
                self.chair(cx, cy, h - 90.0, seat, metal)
        self.lift = old

    def put(self, key, expr, mat, at=(0.0, 0.0, 0.0), heading=0.0):
        z = (at[2] if len(at) > 2 else 0.0) + getattr(self, "lift", 0.0)
        kit.Kit.put(self, key, expr, mat, (at[0], at[1], z), heading)

    def flat(self, mat, x0, x1, y0, y1, z0, z1):
        kit.Kit.flat(self, mat, x0, x1, y0, y1, z0, z1)

    def steps(self, mat, x0, x1, y_top, y_foot, z_top, z_foot, n):
        """A flight of n risers from (y_top, z_top) down to (y_foot, z_foot), solid to its foot."""
        dy, dz = (y_foot - y_top) / (n - 1), (z_top - z_foot) / n
        for k in range(1, n):
            y, z = y_top + dy * (k - 1), z_top - dz * k
            a, b = sorted((y, y + dy))
            self.solid(x0, x1, a, b, z_foot - 0.3, z)
            if self.lod < 2:
                self.bx(mat, x0, x1, a - 0.01, b + 0.01, z_foot - 0.3, z)
        if self.lod >= 2:
            pts = [(y_top, z_top - dz), (y_foot, z_foot), (y_foot, z_foot - 0.3), (y_top, z_foot - 0.3)]
            if (y_foot > y_top):
                pts = pts[::-1]
            # A wedge: a polygon in (y, z) run along x.
            self.put(f"wedge{kit._n(x1 - x0)}_{kit._n(z_top)}_{kit._n(y_foot)}",
                     upright([(p[0], p[1]) for p in (pts if _ccw(pts) else pts[::-1])], -(x1 - x0) / 2, (x1 - x0) / 2) + " | rot(0,0,90)",
                     mat, ((x0 + x1) / 2, 0.0, 0.0))


def _ccw(p):
    return sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(p, p[1:] + p[:1])) > 0


class Riverwalk(Piece):
    def __init__(self, name, lod):
        super().__init__(name, lod)
        if name in rs.PAVILIONS:
            self.hw = rs.PAVILIONS[name] / 2.0 - 0.15
            self.pavilion()
        else:
            getattr(self, name)()

    # -- the pavilions ------------------------------------------------------------------------------
    def pavilion(self):
        lod, hw, eat = self.lod, self.hw, self.name in rs.EATERIES
        n = rs.PAVILIONS[self.name] // 4
        w = 2 * hw / n
        bays = [-hw + w * (k + 0.5) for k in range(n)]
        door = bays[(n - 1) // 2] if n > 2 else bays[1]
        doors = bays if self.kind == "kayaks" else [door]
        self.shade.append((-hw, FRONT - 1.7, hw, 0.0, ROOF, ROOF))
        self.glow = dict(at=(0.0, FRONT - 1.6, 1.0), reach=9.0 + 0.4 * rs.PAVILIONS[self.name], power=0.55)
        # The shell: side walls, back, roof slab, cornice and a stepped parapet over the middle.
        for s in (-1, 1):
            self.sb("trim", *sorted((s * hw, s * (hw - 0.28))), FRONT, 0.0, -0.25, ROOF - 0.05)
        self.sb("trim", -hw, hw, -0.18, 0.0, -0.25, ROOF - 0.05)
        self.solid(-hw, hw, FRONT, 0.0, CEIL, ROOF)
        self.flat("trim", -hw, hw, FRONT, 0.0, CEIL + 0.06, ROOF - 0.02)
        self.flat("trim", -hw - 0.12, hw + 0.12, FRONT - 0.18, FRONT + 0.2, ROOF - 0.28, ROOF)
        for s in (-1, 1):
            self.bx("trim", *sorted((s * (hw + 0.12), s * (hw - 0.1))), FRONT, 0.0, ROOF - 0.28, ROOF)
        if lod < 2:
            self.flat("trim", -hw - 0.05, hw + 0.05, FRONT - 0.09, FRONT, ROOF - 0.38, ROOF - 0.28)
        for k in range(1, n):
            self.sb("trim", -hw + w * k - 0.17, -hw + w * k + 0.17, FRONT, FRONT + 0.3, -0.2, CEIL)
        for x in ([-hw + 0.14] + [-hw + w * k for k in range(1, n)] + [hw - 0.14]) if lod == 0 else ():     # fluted pilasters
            for q in (-0.09, 0.0, 0.09):
                self.bx("trim", x + q - 0.025, x + q + 0.025, FRONT - 0.045, FRONT, 0.0, HEAD + 0.05)
            self.bx("trim", x - 0.19, x + 0.19, FRONT - 0.07, FRONT, -0.02, 0.22)
        # The sign band.
        self.flat("p0", -hw + 0.28, hw - 0.28, FRONT - 0.07, FRONT + 0.14, HEAD + 0.05, CEIL + 0.12)
        word = self.name[5:].replace("_", " ").upper()
        zs = (HEAD + CEIL + 0.17) / 2
        if lod == 3:
            half = min(0.16 * len(word), hw - 0.6)
            self.flat("p8", -half, half, FRONT - 0.10, FRONT - 0.07, zs - 0.15, zs + 0.15)
            self.flat("p15", -hw + 0.28, hw - 0.28, FRONT + 0.05, FRONT + 0.15, 0.9, HEAD + 0.05)
            self.flat("p2", -hw + 0.28, hw - 0.28, FRONT + 0.05, FRONT + 0.15, -0.1, 0.9)
        else:
            self.text(word, (0.0, FRONT - 0.07, zs), "p8", height=0.46, width=2 * hw - 1.6, deep=0.06)
            if lod < 2:
                for z in (HEAD + 0.05, CEIL + 0.08):
                    self.flat("p11", -hw + 0.28, hw - 0.28, FRONT - 0.10, FRONT - 0.07, z, z + 0.04)
        for x in bays:
            self.bay(x, w, x in doors)
        self.awning(bays, w)
        if lod < 3:
            self.flat(STYLE[self.kind][0] if eat else "p6", -hw + 0.28, hw - 0.28, FRONT, -0.18, -0.08, 0.02)
            self.flat("p5", -hw + 0.28, hw - 0.28, FRONT + 0.14, -0.18, CEIL, CEIL + 0.06)
            self.flat("p5", -hw + 0.28, hw - 0.28, -0.22, -0.18, 0.0, CEIL)
            for s in (-1, 1):
                self.bx("p5", *sorted((s * (hw - 0.28), s * (hw - 0.32))), FRONT + 0.3, -0.2, 0.0, CEIL)
            for x in bays:
                self.bx("p7", x - 0.8, x + 0.8, -2.9, -2.7, CEIL - 0.05, CEIL)
        (self.eatery if eat else self.kayak_hire if self.kind == "kayaks" else self.shop)(bays, w, door)
        (self.terrace if eat else self.green_roof)()

    def bay(self, x, w, door):
        o = w / 2 - 0.17
        lod = self.lod
        if door:
            return                              # folded back: open
        self.solid(x - o, x + o, FRONT, FRONT + 0.2, 0.0, HEAD + 0.1)
        if lod == 3:
            return
        self.bx("p0", x - o, x + o, FRONT + 0.04, FRONT + 0.16, -0.1, 0.42)
        self.bx("glass", x - o, x + o, FRONT + 0.09, FRONT + 0.105, 0.42, HEAD + 0.05)
        if lod < 2:
            for q in ((-o + 0.03, -o / 3, o / 3, o - 0.03) if lod == 0 else (-o + 0.03, o - 0.03)):
                self.bx("p11", x + q - 0.025, x + q + 0.025, FRONT + 0.06, FRONT + 0.14, 0.42, HEAD + 0.05)
            for z in (0.42, 2.15):
                self.bx("p11", x - o, x + o, FRONT + 0.06, FRONT + 0.14, z, z + 0.05)

    def awning(self, bays, w):
        lod = self.lod
        prof = [(0.0, 2.78), (1.6, 2.42), (1.6, 2.26), (1.63, 2.26), (1.63, 2.46), (0.0, 2.84)]
        for x in bays:
            if lod >= 2:
                self.put(f"awn{lod}", upright(prof[:2] + prof[-2:], -w / 2 + 0.15, w / 2 - 0.15), "p0", (x, FRONT), -90.0)
                continue
            m = 8
            s = (w - 0.3) / m
            for k in range(m):
                c = "p0" if k % 2 == 0 else "p9"
                self.put(f"awning_{c}_{kit._n(s)}", upright(prof, -s / 2, s / 2), c, (x - w / 2 + 0.15 + s * (k + 0.5), FRONT), -90.0)

    def eatery(self, bays, w, door):
        lod, hw = self.lod, self.hw
        floor, seat, top, bar = STYLE[self.kind]
        big = len(bays) > 2
        x0, x1 = (-hw + 2.6, hw - 0.5) if big else (-hw + 1.4, hw - 0.5)
        y0, y1 = -1.72, -1.22
        self.solid(x0, x1, y0, y1, 0.0, 1.05)
        self.solid(x0, x1, -0.6, -0.18, 0.0, 0.95)
        if lod < 3:
            self.flat(bar, x0, x1, y0 + 0.06, y1, 0.02, 1.0)
            self.flat(top, x0 - 0.04, x1, y0 - 0.06, y1 + 0.05, 1.0, 1.05)
            self.flat("p6" if bar != "p6" else "p2", x0, x1, -0.58, -0.22, 0.02, 0.95)
            for z in (1.45, 1.90, 2.35):
                self.flat("p6", x0 + 0.1, x1 - 0.1, -0.48, -0.22, z - 0.03, z)
                n = int((x1 - x0 - 0.4) / (0.15 if lod == 0 else 0.7))
                for k in range(n):
                    x = x0 + 0.2 + (k + 0.5) * (x1 - x0 - 0.4) / n
                    m = WARES[(k * 5 + int(z * 7)) % len(WARES)]
                    if lod == 0:
                        self.cy(m, 0.042, x, -0.34, z, z + 0.24, 6)
                    else:
                        self.bx(m, x - 0.28, x + 0.28, -0.44, -0.26, z, z + 0.22)
        stools = [x0 + 0.5 + 0.85 * k for k in range(int((x1 - x0 - 0.6) / 0.85) + 1)][:6 if big else 4]
        for x in stools:
            self.seat(x, y0 - 0.42, 0.76, 90.0)
            self.solid(x - 0.16, x + 0.16, y0 - 0.58, y0 - 0.26, 0.0, 0.76)
            if lod < 2:
                self.stool(x, y0 - 0.42)
        for k in ((0.3, 0.75) if big else (0.5,)):
            self.person(x0 + (x1 - x0) * k, -0.9, -90.0)
        for x in bays:                          # by the windows; the doorway's stays clear
            if x == door:
                continue
            for dx in ((-0.95, 0.95) if big else (0.0,)):
                self.table(x + dx, FRONT + 1.25, 0.0, (0.0, 180.0) if not big else (90.0, 270.0), seat, "p4", top)
        if lod < 2:
            for x in stools[::2] + [x + dx for x in bays if x != door for dx in ((-0.95, 0.95) if big else (0.0,))]:
                y = y0 + 0.2 if x in stools else FRONT + 1.25
                self.cy("p0" if lod == 0 else "p7", 0.17, x, y, 2.30, 2.48, 10 if lod == 0 else 4, r1=0.06)
                if lod == 0:
                    self.cy("p7", 0.12, x, y, 2.27, 2.305, 10)
                    self.bx("p2", x - 0.008, x + 0.008, y - 0.008, y + 0.008, 2.47, CEIL)
        # Outside, under the awning and beyond it.
        for x in bays:
            for dx in ((-0.9, 0.9) if x != door else ((-1.6,) if big else (1.55,))):
                self.table(x + dx, FRONT - 1.05, 0.0, (90.0, 270.0), "p9" if seat != "p9" else "p0")
        for s in (-1, 1):
            self.tub(s * (hw - 0.35), FRONT - 2.2, 0.9)

    def tub(self, x, y, h, z=0.0):
        self.solid(x - 0.3, x + 0.3, y - 0.3, y + 0.3, z, z + 0.55)
        if self.lod < 3:
            self.bx("trim", x - 0.3, x + 0.3, y - 0.3, y + 0.3, z - 0.02, z + 0.5)
        self.shrub(x, y, z + (0.45 if self.lod < 3 else 0.0), 0.34, h)

    def shop(self, bays, w, door):
        lod, hw = self.lod, self.hw
        rng = random.Random(self.name)
        # The till near the back, its keeper behind, shelves along the walls and a table of wares.
        self.solid(-0.9, 0.9, -1.9, -1.35, 0.0, 1.0)
        self.person(0.0, -0.95, -90.0)
        self.person(-hw + 1.6, -2.9, 180.0)
        for s in (-1, 1):
            a, b = sorted((s * (hw - 0.3), s * (hw - 0.75)))
            self.solid(a, b, FRONT + 0.7, -0.3, 0.0, 2.2)
            if lod == 3:
                continue
            self.bx("p6", a, b, FRONT + 0.7, -0.3, 0.0, 0.12)
            c = s * (hw - 0.33)
            self.bx("p6", c - 0.03, c + 0.03, FRONT + 0.7, -0.3, 0.0, 2.2)
            for z in (0.12, 0.62, 1.12, 1.62):
                self.bx("p6", a, b, FRONT + 0.7, -0.3, z + 0.42, z + 0.46)
                y, end = FRONT + 0.78, -0.4
                while y < end:
                    d = {0: rng.uniform(0.07, 0.16), 1: 0.5, 2: 1.4}[lod]
                    d = min(d, end - y)
                    m = "p12" if self.kind == "flowers" and rng.random() < 0.5 else rng.choice(WARES)
                    self.bx(m, *sorted((s * (hw - 0.4), s * (hw - 0.68))), y, y + d - (0.012 if lod == 0 else 0.0), z, z + rng.choice((0.24, 0.30, 0.36)))
                    y += d
        x = [q for q in bays if q != door][0]
        self.solid(x - 0.9, x + 0.9, FRONT + 0.8, FRONT + 1.7, 0.0, 0.8)
        if lod == 3:
            return
        self.bx("p6", -0.9, 0.9, -1.9, -1.35, 0.02, 0.96)
        self.bx("p3", -0.95, 0.95, -1.95, -1.3, 0.96, 1.0)
        self.bx("p6", x - 0.9, x + 0.9, FRONT + 0.8, FRONT + 1.7, 0.60, 0.68)
        for q in range({0: 12, 1: 5, 2: 2}[lod]):
            cx, cy = x + rng.uniform(-0.7, 0.7), FRONT + 1.25 + rng.uniform(-0.3, 0.3)
            if self.kind == "flowers":
                self.shrub(cx, cy, 0.68, 0.18, 0.4)
            else:
                self.bx(rng.choice(WARES), cx - 0.13, cx + 0.13, cy - 0.1, cy + 0.1, 0.68, 0.68 + rng.uniform(0.05, 0.3))
        if self.kind in ("gallery", "prints", "records"):
            for k in range(4):
                c = -hw + 1.3 + (2 * hw - 2.6) * k / 3
                self.bx("p2", c - 0.42, c + 0.42, -0.26, -0.21, 1.45, 2.35)
                self.bx(WARES[k % 2], c - 0.36, c + 0.36, -0.28, -0.25, 1.51, 2.29)
        if self.kind == "flowers":              # and buckets of them out before the window
            for k in range(6):
                c = x - 1.4 + 0.56 * k
                if lod < 2:
                    self.cy("p11", 0.16, c, FRONT - 0.45, 0.0, 0.34, 8, r1=0.2)
                self.shrub(c, FRONT - 0.45, 0.3, 0.24, 0.5)
            self.solid(x - 1.65, x + 1.65, FRONT - 0.7, FRONT - 0.2, 0.0, 0.5)

    def kayak_hire(self, bays, w, door):
        """Racks of kayaks along the back, paddles, two boats out on trestles."""
        lod, hw = self.lod, self.hw
        kayak = "loft([(0, [(-0.02,0.10),(0.0,0.08),(0.02,0.10),(0.0,0.13)]), (1.2, [(-0.28,0.14),(0.0,0.0),(0.28,0.14),(0.0,0.27)]), " \
                "(2.4, [(-0.28,0.14),(0.0,0.0),(0.28,0.14),(0.0,0.27)]), (3.6, [(-0.02,0.10),(0.0,0.08),(0.02,0.10),(0.0,0.13)])]) | rot(90,0,0) | rot(0,0,90)"
        self.solid(-hw + 0.4, hw - 0.4, -1.3, -0.3, 0.0, 2.6)
        self.solid(hw - 1.6, hw - 0.4, -3.2, -2.5, 0.0, 1.0)
        self.person(hw - 1.0, -2.0, -90.0)
        for x in (-hw + 1.3, 0.3):
            self.solid(x, x + 3.6, FRONT - 1.4, FRONT - 0.8, 0.0, 0.8)
        if lod == 3:
            return
        self.bx("p6", hw - 1.6, hw - 0.4, -3.2, -2.5, 0.0, 1.0)
        for r, z in enumerate((0.25, 0.80, 1.35, 1.90)):
            for c in range(3):
                m = ("p13", "p14", "p3", "p0")[(r + 2 * c) % 4]
                self.put(f"kayak_{m}", kayak if lod == 0 else "box(3.4, 0.5, 0.22, at=(1.8,0,0), z0=0.03)", m, (-hw + 0.45 + 3.66 * c, -0.8, z))
        for x in [-hw + 0.42 + 3.66 * c for c in range(4)]:
            self.bx("p11", min(x, hw - 0.46) - 0.03, min(x, hw - 0.46) + 0.03, -1.2, -0.4, 0.0, 2.5)
        for k, x in enumerate((-hw + 1.3, 0.3)):
            self.put(f"kayak_{('p0', 'p13')[k]}", kayak if lod == 0 else "box(3.4, 0.5, 0.22, at=(1.8,0,0), z0=0.03)", ("p0", "p13")[k], (x, FRONT - 1.1, 0.5))
            for q in (0.8, 2.8):
                self.bx("p10", x + q - 0.04, x + q + 0.04, FRONT - 1.4, FRONT - 0.8, 0.0, 0.55)

    # -- the roofs ----------------------------------------------------------------------------------
    def rail_run(self, x0, y0, x1, y1, z, mat="iron", h=1.05):
        """A railing between two points at height z: posts, a handrail and bars; solid."""
        L = math.dist((x0, y0), (x1, y1))
        hd = math.degrees(math.atan2(y1 - y0, x1 - x0))
        if abs(y1 - y0) < 1e-6:
            self.solid(min(x0, x1), max(x0, x1), y0 - 0.05, y0 + 0.05, z, z + h)
        else:
            self.solid(x0 - 0.05, x0 + 0.05, min(y0, y1), max(y0, y1), z, z + h)
        n = max(1, round(L / 1.9))
        lod = self.lod
        mid = ((x0 + x1) / 2, (y0 + y1) / 2)
        if lod == 3:
            self.put(f"rl3_{kit._n(L)}_{mat}", fbr.box(-L / 2, L / 2, -0.02, 0.02, h - 0.08, h), mat, (*mid, z), hd)
            return
        for k in range(n):                      # no piece so long that the floor's curve leaves it
            c = kit.turn((-L / 2 + L * (k + 0.5) / n, 0.0), hd, mid)
            s = L / n
            self.put(f"hand_{kit._n(s)}", fbr.box(-s / 2, s / 2, -0.035, 0.035, h - 0.05, h), "p10", (*c, z), hd)
            for q in ((0.16, 0.36, 0.56, 0.76) if lod == 0 else (0.45,)):
                self.put(f"bar_{lod}_{kit._n(s)}", fbr.box(-s / 2, s / 2, -0.011, 0.011, -0.011, 0.011), mat, (*c, z + q), hd)
        for k in range(n + 1):
            c = kit.turn((-L / 2 + L * k / n, 0.0), hd, mid)
            self.put("post", fbr.box(-0.03, 0.03, -0.03, 0.03, 0.0, h - 0.03), mat, (*c, z), hd)

    def terrace(self):
        """Tables under parasols, and the flight up to it from the street behind."""
        lod, hw, z = self.lod, self.hw, ROOF
        self.flat("p10", -hw + 0.1, hw - 0.1, FRONT + 0.1, -0.1, z - 0.03, z + 0.03)
        self.solid(-hw, hw, FRONT, 0.0, z - 0.1, z + 0.03)
        y = FRONT + 0.1
        self.rail_run(-hw + 0.05, y, hw - 0.05, y, z)
        big = hw > 5
        sx = 0.0 if big else -hw + 1.7          # the stair's middle, and half its width
        for s in (-1, 1):
            self.rail_run(s * (hw - 0.05), y, s * (hw - 0.05), -0.06, z)
        self.rail_run(-hw + 0.05, -0.06, sx - 1.2, -0.06, z)
        self.rail_run(sx + 1.2, -0.06, hw - 0.05, -0.06, z)
        self.steps("trim", sx - 1.2, sx + 1.2, 0.0, 2.7, z + 0.03, rs.RISE, 10)
        for s in (-1, 1):                       # its cheeks
            c = sx + s * 1.3
            self.solid(c - 0.1, c + 0.1, 0.0, 2.7, rs.RISE - 0.3, z + 0.5)
            pts = [(0.0, rs.RISE - 0.3), (2.75, rs.RISE - 0.3), (2.75, rs.RISE + 0.75), (0.0, z + 0.95)]
            self.put("cheek", upright(pts, -0.1, 0.1) + " | rot(0,0,90)", "trim", (c, 0.0, 0.0))
        xs = (-4.2, 0.0, 4.2) if big else (-2.0, 2.0)
        for k, x in enumerate(xs):
            self.table(x, -3.2 if big or k else -3.6, z, (45.0, 135.0, 225.0, 315.0), "p10", top="p9")
            self.parasol(x, -3.2 if big or k else -3.6, z, ("p0", "p9")[(k + 1) % 2])
        for x in ((-2.1, 2.1) if big else (0.0,)):
            self.table(x, FRONT + 0.95, z, (0.0, 180.0), "p10", top="p9")
        for s in (-1, 1):
            self.tub(s * (hw - 0.55), -0.6, 0.8, z)
        if lod >= 2:
            if lod == 2:
                self.flat("p7", -hw + 0.3, hw - 0.3, FRONT + 0.28, FRONT + 0.32, z + 2.5, z + 2.55)
            return
        # Lamps strung over it, corner to corner along both sides.
        for yy in (FRONT + 0.3, -0.35):
            for s in (-1, 1):
                self.put("lamp_mast", "cyl(0.035, 2.75, segs=6, z0=0)", "iron", (s * (hw - 0.3), yy, z))
            n = 12 if big else 8
            q = [(-hw + 0.3 + (2 * hw - 0.6) * k / n) for k in range(n + 1)]
            zz = [z + 2.70 - 0.35 * (1.0 - (2.0 * k / n - 1.0) ** 2) for k in range(n + 1)]
            for k in range(n):
                self.put(f"wire{k}_{n}", f"tube([({q[k]:.3f},0,{zz[k] - z:.3f}), ({q[k + 1]:.3f},0,{zz[k + 1] - z:.3f})], r=0.008)", "iron", (0.0, yy, z))
                if k:
                    self.put(f"bulb{lod}", f"cyl(0.045, 0.1, segs={6 if lod == 0 else 4}, z0=-0.1)", "p7", (q[k], yy, zz[k]))

    def green_roof(self):
        """Grasses and shrubs inside a low parapet."""
        hw, z = self.hw, ROOF
        for y in (FRONT, -0.22):
            self.sb("trim", -hw, hw, y, y + 0.22, z - 0.05, z + 0.42)
        for s in (-1, 1):
            a, b = sorted((s * hw, s * (hw - 0.22)))
            self.sb("trim", a, b, FRONT, 0.0, z - 0.05, z + 0.42)
        self.sb("p12", -hw + 0.2, hw - 0.2, FRONT + 0.2, -0.2, z - 0.05, z + 0.22)
        rng = random.Random("roof" + self.name)
        for k in range({0: 16, 1: 12, 2: 7, 3: 3}[self.lod]):
            self.shrub(rng.uniform(-hw + 0.8, hw - 0.8), rng.uniform(FRONT + 0.8, -0.8), z + 0.15, rng.choice((0.4, 0.55)), rng.choice((0.5, 0.8)))

    # -- between them -------------------------------------------------------------------------------
    def stair(self):
        """From the street down to the walk."""
        w, foot = 1.75, -3.9
        self.steps("trim", -w, w, 0.0, foot, rs.RISE, 0.0, 13)
        for s in (-1, 1):
            a, b = sorted((s * w, s * (w + 0.22)))
            pts = [(-foot, -0.3), (-foot, 0.75), (0.0, rs.RISE + 0.85), (-0.12, rs.RISE + 0.85), (-0.12, -0.3)]
            pts = [(-p[0], p[1]) for p in pts]
            self.put("cheek", upright(pts if _ccw(pts) else pts[::-1], -0.11, 0.11) + " | rot(0,0,90)", "trim", ((a + b) / 2, 0.0, 0.0))
            for k in range(4):                  # solid in lengths, or it would hang over the foot
                y0, y1 = foot * k / 4, foot * (k + 1) / 4
                self.solid(a, b, y0, y1, -0.3, rs.RISE + 0.85 - (rs.RISE + 0.1) * k / 4)
            self.sb("trim", *sorted((s * (w - 0.06), s * (w + 0.28))), foot - 0.4, foot, -0.2, 1.05)
            if self.lod < 3:
                self.shrub(s * (w + 0.11), foot - 0.2, 1.02, 0.3, 0.45)

    def amphi(self):
        """Broad steps to sit on, facing the water, with a flight down one side."""
        x0, x1, n = -5.9, 3.9, 5
        dz = rs.RISE / n
        rng = random.Random("amphi")
        for k in range(n - 1):
            y1, z = -0.95 * k, rs.RISE - dz * (k + 1)
            self.sb("trim", x0, x1, y1 - 0.95, y1, -0.3, z)
            if self.lod < 2:
                self.flat("p10", x0 + 0.1, x1 - 0.1, y1 - 0.9, y1 - 0.42, z, z + 0.04)
            for x in [x0 + 0.7 + 1.05 * q for q in range(9)]:
                self.seat(x, y1 - 0.66, z + 0.03, -90.0)
            for x in ((x0 + 0.45,) if k % 2 else (x1 - 0.45,)):
                if self.lod < 3:
                    self.shrub(x, y1 - 0.3, z, 0.3, 0.6 + 0.2 * rng.random())
        self.steps("trim", 4.1, 5.7, 0.0, -3.9, rs.RISE, 0.0, 13)
        self.sb("trim", 3.88, 4.12, -3.8, 0.0, -0.3, 0.6)
        self.sb("trim", 5.68, 5.92, -3.8, 0.0, -0.3, 0.6)

    def garden(self):
        """A raised bed against the wall, a slatted seat along its front, and climbers up the wall."""
        hw = 3.85
        self.sb("trim", -hw, hw, -1.5, -0.02, -0.2, 0.55)
        self.flat("p12", -hw + 0.15, hw - 0.15, -1.38, -0.05, 0.5, 0.60)
        self.solid(-hw + 0.4, hw - 0.4, -2.02, -1.5, 0.0, 0.45)
        self.flat("p10", -hw + 0.4, hw - 0.4, -2.02, -1.52, 0.39, 0.45)
        if self.lod < 3:
            for x in (-3.2, -1.1, 1.1, 3.2):
                self.bx("trim", x - 0.12, x + 0.12, -1.95, -1.5, -0.1, 0.39)
        for x in (-2.7, -1.9, 1.9, 2.7):
            self.seat(x, -1.76, 0.45, -90.0)
        rng = random.Random("garden")
        for k in range({0: 12, 1: 9, 2: 6, 3: 3}[self.lod]):
            x = -hw + 0.6 + (2 * hw - 1.2) * (k + 0.5) / {0: 12, 1: 9, 2: 6, 3: 3}[self.lod]
            self.shrub(x, -0.95 + rng.uniform(-0.15, 0.25), 0.5, rng.choice((0.38, 0.48)), rng.choice((0.6, 0.9, 1.2)))
        if self.lod < 2:                        # a trellis with something growing up it
            for x in [-3.4 + 0.85 * k for k in range(9)]:
                self.bx("p10", x - 0.02, x + 0.02, -0.1, -0.05, 0.5, 2.15)
            for k in range(14 if self.lod == 0 else 7):
                x, z = -3.3 + 6.6 * rng.random(), 0.7 + 1.0 * rng.random()
                self.put(f"climber{self.lod}", f"box(0.75, 0.12, 0.5, at=(0,-0.08,0), z0=0)", "p12", (x, 0.0, z))

    def harbour(self):
        """The harbour master's: an office, and a look-out over it with a light."""
        lod, hw = self.lod, 5.7
        self.shade.append((-hw, FRONT, hw, 0.0, ROOF, ROOF))
        self.glow = dict(at=(0.0, FRONT - 1.6, 1.0), reach=13.0, power=0.5)
        self.solid(-hw, hw, FRONT, 0.0, -0.2, ROOF)
        self.flat("trim", -hw, hw, FRONT, 0.0, -0.25, ROOF - 0.1)
        self.flat("trim", -hw - 0.12, hw + 0.12, FRONT - 0.15, 0.0, ROOF - 0.3, ROOF)
        self.flat("p0", -hw + 0.3, hw - 0.3, FRONT - 0.06, FRONT, HEAD + 0.05, CEIL + 0.12)
        for x in (-4.2, -2.1, 2.1, 4.2):
            self.bx("p15", x - 0.8, x + 0.8, FRONT - 0.03, FRONT, 0.85, 2.55)
            if lod < 2:
                self.bx("p11", x - 0.03, x + 0.03, FRONT - 0.06, FRONT, 0.85, 2.55)
                self.bx("trim", x - 0.95, x + 0.95, FRONT - 0.12, FRONT, 0.72, 0.85)
        self.bx("p6", -0.6, 0.6, FRONT - 0.05, FRONT, 0.0, 2.4)
        if lod < 3:
            self.text("MARINA", (0.0, FRONT - 0.06, (HEAD + CEIL + 0.17) / 2), "p8", height=0.46, deep=0.06)
        else:
            self.flat("p8", -1.6, 1.6, FRONT - 0.09, FRONT - 0.06, 2.95, 3.25)
        self.rail_run(-hw + 0.1, FRONT + 0.05, hw - 0.1, FRONT + 0.05, ROOF)
        # The look-out: eight-sided, glass all round under a copper cap, and a lantern.
        seg, y = 8, -2.75
        self.solid(-1.6, 1.6, y - 1.6, y + 1.6, ROOF, 11.4)
        for r, z0, z1, m in ((1.75, ROOF - 0.1, 7.6, "trim"), (1.95, 7.6, 7.85, "trim"), (1.55, 7.85, 9.5, "p15"), (2.05, 9.5, 9.72, "trim")):
            self.cy(m, r, 0.0, y, z0, z1, seg)
        self.cy("p0", 2.0, 0.0, y, 9.72, 10.7, seg, r1=0.5)
        self.cy("p7", 0.36, 0.0, y, 10.65, 11.25, 6 if lod < 2 else 4)
        self.cy("p0", 0.5, 0.0, y, 11.25, 11.7, seg, r1=0.03)
        if lod < 2:
            for k in range(8):
                a = math.radians(22.5 + 45 * k)
                self.cy("trim", 0.09, 1.52 * math.cos(a), y + 1.52 * math.sin(a), 7.85, 9.5, 5)
            for k in range(3):
                self.cy("trim", 1.82, 0.0, y, 5.0 + 0.9 * k, 5.12 + 0.9 * k, seg)
        self.cy("p11", 0.05, 4.6, -1.0, ROOF, 12.5, 5)
        self.put("flag", "box(1.5, 0.03, 0.9, at=(0.78,0,0), z0=0)", "p0", (4.62, -1.0, 11.4))

    # -- loose things -------------------------------------------------------------------------------
    def quay_bench(self):
        self.solid(-0.95, 0.95, -0.25, 0.25, 0.0, 0.45)
        for x in (-0.45, 0.45):
            self.seat(x, 0.0, 0.45, -90.0)
        for s in (-0.7, 0.7):
            self.bx("trim", s - 0.14, s + 0.14, -0.22, 0.22, -0.05, 0.38)
        if self.lod:
            self.bx("p10", -0.95, 0.95, -0.25, 0.25, 0.38, 0.45)
        else:
            for k in range(5):
                self.bx("p10", -0.95, 0.95, -0.25 + 0.102 * k, -0.17 + 0.102 * k, 0.38, 0.45)

    def planter(self):
        self.solid(-0.75, 0.75, -0.75, 0.75, 0.0, 0.62)
        self.cy("trim", 0.62, 0.0, 0.0, -0.05, 0.6, (12, 8, 6, 4)[self.lod], r1=0.78)
        if self.lod < 2:
            self.cy("trim", 0.86, 0.0, 0.0, 0.52, 0.62, (12, 8)[self.lod])
        self.shrub(0.0, 0.0, 0.5, 0.75, 1.5)

    def lifebuoy(self):
        self.solid(-0.08, 0.08, -0.08, 0.08, 0.0, 1.5)
        self.bx("p11", -0.04, 0.04, -0.04, 0.04, -0.05, 1.55)
        if self.lod == 0:
            self.put("ring", f"torus(0.27, 0.06) | rot(90,0,0)", "p13", (0.0, -0.1, 1.15))
        else:
            self.bx("p13", -0.3, 0.3, -0.12, -0.05, 0.85, 1.45)

    def rail(self):
        """RAIL m of railing on the street's edge, stretched to fit and sheared to a ramp."""
        h = rs.RAIL / 2
        if self.lod == 3:
            self.solid(-h, h, -0.05, 0.05, 0.0, 1.05)
            self.flat("iron", -h, h, -0.025, 0.025, 0.9, 1.02)
            return
        self.rail_run(-h, 0.0, h, 0.0, 0.0)
        for x in (-h, 0.0):
            self.bx("trim", x - 0.13, x + 0.13, -0.13, 0.13, -0.05, 1.12)

    def landing(self):
        """A stage afloat at the walk's edge, for the water taxis: y runs out from the edge, z = 0 on the walk."""
        L, W = rs.LANDING
        z = rs.DOCK_Z - 0.7                     # the water is 0.7 m under the walk
        self.sb("p10", -L / 2, L / 2, -W, -0.05, z - 0.12, z)
        self.flat("p2", -L / 2 + 0.1, L / 2 - 0.1, -W + 0.1, -0.1, z - 0.75, z - 0.12)
        for s in (-1, 1):
            self.cy("trim", 0.17, s * (L / 2 + 0.05), -W + 0.4, -7.5, 1.4, 8 if self.lod < 2 else 5)
            self.solid(s * (L / 2 + 0.05) - 0.17, s * (L / 2 + 0.05) + 0.17, -W + 0.23, -W + 0.57, -4.0, 1.4)
        # A shelter: four posts, a flat roof, a sign.
        self.shade.append((-3.4, -3.3, 3.4, -0.9, 2.6, 2.6))
        for x in (-3.1, 3.1):
            for y in (-3.0, -1.2):
                self.sb("p11", x - 0.05, x + 0.05, y - 0.05, y + 0.05, z, 2.5)
        self.flat("p0", -3.4, 3.4, -3.3, -0.9, 2.5, 2.66)
        self.solid(-2.4, 2.4, -1.5, -1.1, z, z + 0.45)
        self.flat("p10", -2.4, 2.4, -1.5, -1.1, z + 0.38, z + 0.45)
        for x in (-1.8, -0.6, 0.6, 1.8):
            self.seat(x, -1.3, z + 0.45, -90.0)
        self.glow = dict(at=(0.0, -2.0, 1.4), reach=8.0, power=0.5)
        self.flat("p7", -2.6, 2.6, -2.2, -2.0, 2.44, 2.5)
        if self.lod < 3:
            self.flat("p2", -2.4, 2.4, -2.16, -2.04, 2.66, 3.28)
            for h, y in ((0.0, -2.16), (180.0, -2.04)):
                self.text("WATER TAXI", (0.0, y, 2.97), "p8", heading=h, height=0.42, deep=0.06)
        else:
            self.flat("p8", -1.9, 1.9, -2.2, -2.0, 2.8, 3.1)


@functools.lru_cache(maxsize=None)
def piece(name):
    """The model at its finest, for what it says of itself."""
    return Riverwalk(name, 0)


if __name__ == "__main__":
    fbr.run(rs.RIVERWALK, "riverwalk", Riverwalk, {},
            dict(note="Modelled in Forma. Placement is world/riverwalk.bin (riverwalk.py); modules are matched by name.",
                 axes="glTF Y-up; module-local (x, y, z up) = (x, -z, y) of glTF; origin and axes: tools/riverwalk_shapes.py",
                 color=list(COL_STONE), iron=list(COL_IRON), palette=[list(c) for c in PALETTE], accents=[list(c) for c in ACCENTS]),
            "tools/forma_riverwalk.py", bands=LOD_BANDS)
