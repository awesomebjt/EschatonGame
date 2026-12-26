"""
forma_fronts.py  --  the old city's shopfronts, offices and front doors, modelled in Forma at four LODs.

    python3 forma_fronts.py [--jobs 6] [--types notary,hall]        writes assets/models/fronts/

front_shapes.py says what a unit is and which there are; fronts.py puts them in the buildings. The shops are
forma_shops.py's, room, wares and all, behind a painted timber front with pilasters and a cornice as old streets have
them; the offices and the flats' halls, windows and gates are here. LODs and colours as forma_shops.py's.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma_bridges as fbr  # noqa: E402
import forma_shops as sh  # noqa: E402
import front_shapes as fr  # noqa: E402
import ground_shapes as gs  # noqa: E402

LOD_BANDS = [25.0, 70.0, 200.0]
RISER, WIN = 0.45, 3.22                 # the window's foot and head
Z0, Z1 = 3.30, 3.90                     # the signboard
D, CEIL = fr.DEPTH, fr.CEILING


class Front(sh.Shop):
    bay, open, kinds = fr.BAY, fr.OPEN, fr.BAYS

    # -- the timber front -------------------------------------------------------------------------------
    def front(self, word, door=None, awning=False, sill=RISER, letters="p2"):
        lod, hw, o = self.lod, self.hw, self.open
        if lod == 3:
            self.flat("p15", -hw + 0.4, hw - 0.4, -0.05, 0.0, 1.0, WIN)
            self.flat("p4", -hw + 0.4, hw - 0.4, -0.05, 0.0, -0.2, 1.0)
            self.flat("p0", -hw + 0.25, hw - 0.25, -0.18, 0.0, WIN, fr.HEAD + 0.04)
            if word:
                w = min(hw - 0.9, 0.17 * len(word))
                self.flat("p2", -w, w, -0.21, -0.17, 3.50, 3.72)
            if awning:
                self.awning()
            return
        sill = min(sill, RISER)
        for k, x in enumerate(self.bays):
            shut = k == door
            s = 0.10 if shut else sill
            self.bx("p0", -o, o, -0.07, 0.34, -0.25, s, (x, 0.0))
            self.bx("glass", -o + 0.05, o - 0.05, 0.285, 0.30, s, WIN, (x, 0.0))
            if lod == 2:
                continue
            for q in ((-1, 1) if not shut else (-1, -0.30, 0.30, 1)):
                c = q * (o - 0.05)
                self.bx("p0", c - 0.05, c + 0.05, 0.20, 0.36, s, WIN, (x, 0.0))
            self.bx("p0", -o, o, 0.21, 0.36, 2.55, 2.63, (x, 0.0))
            if shut:
                self.bx("p0", -0.60, 0.60, 0.26, 0.33, 0.10, 0.75, (x, 0.0))
                if lod == 0:
                    self.bx("p14", 0.44, 0.48, 0.16, 0.20, 0.95, 1.35, (x, 0.0))
                    self.bx("p6", -0.20, 0.20, 0.268, 0.282, 1.20, 1.35, (x, 0.0))
            elif lod == 0:
                for q in (-1.05, 0.0, 1.05):                # panels in the riser
                    self.bx("p0", q - 0.42, q + 0.42, -0.095, -0.06, 0.08, s - 0.09, (x, 0.0))
                self.bx("p0", -o, o, -0.10, 0.34, s, s + 0.045, (x, 0.0))
                self.bx("p0", -0.025, 0.025, 0.22, 0.34, 2.63, WIN, (x, 0.0))
        # Pilasters at the ends and over the piers.
        ends = [(-hw + 0.14, -hw + 0.42), (hw - 0.42, hw - 0.14)]
        piers = [(-hw + self.bay * k - 0.42, -hw + self.bay * k + 0.42) for k in range(1, self.n)]
        for a, b in ends + piers:
            self.bx("p0", a, b, -0.10, 0.04, -0.25, WIN + 0.05)
            if lod == 0:
                self.bx("p0", a - 0.03, b + 0.03, -0.14, 0.02, -0.25, 0.30)
                self.bx("p0", a - 0.03, b + 0.03, -0.14, 0.02, WIN - 0.10, WIN + 0.05)
                self.bx("p0", a + 0.06, b - 0.06, -0.12, -0.09, 0.50, WIN - 0.30)
        self.flat("p0", -hw + 0.14, hw - 0.14, -0.15, 0.30, WIN, fr.HEAD + 0.02)
        if lod < 2:
            for z, y in ((Z0 - 0.08, -0.19), (Z1 + 0.02, -0.22), (Z1 + 0.09, -0.28)):
                self.flat("p0", -hw + 0.10, hw - 0.10, y, -0.10, z, z + 0.07)
        if word:
            self.text(word, (0.0, -0.15, (Z0 + Z1) / 2), letters, height=0.40, width=2 * hw - 1.4)
        if awning:
            self.awning()

    def awning(self, z=WIN - 0.02, out=1.05):
        prof = [(0.12, z - 0.06), (out, z - 0.62), (out, z - 0.80), (out + 0.03, z - 0.80), (out + 0.03, z - 0.58), (0.12, z)]
        x0, x1 = -self.hw + 0.42, self.hw - 0.42
        if self.lod == 3:
            for x in self.bays:
                self.put("awn", fbr.upright(prof[:2] + prof[-2:], -2.0, 2.0), "p0", (x, 0.0), -90.0)
            return
        n = 2 * round((x1 - x0) / 0.9) + 1
        w = (x1 - x0) / n
        for k in range(n):
            m = "p0" if k % 2 == 0 else "p10"
            self.put(f"stripe_{m}", fbr.upright(prof, -w / 2, w / 2), m, (x0 + (k + 0.5) * w, 0.0), -90.0)

    # -- offices -----------------------------------------------------------------------------------------------
    def desks(self, spots, busy=0.6):
        for x, y in spots:
            self.bx("p4", x - 0.75, x + 0.75, y - 0.38, y + 0.38, 0.70, 0.75)
            if self.lod == 2:
                self.bx("p4", x - 0.7, x + 0.7, y - 0.3, y + 0.3, 0.02, 0.70)
                continue
            for q in (-0.71, 0.71):
                self.bx("p5", x + q - 0.02, x + q + 0.02, y - 0.34, y + 0.34, 0.02, 0.70)
            self.bx("p5", x - 0.30, x + 0.30, y - 0.10, y - 0.07, 0.90, 1.24)
            self.bx("p8", x - 0.27, x + 0.27, y - 0.072, y - 0.060, 0.93, 1.21)
            self.bx("p5", x - 0.22, x + 0.22, y + 0.62, y + 1.06, 0.40, 0.46)
            self.bx("p5", x - 0.20, x + 0.20, y + 1.02, y + 1.07, 0.60, 1.05)
            if self.lod == 0:
                self.bx("p5", x - 0.03, x + 0.03, y - 0.10, y - 0.06, 0.75, 0.92)
                self.bx("p6", x + 0.36, x + 0.60, y - 0.20, y + 0.12, 0.75, 0.75 + 0.02 * self.rng.randint(1, 6))
                self.bx("p7", x - 0.20, x + 0.20, y + 0.08, y + 0.22, 0.75, 0.77)
                self.bx("p5", x - 0.025, x + 0.025, y + 0.81, y + 0.86, 0.02, 0.40)
                self.cy(self.rng.choice(sh.MIX), 0.04, x - 0.55, y + 0.1, 0.75, 0.85, 7)
            if self.rng.random() < busy:
                self.person(x, y + 0.84, -90.0, 0.46)

    def cabinets(self, x0, x1, y=D - 0.06, mat="p7"):
        n = max(1, round((x1 - x0) / 0.5))
        w = (x1 - x0) / n
        for k in range(n):
            self.bx(mat, x0 + k * w + 0.01, x0 + (k + 1) * w - 0.01, y - 0.45, y, 0.02, 1.35)
            if self.lod == 0:
                for q in range(4):
                    self.bx("p5", x0 + (k + 0.5) * w - 0.07, x0 + (k + 0.5) * w + 0.07, y - 0.47, y - 0.45, 0.24 + 0.33 * q, 0.27 + 0.33 * q)

    def office(self, word, door, wall="p3", floor="p5"):
        self.front(word, door=door)
        return self.room(wall, floor)

    def notary(self):
        if self.office("NOTARY", None, "p3", "p4"):
            self.desks([(0.6, 2.6)], 1.0)
            self.wall_shelves(sh.Shop.g_books, [0.5, 0.95, 1.4, 1.85, 2.3, 2.75], 0.3, sides=False)
            self.plant(-1.8, 1.0, "p4", "p13", 1.0, 0.25)
            self.picture(0.0, 3.3, 0.9, 0.6, "p12")

    def accounts(self):
        if self.office("ACCOUNTS", None):
            self.desks([(-1.15, 1.7), (1.15, 1.7), (-1.15, 3.8), (1.15, 3.8)], 0.7)
            self.cabinets(-2.2, 2.2)

    def travel(self):
        if self.office("TRAVEL", 0, "p6", "p4"):
            self.desks([(0.9, 2.8)], 1.0)
            for k, m in enumerate(("p12", "p14", "p13", "p11")):
                x = -1.65 + 1.1 * k
                self.picture(x, 1.5, 0.8, 1.15, m)
                if self.lod == 0:
                    self.bx("p6", x - 0.3, x + 0.3, D - 0.115, D - 0.10, 1.6, 1.75)
                    self.cy("p8", 0.16, x + 0.1, D - 0.12, 2.25, 2.27, 12)
            self.cy("p12", 0.28, -1.6, 1.0, 1.05, 1.6, (14, 10, 6, 4)[self.lod])
            self.bx("p4", -1.85, -1.35, 0.75, 1.25, 0.02, 1.05)

    def architects(self):
        if self.office("ARCHITECTS", 1, "p6", "p4"):
            self.desks([(x, y) for x in (-3.6, -1.4) for y in (1.7, 3.9)] + [(3.4, 3.9)], 0.7)
            # A model town on a table in the window.
            self.bx("p6", 1.0, 3.9, 0.7, 1.7, 0.85, 0.92)
            self.bx("p5", 1.2, 3.7, 0.8, 1.6, 0.02, 0.85)
            if self.lod < 2:
                for k in range(26 if self.lod == 0 else 8):
                    x, y, z = self.rng.uniform(1.15, 3.75), self.rng.uniform(0.8, 1.6), self.rng.choice((0.08, 0.12, 0.2, 0.34))
                    self.bx("p3" if k % 5 else "p1", x - 0.05, x + 0.05, y - 0.04, y + 0.04, 0.92, 0.92 + z)
            for k, x in enumerate((-3.6, -1.9, 0.0, 1.9, 3.6)):
                self.picture(x, 1.5, 1.2, 0.85, "p12" if k % 2 else "p6")

    def insurance(self):
        if self.office("INSURANCE", 0):
            self.desks([(x, y) for x in (-1.0, 1.2, 3.4) for y in (1.7, 3.9)], 0.65)
            self.cabinets(-1.0, 4.4)
            self.plant(-4.4, 4.9, "p6", "p13", 1.2, 0.3)

    def agency(self):
        if self.office("HOMES TO LET", 0, "p3", "p4"):
            self.desks([(1.2, 3.4), (3.5, 3.4)], 1.0)
            if self.lod < 3:                    # cards in the window
                for r in range(3):
                    for k in range(5):
                        x, z = 0.95 + 0.78 * k, 1.05 + 0.5 * r
                        self.bx("p6", x - 0.30, x + 0.30, 0.46, 0.47, z, z + 0.40)
                        if self.lod == 0:
                            self.bx(self.rng.choice(("p12", "p13", "p14")), x - 0.26, x + 0.26, 0.45, 0.462, z + 0.14, z + 0.36)
            self.cabinets(-4.4, 0.0)

    # -- what one can walk into -----------------------------------------------------------------------------------
    def doorway(self, side, leaf):
        """A stone (or glass) front about an open double door, with a light over it."""
        lod, o, d, h = self.lod, self.open, fr.DOOR_W / 2, fr.DOOR_H
        self.bx("p4" if side == "trim" else "p9", -d - 0.09, d + 0.09, 0.02, 0.36, h, h + 0.10)
        self.bx("glass", -d, d, 0.285, 0.30, h + 0.10, 3.62)
        self.bx(side if side == "trim" else "p0", -o - 0.02, o + 0.02, 0.0, 0.36, 3.62, fr.HEAD + 0.02)
        for s in (-1, 1):
            a, b = sorted((s * (d + 0.09), s * (o + 0.02)))
            if side == "trim":
                self.bx("trim", a, b, 0.0, 0.36, -0.25, 3.62)
                if lod < 2:                     # a pilaster and a lantern
                    self.bx("trim", s * 1.55 - 0.22, s * 1.55 + 0.22, -0.08, 0.02, -0.25, 3.30)
                    self.bx("p9", s * 1.55 - 0.08, s * 1.55 + 0.08, -0.26, -0.08, 2.10, 2.16)
                self.bx("p8", s * 1.55 - 0.07, s * 1.55 + 0.07, -0.25, -0.11, 2.16, 2.46)
            else:
                self.bx("p0", a, b, -0.05, 0.34, -0.25, RISER)
                self.bx("glass", a, b, 0.285, 0.30, RISER, 3.62)
            self.bx("p4" if side == "trim" else "p9", s * (d + 0.045) - 0.045, s * (d + 0.045) + 0.045, 0.02, 0.36, 0.0, h)
            e, y = s * d, gs.FRONT
            if leaf == "glass":
                self.bx("glass", e - 0.006, e + 0.006, y, y + 0.9, 0.14, h - 0.1)
                if lod < 2:
                    for y0, y1, z0, z1 in ((0.0, 0.9, 0.02, 0.14), (0.0, 0.9, h - 0.1, h - 0.02), (0.0, 0.06, 0.02, h - 0.02), (0.84, 0.9, 0.02, h - 0.02)):
                        self.bx("p7", e - 0.024, e + 0.024, y + y0, y + y1, z0, z1)
            else:
                self.bx(leaf, e - 0.03, e + 0.03, y, y + 0.9, 0.02, h - 0.02)
                if lod == 0:
                    for z0, z1 in ((0.2, 1.1), (1.3, 2.6)):
                        self.bx(leaf, e - 0.045, e + 0.045, y + 0.14, y + 0.76, z0, z1)
                    self.bx("p14", e - 0.09, e + 0.09, y + 0.78, y + 0.82, 1.05, 1.15)

    def cage(self, x0, y0, x1, y1):
        """A lift, its doors facing the street."""
        self.bx("p7", x0, x1, y0, y1, 0.02, 2.45)
        self.bx("p5", x0 - 0.05, x1 + 0.05, y0 - 0.04, y1, 2.45, 2.62)
        if self.lod < 2:
            m = (x0 + x1) / 2
            self.bx("p5", m - 0.008, m + 0.008, y0 - 0.02, y0, 0.05, 2.15)
            self.bx("p14", x0 + 0.06, x1 - 0.06, y0 - 0.03, y0, 2.15, 2.21)
            self.bx("p8", m - 0.14, m + 0.14, y0 - 0.05, y0 - 0.02, 2.27, 2.38)

    def hall(self):
        """The way up to the flats."""
        lod = self.lod
        if lod == 3:
            self.flat("trim", -self.open, self.open, -0.03, 0.0, -0.2, fr.HEAD + 0.02)
            self.flat("p15", -0.95, 0.95, -0.06, -0.03, 0.0, 3.6)
            return
        self.doorway("trim", "p0")
        if lod < 2:                             # a hood on brackets
            self.bx("p0", -1.25, 1.25, -0.85, 0.02, 3.10, 3.20)
            for s in (-1, 1):
                self.bx("p0", s * 1.12 - 0.05, s * 1.12 + 0.05, -0.55, 0.0, 2.95, 3.10)
        self.room("p3", "p6", "p5")
        x0, y0, x1, y1 = fr.STAIR
        n = fr.STEPS if lod == 0 else 7 if lod == 1 else 4
        for k in range(n):
            self.bx("p4", x0, x1, y0 + (y1 - y0) * k / n, y1, 2.45 * k / n, 2.45 * (k + 1) / n)
            if lod == 0:
                self.bx("p11", x0 + 0.22, x1 - 0.12, y0 + (y1 - y0) * k / n - 0.012, y0 + (y1 - y0) * (k + 1) / n, 2.45 * k / n + 0.03, 2.45 * (k + 1) / n + 0.012)
                self.bx("p5", x0 + 0.02, x0 + 0.05, y0 + (y1 - y0) * (k + 0.5) / n - 0.012, y0 + (y1 - y0) * (k + 0.5) / n + 0.012, 2.45 * (k + 1) / n,
                        2.45 * (k + 1) / n + 0.88)
        self.bx("p5", x0, x1, y1 - 0.02, D, 2.45, CEIL)      # it goes on up, in the dark
        if lod == 0:
            self.put("handrail", fbr.upright([(y0 + 0.1, 1.05), (y0 + 0.1, 0.99), (y1, 3.33), (y1, 3.39)], -0.03, 0.03), "p4", (x0 + 0.035, 0.0), 90.0)
        self.cage(*fr.LIFT)
        bx0, by0, bx1, by1 = fr.BOXES
        self.bx("p14", bx0, bx1 - 0.04, by0, by1, 0.85, 1.75)
        if lod == 0:
            for r in range(4):
                for k in range(8):
                    y = by0 + 0.03 + k * (by1 - by0 - 0.04) / 8
                    self.bx("p4", bx1 - 0.05, bx1 - 0.02, y, y + 0.19, 0.89 + 0.215 * r, 0.89 + 0.215 * r + 0.18)
        self.plant(-2.1, 4.0, "p5", "p13", 1.0, 0.2)

    def reception(self):
        """An office building's way in."""
        lod = self.lod
        if lod == 3:
            self.front("OFFICES")
            return
        self.doorway("glass", "glass")
        self.text("OFFICES", (0.0, 0.0, 3.84), "p2", height=0.28, width=3.2)
        self.room("p6", "p5", back="p4")
        x0, y0, x1, y1, z = fr.DESK
        self.bx("p4", x0, x1, y0, y1, 0.02, z - 0.05)
        self.bx("p6", x0 - 0.06, x1 + 0.06, y0 - 0.06, y1 + 0.06, z - 0.05, z)
        if lod < 2:
            self.bx("p5", x0 + 0.30, x0 + 0.34, 3.8, 4.3, z, z + 0.34)
            self.bx("p8", x0 + 0.34, x0 + 0.35, 3.83, 4.27, z + 0.03, z + 0.31)
            self.bx("p14", x0 - 0.012, x0, y0, y1, 0.80, 0.86)
        self.person(x1 + 0.45, (y0 + y1) / 2, 180.0)
        a0, b0, a1, b1, s = fr.SOFA
        self.bx("p1", a0, a1, b0, b1, 0.10, s)
        self.bx("p1", a0 - 0.10, a0 + 0.12, b0, b1, 0.10, 0.82)
        self.cage(*fr.LIFT)
        if lod == 0:
            for k in range(7):
                self.bx("p6", 0.2, 0.55 + 0.1 * (k * 3 % 4), D - 0.09, D - 0.06, 1.5 + 0.14 * k, 1.55 + 0.14 * k)

    # -- somebody's ground floor -------------------------------------------------------------------------------------
    def around(self, w, z0, z1):
        """The opening filled with stone but for a hole."""
        o, y0, y1 = self.open + 0.02, 0.0, 0.14
        for a, b, c, d in ((-o, -w, -0.25, fr.HEAD + 0.02), (w, o, -0.25, fr.HEAD + 0.02), (-w, w, z1, fr.HEAD + 0.02), (-w, w, -0.25, z0)):
            if d - c > 0.01:
                self.bx("trim", a, b, y0, y1, c, d)

    def window(self):
        lod, w, z0, z1 = self.lod, 0.80, 0.95, 3.15
        if lod == 3:
            self.flat("trim", -self.open, self.open, -0.03, 0.0, -0.2, fr.HEAD + 0.02)
            self.flat("p15", -w, w, -0.06, -0.03, z0, z1)
            for s in (-1, 1):
                self.flat("p0", s * 1.2 - 0.36, s * 1.2 + 0.36, -0.07, -0.03, z0, z1)
            return
        self.around(w, z0, z1)
        self.bx("p3", -w - 0.3, w + 0.3, 1.0, 1.06, 0.6, 3.5)       # the room, a metre of it
        self.bx("p4", -w - 0.3, w + 0.3, 0.14, 1.06, 0.55, 0.62)
        self.bx("p6", -w - 0.3, w + 0.3, 0.14, 1.06, 3.45, 3.5)
        for s in (-1, 1):
            a, b = sorted((s * (w + 0.24), s * (w + 0.30)))
            self.bx("p3", a, b, 0.14, 1.06, 0.6, 3.5)
            a, b = sorted((s * w, s * (w - 0.34)))
            self.bx("p6", a, b, 0.20, 0.26, z0, z1)                 # curtains
            self.bx("p0", s * 1.2 - 0.36, s * 1.2 + 0.36, -0.06, 0.0, z0, z1)       # shutters
            if lod == 0:
                for k in range(9):
                    self.bx("p0", s * 1.2 - 0.30, s * 1.2 + 0.30, -0.085, -0.05, z0 + 0.10 + 0.235 * k, z0 + 0.26 + 0.235 * k)
        self.bx("glass", -w, w, 0.10, 0.115, z0, z1)
        self.bx("trim", -w - 0.15, w + 0.15, -0.12, 0.05, z0 - 0.12, z0)
        self.bx("trim", -w - 0.12, w + 0.12, -0.10, 0.02, z1, z1 + 0.22)
        if lod < 2:
            self.bx("p10", -0.03, 0.03, 0.06, 0.12, z0, z1)
            self.bx("p10", -w, w, 0.06, 0.12, 2.38, 2.44)
            for s in (-1, 1):
                self.bx("p10", s * (w - 0.03) - 0.03, s * (w - 0.03) + 0.03, 0.06, 0.12, z0, z1)
            self.bx("p9", -w + 0.05, w - 0.05, -0.30, -0.12, z0 - 0.02, z0 + 0.16)      # flowers
            self.bx("p13", -w + 0.07, w - 0.07, -0.28, -0.14, z0 + 0.16, z0 + 0.26)
        if lod == 0:
            for k in range(9):
                self.cy(("p11", "p14", "p6")[k % 3], 0.045, -w + 0.15 + 0.165 * k, -0.25 + 0.05 * (k % 2), z0 + 0.24, z0 + 0.33, 6)
            self.cy("p8", 0.12, 0.35, 0.7, 2.2, 2.42, 10, r1=0.07)                   # a lamp
            self.bx("p5", 0.34, 0.36, 0.69, 0.71, 0.62, 2.2)

    def gate(self):
        lod, w, h = self.lod, 1.45, 3.35
        if lod == 3:
            self.flat("trim", -self.open, self.open, -0.03, 0.0, -0.2, fr.HEAD + 0.02)
            self.flat("p0", -w, w, -0.05, -0.03, 0.0, h)
            return
        self.around(w, 0.0, h)
        self.bx("p0", -w, w, 0.06, 0.14, -0.2, h)
        self.bx("trim", -0.2, 0.2, -0.08, 0.02, h - 0.05, h + 0.45)
        if lod < 2:
            self.bx("p5", -0.012, 0.012, 0.045, 0.07, 0.0, h)
            for s in (-1, 1):
                for z0, z1 in ((0.25, 1.2), (1.4, 3.1)):
                    a, b = sorted((s * 0.2, s * 1.25))
                    self.bx("p0", a, b, 0.03, 0.07, z0, z1)
        if lod == 0:
            for s in (-1, 1):
                self.cy("p14", 0.06, s * 0.12, 0.02, 1.2, 1.32, 8)
                self.bx("trim", s * 1.6 - 0.14, s * 1.6 + 0.14, -0.22, 0.02, -0.25, 0.42)       # wheel guards


if __name__ == "__main__":
    fbr.run(fr.MODULES, "fronts", Front, {},
            dict(note="Modelled in Forma. Placement is world/fronts.bin (fronts.py); modules are matched by name.",
                 axes="glTF Y-up; module-local (x, y, z up) = (x, -z, y) of glTF; origin and axes: tools/front_shapes.py",
                 color=[1.06, 1.02, 0.92], iron=[0.16, 0.16, 0.17], palette=[list(c) for c in sh.PALETTE], accents=[list(c) for c in sh.ACCENTS]),
            "tools/forma_fronts.py", bands=LOD_BANDS)
