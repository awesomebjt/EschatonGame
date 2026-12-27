"""
forma_cellars.py  --  the plant room under a skyscraper, modelled in Forma at four LODs.

    python3 forma_cellars.py [--jobs 6]        writes assets/models/cellars/

Plan: cellar_shapes.py. It is seen only from inside, so LOD0 is all but the whole of it; the others are there because
the module sets have four, and are what shows of a neighbour's if the walls between were ever gone.
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cellar_shapes as cs  # noqa: E402
import forma_bridges as fbr  # noqa: E402
import forma_kit as kit  # noqa: E402
from forma_buildings import f  # noqa: E402

IN = 0.0         # nothing glows but what does: the lamps light the room (main.cpp, cellar_lamps)
PALETTE = [
    (0.60, 0.59, 0.55, IN),      # p0 whitewashed concrete
    (0.34, 0.34, 0.33, IN),      # p1 the floor
    (0.55, 0.57, 0.59, IN),      # p2 galvanized steel
    (0.20, 0.36, 0.30, IN),      # p3 machine green
    (0.72, 0.54, 0.24, IN),      # p4 brass
    (0.06, 0.06, 0.07, IN),      # p5 black
    (0.90, 0.94, 0.98, IN),      # p6 frost
    (0.62, 0.12, 0.08, IN),      # p7 red
    (1.00, 0.94, 0.80, 1.25),    # p8 lamps
    (0.14, 0.26, 0.48, IN),      # p9 blue
    (0.46, 0.32, 0.18, IN),      # p10 wood
    (0.86, 0.66, 0.10, IN),      # p11 yellow
    (0.88, 0.85, 0.76, IN),      # p12 paper, dials
    (1.00, 0.30, 0.10, 1.4),     # p13 the lift's red lamp
    (0.24, 0.25, 0.27, IN),      # p14 dark steel
    (0.70, 0.70, 0.68, IN),      # p15 plates
] + kit.TUBES                    # p16 green, p17 amber
LOD_BANDS = [60.0, 90.0, 120.0]
kit.materials(PALETTE)
D, H = cs.D, cs.H


class Cellar(kit.Kit):
    """Heights are over the cellar's floor."""

    def __init__(self, name, lod):
        super().__init__(lod)
        if name == "needle":                    # in the plane of y and z, up for 0: its instance turns it
            if lod < 3:
                self.bx("p7", 0.012, 0.018, -0.005, 0.005, -0.026, 0.098)
                self.put("needle_hub", "cyl(0.014, 0.016, segs=8, axis=x)", "p5", (0.018, 0.0, 0.0))
            else:
                self.bx("p7", 0.012, 0.018, -0.005, 0.005, -0.026, 0.098)
            return
        self.room()
        if lod < 3:
            self.exchanger()
            self.pumps()
            self.tank()
            self.furniture()

    def b(self, mat, x0, x1, y0, y1, z0, z1):
        self.bx(mat, x0, x1, y0, y1, D + z0, D + z1)

    def c(self, mat, r, x, y, z0, z1, segs=12, r1=None):
        self.cy(mat, r, x, y, D + z0, D + z1, segs, r1)

    def along(self, mat, r, x0, x1, y, z, segs=12, axis="x"):
        """A cylinder lying along x from x0 to x1 at y, or along y from x0 to x1 at x = y."""
        n = x1 - x0
        at = ((x0 + x1) / 2, y) if axis == "x" else (y, (x0 + x1) / 2)
        self.put(f"l{axis}_{mat}_{kit._n(r)}_{kit._n(n)}_{segs}", f"cyl({f(r)}, {f(n)}, segs={segs}, axis={axis})", mat, (*at, D + z))

    # -- the room, and the lift's car -------------------------------------------------------------------------
    def room(self):
        T, w, L = 0.12, cs.DOOR_W, cs.LIFT_W
        x0, x1, y0 = cs.X0, cs.X1, cs.Y0
        for a, z0, z1, m in (("floor", -0.15, 0.0, "p1"), ("ceiling", H, H + 0.15, "p0")):
            for k in range(4):                  # strips under 4 m
                q0, q1 = x0 + (x1 - x0) * k / 4, x0 + (x1 - x0) * (k + 1) / 4
                self.b(m, q0, q1, y0, 0.0, z0, z1)
        for k in range(4):
            q0, q1 = x0 + (x1 - x0) * k / 4, x0 + (x1 - x0) * (k + 1) / 4
            self.b("p0", q0, q1, y0 - T, y0, 0.0, H)
        self.b("p0", x0 - T, x0, y0, 0.0, 0.0, H)
        self.b("p0", x1, x1 + T, y0, 0.0, 0.0, H)
        self.b("p0", x0, -w, 0.0, T, 0.0, H)
        self.b("p0", w, x1, 0.0, T, 0.0, H)
        self.b("p0", -w, w, 0.0, T, cs.LIFT_H, H)
        # The car: steel, a brass rail, its lamp.
        self.b("p14", -L, L, 0.0, cs.LIFT_D, -0.15, 0.0)
        self.b("p2", -L - T, -L, T, cs.LIFT_D, 0.0, cs.LIFT_H)
        self.b("p2", L, L + T, T, cs.LIFT_D, 0.0, cs.LIFT_H)
        self.b("p2", -L, L, cs.LIFT_D, cs.LIFT_D + T, 0.0, cs.LIFT_H)
        self.b("p2", -L, L, 0.0, cs.LIFT_D, cs.LIFT_H, cs.LIFT_H + T)
        self.b("p8", -0.35, 0.35, 0.6, 1.2, cs.LIFT_H - 0.03, cs.LIFT_H)
        self.b("p13", -0.22, 0.22, -0.05, 0.0, 2.50, 2.66)
        if self.lod > 1:
            return
        self.b("p4", -L + 0.03, L - 0.03, cs.LIFT_D - 0.07, cs.LIFT_D - 0.03, 0.92, 0.98)
        for s in (-1, 1):                       # the doorway's frame, and the leaves slid into the wall
            a, b = sorted((s * w, s * (w + 0.10)))
            self.b("p14", a, b, -0.04, T, 0.0, cs.LIFT_H + 0.10)
        self.b("p14", -w, w, -0.04, T, cs.LIFT_H, cs.LIFT_H + 0.10)
        self.b("p4", w + 0.18, w + 0.30, -0.03, 0.0, 1.02, 1.26)
        # A dado of green up to the shoulder, as in every plant room there ever was.
        for q0, q1 in ((x0, -w - 0.10), (w + 0.10, x1)):
            self.b("p3", q0, q1, -0.02, 0.0, 0.0, 1.30)
        self.b("p3", x0, x0 + 0.02, y0, 0.0, 0.0, 1.30)
        self.b("p3", x1 - 0.02, x1, y0, 0.0, 0.0, 1.30)
        for k in range(4):
            q0, q1 = x0 + (x1 - x0) * k / 4, x0 + (x1 - x0) * (k + 1) / 4
            self.b("p3", q0, q1, y0, y0 + 0.02, 0.0, 1.30)
        # Lamps in cages, the mains and the duct under the ceiling.
        for x, y in cs.LAMPS:
            self.b("p14", x - 0.75, x + 0.75, y - 0.13, y + 0.13, H - 0.10, H)
            self.b("p8", x - 0.70, x + 0.70, y - 0.09, y + 0.09, H - 0.17, H - 0.10)
        for y, m in ((-10.45, "p9"), (-9.75, "p7")):
            for k in range(2):
                self.along("p2", 0.27, x0 + 7.0 * k, x0 + 7.0 * (k + 1), y, 3.35, 16)
            for x in (-5.5, -1.0, 3.5):
                self.along(m, 0.285, x, x + 0.35, y, 3.35, 16)
                self.b("p14", x - 0.35, x - 0.29, y - 0.31, y + 0.31, 3.0, H)
        for k in range(3):                      # the shaft's duct, along the right wall
            self.b("p2", 5.15, x1, y0 + 11.0 * k / 3 + 0.02, y0 + 11.0 * (k + 1) / 3 - 0.02, 2.95, 3.85)
            self.b("p14", 5.11, x1, y0 + 11.0 * k / 3 - 0.02, y0 + 11.0 * k / 3 + 0.02, 2.90, 3.90)
        # Yellow round the plant, a gutter, its grate.
        for a, b, e, g in ((-7.4, 2.6, -5.22, -5.14), (2.52, 2.6, -9.4, -5.22), (-7.4, 2.6, -9.4, -9.32)):
            n = max(1, math.ceil((b - a) / 3.9))
            for k in range(n):
                self.b("p11", a + (b - a) * k / n, a + (b - a) * (k + 1) / n, e, g, 0.0, 0.004)
        self.b("p5", 3.0, 3.25, -9.6, -5.0, 0.0, 0.006)
        for k in range(22):
            self.b("p14", 2.98, 3.27, -9.55 + 0.2 * k, -9.47 + 0.2 * k, 0.0, 0.012)

    # -- the exchanger and its pipes --------------------------------------------------------------------------
    def dial(self, x, y, z, needle, r=0.13):
        """A thermometer on a stem, facing +y, from 10 below to 10 over, 0 at the top; the needle's reading, or None for one
        that is a module of its own."""
        self.along("p4", r + 0.018, y - 0.05, y + 0.005, x, z, 20, axis="y")
        self.along("p12", r, y - 0.02, y + 0.012, x, z, 20, axis="y")
        self.c("p4", 0.018, x, y - 0.03, z - r - 0.16, z - r + 0.02, 8)
        if self.lod:
            return
        for k in range(11):                     # its scale, three quarters round
            a = math.radians(-135.0 + 27.0 * k)
            w, t = (0.010, 0.034) if k % 5 == 0 else (0.006, 0.020)
            # From +y, right is -x.
            cx, cz = x - (r - 0.022) * math.sin(a), z + (r - 0.022) * math.cos(a)
            self.put(f"tick_{k}_{kit._n(r)}", f"box({f(w)}, 0.006, {f(t)}) | rot(0,{f(-math.degrees(a))},0)", "p9" if k < 5 else "p5",
                     (cx, y + 0.014, D + cz))
        if needle is None:
            return
        needle *= cs.DEGREE
        a = math.radians(needle)
        cx, cz = x - 0.036 * math.sin(a), z + 0.036 * math.cos(a)
        self.put(f"needle_{kit._n(needle)}_{kit._n(r)}", f"box(0.010, 0.006, {f(r * 0.95)}) | rot(0,{f(-needle)},0)", "p7", (cx, y + 0.018, D + cz))
        self.along("p5", 0.014, y + 0.010, y + 0.026, x, z, 8, axis="y")

    def exchanger(self):
        x0, y0, x1, y1, z0, z1 = cs.PLATES
        lod, Y, R = self.lod, cs.PIPE_Y, cs.PIPE_R
        for x in (x0 - 0.12, x1):               # end plates
            self.b("p3", x, x + 0.12, y0, y1, 0.05, z1 + 0.10)
        self.b("p14", x0 - 0.2, x1 + 0.2, y0 + 0.15, y0 + 0.35, 0.0, 0.12)
        self.b("p14", x0 - 0.2, x1 + 0.2, y1 - 0.35, y1 - 0.15, 0.0, 0.12)
        if lod < 2:
            n = 40                              # forty plates
            for k in range(n):
                q = x0 + 0.03 + (x1 - x0 - 0.06) * k / n
                self.b("p15" if k % 2 else "p2", q, q + 0.045, y0 + (0.06 if k % 2 else 0.09), y1 - (0.06 if k % 2 else 0.09), z0, z1)
            for y in (y0 + 0.02, y1 - 0.02):    # tie bolts
                for z in (0.45, 1.2, 1.92):
                    self.along("p14", 0.022, x0 - 0.22, x1 + 0.22, y, z, 8)
            self.along("p14", 0.05, x0, x1, (y0 + y1) / 2, z1 + 0.06, 8)
        else:
            self.b("p15", x0, x1, y0 + 0.08, y1 - 0.08, z0, z1)
        # The brine, from the wall on the left: the supply white with frost, the return blue.
        for z, m, r in ((cs.SUPPLY_Z, "p6", R + 0.02), (cs.RETURN_Z, "p9", R)):
            self.along(m, r, cs.X0, x0 - 0.12, Y, z, 16)
            for x in (cs.X0 + 0.06, x0 - 0.24):
                self.along("p14" if m == "p9" else "p6", r + 0.06, x - 0.03, x + 0.03, Y, z, 16)
        # The tower's own water, off the right end and up through the ceiling: red comes warm, blue goes cooled.
        for z, m, x in ((cs.RETURN_Z, "p7", 0.75), (cs.SUPPLY_Z, "p9", 0.25)):
            self.along(m, R, x1 + 0.12, x + R, Y, z, 16)
            self.c(m, R, x, Y, z, H, 16)
            self.along("p14", R + 0.06, x1 + 0.18, x1 + 0.24, Y, z, 16)
        if lod > 1:
            return
        if lod == 0:                            # frost doesn't lie evenly
            for k in range(36):
                x = cs.X0 + 0.10 + 0.077 * k
                if (x + 0.08 < cs.VALVE_X - 0.17 or x > cs.VALVE_X + 0.17) and x < x0 - 0.36:
                    self.along("p6", R + 0.024 + 0.003 * ((k * 7 + k // 3) % 5), x, x + 0.08, Y, cs.SUPPLY_Z, 18)
        # The regulator on the supply: a body, a yoke, a box, a wheel.
        x, z = cs.VALVE_X, cs.SUPPLY_Z
        self.b("p14", x - 0.17, x + 0.17, Y - 0.17, Y + 0.17, z - 0.17, z + 0.17)
        self.c("p4", 0.035, x, Y, z + 0.17, z + 0.36, 8)
        self.b("p3", x - 0.13, x + 0.13, Y - 0.10, Y + 0.13, z + 0.32, z + 0.55)
        self.b("p4", x - 0.08, x + 0.08, Y + 0.13, Y + 0.135, z + 0.38, z + 0.46)
        self.dial(cs.GAUGE[0], cs.GAUGE[1], cs.GAUGE[2], None)
        self.dial(-4.95, Y + 0.12, cs.RETURN_Z + 0.33, 6.0)
        self.dial(-0.55, Y + 0.12, cs.RETURN_Z + 0.33, 9.0)
        self.dial(-0.55, Y + 0.12, cs.SUPPLY_Z + 0.33, 1.0)
        if lod == 0:                            # the maker's tag, wired to it
            gx, gy, gz = cs.GAUGE
            self.b("p11", gx + 0.17, gx + 0.25, gy - 0.02, gy - 0.014, gz - 0.13, gz + 0.02)
            self.b("p14", gx + 0.10, gx + 0.21, gy - 0.018, gy - 0.015, gz + 0.03, gz + 0.036)
            self.b("p14", gx + 0.208, gx + 0.212, gy - 0.018, gy - 0.015, gz, gz + 0.036)
            for k in range(3):
                self.b("p5", gx + 0.18, gx + 0.235, gy - 0.014, gy - 0.012, gz - 0.04 - 0.03 * k, gz - 0.034 - 0.03 * k)
        for word, z in (("SUPPLY", cs.SUPPLY_Z), ("RETURN", cs.RETURN_Z)):
            self.b("p14", -7.40, -6.80, Y + 0.15, Y + 0.165, z - 0.07, z + 0.07)
            self.text(word, (-7.10, Y + 0.165, D + z), "p12", 180.0, height=0.075, deep=0.006)
        self.b("p11", -2.75, -1.75, y1 - 0.045, y1 - 0.02, 2.02, 2.24)
        self.text("COOLING", (-2.25, y1 - 0.02, D + 2.13), "p5", 180.0, height=0.12, deep=0.008)
        # The service card on its string.
        x, y, z = cs.CARD
        self.b("p10", x - 0.13, x + 0.13, y - 0.03, y - 0.015, z - 0.18, z + 0.18)
        self.b("p12", x - 0.11, x + 0.11, y - 0.015, y - 0.010, z - 0.16, z + 0.13)
        if lod == 0:
            self.b("p4", x - 0.04, x + 0.04, y - 0.012, y, z + 0.12, z + 0.17)
            for k in range(6):
                self.b("p9", x - 0.09 + 0.02 * (k % 2), x + 0.02 + 0.012 * (k * 5 % 6), y - 0.011, y - 0.007, z + 0.08 - 0.032 * k, z + 0.086 - 0.032 * k)
            self.b("p5", x - 0.003, x + 0.003, y - 0.03, y - 0.024, z + 0.18, z + 0.62)
        # The new regulator, in its box.
        x0, y0, x1, y1, h = cs.CRATE
        self.b("p10", x0, x1, y0, y0 + 0.03, 0.0, h)
        self.b("p10", x0, x1, y1 - 0.03, y1, 0.0, h)
        self.b("p10", x0, x0 + 0.03, y0, y1, 0.0, h)
        self.b("p10", x1 - 0.03, x1, y0, y1, 0.0, h)
        self.b("p12", x0, x1, y0, y1, 0.0, 0.16)
        cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
        self.b("p14", cx - 0.17, cx + 0.17, cy - 0.12, cy + 0.12, 0.12, 0.30)
        self.b("p2", cx - 0.12, cx + 0.06, cy - 0.10, cy + 0.10, 0.30, 0.46)
        self.c("p4", 0.03, cx + 0.12, cy, 0.30, 0.44, 8)
        if lod == 0:                            # its lid beside it, against the wall
            self.b("p10", x0 - 0.50, x0 - 0.46, y0 - 0.05, y1 + 0.05, 0.0, 0.70)

    def pumps(self):
        for x, y in cs.PUMPS:
            self.b("p1", x - 0.75, x + 0.75, y - 0.45, y + 0.45, 0.0, 0.22)
            self.along("p3", 0.26, x - 0.55, x + 0.20, y, 0.62, 16)
            self.along("p14", 0.30, x + 0.24, x + 0.48, y, 0.62, 16)
            if self.lod < 2:
                self.along("p2", 0.05, x + 0.15, x + 0.30, y, 0.62, 8)
                self.b("p5", x - 0.30, x + 0.0, y - 0.12, y + 0.12, 0.86, 1.00)
                self.c("p2", 0.09, x + 0.36, y, 0.85, 3.10, 12)
                if y < cs.PIPE_Y - 0.5:
                    self.along("p2", 0.09, y, cs.PIPE_Y, x + 0.36, 3.10, 12, axis="y")
                for s in (-1, 1):
                    self.b("p14", x - 0.45, x + 0.10, y + s * 0.22 - 0.03, y + s * 0.22 + 0.03, 0.22, 0.44)

    def tank(self):
        x, y, r, h = cs.TANK
        segs = (28, 20, 12, 8)[self.lod]
        self.c("p2", r, x, y, 0.12, h, segs)
        self.c("p1", r + 0.12, x, y, 0.0, 0.12, segs)
        if self.lod > 1:
            return
        for z in (0.5, 1.4, 2.3):
            self.c("p14", r + 0.02, x, y, z, z + 0.06, segs)
        self.c("p9", 0.07, x + 0.2, y - 0.3, h, H, 10)      # what drips off the tower's fins
        self.b("p5", x - 0.05, x + 0.05, y + r - 0.01, y + r + 0.035, 0.6, 2.5)     # how full it is
        self.b("p9", x - 0.03, x + 0.03, y + r + 0.03, y + r + 0.045, 0.62, 1.85)

    # -- the desk, the lockers, the bench ---------------------------------------------------------------------
    def furniture(self):
        lod = self.lod
        x0, y0, x1, y1, h = cs.DESK
        self.b("p10", x0, x1, y0, y1, h - 0.05, h)
        for x in (x0 + 0.02, x1 - 0.50):
            self.b("p14", x, x + 0.48, y0 + 0.04, y1, 0.0, h - 0.05)
        if lod == 0:
            for x in (x0 + 0.02, x1 - 0.50):
                for k in range(3):
                    self.b("p2", x + 0.03, x + 0.45, y0 + 0.02, y0 + 0.04, 0.06 + 0.22 * k, 0.25 + 0.22 * k)
                    self.b("p4", x + 0.18, x + 0.30, y0, y0 + 0.02, 0.15 + 0.22 * k, 0.17 + 0.22 * k)
        # The log, open, a pencil in it.
        x, y, z = cs.LOG
        self.b("p5", x - 0.23, x + 0.23, y - 0.16, y + 0.16, h, h + 0.012)
        for s in (-1, 1):
            a, b = sorted((x + s * 0.008, x + s * 0.215))
            self.b("p12", a, b, y - 0.145, y + 0.145, h + 0.012, h + 0.030)
            if lod == 0:
                for k in range(11):
                    self.b("p9", a + 0.02, a + 0.15 + 0.004 * (k * 3 % 5), y - 0.115 + 0.022 * k, y - 0.112 + 0.022 * k, h + 0.030, h + 0.0312)
        if lod == 0:
            self.along("p11", 0.005, x + 0.06, x + 0.22, y - 0.02, h + 0.036, 6)
        x, y, z = cs.TUBE
        self.tube("p17", x, y - 0.02, D + z + 0.02, 0.40, 0.31, 0.36, 0.0, case="p14")
        self.b("p5", x - 0.24, x + 0.24, y - 0.24, y - 0.08, h, h + 0.035)
        # A lamp, a mug.
        self.c("p14", 0.08, x0 + 0.22, y1 - 0.2, h, h + 0.02, 12)
        self.c("p14", 0.010, x0 + 0.22, y1 - 0.2, h, h + 0.42, 6)
        self.c("p3", 0.10, x0 + 0.22, y1 - 0.2, h + 0.36, h + 0.48, 12, r1=0.04)
        self.c("p8", 0.06, x0 + 0.22, y1 - 0.2, h + 0.345, h + 0.36, 10)
        self.c("p7", 0.045, 3.45, -0.30, h, h + 0.10, 12)
        # A stool, a notice board over the desk.
        self.c("p10", 0.19, 2.8, -1.10, 0.44, 0.49, 14)
        for k in range(3):
            a = 2.094 * k
            self.c("p14", 0.016, 2.8 + 0.13 * math.cos(a), -1.10 + 0.13 * math.sin(a), 0.0, 0.44, 6)
        self.b("p10", 2.2, 4.6, -0.05, -0.02, 1.62, 2.52)
        if lod == 0:
            for x, z, w, t, m in ((2.35, 1.95, 0.30, 0.42, "p12"), (2.8, 1.78, 0.22, 0.30, "p11"), (3.15, 2.0, 0.42, 0.36, "p12"),
                                  (3.75, 1.75, 0.24, 0.34, "p12"), (4.1, 2.05, 0.36, 0.30, "p9")):
                self.b(m, x, x + w, -0.056, -0.05, z, z + t)
                self.b("p7", x + w / 2 - 0.012, x + w / 2 + 0.012, -0.068, -0.056, z + t - 0.04, z + t - 0.016)
        # Two lockers, one open on somebody's things.
        x0, y0, x1, y1, h = cs.LOCKERS
        xm = (x0 + x1) / 2
        self.b("p2", x0, xm, y0, y1 + 0.10, 0.0, h)
        self.b("p2", xm, x1, y1 + 0.07, y1 + 0.10, 0.0, h)
        self.b("p2", x1 - 0.02, x1, y0, y1 + 0.10, 0.0, h)
        self.b("p2", xm, x1, y0, y1 + 0.10, h - 0.02, h)
        self.b("p2", xm, x1, y0, y1 + 0.10, 0.0, 0.08)
        self.b("p2", x1 - 0.02, x1, y0 - 0.58, y0, 0.05, h - 0.03)       # its door
        if lod < 2:
            for k in range(4):
                self.b("p5", x0 + 0.12, xm - 0.12, y0 - 0.004, y0, 1.60 + 0.05 * k, 1.615 + 0.05 * k)
            self.b("p4", xm - 0.10, xm - 0.07, y0 - 0.02, y0, 0.95, 1.10)
            cx = (xm + x1) / 2
            self.b("p2", xm, x1 - 0.02, y0 + 0.05, y1 + 0.07, 1.68, 1.70)
            self.b("p9", cx - 0.18, cx + 0.18, y0 + 0.16, y0 + 0.36, 0.62, 1.52)       # the coat
            self.b("p9", cx - 0.24, cx - 0.17, y0 + 0.18, y0 + 0.32, 0.78, 1.46)
            self.b("p9", cx + 0.17, cx + 0.24, y0 + 0.18, y0 + 0.32, 0.78, 1.46)
            self.c("p4", 0.012, cx, y0 + 0.26, 1.50, 1.68, 6)
            for s in (-1, 1):                    # boots
                self.b("p5", cx + s * 0.09 - 0.05, cx + s * 0.09 + 0.05, y0 + 0.12, y0 + 0.40, 0.08, 0.17)
                self.b("p5", cx + s * 0.09 - 0.05, cx + s * 0.09 + 0.05, y0 + 0.28, y0 + 0.40, 0.17, 0.36)
            self.along("p10", 0.05, cx - 0.2, cx + 0.2, y0 + 0.2, 1.755, 10)            # a roll of spanners
        # The bench: a vice, a flask, a tool box.
        x0, y0, x1, y1, h = cs.BENCH
        self.b("p10", x0, x1, y0, y1, h - 0.06, h)
        for y in (y0 + 0.05, y1 - 0.13):
            for x in (x0 + 0.05, x1 - 0.13):
                self.b("p14", x, x + 0.08, y, y + 0.08, 0.0, h - 0.06)
        self.b("p14", x0, x1 - 0.05, y0 + 0.05, y1 - 0.05, 0.25, 0.28)
        if lod < 2:
            self.b("p9", x1 - 0.30, x1 - 0.12, y0 + 0.25, y0 + 0.37, h, h + 0.16)
            self.b("p9", x1 - 0.30, x1 - 0.12, y0 + 0.43, y0 + 0.50, h + 0.03, h + 0.16)
            self.b("p7", x0 + 0.10, x0 + 0.36, y0 + 0.75, y0 + 1.25, h, h + 0.22)
            self.c("p2", 0.055, x0 + 0.35, y1 - 0.40, h, h + 0.27, 14)
            self.c("p7", 0.045, x0 + 0.35, y1 - 0.40, h + 0.27, h + 0.33, 12)
            self.b("p14", x0 + 0.05, x1 - 0.1, y0 + 0.4, y0 + 1.2, 0.28, 0.55)


if __name__ == "__main__":
    fbr.run(["cellar", "needle"], "cellars", Cellar, {},
            dict(note="Modelled in Forma. Placement is world/cellars.bin (cellars.py); modules are matched by name.",
                 axes="glTF Y-up; module-local (x, y, z up) = (x, -z, y) of glTF; origin and axes: tools/cellar_shapes.py",
                 color=[0.60, 0.59, 0.55], iron=[0.24, 0.25, 0.27], palette=[list(c) for c in PALETTE]),
            "tools/forma_cellars.py", bands=LOD_BANDS)
