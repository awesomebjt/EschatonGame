"""
forma_shops.py  --  the shops in the skyscrapers' ground floors, modelled in Forma at four LODs.

    python3 forma_shops.py [--jobs 6] [--types books,bank]        writes assets/models/shops/

ground_shapes.py says what a unit is and which there are; ground_floors.py puts them in the towers' bays.
All of a shop is one module: the front (stall riser, window, signboard, the lights over it) and the room
behind, with its wares and whoever keeps it. Nobody can enter, so nothing collides but the front.

    LOD0   to 25 m    every article on the shelves; real glass
    LOD1   to 70 m    shelves of blocks, people as four boxes; the glass still there
    LOD2   to 200 m   what the window shows from over the road: walls, floor, a band of colour a shelf
    LOD3   beyond     no room: lit panes, dark below, and the signboard

p0 and p1 are the shop's own colour, one of ACCENTS, which the engine picks for every instance (vs_bridge's
u_accents, from the turns ground_floors.py adds to its heading): p0 out of doors, p1 inside.
"""

import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma_bridges as fbr  # noqa: E402
import forma_kit as kit  # noqa: E402
import ground_shapes as gs  # noqa: E402
from forma_bridges import upright  # noqa: E402

IN = 0.50
PALETTE = [
    (0.55, 0.08, 0.07, 0.06),    # p0 the shop's colour, outdoors (replaced by the instance's)
    (0.55, 0.08, 0.07, IN),      # p1 the same, indoors
    (1.00, 0.92, 0.76, 1.25),    # p2 lit letters
    (0.90, 0.84, 0.72, IN),      # p3 cream walls
    (0.50, 0.32, 0.18, IN),      # p4 wood
    (0.09, 0.09, 0.10, IN),      # p5 dark
    (0.93, 0.92, 0.90, IN),      # p6 white
    (0.66, 0.69, 0.72, IN),      # p7 metal, glass cases
    (1.00, 0.88, 0.68, 1.2),     # p8 lamps, screens
    (0.24, 0.23, 0.22, 0.0),     # p9 the front's metal
    (0.88, 0.86, 0.80, 0.0),     # p10 white canvas
    (0.74, 0.14, 0.10, IN),      # p11 red
    (0.16, 0.30, 0.58, IN),      # p12 blue
    (0.24, 0.50, 0.20, IN),      # p13 green
    (0.90, 0.68, 0.18, IN),      # p14 yellow
    (0.86, 0.70, 0.48, 0.80),    # p15 a window seen from far off
]
ACCENTS = [(0.52, 0.07, 0.07), (0.07, 0.13, 0.30), (0.06, 0.24, 0.15), (0.07, 0.07, 0.08),
           (0.64, 0.43, 0.08), (0.30, 0.08, 0.26), (0.06, 0.33, 0.35), (0.62, 0.24, 0.07)]
assert len(ACCENTS) == gs.ACCENTS
SKIN, HAIR = "p4", "p5"
MIX = ["p11", "p12", "p13", "p14", "p6", "p1", "p4", "p5"]
LOD_BANDS = [25.0, 70.0, 200.0]
kit.materials(PALETTE)

Z0, Z1 = gs.SIGN
SILL = 0.45
WIN = 4.30                          # the window's head, under the signboard
Y0, D, CEIL = gs.FRONT, gs.SHOP_DEPTH, gs.SHOP_CEILING


