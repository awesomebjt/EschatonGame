"""
forma_eateries.py  --  the restaurants in the skyscrapers' ground floors, modelled in Forma at four LODs.

    python3 forma_eateries.py [--jobs 6]        writes assets/models/eateries/

The corner diner's furniture and palette (forma_diner.py) in rooms two, three and five bays wide, open to the
street: ground_shapes.py has their plans, which the collision and the guests (street_life.py) share. The LODs
are the diner's. One module each: `cafe` and `bar` are one plan, `diner` and `grill` another.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma_bridges as fbr  # noqa: E402
import forma_diner as fd  # noqa: E402
import forma_kit as kit  # noqa: E402
import ground_shapes as gs  # noqa: E402
from forma_bridges import upright  # noqa: E402

Y0, D, CEIL = gs.FRONT, gs.EAT_DEPTH, gs.EAT_CEILING
WIN, SILL = 4.30, 0.50
Z0, Z1 = gs.SIGN
# The walls, the panelling under them and on the counter, seats, table tops, floor and its tiles, bottles behind
# the counter, the signboard and its letters, the canvas.
STYLE = dict(
    cafe=dict(wall="p1", dado="p13", seat="p13", top="p3", floor="p3", tile="p13", sign="frame", word="p8", canvas="p9"),
    bar=dict(wall="p13", dado="p2", seat="p0", top="p13", floor="p13", tile=None, sign="iron", word="p6", canvas=None),
    diner=dict(wall="p1", dado="p5", seat="p0", top="p3", floor="p3", tile="p2", sign="frame", word="p6", canvas="p9"),
    grill=dict(wall="p1", dado="p0", seat="p2", top="p13", floor="p14", tile="p13", sign="p9", word="p8", canvas="p10"),
    bistro=dict(wall="p1", dado="p13", seat="p0", top="p3", floor="p13", tile="p3", sign="iron", word="p8", canvas="p9"))


class Eatery(kit.Kit, fd.Diner):
    def __init__(self, name, lod):
        super().__init__(lod)
        self.name, self.n, self.r, self.s = name, gs.EATERIES[name], gs.ROOMS[name], STYLE[name]
        self.hw = gs.BAY * self.n / 2.0
        self.bays = [-self.hw + gs.BAY * (k + 0.5) for k in range(self.n)]
        self.front()
        if lod < 3:
            self.room()
            self.outside()

    def front(self):
        lod, hw, o, s = self.lod, self.hw, gs.OPEN, self.s
        if lod == 3:
            self.flat("p15", -hw + 0.3, hw - 0.3, 0.26, gs.GLASS_Y, 1.35, gs.TOP)
            self.flat("p13", -hw + 0.3, hw - 0.3, 0.26, gs.GLASS_Y, -0.2, 1.35)
            self.flat(s["sign"], -hw + 0.6, hw - 0.6, -0.24, 0.10, Z0, Z1)
            w = 0.32 * len(self.name)
            self.flat(s["word"], -w, w, -0.27, -0.24, 4.90, 5.30)
            self.awnings()
            return
        for x in self.bays:
            door = abs(x - gs.DOOR_BAY[self.name]) < 0.1
            lo = 0.0 if door else SILL
            self.bx("p11", -o, o, 0.10, 0.36, WIN, 5.76, (x, 0.0))
            self.bx("p1", -o, o, 0.24, 0.34, 5.76, gs.TOP, (x, 0.0))
            if lod < 2:
                for q in (-0.85, 0.0, 0.85):
                    self.bx("p11", q - 0.025, q + 0.025, 0.20, 0.25, 5.76, gs.TOP, (x, 0.0))
                for sx in (-1, 1):
                    self.bx("p11", sx * (o - 0.03) - 0.03, sx * (o - 0.03) + 0.03, 0.22, 0.36, lo, WIN, (x, 0.0))
            if not door:
                self.bx(s["sign"] if s["sign"] != "p9" else "p9", -o, o, 0.04, 0.34, -0.25, SILL, (x, 0.0))
                self.bx("glass", -o + 0.05, o - 0.05, 0.285, 0.30, SILL, WIN, (x, 0.0))
                if lod == 0:
                    self.bx("p11", -o, o, 0.02, 0.40, SILL, SILL + 0.05, (x, 0.0))
                continue
            d = gs.DOOR_W / 2.0
            self.bx("p11", -o, o, 0.22, 0.36, gs.DOOR_H, gs.DOOR_H + 0.08, (x, 0.0))
            self.bx("glass", -o + 0.05, o - 0.05, 0.285, 0.30, gs.DOOR_H + 0.08, WIN, (x, 0.0))
            for sx in (-1, 1):
                a, b = sorted((sx * d, sx * o))
                self.bx("p11", a, b, 0.24, 0.34, -0.2, 0.35, (x, 0.0))
                self.bx("glass", a, b, 0.285, 0.30, 0.35, gs.DOOR_H, (x, 0.0))
                self.bx("p11", sx * (d + 0.03) - 0.03, sx * (d + 0.03) + 0.03, 0.22, 0.36, 0.0, gs.DOOR_H, (x, 0.0))
                # The leaf, standing open into the room.
                e, y = sx * d, Y0
                self.bx("glass", e - 0.006, e + 0.006, y, y + 0.9, 0.2, 2.9, (x, 0.0))
                if lod < 2:
                    for y0, y1, z0, z1 in ((0.0, 0.9, 0.02, 0.2), (0.0, 0.9, 2.88, 2.97), (0.0, 0.06, 0.02, 2.97), (0.84, 0.9, 0.02, 2.97)):
                        self.bx("p11", e - 0.022, e + 0.022, y + y0, y + y1, z0, z1, (x, 0.0))
        self.flat(s["sign"], -hw + 0.6, hw - 0.6, -0.20, 0.12, Z0, Z1)
        if lod < 2:
            for z in (Z0 + 0.03, Z1 - 0.08):
                self.flat("p7", -hw + 0.6, hw - 0.6, -0.25, -0.20, z, z + 0.05)
        self.text(self.name.upper(), (0.0, -0.20, (Z0 + Z1) / 2), s["word"], height=0.72, width=2 * hw - 1.9, deep=0.08)
        self.awnings()

    def awnings(self):
        if not self.s["canvas"]:
            return
        prof = [(0.0, 4.42), (1.25, 3.66), (1.25, 3.46), (1.28, 3.46), (1.28, 3.70), (0.0, 4.48)]
        for x in self.bays:
            if abs(x - gs.DOOR_BAY[self.name]) < 0.1:
                continue
            if self.lod == 3:
                self.put("awn", upright(prof[:2] + prof[-2:], -1.8, 1.8), self.s["canvas"], (x, 0.0), -90.0)
                continue
            for k in range(7):
                m = self.s["canvas"] if k % 2 == 0 else ("p10" if self.s["canvas"] == "p9" else "p13")
                self.put(f"stripe_{m}", upright(prof, -1.8 / 7, 1.8 / 7), m, (x - 1.8 + 3.6 * (k + 0.5) / 7, 0.0), -90.0)

    def room(self):
        lod, hw, r, s = self.lod, self.hw, self.r, self.s
        x0, x1 = -hw + 0.06, hw - 0.06
        self.flat(s["floor"] if lod < 2 or not s["tile"] else "p14", x0, x1, 0.30, D, -0.10, 0.02)
        self.flat("p1", x0, x1, 0.34, D, CEIL, CEIL + 0.06)
        self.flat(s["wall"], x0, x1, D - 0.06, D, 0.0, CEIL)
        self.flat(s["dado"], x0, x1, D - 0.10, D - 0.05, 0.0, 1.1)
        for sx in (-1, 1):
            a, b = sorted((sx * hw, sx * (hw - 0.06)))
            self.bx(s["wall"], a, b, 0.34, D, 0.0, CEIL)
            a, b = sorted((sx * (hw - 0.05), sx * (hw - 0.10)))
            self.bx(s["dado"], a, b, Y0, D, 0.0, 1.1)
        for x in [-hw + 0.15, hw - 0.15] + [-hw + gs.BAY * k for k in range(1, self.n)]:
            q = 0.15 if abs(x) > hw - 0.2 else 0.30
            self.bx(s["wall"], x - q, x + q, 0.26, Y0, 0.0, CEIL)
        if s["tile"] and lod < 2:
            n = round((x1 - x0) / 0.99)
            t = (x1 - x0) / n
            for i in range(n):
                for j in range(int((D - 0.4) / t)):
                    if (i + j) % 2:
                        self.bx(s["tile"], x0 + i * t, x0 + (i + 1) * t, 0.36 + j * t, 0.36 + (j + 1) * t, 0.0, 0.028)
        for x in self.bays:
            for y in (2.2, 5.0):
                self.bx("p8", x - 0.9, x + 0.9, y - 0.12, y + 0.12, CEIL - 0.05, CEIL)
        # The counter, and behind it the bar, its bottles or the pass into the kitchen.
        cx0, cy0, cx1, cy1 = r["counter"]
        self.flat(s["dado"], cx0, cx1, cy0, cy1, 0.02, 1.0)
        self.flat(s["top"], cx0 - 0.05, cx1 + 0.05, cy0 - 0.12, cy1 + 0.06, 1.0, 1.05)
        self.flat("p4" if self.name in ("diner", "grill") else s["dado"], cx0, cx1, D - 0.6, D - 0.06, 0.02, 0.95)
        if lod < 2:
            self.flat("p4", cx0, cx1, cy0 - 0.03, cy0 + 0.02, 0.16, 0.21)
        mid, w = (cx0 + cx1) / 2, cx1 - cx0
        if self.name in ("bar", "bistro"):
            self.flat("p4", cx0 + 0.3, cx1 - 0.3, D - 0.09, D - 0.05, 1.15, 3.3)
            for z in (1.35, 1.80, 2.25, 2.70):
                self.flat("p13", cx0 + 0.2, cx1 - 0.2, D - 0.36, D - 0.06, z - 0.03, z)
                if lod == 2:
                    self.flat(("p5", "p0", "p13", "p8")[int(z * 20) % 4], cx0 + 0.3, cx1 - 0.3, D - 0.3, D - 0.15, z, z + 0.24)
                    continue
                n = int((w - 0.6) / (0.13 if lod == 0 else 0.5))
                for k in range(n):
                    x, m = cx0 + 0.3 + (k + 0.5) * (w - 0.6) / n, ("p5", "p13", "p0", "p12", "p3", "p13", "p5")[(k * 3 + int(z * 9)) % 7]
                    if lod:
                        self.bx(m, x - 0.2, x + 0.2, D - 0.30, D - 0.15, z, z + 0.26)
                    else:
                        self.cy(m, 0.038, x, D - 0.21, z, z + 0.20, 6)
                        self.cy(m, 0.014, x, D - 0.21, z + 0.20, z + 0.30, 5)
        else:
            self.bx("p8", mid - 1.3, mid + 1.3, D - 0.12, D - 0.05, 1.25, 2.10)
            for k in (-1, 1):
                x = mid + k * (0.36 * w)
                self.bx("p2", x - 0.75, x + 0.75, D - 0.14, D - 0.05, 2.35, 3.35)
                self.bx("p4", x - 0.4, x + 0.4, D - 0.55, D - 0.15, 0.95, 1.45)
                if lod == 0:
                    for q in range(6):
                        self.bx("p8", x - 0.65, x - 0.35 + 0.09 * (q * 5 % 4), D - 0.155, D - 0.135, 3.18 - 0.13 * q, 3.215 - 0.13 * q)
                        self.bx("p8", x + 0.45, x + 0.62, D - 0.155, D - 0.135, 3.18 - 0.13 * q, 3.215 - 0.13 * q)
        seat = s["seat"]
        if lod == 2:
            for x in r["booths"]:
                for sx in (-1, 1):
                    self.bx("p0", x + sx * 0.97 - 0.08, x + sx * 0.97 + 0.08, Y0, Y0 + 1.4, 0.0, 1.12)
                self.bx("p3", x - 0.35, x + 0.35, Y0, Y0 + 1.3, 0.70, 0.76)
            self.flat(seat, r["stools"][0] - 0.1, r["stools"][-1] + 0.1, cy0 - gs.STOOL_BACK - 0.12, cy0 - gs.STOOL_BACK + 0.12, 0.66, 0.76)
            for x, y, along in r["tables"]:
                self.bx(s["top"], x - 0.36, x + 0.36, y - 0.36, y + 0.36, 0.70, 0.76)
            return
        for x in r["booths"]:
            self.booth((x, Y0 - 0.12), 0.0)
        for x in r["stools"]:
            self.stool(x, cy0 - gs.STOOL_BACK)
        for x, y, along in r["tables"]:
            if self.name == "bistro":           # a white cloth to the chairs' seats, and a candle
                self.bx("p3", x - 0.38, x + 0.38, y - 0.38, y + 0.38, 0.48, 0.75)
                self.bx("p13", x - 0.05, x + 0.05, y - 0.05, y + 0.05, 0.02, 0.5)
                if lod == 0:
                    self.cy("p8", 0.03, x, y, 0.75, 0.90, 6)
                    for sx in (-1, 1):
                        p = kit.turn((sx * 0.24, 0.0), 90.0 if along else 0.0, (x, y))
                        self.cy("p4", 0.10, *p, 0.75, 0.765, 10)
                        self.cy("p4", 0.03, p[0], p[1] + 0.17, 0.75, 0.88, 6)
            else:
                self.round_table(x, y, 0.36, s["top"], "p4")
            for sx in (-1, 1):
                p = (x, y + sx * gs.CHAIR_OFF) if along else (x + sx * gs.CHAIR_OFF, y)
                self.chair(*p, (180.0 if sx > 0 else 0.0) if along else 90.0 * sx, seat, "p13" if self.name == "bistro" else "p4")
        pend = [(x, Y0 + 0.75) for x in r["booths"]] + [(x, y) for x, y, _ in r["tables"]] + [(x, cy0 + 0.3) for x in r["stools"][::2]]
        for x, y in pend:
            if lod:
                self.bx("p8", x - 0.13, x + 0.13, y - 0.13, y + 0.13, 2.45, 2.65)
                continue
            self.cy(s["seat"] if s["seat"] != "p2" else "p13", 0.21, x, y, 2.46, 2.66, 12, r1=0.07)
            self.cy("p8", 0.15, x, y, 2.43, 2.465, 12)
            self.bx("p2", x - 0.008, x + 0.008, y - 0.008, y + 0.008, 2.65, CEIL)
        # Pictures down the side walls.
        for sx in (-1, 1):
            for k, y in enumerate((2.4, 4.2, 6.0)):
                a, b = sorted((sx * (hw - 0.05), sx * (hw - 0.09)))
                self.bx("p2" if self.name != "bar" else "p4", a, b, y - 0.5, y + 0.5, 1.6, 2.4)
                a, b = sorted((sx * (hw - 0.08), sx * (hw - 0.10)))
                self.bx(("p5", "p13", "p12")[(k + (sx > 0)) % 3], a, b, y - 0.43, y + 0.43, 1.67, 2.33)
        for x, y in ((hw - 0.55, 0.95), (-hw + 0.55, 0.95)):
            if not any(abs(x - q) < 1.4 for q in r["booths"]) and not any(abs(x - t[0]) < 0.9 and t[1] < 2.6 for t in r["tables"]):
                self.plant(x, y, "p13", "p12", 1.2, 0.24)
        if self.name == "bistro":               # the banquette along the back
            self.bx("p0", -9.6, -2.4, D - 0.55, D - 0.10, 0.02, 0.10)
            self.flat("p0", -9.6, -2.4, D - 0.30, D - 0.10, 0.10, 1.25)

    def outside(self):
        y = -gs.CAFE_TABLES
        m = "p9" if self.s["canvas"] != "p10" else "p11"
        for x in self.r["outside"]:
            self.round_table(x, y, 0.30, "p11", "p11")
            self.chair(x - 0.55, y, -90.0, m, "p11")
            self.chair(x + 0.55, y, 90.0, m, "p11")


if __name__ == "__main__":
    fbr.run(list(gs.EATERIES), "eateries", Eatery, {},
            dict(note="Modelled in Forma. Placement is world/eateries.bin (ground_floors.py); modules are matched by name.",
                 axes="glTF Y-up; module-local (x, y, z up) = (x, -z, y) of glTF; origin and axes: tools/ground_shapes.py",
                 color=list(fd.COL_STONE), iron=list(fd.COL_IRON), frame=list(fd.COL_ENAMEL), palette=[list(c) for c in fd.PALETTE]),
            "tools/forma_eateries.py", bands=fd.LOD_BANDS)
