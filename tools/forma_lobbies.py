"""
forma_lobbies.py  --  the lobbies in the skyscrapers' ground floors, modelled in Forma at four LODs.

    python3 forma_lobbies.py [--jobs 8] [--types lobby_2,hall_tower300]        writes assets/models/lobbies/

`lobby_2` and `lobby_3` are the room behind the front doors of a tower with shops, two or three bays wide, its
lifts in the back wall. `hall_<tower>` is the whole ground floor of an office building, one for each tower type:
glass on all four sides, a stone core with lifts front and back, columns, a desk, sofas. Plans:
ground_shapes.py. One can walk into all of them; the lifts are shut.

    LOD0   to 45 m    everything; real glass
    LOD1   to 110 m   plain blocks
    LOD2   to 280 m   floor, ceiling, core, desk
    LOD3   beyond     no room: lit panes
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma_bridges as fbr  # noqa: E402
import forma_kit as kit  # noqa: E402
import ground_shapes as gs  # noqa: E402
import towers as tw  # noqa: E402

IN = 0.48
PALETTE = [
    (0.80, 0.77, 0.70, IN),      # p0 pale marble
    (0.20, 0.20, 0.21, IN),      # p1 dark marble
    (0.78, 0.66, 0.50, IN),      # p2 travertine walls
    (0.42, 0.25, 0.14, IN),      # p3 walnut
    (0.78, 0.58, 0.24, IN),      # p4 brass
    (0.07, 0.07, 0.08, IN),      # p5 black
    (0.62, 0.64, 0.66, IN),      # p6 the lifts' steel
    (0.18, 0.42, 0.16, IN),      # p7 leaves
    (1.00, 0.90, 0.72, 1.2),     # p8 lamps
    (0.24, 0.22, 0.19, 0.0),     # p9 bronze, outdoors
    (0.48, 0.16, 0.10, IN),      # p10 leather
    (0.14, 0.28, 0.36, IN),      # p11 blue cloth
    (0.93, 0.92, 0.89, IN),      # p12 white
    (1.00, 0.42, 0.12, 1.5),     # p13 the lifts' lights
    (0.84, 0.72, 0.52, 0.75),    # p14 a lobby seen from far off
    (0.60, 0.42, 0.30, IN),      # p15 skin
]
LOD_BANDS = [45.0, 110.0, 280.0]
kit.materials(PALETTE)
DW, DH = gs.DOOR_W / 2.0, gs.DOOR_H


class Lobby(kit.Kit):
    def __init__(self, name, lod):
        super().__init__(lod)
        if name in gs.LOBBIES:
            self.lobby(gs.LOBBIES[name])
        else:
            self.hall(gs.HALLS[name])

    # -- the glass, a bay at a time, in the wall's own frame -------------------------------------------------------
    def window(self, x):
        o, lod = gs.OPEN, self.lod
        self.bx("p9", -o, o, 0.16, 0.36, -0.25, 0.12, (x, 0.0))
        self.bx("p9", -o, o, 0.16, 0.36, 7.08, gs.TOP, (x, 0.0))
        self.bx("glass", -o + 0.02, o - 0.02, 0.285, 0.30, 0.12, 7.08, (x, 0.0))
        if lod < 2:
            for q in (-o + 0.03, 0.0, o - 0.03):
                self.bx("p9", q - 0.03, q + 0.03, 0.20, 0.36, 0.12, 7.08, (x, 0.0))
            for z in (3.0, 5.1):
                self.bx("p9", -o, o, 0.22, 0.34, z, z + 0.07, (x, 0.0))

    def doorway(self, x):
        o, lod = gs.OPEN, self.lod
        self.bx("p9", -o, o, 0.16, 0.36, 7.08, gs.TOP, (x, 0.0))
        self.bx("p9", -o, o, 0.16, 0.36, DH, DH + 0.10, (x, 0.0))
        self.bx("glass", -o + 0.02, o - 0.02, 0.285, 0.30, DH + 0.10, 7.08, (x, 0.0))
        for s in (-1, 1):
            a, b = sorted((s * DW, s * o))
            self.bx("p9", a, b, 0.20, 0.36, -0.25, 0.12, (x, 0.0))
            self.bx("glass", a, b, 0.285, 0.30, 0.12, DH, (x, 0.0))
            self.bx("p9", s * (DW + 0.04) - 0.04, s * (DW + 0.04) + 0.04, 0.18, 0.38, 0.0, DH, (x, 0.0))
            e, y = s * DW, gs.FRONT
            self.bx("glass", e - 0.006, e + 0.006, y, y + 0.9, 0.14, 2.92, (x, 0.0))
            if lod < 2:
                for y0, y1, z0, z1 in ((0.0, 0.9, 0.02, 0.14), (0.0, 0.9, 2.90, 2.98), (0.0, 0.06, 0.02, 2.98), (0.84, 0.9, 0.02, 2.98)):
                    self.bx("p4", e - 0.024, e + 0.024, y + y0, y + y1, z0, z1, (x, 0.0))
            if lod == 0:
                self.bx("p4", e - 0.07, e + 0.07, y + 0.74, y + 0.78, 0.8, 1.5, (x, 0.0))

    def pane(self, x0, x1):
        """LOD3: a run of bays."""
        self.flat("p14", x0, x1, 0.26, 0.30, 1.2, gs.TOP)
        self.flat("p3", x0, x1, 0.26, 0.30, -0.2, 1.2)

    # -- pieces ----------------------------------------------------------------------------------------------
    def lift(self, x, y, k):
        """A lift's doors in a wall facing -y whose face is at y."""
        lod = self.lod
        self.bx("p1", x - 0.95, x + 0.95, y - 0.05, y + 0.02, 0.0, 2.75)
        self.bx("p6", x - 0.62, x + 0.62, y - 0.08, y, 0.02, 2.35)
        if lod >= 2:
            return
        self.bx("p13" if k % 2 == 0 else "p8", x - 0.22, x + 0.22, y - 0.09, y, 2.46, 2.62)
        self.bx("p4", x + 0.74, x + 0.84, y - 0.08, y, 1.02, 1.26)
        if lod == 0:
            self.bx("p5", x - 0.006, x + 0.006, y - 0.09, y, 0.02, 2.35)
            for s in (-1, 1):
                self.bx("p4", x + s * 0.65 - 0.03, x + s * 0.65 + 0.03, y - 0.10, y, 0.0, 2.41)
                for q in range(4):              # the doors' fluting
                    self.bx("p12", x + s * (0.13 + 0.13 * q) - 0.012, x + s * (0.13 + 0.13 * q) + 0.012, y - 0.095, y, 0.12, 2.25)
            self.bx("p4", x - 0.68, x + 0.68, y - 0.10, y, 2.35, 2.41)
            for q, m in ((1.18, "p13"), (1.09, "p8")):
                self.bx(m, x + 0.77, x + 0.81, y - 0.095, y, q - 0.02, q + 0.02)

    def lifts(self, x0, x1, y, n):
        for k in range(n):
            self.lift(x0 + (x1 - x0) * (k + 0.5) / n, y, k)

    def sofa(self, x, y, s, m):
        """Facing -y (s = 1) or +y."""
        def b(mat, a0, a1, b0, b1, z0, z1):
            lo, hi = sorted((s * b0, s * b1))
            self.bx(mat, x + a0, x + a1, y + lo, y + hi, z0, z1)
        b(m, -1.1, 1.1, -0.38, 0.40, 0.10, gs.SOFA_SEAT)
        b(m, -1.1, 1.1, 0.20, 0.42, gs.SOFA_SEAT, 0.80)
        if self.lod < 2:
            for q in (-1, 1):
                b(m, q * 1.04 - 0.10, q * 1.04 + 0.10, -0.38, 0.42, 0.10, 0.62)
            b("p4", -1.0, 1.0, -0.30, 0.34, 0.02, 0.10)
        if self.lod == 0:
            for q in (-0.5, 0.5):
                b(m, q - 0.46, q + 0.46, -0.36, 0.20, gs.SOFA_SEAT, gs.SOFA_SEAT + 0.05)

    def group(self, x, y, m):
        if self.lod < 2:
            self.bx("p10" if m == "p11" else "p11", x - 1.5, x + 1.5, y - 1.7, y + 1.7, 0.0, 0.035)
        for s in (-1, 1):
            self.sofa(x, y + s * 1.15, s, m)
        self.bx("p3", x - 0.55, x + 0.55, y - 0.30, y + 0.30, 0.34, 0.40)
        if self.lod < 2:
            self.bx("p4", x - 0.45, x + 0.45, y - 0.2, y + 0.2, 0.04, 0.34)
        if self.lod == 0:
            self.bx("p12", x - 0.35, x - 0.08, y - 0.12, y + 0.10, 0.40, 0.42)
            self.cy("p7", 0.07, x + 0.25, y, 0.40, 0.62, 7, r1=0.12)

    def desk(self, x, y):
        """Reception, facing -y."""
        hx, hy, z = gs.DESK
        self.bx("p3", x - hx, x + hx, y - hy, y + hy, 0.02, z)
        self.bx("p0", x - hx - 0.06, x + hx + 0.06, y - hy - 0.06, y - hy + 0.35, z, z + 0.06)
        if self.lod < 2:
            self.bx("p4", x - hx - 0.01, x + hx + 0.01, y - hy - 0.02, y - hy, 0.14, 0.20)
            self.bx("p4", x - hx - 0.01, x + hx + 0.01, y - hy - 0.02, y - hy, 0.86, 0.92)
        if self.lod == 0:
            for q in range(9):
                self.bx("p4", x - hx + 0.2 + 0.425 * q, x - hx + 0.225 + 0.425 * q, y - hy - 0.015, y - hy, 0.2, 0.86)
            for s in (-0.8, 0.7):
                self.bx("p5", x + s - 0.25, x + s + 0.25, y + 0.1, y + 0.14, z + 0.05, z + 0.40)
                self.bx("p8", x + s - 0.22, x + s + 0.22, y + 0.138, y + 0.15, z + 0.08, z + 0.37)
            self.cy("p7", 0.09, x - 1.55, y - 0.2, z + 0.06, z + 0.40, 8, r1=0.2)

    def board(self, x, y, h=0.0):
        """Who is on which floor: white lines on black, on a wall facing -y (turned by h)."""
        self.bx("p4", -0.85, 0.85, -0.06, 0.0, 1.05, 2.65, (x, y), h)
        self.bx("p5", -0.78, 0.78, -0.075, -0.02, 1.12, 2.58, (x, y), h)
        if self.lod == 0:
            for k in range(11):
                self.bx("p12", -0.68, -0.68 + 0.35 + 0.11 * (k * 7 % 5), -0.085, -0.06, 1.24 + 0.115 * k, 1.275 + 0.115 * k, (x, y), h)
                self.bx("p12", 0.52, 0.66, -0.085, -0.06, 1.24 + 0.115 * k, 1.275 + 0.115 * k, (x, y), h)

    # -- behind the doors of a tower with shops -----------------------------------------------------------------
    def lobby(self, n):
        lod, hw, D, H = self.lod, gs.BAY * n / 2.0, gs.LOBBY_DEPTH, gs.LOBBY_CEILING
        if lod == 3:
            self.pane(-hw + 0.3, hw - 0.3)
            return
        bays = [-hw + gs.BAY * (k + 0.5) for k in range(n)]
        for x in bays:
            self.doorway(x)
        x0, x1, y0 = -hw + 0.08, hw - 0.08, gs.FRONT
        self.flat("p0", x0, x1, 0.30, D, -0.10, 0.02)
        self.flat("p12", x0, x1, 0.34, D, H, H + 0.06)
        self.flat("p9", x0, x1, 0.26, 0.40, H, gs.TOP)
        self.flat("p2", x0, x1, D - 0.08, D, 0.0, H)
        for s in (-1, 1):
            a, b = sorted((s * hw, s * (hw - 0.08)))
            self.bx("p2", a, b, 0.34, D, 0.0, H)
        for x in [-hw + 0.17, hw - 0.17] + [-hw + gs.BAY * k for k in range(1, n)]:
            q = 0.15 if abs(x) > hw - 0.2 else 0.30
            self.bx("p2", x - q, x + q, 0.26, y0, 0.0, H)
        if lod < 2:
            # A dark border and a runner of squares to the lifts.
            for s in (-1, 1):
                a, b = sorted((s * (hw - 0.45), s * (hw - 0.65)))
                self.bx("p1", a, b, 0.6, D - 0.5, 0.0, 0.028)
            for k in range(11):
                self.put("diamond", kit.box(-0.36, 0.36, -0.36, 0.36, 0.0, 0.028), "p1" if k % 2 else "p10", (0.0, 1.2 + 1.05 * k), 45.0) \
                    if k % 2 else self.put("diamond2", kit.box(-0.30, 0.30, -0.30, 0.30, 0.0, 0.028), "p10", (0.0, 1.2 + 1.05 * k), 45.0)
            for s in (-1, 1):                   # brass and walnut up the walls
                for k in range(5):
                    a, b = sorted((s * (hw - 0.08), s * (hw - 0.14)))
                    y = 1.6 + 2.35 * k
                    self.bx("p4", a, b, y - 0.05, y + 0.05, 0.0, H)
                    if k < 4 and lod == 0:
                        self.bx("p8", a, b, y + 1.05, y + 1.30, 2.6, 3.5)
            self.flat("p4", x0, x1, D - 0.12, D - 0.06, 3.05, 3.13)
        for y in (2.4, 5.6, 8.8, 11.6):         # light troughs
            self.bx("p8", -hw * 0.62, hw * 0.62, y - 0.2, y + 0.2, H - 0.06, H)
        self.lifts(-hw + 1.0, hw - 1.0, D - 0.08, n)
        self.bx("p3", -hw + 0.1, hw - 0.1, D - 0.16, D - 0.06, 3.2, 3.9)
        self.text("LOBBY" if n == 2 else "ELEVATORS", (0.0, D - 0.16, 3.55), "p8", height=0.36, deep=0.04)
        # The porter's desk along the left wall, a sofa along the right.
        self.where = (-hw + 1.05, 6.3, 90.0)
        self.bx("p3", -1.7, 1.7, -0.30, 0.30, 0.02, gs.DESK[2])
        self.bx("p0", -1.75, 1.75, -0.36, 0.05, gs.DESK[2], gs.DESK[2] + 0.05)
        if lod == 0:
            for q in range(8):
                self.bx("p4", -1.5 + 0.42 * q, -1.47 + 0.42 * q, -0.32, -0.30, 0.1, 1.0)
        self.where = (0.0, 0.0, 0.0)
        self.person(-hw + 0.45, 6.4, 0.0, "p10", "p5", "p15", "p5")
        self.where = (hw - 0.55, 5.5, -90.0)
        self.sofa(0.0, 0.0, 1, "p11")
        self.where = (0.0, 0.0, 0.0)
        self.board(hw - 0.08, 9.3, -90.0)
        for s in (-1, 1):
            self.plant(s * (hw - 0.6), D - 0.7, "p4", "p7", 1.5, 0.30)

    # -- a whole ground floor ---------------------------------------------------------------------------------------
    def hall(self, T):
        lod, h, H = self.lod, gs.hall(T), 7.2
        hx, hy, c = h["hx"], h["hy"], h["core"]
        floor = gs.Floor(T)
        for wall, (_, _, n, m) in enumerate(floor.walls):
            at, turn_ = (((-hx, -hy), 0.0), ((hx, -hy), 90.0), ((hx, hy), 180.0), ((-hx, hy), 270.0))[wall]
            self.where = (*at, turn_)
            if lod == 3:
                self.pane(m + 0.3, m + gs.BAY * n - 0.3)
                continue
            for k in range(n):
                x = m + gs.BAY * (k + 0.5)
                if wall == 0 and k in floor.doors:
                    self.doorway(x)
                else:
                    self.window(x)
            # The walls' inside, at the corners and behind the piers.
            L = 2 * m + gs.BAY * n
            self.bx("p2", 0.27, m + 0.30, 0.26, gs.FRONT, 0.0, H)
            self.bx("p2", L - m - 0.30, L - 0.27, 0.26, gs.FRONT, 0.0, H)
            for k in range(1, n):
                self.bx("p2", m + gs.BAY * k - 0.30, m + gs.BAY * k + 0.30, 0.26, gs.FRONT, 0.0, H)
        self.where = (0.0, 0.0, 0.0)
        if lod == 3:
            return
        x0, x1, y0, y1 = -hx + 0.28, hx - 0.28, -hy + 0.28, hy - 0.28
        self.flat("p0", x0, x1, y0, y1, -0.10, 0.02)
        self.flat("p12", x0, x1, y0, y1, H, H + 0.06)
        if lod == 0:                            # joints of dark marble, bay by bay
            nx, ny = round((x1 - x0) / 4.0), round((y1 - y0) / 4.0)
            for k in range(1, nx):
                x = x0 + (x1 - x0) * k / nx
                self.bx("p1", x - 0.06, x + 0.06, y0, y1, 0.0, 0.026)
            for k in range(1, ny):
                y = y0 + (y1 - y0) * k / ny
                self.flat("p1", x0, x1, y - 0.06, y + 0.06, 0.0, 0.030)
        # The core: stone, a dark plinth, brass lines, the lifts on both faces.
        self.flat("p2", c[0], c[2], c[1], c[3], 0.0, H)
        if lod < 2:
            for a, b, e, g in ((c[0] - 0.04, c[2] + 0.04, c[1] - 0.04, c[1]), (c[0] - 0.04, c[2] + 0.04, c[3], c[3] + 0.04)):
                self.flat("p1", a, b, e, g, 0.0, 0.25)
                for z in (3.1, 6.6):
                    self.flat("p4", a, b, e, g, z, z + 0.08)
            for a, b in ((c[0] - 0.04, c[0]), (c[2], c[2] + 0.04)):
                self.bx("p1", a, b, c[1], c[3], 0.0, 0.25)
                for z in (3.1, 6.6):
                    self.bx("p4", a, b, c[1], c[3], z, z + 0.08)
        w = c[2] - c[0]
        n = max(2, min(8, int((w - 1.0) / 2.3)))
        self.lifts(c[0] + 0.4, c[2] - 0.4, c[1], n)
        self.where = (0.0, 0.0, 180.0)
        self.lifts(-c[2] + 0.4, -c[0] - 0.4, -c[3], n)
        self.where = (0.0, 0.0, 0.0)
        for x, y in h["columns"]:
            r = tw.COLUMN
            self.bx("p0", x - r, x + r, y - r, y + r, 0.0, H)
            if lod < 2:
                self.bx("p1", x - r - 0.03, x + r + 0.03, y - r - 0.03, y + r + 0.03, 0.0, 0.3)
                self.bx("p4", x - r - 0.03, x + r + 0.03, y - r - 0.03, y + r + 0.03, 6.5, 6.7)
        # Lights in the ceiling, clear of the core.
        nx, ny = max(3, round(2 * hx / 6.0)), max(3, round(2 * hy / 6.0))
        for i in range(nx):
            for j in range(ny):
                x, y = -hx + 2 * hx * (i + 0.5) / nx, -hy + 2 * hy * (j + 0.5) / ny
                if not (c[0] - 1.2 < x < c[2] + 1.2 and c[1] - 1.2 < y < c[3] + 1.2):
                    self.bx("p8", x - 1.1, x + 1.1, y - 0.5, y + 0.5, H - 0.06, H)
        dx, dy = h["desk"]
        self.desk(dx, dy)
        if lod < 2:
            self.bx("p10", dx - 3.0, dx + 3.0, dy - 2.2, dy + 1.6, 0.0, 0.034)
        self.board(c[0] - 0.04, c[1] + 0.25 * (c[3] - c[1]), -90.0)
        self.board(c[2] + 0.04, c[1] + 0.25 * (c[3] - c[1]), 90.0)
        for k, (x, y) in enumerate(h["groups"]):
            self.group(x, y, ("p11", "p10")[k % 2])
        # Planters in the corners and either side of the doors.
        d = gs.BAY * len(floor.doors) / 2.0 + 0.9
        for x, y in [(s * (hx - 1.0), t * (hy - 1.0)) for s in (-1, 1) for t in (-1, 1)] + [(s * d, -hy + 1.1) for s in (-1, 1)]:
            self.plant(x, y, "p1", "p7", 1.9, 0.42)


if __name__ == "__main__":
    fbr.run(gs.LOBBY_MODULES, "lobbies", Lobby, {},
            dict(note="Modelled in Forma. Placement is world/lobbies.bin (ground_floors.py); modules are matched by name.",
                 axes="glTF Y-up; module-local (x, y, z up) = (x, -z, y) of glTF; origin and axes: tools/ground_shapes.py",
                 color=[0.80, 0.79, 0.76], iron=[0.16, 0.16, 0.17], palette=[list(c) for c in PALETTE]),
            "tools/forma_lobbies.py", bands=LOD_BANDS)