class Shop(kit.Kit):
    def __init__(self, name, lod):
        super().__init__(lod)
        self.rng = random.Random(name)          # the same shelves at every LOD
        self.name, self.n = name, gs.SHOP_BAYS[name]
        self.hw = gs.BAY * self.n / 2.0
        self.bays = [-self.hw + gs.BAY * (k + 0.5) for k in range(self.n)]
        getattr(self, name)()

    # -- the front -------------------------------------------------------------------------------------
    def front(self, word, door=None, awning=False, sill=SILL, letters="p2"):
        """The shopfront. `door`: which bay has the (shut) door."""
        lod, hw, o = self.lod, self.hw, gs.OPEN
        if lod == 3:
            self.flat("p15", -hw + 0.3, hw - 0.3, 0.26, gs.GLASS_Y, 1.5, gs.TOP)
            self.flat("p4", -hw + 0.3, hw - 0.3, 0.26, gs.GLASS_Y, -0.2, 1.5)
            self.flat("p0", -hw + 0.6, hw - 0.6, -0.24, 0.10, Z0, Z1)
            if word:
                w = min(hw - 1.0, 0.24 * len(word))
                self.flat("p2", -w, w, -0.27, -0.24, 4.95, 5.25)
            if awning:
                self.awning()
            return
        for k, x in enumerate(self.bays):
            shut = k == door
            s = 0.10 if shut else sill
            self.bx("p0", -o, o, 0.04, 0.34, -0.25, s, (x, 0.0))
            self.bx("p9", -o, o, 0.10, 0.36, WIN, 5.76, (x, 0.0))
            # Over the sign, a row of frosted lights to the top of the opening.
            self.bx("p3", -o, o, 0.24, 0.34, 5.76, gs.TOP, (x, 0.0))
            self.bx("glass", -o + 0.05, o - 0.05, 0.285, 0.30, s, WIN, (x, 0.0))
            if lod == 2:
                continue
            for sx in (-1, 1):
                self.bx("p9", sx * (o - 0.03) - 0.03, sx * (o - 0.03) + 0.03, 0.22, 0.36, s, WIN, (x, 0.0))
            for q in (-0.85, 0.0, 0.85):
                self.bx("p9", q - 0.025, q + 0.025, 0.20, 0.25, 5.76, gs.TOP, (x, 0.0))
            if shut:
                self.bx("p9", -o, o, 0.22, 0.36, 2.60, 2.70, (x, 0.0))
                for q in (-0.62, 0.62):
                    self.bx("p9", q - 0.05, q + 0.05, 0.22, 0.36, 0.10, 2.60, (x, 0.0))
                self.bx("p0", -0.57, 0.57, 0.26, 0.33, 0.10, 0.45, (x, 0.0))
                if lod == 0:
                    self.bx("p7", 0.40, 0.44, 0.16, 0.20, 0.9, 1.5, (x, 0.0))
                    self.bx("p6", -0.22, 0.22, 0.268, 0.282, 1.12, 1.28, (x, 0.0))
            elif lod == 0:
                self.bx("p9", -o, o, 0.02, 0.38, s, s + 0.05, (x, 0.0))
        # The signboard runs over the piers.
        self.flat("p0", -hw + 0.6, hw - 0.6, -0.20, 0.12, Z0, Z1)
        if lod < 2:
            for z in (Z0, Z1 - 0.07):
                self.flat("p9", -hw + 0.55, hw - 0.55, -0.25, -0.18, z, z + 0.07)
        if word:
            self.text(word, (0.0, -0.20, (Z0 + Z1) / 2), letters, height=0.66, width=2 * hw - 1.9)
        if awning:
            self.awning()

    def awning(self):
        """Canvas in the shop's colour and white, over the windows, under the signboard."""
        prof = [(0.0, 4.42), (1.15, 3.72), (1.15, 3.54), (1.18, 3.54), (1.18, 3.76), (0.0, 4.48)]
        x0, x1 = -self.hw + 0.35, self.hw - 0.35
        if self.lod == 3:
            for x in self.bays:
                self.put("awn", upright(prof[:2] + prof[-2:], -1.65, 1.65), "p0", (x, 0.0), -90.0)
            return
        n = 2 * round((x1 - x0) / 0.9) + 1
        w = (x1 - x0) / n
        for k in range(n):
            m = "p0" if k % 2 == 0 else "p10"
            self.put(f"stripe_{m}", upright(prof, -w / 2, w / 2), m, (x0 + (k + 0.5) * w, 0.0), -90.0)

    # -- the room -------------------------------------------------------------------------------------------
    def room(self, wall="p3", floor="p4", tiles=None, depth=D, ceil=CEIL, lights=True, back=None):
        """The box behind the front; False if this LOD shows none."""
        lod, hw = self.lod, self.hw
        if lod == 3:
            return False
        x0, x1 = -hw + 0.06, hw - 0.06
        self.flat(floor, x0, x1, 0.30, depth, -0.10, 0.02)
        self.flat("p6", x0, x1, 0.34, depth, ceil, ceil + 0.06)
        self.flat(back or wall, x0, x1, depth - 0.06, depth, 0.0, ceil)
        for sx in (-1, 1):
            self.bx(wall, min(sx * hw, sx * (hw - 0.06)), max(sx * hw, sx * (hw - 0.06)), 0.34, depth, 0.0, ceil)
        # Behind the piers.
        for x in [-hw + 0.15, hw - 0.15] + [-hw + gs.BAY * k for k in range(1, self.n)]:
            q = 0.15 if abs(x) > hw - 0.2 else 0.30
            self.bx(wall, x - q, x + q, 0.26, Y0, 0.0, ceil)
        if tiles and lod == 0:
            t = (x1 - x0) / round((x1 - x0) / 0.8)
            for i in range(round((x1 - x0) / t)):
                for j in range(int((depth - 0.4) / t)):
                    if (i + j) % 2:
                        self.bx(tiles, x0 + i * t, x0 + (i + 1) * t, 0.36 + j * t, 0.36 + (j + 1) * t, 0.0, 0.028)
        if lights:
            for x in self.bays:
                for y in (1.6, 3.8) if depth > 3 else (0.9,):
                    self.bx("p8", x - 0.75, x + 0.75, y - 0.12, y + 0.12, ceil - 0.05, ceil)
        return True

    def shelves(self, x0, x1, back, depth, zs, goods, frame="p4", h=0.0, at=(0.0, 0.0), top=None):
        """Shelves against a wall at y = back (in the frame `at`, `h`), standing `depth` out of it, goods on each
        (a function of the length to fill). Far off, a band of colour a shelf."""
        lod, rng = self.lod, self.rng
        y0 = back - depth
        top = top or zs[-1] + 0.45
        for k, z in enumerate(zs):
            step = (zs[k + 1] if k + 1 < len(zs) else top) - z
            if lod == 2:
                self.bx(rng.choice(MIX), x0, x1, y0 + 0.02, back, z, z + 0.72 * step, at, h)
                continue
            self.bx(frame, x0, x1, y0, back, z - 0.03, z, at, h)
            state = rng.getstate()
            if lod == 0:
                goods(self, x0 + 0.05, x1 - 0.05, y0 + 0.04, back, z, step - 0.06, at, h)
            else:
                n = max(1, round((x1 - x0) / 0.9))
                w = (x1 - x0) / n
                for q in range(n):
                    self.bx(rng.choice(MIX), x0 + q * w + 0.03, x0 + (q + 1) * w - 0.03, y0 + 0.05, back, z,
                            z + step * rng.choice((0.55, 0.7)), at, h)
            rng.setstate(state)
            rng.random()
        if lod < 2:
            for x in (x0, x1):
                self.bx(frame, x - 0.025, x + 0.025, y0, back, 0.02, top, at, h)

    # What stands on a shelf: each fills x0 .. x1 of one, `room` high.
    def _row(self, x0, x1, pitch, fn):
        n = max(1, int((x1 - x0) / pitch))
        g = (x1 - x0) / n
        for k in range(n):
            fn(x0 + (k + 0.5) * g, k)

    def g_books(self, x0, x1, y0, y1, z, room, at, h):
        x = x0
        while x < x1 - 0.12:
            w = self.rng.choice((0.12, 0.18, 0.24))
            t = room * self.rng.choice((0.66, 0.76, 0.86))
            if self.rng.random() > 0.07:
                self.bx(self.rng.choice(MIX), x, min(x + w - 0.01, x1), y0 + 0.02, y1, z, z + t, at, h)
            x += w

    def g_boxes(self, x0, x1, y0, y1, z, room, at, h):
        x = x0
        while x < x1 - 0.2:
            w = self.rng.choice((0.22, 0.30, 0.38))
            self.bx(self.rng.choice(MIX), x, min(x + w - 0.03, x1), y0, y1, z, z + room * self.rng.choice((0.4, 0.6, 0.8)), at, h)
            x += w

    def _jar(self, mats, r, t, pitch):
        def fill(self, x0, x1, y0, y1, z, room, at, h):
            def one(x, k):
                p = kit.turn((x, (y0 + y1) / 2), h, at)
                self.cy(self.rng.choice(mats), r, *p, z, z + min(t, room), 6)
            self._row(x0, x1, pitch, one)
        return fill

    def g_folded(self, x0, x1, y0, y1, z, room, at, h):
        self._row(x0, x1, 0.36, lambda x, k: self.bx(self.rng.choice(MIX), x - 0.14, x + 0.14, y0, y1, z, z + room * self.rng.choice((0.4, 0.6)), at, h))

    def g_shoes(self, x0, x1, y0, y1, z, room, at, h):
        def one(x, k):
            m = self.rng.choice(("p5", "p4", "p1", "p11", "p6"))
            for s in (-1, 1):
                self.bx(m, x + s * 0.06 - 0.04, x + s * 0.06 + 0.04, y0, y0 + 0.26, z, z + 0.07, at, h)
                self.bx(m, x + s * 0.06 - 0.04, x + s * 0.06 + 0.04, y0 + 0.15, y0 + 0.26, z + 0.07, z + 0.14, at, h)
        self._row(x0, x1, 0.36, one)

    def g_hats(self, x0, x1, y0, y1, z, room, at, h):
        def one(x, k):
            m, p = self.rng.choice(MIX), kit.turn((x, (y0 + y1) / 2), h, at)
            self.cy(m, 0.17, *p, z + 0.02, z + 0.04, 12)
            self.cy(m, 0.10, *p, z + 0.04, z + 0.16, 10, r1=0.085)
        self._row(x0, x1, 0.44, one)

    def g_loaves(self, x0, x1, y0, y1, z, room, at, h):
        def one(x, k):
            r = self.rng.choice((0.07, 0.085))
            w = self.rng.choice((0.09, 0.13))
            self.bx("p4", x - w, x + w, y0 + 0.02, y0 + 0.02 + 2 * r, z, z + 1.5 * r, at, h)
            self.bx("p14", x - w + 0.02, x + w - 0.02, y0 + 0.05, y0 + 2 * r - 0.01, z + 1.5 * r, z + 1.9 * r, at, h)
        self._row(x0, x1, 0.30, one)

    def g_toys(self, x0, x1, y0, y1, z, room, at, h):
        def one(x, k):
            p, m = kit.turn((x, (y0 + y1) / 2), h, at), self.rng.choice(MIX)
            q = self.rng.randrange(4)
            if q == 0:                          # a bear
                self.cy(m, 0.09, *p, z, z + 0.16, 8, r1=0.06)
                self.cy(m, 0.065, *p, z + 0.15, z + 0.26, 8)
            elif q == 1:                        # a lorry
                self.bx(m, x - 0.14, x + 0.06, y0, y0 + 0.13, z + 0.03, z + 0.17, at, h)
                self.bx("p14", x + 0.07, x + 0.15, y0, y0 + 0.13, z + 0.03, z + 0.12, at, h)
            elif q == 2:                        # a ball
                self.cy(m, 0.06, *p, z, z + 0.08, 10, r1=0.10)
                self.cy(m, 0.10, *p, z + 0.08, z + 0.17, 10, r1=0.05)
            else:                               # bricks
                for j in range(3):
                    self.bx(self.rng.choice(MIX), x - 0.05, x + 0.05, y0, y0 + 0.1, z + 0.1 * j, z + 0.1 * j + 0.095, at, h)
        self._row(x0, x1, 0.38, one)

    def wall_shelves(self, goods, zs, depth=0.35, sides=True, frame="p4", y0=1.1, dback=D):
        """Shelves along the back wall, and the two side walls."""
        hw = self.hw - 0.06
        self.shelves(-hw + 0.45, hw - 0.45, dback - 0.06, depth, zs, goods, frame)
        if sides:
            L = (dback - 0.06 - depth) - y0
            self.shelves(-L / 2, L / 2, 0.0, depth, zs, goods, frame, 90.0, (-hw, y0 + L / 2))
            self.shelves(-L / 2, L / 2, 0.0, depth, zs, goods, frame, -90.0, (hw, y0 + L / 2))

    def counter(self, x0, x1, y, mat="p4", top="p6", till=True):
        self.bx(mat, x0, x1, y, y + 0.55, 0.02, 0.95)
        self.bx(top, x0 - 0.04, x1 + 0.04, y - 0.05, y + 0.59, 0.95, 1.00)
        if till and self.lod < 2:
            self.bx("p5", x1 - 0.55, x1 - 0.15, y + 0.12, y + 0.42, 1.00, 1.22)
            if self.lod == 0:
                self.bx("p8", x1 - 0.48, x1 - 0.22, y + 0.10, y + 0.13, 1.10, 1.19)

    def case(self, x0, x1, y0, y1, z=1.05):
        """A glass-topped showcase of small things."""
        self.bx("p4", x0, x1, y0, y1, 0.02, z - 0.25)
        self.bx("p1", x0 + 0.04, x1 - 0.04, y0 + 0.04, y1 - 0.04, z - 0.25, z - 0.20)
        if self.lod == 0:
            self._row(x0 + 0.1, x1 - 0.1, 0.17, lambda x, k: self.cy(self.rng.choice(("p14", "p6", "p7")), 0.035, x, (y0 + y1) / 2 + 0.1 * (k % 2) - 0.05,
                                                                 z - 0.2, z - 0.12, 6))
            for x in (x0, x1 - 0.02):
                self.bx("p7", x, x + 0.02, y0, y1, z - 0.25, z)
        if self.lod < 2:
            self.bx("p7", x0, x1, y0, y0 + 0.02, z - 0.02, z)
            self.bx("p7", x0, x1, y1 - 0.02, y1, z - 0.02, z)

    def plinth(self, x, y, z=0.45, w=0.5, mat="p6"):
        self.bx(mat, x - w / 2, x + w / 2, y - 0.25, y + 0.25, 0.02, z)

    def dummy(self, x, y, coat, skirt=None, h=-90.0, z=0.02, hat=False):
        """A dressmaker's dummy."""
        segs = (10, 6, 4, 4)[self.lod]
        if self.lod < 2:
            self.cy("p5", 0.16, x, y, z, z + 0.03, segs)
            self.bx("p5", x - 0.015, x + 0.015, y - 0.015, y + 0.015, z, z + 0.6)
        if skirt:
            self.cy(skirt, 0.30, x, y, z + 0.40, z + 0.98, segs, r1=0.13)
        else:
            for s in (-1, 1):
                self.bx("p5", s * 0.08 - 0.065, s * 0.08 + 0.065, -0.07, 0.07, z + 0.06, z + 0.92, (x, y), h + 90.0)
        self.cy(coat, 0.13, x, y, z + 0.90, z + 1.38, segs, r1=0.19)
        self.cy("p6", 0.05, x, y, z + 1.38, z + 1.50, 6)
        self.cy("p6", 0.09, x, y, z + 1.48, z + 1.70, segs, r1=0.08)
        if self.lod == 0:
            for s in (-1, 1):
                self.bx(coat, s * 0.23 - 0.04, s * 0.23 + 0.04, -0.05, 0.05, z + 0.85, z + 1.36, (x, y), h + 90.0)
        if hat:
            self.cy(coat, 0.19, x, y, z + 1.66, z + 1.69, segs)
            self.cy(coat, 0.10, x, y, z + 1.69, z + 1.82, segs)

    def rail(self, x0, x1, y):
        """A rail of clothes."""
        if self.lod == 2:
            self.bx(self.rng.choice(MIX), x0, x1, y - 0.18, y + 0.18, 0.55, 1.45)
            return
        for x in (x0, x1):
            self.bx("p7", x - 0.02, x + 0.02, y - 0.02, y + 0.02, 0.02, 1.55)
        self.bx("p7", x0, x1, y - 0.015, y + 0.015, 1.52, 1.55)
        pitch = 0.09 if self.lod == 0 else 0.5
        self._row(x0 + 0.05, x1 - 0.05, pitch, lambda x, k: self.bx(self.rng.choice(MIX), x - 0.40 * pitch, x + 0.40 * pitch, y - 0.20, y + 0.20,
                                                                self.rng.choice((0.5, 0.6, 0.75)), 1.48))

    def keeper(self, x, y, h=-90.0, coat="p6", legs="p5"):
        self.person(x, y, h, coat, legs, SKIN, HAIR)

    def picture(self, x, z, w, t, mat, y=D - 0.06):
        self.bx("p7", x - w / 2 - 0.04, x + w / 2 + 0.04, y - 0.03, y, z - 0.04, z + t + 0.04)
        self.bx(mat, x - w / 2, x + w / 2, y - 0.045, y - 0.02, z, z + t)

    # -- one bay --------------------------------------------------------------------------------------------
    def watches(self):
        self.front("WATCHES")
        if not self.room("p1", "p4"):
            return
        self.case(-1.6, 1.6, 0.8, 1.3)
        self.case(-1.6, 0.8, 3.4, 3.9)
        self.keeper(-0.4, 4.5)
        for k, (x, z, r) in enumerate(((-1.2, 2.3, 0.28), (-0.45, 2.7, 0.36), (0.45, 2.3, 0.30), (1.2, 2.75, 0.32), (0.4, 3.35, 0.22), (-1.2, 3.2, 0.22))):
            if self.lod == 2:
                self.bx("p6", x - r, x + r, D - 0.10, D - 0.06, z - r, z + r)
                continue
            for m, q, y in (("p4", r, 0.10), ("p6", r * 0.86, 0.115)):
                self.put(f"clock{k}{m}", f"cyl({q:.3f}, 0.05, segs=16, axis=y, at=(0,0,0))", m, (x, D - y, z))
            if self.lod == 0:
                self.bx("p5", x - 0.012, x + 0.012, D - 0.155, D - 0.14, z, z + r * 0.7)
                self.bx("p5", x, x + r * 0.5, D - 0.155, D - 0.14, z - 0.012, z + 0.012)

    def news(self):
        self.front("NEWS", awning=True)
        if not self.room("p3", "p5"):
            return
        self.wall_shelves(Shop.g_books, [0.5, 0.95, 1.4, 1.85, 2.3], 0.22)
        self.counter(-1.0, 1.0, 2.6)
        self.keeper(0.0, 3.6, coat="p12")
        for x in (-1.2, -0.4, 0.4, 1.2):       # stacks of papers in the window
            self.bx("p6", x - 0.2, x + 0.2, 0.6, 0.95, 0.45, 0.45 + 0.1 * self.rng.randint(2, 5))
        self.bx("p4", -1.6, 1.6, 0.5, 1.05, 0.02, 0.45)

    def sweets(self):
        self.front("SWEETS", awning=True)
        if not self.room("p6", "p3", "p11"):
            return
        jars = self._jar(["p11", "p12", "p13", "p14", "p1"], 0.075, 0.24, 0.20)
        self.wall_shelves(jars, [0.9, 1.3, 1.7, 2.1, 2.5], 0.25, frame="p6")
        self.counter(-1.4, 0.9, 2.9, "p1")
        self.keeper(-0.4, 3.9)
        self.shelves(-1.6, 1.6, 1.0, 0.45, [0.55, 0.95], jars, "p6")

    def tobacco(self):
        self.front("CIGARS")
        if not self.room("p4", "p4", back="p4"):
            return
        self.wall_shelves(Shop.g_boxes, [0.6, 1.0, 1.4, 1.8, 2.2, 2.6], 0.25, frame="p5")
        self.counter(-1.4, 1.1, 2.8, "p5", "p4")
        self.keeper(-0.2, 3.8, coat="p13")
        self.case(-1.6, 1.6, 0.6, 1.1, 0.9)

    # -- two bays --------------------------------------------------------------------------------------------
    def books(self):
        self.front("BOOKS", door=1)
        if not self.room("p3", "p4"):
            return
        self.wall_shelves(Shop.g_books, [0.12, 0.5, 0.88, 1.26, 1.64, 2.02, 2.4], 0.28)
        for x in (-2.4, -0.5):                  # tables piled with new ones
            self.bx("p4", x - 0.7, x + 0.7, 2.2, 3.1, 0.62, 0.68)
            if self.lod < 2:
                self.bx("p4", x - 0.6, x + 0.6, 2.3, 3.0, 0.02, 0.62)
            for i in range(4):
                for j in range(2):
                    if self.lod == 0 or (i + j) % 2:
                        self.bx(self.rng.choice(MIX), x - 0.62 + 0.32 * i, x - 0.38 + 0.32 * i, 2.27 + 0.4 * j, 2.6 + 0.4 * j, 0.68,
                                0.68 + 0.05 * self.rng.randint(1, 5))
        self.shelves(-3.6, -0.4, 1.1, 0.3, [0.5, 0.9], Shop.g_books)
        self.counter(1.6, 3.2, 3.6)
        self.keeper(2.3, 4.6, coat="p13")
        self.person(-1.4, 4.4, 95.0, "p12", "p5", SKIN, HAIR)

    def shoes(self):
        self.front("SHOES", door=0)
        if not self.room("p6", "p1"):
            return
        self.wall_shelves(Shop.g_shoes, [0.35, 0.75, 1.15, 1.55, 1.95, 2.35], 0.32, frame="p7")
        for x in (0.8, 2.4):
            self.shelves(x - 0.7, x + 0.7, 1.1, 0.35, [0.6, 0.95, 1.3], Shop.g_shoes, "p7")
        for y in (2.6, 3.7):                    # the benches for trying them on
            self.bx("p1", -0.6, 1.8, y, y + 0.45, 0.35, 0.46)
            self.bx("p7", -0.4, 1.6, y + 0.1, y + 0.35, 0.02, 0.35)
        self.keeper(2.5, 3.4, 180.0, "p12")

    def records(self):
        self.front("RECORDS", door=1)
        if not self.room("p5", "p4", back="p5"):
            return
        for x in (-2.9, -1.2):                  # bins of sleeves
            for y in (1.4, 3.0):
                self.bx("p4", x - 0.65, x + 0.65, y, y + 0.9, 0.02, 0.85)
                n = {0: 12, 1: 3, 2: 1}[self.lod]
                for i in range(2):
                    for k in range(n):
                        t = 0.82 / n
                        self.bx(self.rng.choice(MIX), x - 0.60 + 0.62 * i, x - 0.02 + 0.62 * i, y + 0.04 + k * t, y + 0.04 + (k + 0.75) * t, 0.85, 1.12)
        for i in range(8):                      # sleeves on the wall
            for j in range(3):
                x, z = -3.3 + 0.9 * i, 1.35 + 0.85 * j
                if x < 1.0 or j > 0:
                    m = self.rng.choice(MIX[:6])
                    self.bx(m, x - 0.32, x + 0.32, D - 0.09, D - 0.06, z, z + 0.64)
                    if self.lod == 0:
                        self.bx(self.rng.choice(MIX), x - 0.16, x + 0.16, D - 0.10, D - 0.085, z + 0.16, z + 0.48)
        self.counter(1.4, 3.3, 3.5, "p1")
        self.keeper(2.2, 4.5, coat="p11")
        self.person(-2.0, 2.65, -90.0, "p14", "p12", SKIN, HAIR)

    def flowers(self):
        self.front("FLOWERS", door=0, awning=True, sill=0.25)
        if not self.room("p3", "p7", "p6"):
            return
        colours = ["p11", "p14", "p6", "p1", "p12"]

        def tier(x0, x1, y, z):
            self.bx("p4", x0, x1, y, y + 0.42, z - 0.04, z)
            if self.lod < 2:
                self.bx("p4", x0, x1, y + 0.36, y + 0.42, 0.02, z)

            def pot(x, k):
                m = self.rng.choice(colours)
                self.cy("p7", 0.10, x, y + 0.21, z, z + 0.22, 6, r1=0.13)
                self.cy("p13", 0.08, x, y + 0.21, z + 0.2, z + 0.40, 5, r1=0.16)
                self.cy(m, 0.17, x, y + 0.21, z + 0.38, z + 0.50, 6, r1=0.10)
            if self.lod == 2:
                self.bx(self.rng.choice(colours), x0, x1, y + 0.05, y + 0.38, z, z + 0.42)
            else:
                self._row(x0, x1, 0.36 if self.lod == 0 else 0.7, pot)
        for k in range(3):
            tier(0.4, 3.7, 0.6 + 0.45 * k, 0.40 + 0.38 * k)
            tier(-3.6, -0.2, D - 0.6 - 0.45 * k, 1.5 - 0.42 * k)
        self.counter(0.8, 3.0, 3.4)
        self.keeper(1.8, 4.4, coat="p13")
        for x in (-3.4, 3.4):
            self.plant(x, 4.9, "p4", "p13", 1.4, 0.32)

    def bakery(self):
        self.front("BAKERY", door=1, awning=True)
        if not self.room("p3", "p6", "p4"):
            return
        self.wall_shelves(Shop.g_loaves, [1.1, 1.5, 1.9, 2.3], 0.36, sides=False)
        self.bx("p6", -3.4, 1.8, 3.2, 3.8, 0.02, 0.85)
        self.shelves(-3.4, 1.8, 3.8, 0.55, [0.88], Shop.g_loaves, "p7", top=1.2)
        self.counter(2.0, 3.4, 3.2)
        self.shelves(-3.6, -0.4, 1.05, 0.4, [0.55, 0.9, 1.25], Shop.g_loaves, "p4")
        self.keeper(-1.2, 4.5)
        self.keeper(2.7, 4.5)
        self.person(0.3, 2.5, 90.0, "p11", "p12", SKIN, HAIR)

    def pharmacy(self):
        self.front("PHARMACY", door=0)
        if self.lod < 3:                        # the green cross, square to the wall
            for a, b in ((0.10, 0.32), (0.32, 0.10)):
                self.bx("p13", self.hw - 0.34, self.hw - 0.26, -0.75 - a, -0.75 + a, 6.3 - b, 6.3 + b)
                self.bx("p8", self.hw - 0.36, self.hw - 0.24, -0.75 - a + 0.05, -0.75 + a - 0.05, 6.3 - b + 0.05, 6.3 + b - 0.05)
            self.bx("p9", self.hw - 0.32, self.hw - 0.28, -0.75, 0.0, 6.26, 6.34)
        if not self.room("p6", "p6", "p7"):
            return
        self.wall_shelves(self._jar(["p6", "p12", "p13", "p11", "p4"], 0.055, 0.2, 0.17), [0.5, 0.85, 1.2, 1.55, 1.9, 2.25, 2.6], 0.25, frame="p6")
        self.counter(-1.2, 3.0, 3.5, "p13")
        self.keeper(0.2, 4.5)
        self.keeper(2.0, 4.5)
        self.shelves(0.5, 3.4, 1.0, 0.35, [0.55, 0.95], Shop.g_boxes, "p6")

    def hats(self):
        self.front("HATS", door=1)
        if not self.room("p3", "p1"):
            return
        self.wall_shelves(Shop.g_hats, [0.7, 1.1, 1.5, 1.9, 2.3], 0.4)
        for k in range(5):                      # on stands in the window, at different heights
            x, z = -3.3 + 0.7 * k, 0.75 + 0.28 * ((k * 2) % 3)
            self.bx("p7", x - 0.015, x + 0.015, 0.885, 0.915, 0.02, z)
            self.cy(MIX[k], 0.19, x, 0.9, z, z + 0.03, 12 if self.lod == 0 else 6)
            self.cy(MIX[k], 0.11, x, 0.9, z + 0.03, z + 0.17, 10 if self.lod == 0 else 5, r1=0.09)
        self.counter(-2.6, 0.2, 3.3)
        self.keeper(-1.2, 4.3, coat="p5")
        self.dummy(2.6, 3.4, "p11", "p11", hat=True)

    def jewels(self):
        self.front("JEWELS", door=0)
        if not self.room("p1", "p5", back="p1"):
            return
        self.case(0.4, 3.6, 0.6, 1.1)
        self.case(-3.4, 3.4, 3.3, 3.8)
        self.case(2.9, 3.5, 1.5, 3.1)
        self.keeper(-1.5, 4.4, coat="p5")
        self.keeper(1.5, 4.4, coat="p5")
        self.person(-0.8, 2.6, 90.0, "p6", "p5", SKIN, HAIR)
        for x in (-2.6, 0.0, 2.6):
            self.bx("p14", x - 0.75, x + 0.75, D - 0.09, D - 0.06, 1.5, 3.0)
            self.bx("p7", x - 0.68, x + 0.68, D - 0.10, D - 0.08, 1.57, 2.93)
            if self.lod == 0:                   # a chandelier
                self.bx("p14", x - 0.01, x + 0.01, 2.39, 2.41, 3.6, CEIL)
                for q in range(6):
                    a = math.pi * q / 3
                    self.cy("p8", 0.04, x + 0.35 * math.cos(a), 2.4 + 0.35 * math.sin(a), 3.45, 3.62, 6)
                self.cy("p14", 0.37, x, 2.4, 3.42, 3.46, 12)

    def barber(self):
        self.front("BARBER", door=1)
        for q, m in enumerate(("p11", "p6", "p12", "p6", "p11", "p6")) if self.lod < 3 else ():      # the pole
            self.cy(m, 0.09, 0.0, -0.14, 2.0 + 0.2 * q, 2.2 + 0.2 * q, 10 if self.lod == 0 else 6)
        if self.lod < 2:
            for z in (1.94, 3.2):
                self.cy("p9", 0.11, 0.0, -0.14, z, z + 0.06, 10)
        if not self.room("p6", "p6", "p5"):
            return
        for k, x in enumerate((-2.8, -1.0, 0.8)):
            self.bx("p11", x - 0.3, x + 0.3, 3.5, 4.1, 0.45, 0.62)
            self.bx("p11", x - 0.27, x + 0.27, 3.42, 3.54, 0.62, 1.25)
            self.cy("p7", 0.06 if self.lod else 0.05, x, 3.8, 0.02, 0.45, 6)
            if self.lod == 0:
                self.cy("p7", 0.28, x, 3.8, 0.02, 0.06, 14)
                for s in (-1, 1):
                    self.bx("p7", x + s * 0.33 - 0.03, x + s * 0.33 + 0.03, 3.5, 4.0, 0.80, 0.86)
            self.bx("p4", x - 0.8, x + 0.8, D - 0.42, D - 0.06, 0.80, 0.88)
            self.bx("p4", x - 0.8, x + 0.8, D - 0.09, D - 0.06, 1.15, 2.55)
            self.bx("p7", x - 0.73, x + 0.73, D - 0.10, D - 0.08, 1.22, 2.48)
            self.bx("p8", x - 0.7, x + 0.7, D - 0.14, D - 0.06, 2.62, 2.72)
            if k != 1:                          # a customer under a sheet, and who cuts
                self.cy("p6", 0.32, x, 3.75, 0.60, 1.20, 8 if self.lod == 0 else 5, r1=0.16)
                self.bx(SKIN, x - 0.09, x + 0.09, 3.65, 3.85, 1.22, 1.46)
                self.keeper(x + 0.1, 3.0, 90.0)
        for x in (-3.0, -2.2, -1.4, -0.6):      # waiting
            self.bx("p1", x - 0.25, x + 0.25, 0.75, 1.2, 0.40, 0.48)
            self.bx("p1", x - 0.25, x + 0.25, 0.70, 0.76, 0.48, 0.9)

    # -- three bays -------------------------------------------------------------------------------------------
    def fashion(self):
        self.front("FASHION", door=1, sill=0.25)
        if not self.room("p6", "p4"):
            return
        looks = [("p11", "p11"), ("p12", None), ("p14", "p5"), ("p1", "p1"), ("p13", None), ("p6", "p12")]
        for k, (c, s) in enumerate(looks):
            x = (-5.2, -4.0, -2.8, 2.8, 4.0, 5.2)[k]
            self.plinth(x, 1.0, 0.35 + 0.12 * (k % 2), 0.8)
            self.dummy(x, 1.0, c, s, z=0.35 + 0.12 * (k % 2), hat=k in (0, 3))
        for x in (-4.6, -2.4, 2.4, 4.6):
            self.rail(x - 0.9, x + 0.9, 3.0 if abs(x) > 3 else 3.6)
        self.wall_shelves(Shop.g_folded, [0.5, 0.9, 1.3, 1.7, 2.1], 0.4, sides=False, frame="p6")
        self.counter(-0.9, 0.9, 4.2, "p1")
        self.keeper(0.0, 4.95, coat="p5")
        self.person(-3.4, 2.3, 60.0, "p14", "p12", SKIN, HAIR)
        self.person(1.3, 2.6, 0.0, "p11", "p5", SKIN, HAIR)

    def market(self):
        self.front("MARKET", door=2, awning=True)
        if not self.room("p3", "p6", "p13"):
            return
        fruit = ["p11", "p13", "p14", "p11", "p13"]

        def crate(x, y, z, m):
            self.bx("p4", x - 0.28, x + 0.28, y - 0.20, y + 0.20, z, z + 0.16)
            if self.lod == 0:
                for i in range(4):
                    for j in range(3):
                        self.cy(m, 0.065, x - 0.2 + 0.133 * i, y - 0.13 + 0.13 * j, z + 0.10, z + 0.22, 6, r1=0.035)
            else:
                self.bx(m, x - 0.25, x + 0.25, y - 0.17, y + 0.17, z + 0.1, z + 0.21)
        for k in range(12):
            for j in range(2):
                if self.lod == 2 and k % 2:
                    continue
                crate(-5.6 + 0.62 * k, 0.72 + 0.44 * j, 0.40 + 0.22 * j, fruit[(k // 2 + j) % 5])
        self.bx("p4", -5.9, 1.6, 0.5, 1.4, 0.02, 0.40)
        for x in (-4.6, -2.2, 0.2):             # aisles, seen end on
            for s in (-1, 1):
                self.shelves(-1.2, 1.2, 0.0, 0.3, [0.2, 0.6, 1.0, 1.4], Shop.g_boxes, "p6", s * 90.0, (x - s * 0.02, 3.2))
        self.wall_shelves(self._jar(MIX, 0.06, 0.24, 0.18), [0.6, 1.0, 1.4, 1.8, 2.2], 0.3, sides=False, frame="p6")
        self.counter(2.4, 4.6, 3.2, "p13")
        self.keeper(3.4, 4.2)
        self.person(-3.4, 2.2, -60.0, "p12", "p5", SKIN, HAIR)
        self.person(3.1, 2.4, 80.0, "p11", "p4", SKIN, HAIR)

    def toys(self):
        self.front("TOYS", door=0)
        if not self.room("p14", "p12", back="p14"):
            return
        self.wall_shelves(Shop.g_toys, [0.45, 0.9, 1.35, 1.8, 2.25], 0.36, frame="p6")
        self.shelves(-1.6, 5.6, 1.2, 0.55, [0.55, 0.95], Shop.g_toys, "p11")
        # A bear as tall as a man, and a tower of bricks.
        segs = (14, 8, 5, 4)[self.lod]
        self.cy("p4", 0.55, 0.0, 3.0, 0.02, 1.1, segs, r1=0.38)
        self.cy("p4", 0.36, 0.0, 3.0, 1.05, 1.75, segs, r1=0.30)
        for s in (-1, 1):
            self.cy("p4", 0.13, s * 0.27, 3.0, 1.70, 1.95, max(4, segs // 2))
            self.cy("p4", 0.16, s * 0.52, 2.8, 0.35, 0.95, max(4, segs // 2))
        for k in range(5):
            self.bx(MIX[k], 2.2 - 0.3 + 0.03 * k, 2.8 + 0.03 * k, 2.7, 3.3, 0.02 + 0.5 * k, 0.5 + 0.5 * k)
        self.counter(3.6, 5.2, 3.6, "p11")
        self.keeper(4.4, 4.6, coat="p12")
        self.person(-2.6, 2.6, 30.0, "p11", "p5", SKIN, HAIR)

    def radio(self):
        self.front("RADIO", door=2)
        if not self.room("p7", "p5", back="p5"):
            return
        for i in range(11):                     # a wall of sets, some on
            for j in range(4):
                x, z = -5.3 + 1.0 * i, 0.75 + 0.72 * j
                on = self.rng.random() < 0.65
                pic = self.rng.choice(("p8", "p12", "p8", "p14")) if on else "p5"
                self.bx("p4", x - 0.42, x + 0.42, D - 0.45, D - 0.06, z, z + 0.62)
                self.bx(pic, x - 0.34, x + 0.18, D - 0.47, D - 0.44, z + 0.08, z + 0.54)
                if self.lod == 0:
                    for q in (0.16, 0.34):
                        self.bx("p7", x + 0.25, x + 0.35, D - 0.47, D - 0.44, z + q, z + q + 0.1)
        for x in (-4.6, -2.8, -1.0, 0.8):       # cabinets in the window
            self.bx("p4", x - 0.55, x + 0.55, 0.7, 1.2, 0.45, 1.25)
            self.bx("p3", x - 0.47, x + 0.47, 0.67, 0.71, 0.75, 1.17)
            if self.lod == 0:
                for q in range(6):
                    self.bx("p4", x - 0.42 + 0.15 * q, x - 0.38 + 0.15 * q, 0.655, 0.675, 0.78, 1.14)
                self.bx("p8", x - 0.3, x + 0.3, 0.66, 0.70, 0.55, 0.68)
        self.bx("p6", -5.6, 1.6, 0.6, 1.35, 0.02, 0.45)
        self.counter(-3.6, 0.6, 3.1, "p1")
        self.keeper(-1.4, 4.0, coat="p12")
        self.person(1.8, 3.2, 110.0, "p13", "p5", SKIN, HAIR)

    def furniture(self):
        self.front("FURNITURE", door=1, sill=0.25)
        if not self.room("p3", "p4"):
            return

        def sofa(x, y, m, w=1.0):
            self.bx(m, x - w, x + w, y, y + 0.8, 0.12, 0.42)
            self.bx(m, x - w, x + w, y + 0.6, y + 0.85, 0.42, 0.88)
            for s in (-1, 1):
                self.bx(m, x + s * w - 0.1, x + s * w + 0.1, y, y + 0.85, 0.08, 0.62)
                if self.lod == 0:
                    self.bx("p6", x + s * w * 0.45 - 0.22, x + s * w * 0.45 + 0.22, y + 0.42, y + 0.58, 0.44, 0.80)

        def lamp(x, y):
            self.cy("p5", 0.14, x, y, 0.02, 0.05, 8)
            self.bx("p5", x - 0.015, x + 0.015, y - 0.015, y + 0.015, 0.02, 1.45)
            self.cy("p8", 0.22, x, y, 1.40, 1.70, 10 if self.lod == 0 else 5, r1=0.13)
        self.flat("p11", -5.6, -2.3, 0.7, 2.8, 0.0, 0.035)
        self.flat("p12", 2.3, 5.6, 0.7, 2.8, 0.0, 0.035)
        sofa(-4.0, 1.6, "p1", 1.15)
        self.bx("p4", -4.5, -3.5, 0.85, 1.25, 0.30, 0.36)
        lamp(-5.5, 2.2)
        sofa(3.3, 1.6, "p14", 0.6)              # an armchair, and a table for four
        self.bx("p4", 4.3, 5.6, 1.2, 2.1, 0.70, 0.76)
        for x in (4.6, 5.3):
            for y, s in ((0.95, -1), (2.35, 1)):
                self.bx("p4", x - 0.2, x + 0.2, y - 0.2, y + 0.2, 0.40, 0.45)
                self.bx("p4", x - 0.2, x + 0.2, y + s * 0.18 - 0.02, y + s * 0.18 + 0.02, 0.45, 0.95)
        lamp(2.4, 2.4)
        self.bx("p4", -5.3, -3.3, 3.5, 5.4, 0.1, 0.35)        # a bed
        self.bx("p6", -5.25, -3.35, 3.5, 5.3, 0.35, 0.58)
        self.bx("p12", -5.27, -3.33, 3.48, 4.6, 0.40, 0.62)
        self.bx("p4", -5.35, -3.25, 5.38, 5.5, 0.1, 1.2)
        for k in range(3):                      # wardrobes
            self.bx("p4", 1.6 + 1.4 * k, 2.8 + 1.4 * k, 4.9, 5.5, 0.05, 2.2)
            if self.lod == 0:
                self.bx("p5", 2.195 + 1.4 * k, 2.205 + 1.4 * k, 4.88, 4.91, 0.1, 2.15)
        self.counter(-1.2, 0.8, 4.0)
        self.keeper(-0.2, 4.9, coat="p13")
        for x, m in ((-1.9, "p12"), (0.0, "p14")):
            self.picture(x, 1.7, 1.2, 0.8, m)

    def bank(self):
        self.front("BANK", door=1, letters="p2")
        if not self.room("p3", "p6", "p7", back="p4"):
            return
        self.bx("p4", -5.4, 5.4, 3.2, 3.7, 0.02, 1.05)
        self.bx("p6", -5.45, 5.45, 3.1, 3.75, 1.05, 1.11)
        for k in range(5):                      # the tellers' windows, behind brass
            x = -4.3 + 2.15 * k
            for s in (-1, 1):
                self.bx("p14", x + s * 0.95 - 0.04, x + s * 0.95 + 0.04, 3.4, 3.48, 1.11, 2.3)
            if self.lod == 0:
                for q in range(9):
                    self.bx("p14", x - 0.72 + 0.18 * q, x - 0.705 + 0.18 * q, 3.43, 3.45, 1.35, 2.2)
            if k != 3:
                self.keeper(x, 4.4, coat=("p5", "p12", "p6")[k % 3])
        self.bx("p14", -5.4, 5.4, 3.38, 3.5, 2.28, 2.40)
        for s in (-1, 1):                       # ropes to the counter, and desks in the windows
            for q in range(3):
                self.cy("p14", 0.03, s * 1.0, 1.4 + 0.7 * q, 0.02, 0.95, 6)
            self.bx("p11", s * 1.0 - 0.015, s * 1.0 + 0.015, 1.4, 2.8, 0.82, 0.86)
            self.bx("p4", s * 4.0 - 0.8, s * 4.0 + 0.8, 1.2, 1.9, 0.68, 0.76)
            self.bx("p4", s * 4.0 - 0.7, s * 4.0 + 0.7, 1.3, 1.8, 0.02, 0.68)
            self.cy("p13", 0.12, s * 4.0 + 0.5, 1.5, 0.76, 1.05, 8, r1=0.18)
            self.plant(s * 5.4, 0.9, "p14", "p13", 1.4, 0.3)
        self.person(0.6, 2.5, 90.0, "p1", "p5", SKIN, HAIR)
        self.person(-2.1, 2.6, 90.0, "p13", "p4", SKIN, HAIR)
        self.cy("p14", 1.1, 0.0, D - 0.12, 2.75, 2.8, 4)       # the vault's door
        self.put("vault", "cyl(0.85, 0.16, segs=20, axis=y, at=(0,0,0))", "p7", (0.0, D - 0.12, 2.9 - 1.1))

    # -- windows only, by a corner ----------------------------------------------------------------------------
    def shallow(self):
        self.front(None, sill=0.30)
        return self.room("p3", "p4", depth=gs.SHOW_DEPTH, back="p1")

    def show_dress(self):
        if self.shallow():
            self.dummy(-0.8, 0.95, "p14", "p14", z=0.30, hat=True)
            self.dummy(0.35, 0.9, "p12", None, z=0.30)
            self.bx("p6", -1.7, 1.7, 0.45, 1.4, 0.02, 0.30)
            self.bx("p11", 1.05, 1.4, 0.75, 1.0, 0.30, 0.62)

    def show_poster(self):
        if self.shallow():
            y = gs.SHOW_DEPTH - 0.06
            for x, m, q in ((-0.85, "p14", "p11"), (0.85, "p12", "p6")):
                self.picture(x, 1.1, 1.3, 2.0, m, y)
                self.bx(q, x - 0.4, x + 0.4, y - 0.06, y - 0.04, 1.4, 2.2)
                if self.lod == 0:
                    for k in range(3):
                        self.bx("p5", x - 0.45, x + 0.45 - 0.2 * k, y - 0.06, y - 0.04, 2.75 - 0.15 * k, 2.82 - 0.15 * k)
            self.plant(-1.35, 0.8, "p6", "p13", 0.8, 0.2)
            self.plant(1.35, 0.8, "p6", "p13", 0.8, 0.2)

    def show_goods(self):
        if self.shallow():
            for k, (x, z) in enumerate(((-1.25, 0.6), (-0.45, 0.95), (0.4, 1.3), (1.2, 0.8))):
                self.bx("p6", x - 0.32, x + 0.32, 0.65, 1.2, 0.02, z)
                m = ("p11", "p14", "p13", "p12")[k]
                self.cy(m, 0.17, x, 0.92, z, z + 0.32, (12, 8, 5, 4)[self.lod], r1=0.08)
                if self.lod == 0:
                    self.cy("p7", 0.09, x, 0.92, z + 0.32, z + 0.37, 10)

    # -- the blind back ----------------------------------------------------------------------------------------
    def dock(self):
        o = gs.OPEN
        self.bx("trim", -o - 0.02, o + 0.02, 0.12, 0.30, 4.0, gs.TOP)
        self.bx("p9", -o, o, 0.16, 0.30, -0.25, 4.0)
        if self.lod < 2:
            for k in range(13 if self.lod == 0 else 5):
                z = 0.1 + (0.29 if self.lod == 0 else 0.76) * k
                self.bx("p10", -1.5, 1.5, 0.13, 0.17, z, z + (0.24 if self.lod == 0 else 0.68))
        self.bx("p8", -0.35, 0.35, -0.10, 0.12, 4.25, 4.40)

    def service(self):
        o = gs.OPEN
        self.bx("trim", -o - 0.02, o + 0.02, 0.10, 0.30, -0.25, gs.TOP)
        self.bx("p9", -1.2, -0.2, 0.05, 0.12, 0.02, 2.15)
        if self.lod < 3:
            self.bx("p9", 0.3, 1.5, 0.06, 0.12, 2.6, 3.8)
            self.bx("p8", -0.85, -0.55, -0.06, 0.12, 2.4, 2.52)
        if self.lod == 0:
            for k in range(8):
                self.bx("p10", 0.36, 1.44, 0.03, 0.08, 2.68 + 0.14 * k, 2.74 + 0.14 * k)
            self.bx("p10", -0.38, -0.30, -0.02, 0.06, 1.0, 1.1)


if __name__ == "__main__":
    fbr.run(gs.SHOP_MODULES, "shops", Shop, {},
            dict(note="Modelled in Forma. Placement is world/shops.bin (ground_floors.py); modules are matched by name.",
                 axes="glTF Y-up; module-local (x, y, z up) = (x, -z, y) of glTF; origin and axes: tools/ground_shapes.py",
                 color=[0.80, 0.79, 0.76], iron=[0.16, 0.16, 0.17], palette=[list(c) for c in PALETTE], accents=[list(c) for c in ACCENTS]),
            "tools/forma_shops.py", bands=LOD_BANDS)
