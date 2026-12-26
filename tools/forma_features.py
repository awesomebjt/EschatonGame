"""
forma_features.py  --  the strips' stadium, fairs and zoos, modelled in Forma at four LODs.

    python3 forma_features.py [--jobs 6]        writes assets/models/features/

feature_shapes.py has what each module is, its size, collision and how it turns; export_chunks.py places
them (world/features.bin). Rough shapes in bright paint:

    stadium       a bowl of blue seats round a striped pitch, a white facade of fins, a ring of roof, four
                  floodlight masts
    wheel         a Ferris wheel's rims, spokes and hub (it turns about its axle, module x); wheel_frame its
                  legs; wheel_car a gondola hanging from its pivot at the origin
    carousel      a striped canopy over a turning floor of horses on poles
    swing_ride    swings flung out on chains from a turning top on a tower
    teacups       six cups on a turning floor
    drop_tower    a tower with a ring of seats
    coaster       a looping track on white posts round a station
    booth_a..d    stalls with striped awnings, in four colours; hall_a, hall_b low halls; gate_fair
    fence         a zoo's railing, FENCE_RUN long, stretched to its run; pond, rocks, animal_house, kiosk
    elephant, giraffe, zebra
    gate_zoo

    LOD0   to 80 m     everything
    LOD1   to 300 m    no lines, rails, horses or spots
    LOD2   to 1200 m   the masses
    LOD3   beyond      fewer still; the small things a block

glb conventions and the command line are forma_bridges.py's. Materials: `trim` concrete (index.json's
colour), `iron` steel, `frame` white paint, and the palette p0 .. p15 below.
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma_bridges as fbr  # noqa: E402
import forma_buildings as fb  # noqa: E402
import feature_shapes as fs  # noqa: E402
from forma_buildings import P, f, plist  # noqa: E402
from forma_landmarks import ball, bar, frustum, ring, tube  # noqa: E402

COL_CONCRETE = (0.82, 0.81, 0.78)
COL_STEEL = (0.38, 0.40, 0.42)
COL_PAINT = (0.92, 0.92, 0.90)
PALETTE = [
    (0.94, 0.94, 0.92),     # p0 white
    (0.88, 0.17, 0.15),     # p1 red
    (0.97, 0.78, 0.14),     # p2 yellow
    (0.16, 0.40, 0.84),     # p3 blue
    (0.20, 0.66, 0.30),     # p4 green
    (0.97, 0.50, 0.12),     # p5 orange
    (0.58, 0.28, 0.74),     # p6 purple
    (0.97, 0.45, 0.66),     # p7 pink
    (0.10, 0.68, 0.70),     # p8 teal
    (0.24, 0.52, 0.22),     # p9 the pitch
    (0.22, 0.38, 0.46),     # p10 water
    (0.54, 0.52, 0.49),     # p11 rock
    (0.48, 0.47, 0.46),     # p12 elephant
    (0.86, 0.66, 0.34),     # p13 giraffe
    (0.28, 0.18, 0.10),     # p14 dark brown
    (0.10, 0.10, 0.11),     # p15 black
]
LOD_BANDS = [80.0, 300.0, 1200.0]

fb.MATERIALS = fb.MATERIALS[:5] + [(f"p{k}", c, 0.5) for k, c in enumerate(PALETTE)]
fb.MAT_INDEX = {name: i for i, (name, _, _) in enumerate(fb.MATERIALS)}

BOOTH_COLOURS = {"booth_a": "p1", "booth_b": "p3", "booth_c": "p4", "booth_d": "p6"}


def egg(r, at, sy, sz, segs):
    """An ellipsoid r across, sy times as long (along y) and sz as tall, centred at `at`."""
    return ball(r, (0.0, 0.0, 0.0), segs=segs, rings=4) + f" | scale(1,{f(sy)},{f(sz)}) | move{P(at)}"


def rrect(hx, hy, r, n=6):
    """A rounded rectangle, counter-clockwise."""
    pts = []
    for cx, cy, a0 in ((hx - r, hy - r, 0.0), (-hx + r, hy - r, 90.0), (-hx + r, -hy + r, 180.0), (hx - r, -hy + r, 270.0)):
        for k in range(n + 1):
            a = math.radians(a0 + 90.0 * k / n)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def slab(pts, z0, z1, holes=None):
    h = f", holes=[{plist(holes)}]" if holes else ""
    return f"extrude2d({plist(pts)}, {f(z0)}, {f(z1)}{h})"


def circle(r, n, z=0.0, plane="yz", x=0.0):
    """Points round a circle in the y-z plane at x (a wheel's), closed with a small overlap."""
    pts = [(x, r * math.cos(2 * math.pi * k / n), z + r * math.sin(2 * math.pi * k / n)) for k in range(n + 1)]
    pts[-1] = (x, pts[0][1] - 0.02, pts[0][2] + r * 0.02)
    return pts


class Features(fbr.Module):
    def put(self, key, expr, heading=0.0, at=(0.0, 0.0, 0.0), mat="trim"):
        key = key.replace("-", "m").replace(".", "p")      # Forma names: no signs or points
        if key not in self.units:
            self.units[key] = fb.Unit(key, mat, expr)
        self.placements.append((key, heading, tuple(float(c) for c in at)))

    def around(self, key, expr, n, mat, phase=0.0):
        """One solid placed n times round the z axis."""
        for k in range(n):
            self.put(key, expr, heading=phase + 360.0 * k / n, mat=mat)

    def flat(self, key, x0, x1, y0, y1, z0, z1, mat):
        """A level slab in strips at most 4 m across x. The engine bends modules onto the cylinder
        vertex by vertex, so a wide flat face is a chord, c^2 / 8R higher in its middle (0.24 m over
        88 m): a wider slab would rise through a narrower one laid on it."""
        n = max(1, math.ceil((x1 - x0) / 4.0))
        w = (x1 - x0) / n
        for k in range(n):
            self.put(key, bar(-w / 2, w / 2, y0, y1, z0, z1), at=(x0 + (k + 0.5) * w, 0.0, 0.0), mat=mat)

    # -- the stadium ---------------------------------------------------------------
    def stadium(self):
        lod = self.lod
        hx, hy = fs.STADIUM_W / 2, fs.STADIUM_L / 2
        n = {0: 6, 1: 5, 2: 4, 3: 3}[lod]
        outer = rrect(hx, hy, fs.STADIUM_CORNER, n)
        px, py = fs.PITCH[1] / 2, fs.PITCH[0] / 2
        fx, fy = fs.FIELD[1] / 2, fs.FIELD[0] / 2
        self.flat("pitch", -px, px, -py, py, 0.0, 0.16, "p9")
        self.flat("surround", -fx, fx, -fy, fy, 0.0, 0.1, "p11")
        if lod == 0:
            # Mown stripes and the lines.
            for k in range(0, 10, 2):
                y0 = -py + fs.PITCH[0] * k / 10
                self.flat(f"stripe{k}", -px + 0.2, px - 0.2, y0, y0 + fs.PITCH[0] / 10, 0.15, 0.17, "p4")
            w = 0.14
            for name, b in (("touch_l", (-px, -px + w, -py, py)), ("touch_r", (px - w, px, -py, py)),
                            ("goal_n", (-px, px, py - w, py)), ("goal_s", (-px, px, -py, -py + w)),
                            ("halfway", (-px, px, -w / 2, w / 2))):
                self.flat(name, *b, 0.15, 0.185, "p0")
            self.put("circle", f"pipe(9.15, 9.0, 0.03) | move(0,0,0.17)", mat="p0")
            for s in (-1, 1):
                for k, (a0, a1, b0, b1) in enumerate(((-20.16, 20.16, 16.5 - w, 16.5), (-20.16, -20.16 + w, 0, 16.5),
                                                      (20.16 - w, 20.16, 0, 16.5))):
                    y0, y1 = sorted((s * (py - b0), s * (py - b1)))
                    self.flat(f"box{s}_{k}", a0, a1, y0, y1, 0.15, 0.185, "p0")
                self.put(f"goal{s}", bar(-3.66, 3.66, s * py - 0.06 + (0 if s > 0 else 0), s * py + 0.06, 0.0, 2.44)
                         + f" | cut({bar(-3.5, 3.5, s * py - 1, s * py + 1, -0.1, 2.3)})", mat="p0")
        # The bowl: solid to the facade, cut away in a slope from the field's edge up to the back.
        if lod < 3:
            cutter = (f"loft([({f(-1.0)}, {plist(rrect(fx, fy, fs.FIELD_CORNER, n))}), "
                      f"({f(1.2)}, {plist(rrect(fx, fy, fs.FIELD_CORNER, n))}), "
                      f"({f(26.6)}, {plist(rrect(hx - 4.0, hy - 4.0, fs.STADIUM_CORNER - 4.0, n))})])")
            # Inside the facade's wall, so the two never share a face.
            within = rrect(hx - 1.1, hy - 1.1, fs.STADIUM_CORNER - 1.1, n)
            tw, th = fs.TUNNEL
            tunnel = bar(-hx - 1.0, hx + 1.0, -tw, tw, -0.2, th) if lod < 2 else ""
            through = f" | cut({tunnel})" if tunnel else ""
            self.put("bowl", slab(within, 0.0, 26.0) + f" | cut({cutter})" + through, mat="p3")
            # The rows one sits on, two to a ring farther off.
            if lod < 2:
                rows, per = fs.ROWS, 1 if lod == 0 else 3
                rise = (fs.STAND[1] - fs.STAND[0]) / rows
                for k in range(0, rows, per):
                    front, rear = fs.stand_ring(k / rows, n), fs.stand_ring(min((k + per) / rows + 0.002, 1.0), n)
                    z = fs.stand_z(k / rows)
                    self.put(f"row{k}", slab(rear, z - 0.25, z + rise * per, holes=front[::-1]) + (through if z - 0.25 < th else ""),
                             mat="p3" if k // per % 2 else "trim")
        else:
            through = ""
        # The facade: a ring of wall, white fins standing out of it at LOD0 and 1.
        inner = [(x * (1 - 1.2 / hx), y * (1 - 1.2 / hy)) for x, y in outer]
        self.put("facade", slab(outer, 0.0, fs.STADIUM_H, holes=inner[::-1]) + through, mat="trim")
        if lod < 2:
            fins = rrect(hx + 0.6, hy + 0.6, fs.STADIUM_CORNER + 0.6, 10)
            for k, (x, y) in enumerate(fins[::2]):
                ang = math.degrees(math.atan2(y, x))
                self.put("fin", bar(-0.5, 0.5, -0.9, 0.9, 0.0, fs.STADIUM_ROOF[0] + 0.5), heading=ang + 90.0, at=(x, y, 0.0),
                         mat="frame")
        # The roof: a ring over the back of the stands.
        roof_in = rrect(hx - 24.0, hy - 24.0, max(fs.STADIUM_CORNER - 24.0, 8.0), n)   # over the back half of the stands
        self.put("roof", slab(rrect(hx + 2.0, hy + 2.0, fs.STADIUM_CORNER + 2.0, n), *fs.STADIUM_ROOF,
                              holes=roof_in[::-1]), mat="frame")
        # Floodlights at the four corners.
        if lod < 3:
            for sx in (-1, 1):
                for sy in (-1, 1):
                    at = (sx * (hx - 22.0), sy * (hy - 22.0))
                    self.put("mast", ring(0.9, 0.0, fs.MAST_H, segs=8), at=(*at, 0.0), mat="iron")
                    if lod < 2:
                        ang = math.degrees(math.atan2(sy, sx))
                        self.put("lamps", bar(-4.0, 4.0, -0.5, 0.5, fs.MAST_H - 4.0, fs.MAST_H + 0.5),
                                 heading=ang + 90.0, at=(*at, 0.0), mat="p0")

    # -- the fair ---------------------------------------------------------------------
    def wheel(self):
        lod = self.lod
        R, z = fs.WHEEL_R, fs.WHEEL_AXLE
        n = 24 if lod < 2 else 12
        for x, name in ((-1.4, "rim_a"), (1.4, "rim_b")):
            if lod == 3 and x > 0:
                continue
            self.put(name, tube(circle(R + 0.4, n, z, x=x), 0.45 if lod < 3 else 0.8), mat="p1")
        self.put("hub", f"cyl(1.6, 3.6, segs=10, axis=x) | move(0,0,{f(z)})", mat="frame")
        if lod < 3:
            spokes = fs.WHEEL_CARS if lod < 2 else 8
            for k in range(spokes):
                a = 2 * math.pi * k / spokes
                for x in ((-1.3, 1.3) if lod < 2 else (0.0,)):
                    self.put(f"spoke{k}_{x}", tube([(x, 1.2 * math.cos(a), z + 1.2 * math.sin(a)),
                                                    (x, (R + 0.3) * math.cos(a), z + (R + 0.3) * math.sin(a))], 0.18),
                             mat="frame")

    def wheel_frame(self):
        z = fs.WHEEL_AXLE
        r = 0.5 if self.lod < 2 else 0.8
        for sx in (-1, 1):
            for sy in (-1, 1):
                self.put(f"leg{sx}{sy}", tube([(sx * 3.2, sy * 13.0, 0.0), (sx * 2.1, 0.0, z)], r), mat="iron")
        self.put("base", bar(-4.0, 4.0, -1.0, 1.0, 0.0, 1.0), mat="trim")

    def wheel_car(self):
        lod = self.lod
        self.put("hanger", bar(-0.12, 0.12, -0.12, 0.12, -1.3, 0.1), mat="iron")
        self.put("cabin", bar(-1.1, 1.1, -1.2, 1.2, -3.4, -1.3), mat="p2")
        if lod < 2:
            self.put("roof", f"cone(1.7, 0.3, 0.6, segs=4, z0=-1.35) | rot(0,0,45)", mat="p1")
            self.put("window", bar(-1.12, 1.12, -1.22, 1.22, -2.6, -1.7), mat="p15")

    def carousel(self):
        lod = self.lod
        R = fs.CAROUSEL_R
        self.put("floor", ring(R, 0.0, 0.5, segs=16 if lod < 2 else 8), mat="p0")
        self.put("column", ring(1.2, 0.4, 7.0, segs=8), mat="p2")
        self.put("canopy", frustum(R + 0.6, 0.4, 6.4, 9.6, segs=16 if lod < 2 else 8), mat="p1")
        if lod < 3:
            self.put("valance", ring(R + 0.7, 5.7, 6.5, segs=16 if lod < 2 else 8), mat="p2")
        if lod < 2:
            self.put("finial", ball(0.6, (0.0, 0.0, 10.0), segs=8, rings=4), mat="p2")
            for k in range(16):
                a = 2 * math.pi * k / 16
                rr = 7.0 if k % 2 else 5.0
                x, y = rr * math.cos(a), rr * math.sin(a)
                self.put("pole", ring(0.08, 0.5, 5.8, segs=6), at=(x, y, 0.0), mat="p2")
                if lod == 0:
                    zb = 1.6 + 0.4 * (k % 3)
                    self.put(f"horse{k % 3}", bar(-0.2, 0.2, -0.75, 0.75, zb, zb + 0.5)
                             + f" | add({bar(-0.15, 0.15, -1.0, -0.6, zb + 0.3, zb + 1.0)})"
                             + f" | add({bar(-0.06, 0.06, -0.55, -0.45, zb - 0.9, zb)})"
                             + f" | add({bar(-0.06, 0.06, 0.45, 0.55, zb - 0.9, zb)})",
                             heading=math.degrees(a), at=(x, y, 0.0), mat="p0")

    def swing_ride(self):
        lod = self.lod
        self.put("tower", ring(1.2, 0.0, 18.5, segs=8), mat="p8")
        self.put("top", frustum(7.0, 1.3, 15.0, 18.0, segs=12 if lod < 2 else 6), mat="p7")
        if lod < 3:
            self.put("base", ring(4.0, 0.0, 0.6, segs=12), mat="p0")
        n = 16 if lod < 2 else 8
        if lod < 3:
            for k in range(n):
                a = 2 * math.pi * k / n
                c, s = math.cos(a), math.sin(a)
                self.put(f"chain{k}", tube([(6.5 * c, 6.5 * s, 15.0), (fs.SWING_R * c, fs.SWING_R * s, 6.2)], 0.07 if lod < 2 else 0.3),
                         mat="iron")
                self.put("seat", bar(-0.4, 0.4, -0.35, 0.35, 5.6, 6.3), heading=math.degrees(a),
                         at=(fs.SWING_R * c, fs.SWING_R * s, 0.0), mat="p2")

    def teacups(self):
        lod = self.lod
        R = fs.TEACUPS_R
        self.put("floor", ring(R, 0.0, 0.4, segs=16 if lod < 2 else 8), mat="p6")
        cols = ["p1", "p2", "p3", "p4", "p5", "p7"]
        for k in range(6):
            a = 2 * math.pi * k / 6
            at = (6.6 * math.cos(a), 6.6 * math.sin(a))
            self.put(f"cup{k}", frustum(1.2, 1.8, 0.35, 1.8, at=at, segs=10 if lod < 2 else 6), mat=cols[k])
        self.put("middle", frustum(1.6, 2.2, 0.35, 2.2, segs=10), mat="p0")

    def drop_tower(self):
        lod = self.lod
        H = fs.DROP_H
        self.put("tower", bar(-1.5, 1.5, -1.5, 1.5, 0.0, H), mat="p0")
        self.put("cap", bar(-2.3, 2.3, -2.3, 2.3, H - 3.0, H + 0.6), mat="p1")
        if lod < 3:
            self.put("car", f"pipe(3.4, 1.6, 2.0) | move(0,0,{f(9.0)})", mat="p1")
        if lod < 2:
            for k in range(6):
                z0 = 12.0 + k * 7.5
                self.put(f"band{k}", bar(-1.55, 1.55, -1.55, 1.55, z0, z0 + 1.2), mat="p2" if k % 2 else "p3")

    def coaster(self):
        """A circuit: up a lift hill at the station's end, a drop and two humps along, a turn, back low."""
        lod = self.lod
        L, W = fs.COASTER
        hx, hy = L / 2 - 6.0, W / 2 - 8.0
        keys = [(-hx, -hy, 3.0), (-hx + 30, -hy, 30.0), (-hx + 45, -hy, 6.0), (-hx + 65, -hy, 20.0), (-hx + 85, -hy, 5.0),
                (hx - 15, -hy, 14.0), (hx, -hy + 10, 12.0), (hx, hy - 10, 8.0), (hx - 15, hy, 6.0),
                (0.0, hy, 12.0), (-hx + 15, hy, 4.0), (-hx, hy - 10, 3.0), (-hx, -hy + 10, 3.0)]
        pts = []
        steps = 4 if lod == 0 else 2
        for k in range(len(keys)):
            a, b = keys[k], keys[(k + 1) % len(keys)]
            for q in range(steps):
                t = q / steps
                s = t * t * (3 - 2 * t)                 # eased in height, straight in plan
                pts.append((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * s))
        pts.append((pts[0][0] + 0.05, pts[0][1] + 0.02, pts[0][2]))
        if lod == 0:
            for off, name in ((-0.6, "rail_a"), (0.6, "rail_b")):
                rail = []
                for k, p in enumerate(pts):
                    q = pts[min(k + 1, len(pts) - 1)] if k < len(pts) - 1 else pts[k - 1]
                    dx, dy = q[0] - p[0], q[1] - p[1]
                    n = math.hypot(dx, dy) or 1.0
                    sgn = 1.0 if k < len(pts) - 1 else -1.0
                    rail.append((p[0] - sgn * dy / n * off, p[1] + sgn * dx / n * off, p[2]))
                self.put(name, tube(rail, 0.22), mat="p1")
        else:
            self.put("track", tube(pts, 0.6 if lod < 3 else 1.0), mat="p1")
        if lod < 3:
            for k, p in enumerate(pts[:-1:2 if lod < 2 else 4]):
                if p[2] > 2.0:
                    self.put(f"post{k}", ring(0.3 if lod < 2 else 0.5, 0.0, p[2] - 0.3, at=p[:2], segs=6), mat="frame")
        self.put("station", bar(-hx - 4, -hx + 4, -hy + 12, hy - 12, 0.0, 4.5), mat="p5")

    def booth(self, colour):
        lod = self.lod
        self.put("body", bar(-3.0, 3.0, 0.4, 4.0, 0.0, 2.8), mat=colour)
        self.put("roof", bar(-3.2, 3.2, 0.2, 4.2, 2.8, 3.4), mat="p0")
        if lod < 3:
            self.put("counter", bar(-2.4, 2.4, 0.35, 0.5, 1.0, 2.3), mat="p15")
        if lod < 2:
            # The awning: stripes sloping out over the counter.
            for k in range(6):
                x0 = -3.0 + k
                self.put(f"awning{k}", bar(x0, x0 + 1.0, -1.2, 0.45, 2.55, 2.75) + " | rot(-12,0,0)",
                         at=(0.0, 0.0, 0.25), mat="p0" if k % 2 else colour)

    def booth_a(self):
        self.booth(BOOTH_COLOURS["booth_a"])

    def booth_b(self):
        self.booth(BOOTH_COLOURS["booth_b"])

    def booth_c(self):
        self.booth(BOOTH_COLOURS["booth_c"])

    def booth_d(self):
        self.booth(BOOTH_COLOURS["booth_d"])

    def hall_a(self):
        """A low hall with rounded ends (Streamline), an orange band and a sign on its roof."""
        lod = self.lod
        segs = 12 if lod < 2 else 6
        self.put("body", bar(-7.0, 7.0, 0.0, 14.0, 0.0, 6.0), mat="p0")
        for sx in (-1, 1):
            self.put(f"end{sx}", ring(7.0, 0.0, 6.0, at=(sx * 5.0, 7.0), segs=segs), mat="p0")
        self.put("band", bar(-12.2, 12.2, -0.15, 0.3, 4.4, 5.4), mat="p5")
        if lod < 3:
            self.put("sign", bar(-5.0, 5.0, 6.0, 6.6, 6.0, 9.0), mat="p2")
            self.put("door", bar(-2.0, 2.0, -0.12, 0.2, 0.0, 3.2), mat="p15")
        if lod < 2:
            for x in (-9.0, -5.5, 5.5, 9.0):
                self.put(f"window{x}", bar(x - 1.2, x + 1.2, -0.12, 0.2, 1.2, 3.4), mat="p15")

    def hall_b(self):
        """A hall with a stepped (Art Deco) front in teal and pink."""
        lod = self.lod
        self.put("body", bar(-15.0, 15.0, 0.0, 16.0, 0.0, 7.0), mat="p8")
        self.put("front", bar(-6.0, 6.0, -0.4, 1.0, 0.0, 10.0), mat="p7")
        if lod < 3:
            self.put("step", bar(-3.5, 3.5, -0.5, 1.0, 9.9, 12.0), mat="p7")
            self.put("door", bar(-2.4, 2.4, -0.55, 0.0, 0.0, 4.0), mat="p15")
        if lod < 2:
            for x in (-12.0, -9.0, 9.0, 12.0):
                self.put(f"window{x}", bar(x - 1.0, x + 1.0, -0.12, 0.2, 2.0, 5.0)
                         + f" | add(cyl(1.0, 0.32, segs=8, axis=y) | move({f(x)},0.04,5.0))", mat="p15")

    def gate(self, arch):
        lod = self.lod
        for sx in (-1, 1):
            self.put(f"tower{sx}", bar(sx * 10.0 - 2.0, sx * 10.0 + 2.0, -1.5, 1.5, 0.0, 12.0), mat=arch[0])
            if lod < 3:
                self.put(f"knob{sx}", ball(1.5, (sx * 10.0, 0.0, 13.2), segs=8, rings=4), mat=arch[1])
        self.put("beam", bar(-8.1, 8.1, -1.0, 1.0, 8.5, 10.5), mat=arch[2])
        if lod < 2:
            self.put("sign", bar(-6.0, 6.0, -1.2, -0.9, 10.4, 12.4), mat=arch[1])

    def gate_fair(self):
        self.gate(("p1", "p2", "p3"))

    def gate_zoo(self):
        self.gate(("trim", "p4", "p14"))

    # -- the zoo ----------------------------------------------------------------------
    def fence(self):
        h, L = fs.FENCE_H, fs.FENCE_RUN / 2
        self.put("rail", bar(-L, L, -0.06, 0.06, h - 0.12, h), mat="iron")
        if self.lod < 3:
            self.put("low", bar(-L, L, -0.05, 0.05, 0.25, 0.35), mat="iron")
        if self.lod < 2:
            for k in range(5):
                x = -L + 1.0 + 2.0 * k
                self.put("post", bar(-0.06, 0.06, -0.06, 0.06, 0.0, h), at=(x, 0.0, 0.0), mat="iron")
            if self.lod == 0:
                for k in range(20):
                    x = -L + 0.25 + 0.5 * k
                    self.put("bar", bar(-0.02, 0.02, -0.02, 0.02, 0.3, h - 0.1), at=(x, 0.0, 0.0), mat="iron")
        else:
            self.put("mesh", bar(-L, L, -0.02, 0.02, 0.3, h - 0.1), mat="iron")

    def pond(self):
        segs = 20 if self.lod < 2 else 10
        self.put("water", ring(fs.POND_R, 0.0, 0.07, segs=segs), mat="p10")
        if self.lod < 3:
            self.put("edge", f"pipe({f(fs.POND_R + 0.8)}, {f(fs.POND_R - 0.2)}, 0.5) | move(0,0,0.15)", mat="p11")

    def rocks(self):
        segs = 7 if self.lod < 2 else 5
        for k, (x, y, r, sz) in enumerate(((0.0, 0.0, 3.0, 0.9), (-3.2, 1.0, 2.0, 0.8), (2.6, -1.2, 1.8, 1.0), (1.0, 2.4, 1.4, 0.7))):
            if self.lod == 3 and k:
                break
            self.put(f"rock{k}", ball(r, (x, y, r * sz * 0.55), segs=segs, rings=4, sz=sz), mat="p11")

    def animal_house(self):
        lod = self.lod
        self.put("body", bar(-16.0, 16.0, 0.0, 18.0, 0.0, 5.0), mat="trim")
        self.put("roof", f"cyl(9.0, 32.0, segs={12 if lod < 2 else 6}, axis=x) | move(0,9,5) | "
                         f"cut({bar(-17, 17, -1, 19, -10, 5)})", mat="p8")
        if lod < 3:
            self.put("door", bar(-2.5, 2.5, -0.15, 0.2, 0.0, 3.8), mat="p15")

    def kiosk(self):
        self.put("body", bar(-2.0, 2.0, 0.0, 4.0, 0.0, 2.6), mat="p5")
        self.put("roof", f"cone(3.4, 0.3, 1.0, segs=4, z0=2.6) | rot(0,0,45) | move(0,2,0)", mat="p4")
        if self.lod < 3:
            self.put("hatch", bar(-1.4, 1.4, -0.1, 0.1, 1.0, 2.2), mat="p15")

    def animal(self, body, legs, neck, head, colour, extra=()):
        """body: (rx, ry, rz, z) an ellipsoid along y; legs: (x, y, r, top); neck, head as given."""
        lod = self.lod
        rx, ry, rz, zb = body
        segs = 8 if lod < 2 else 5
        self.put("body", egg(rx, (0.0, 0.0, zb), ry / rx, rz / rx, segs), mat=colour)
        if lod == 3:
            return
        lx, ly, lr, top = legs
        for sx in (-1, 1):
            for sy in (-1, 1):
                self.put(f"leg{sx}{sy}", ring(lr, 0.0, top, at=(sx * lx, sy * ly), segs=6), mat=colour)
        if neck:
            self.put("neck", tube(neck[0], neck[1]), mat=colour)
        hr, hc, hs = head
        self.put("head", egg(hr, hc, hs, 1.0, segs), mat=colour)
        if lod == 0:
            for key, expr, mat in extra:
                self.put(key, expr, mat=mat)

    def elephant(self):
        trunk = tube([(0.0, -2.45, 2.55), (0.0, -2.85, 1.7), (0.0, -2.8, 0.7)], 0.22)
        ears = [(f"ear{s}", bar(-0.05, 0.05, -0.6, 0.6, -0.8, 0.8) + f" | rot(0,0,{25 * s}) | move({f(s * 0.75)},-1.95,2.6)", "p12")
                for s in (-1, 1)]
        self.animal((1.25, 2.0, 1.15, 2.05), (0.62, 1.15, 0.36, 1.6), None, (0.75, (0.0, -2.1, 2.5), 1.0), "p12",
                    [("trunk", trunk, "p12")] + ears + [("tusks", bar(-0.4, 0.4, -2.75, -2.45, 1.75, 1.9), "p0")])

    def giraffe(self):
        self.animal((0.62, 1.05, 0.62, 2.35), (0.33, 0.7, 0.11, 2.0),
                    ([(0.0, -0.8, 2.6), (0.0, -1.25, 3.7), (0.0, -1.5, 4.55)], 0.2), (0.28, (0.0, -1.7, 4.65), 1.5), "p13")

    def zebra(self):
        stripes = [(f"stripe{k}", bar(-0.44, 0.44, y - 0.05, y + 0.05, 0.62, 1.42), "p15") for k, y in
                   enumerate((-0.5, -0.2, 0.1, 0.4))]
        self.animal((0.42, 0.9, 0.42, 1.05), (0.22, 0.6, 0.075, 0.85),
                    ([(0.0, -0.75, 1.15), (0.0, -1.0, 1.5)], 0.16), (0.22, (0.0, -1.15, 1.55), 1.5), "p0",
                    stripes + [("mane", bar(-0.05, 0.05, -1.0, -0.65, 1.35, 1.75), "p15")])


if __name__ == "__main__":
    fbr.run(fs.FEATURES, "features", Features, {"fence": fs.FENCE_RUN / 2},
            dict(note="Modelled in Forma. Placement is world/features.bin (export_chunks.py); matched by name.",
                 axes="glTF Y-up; module-local (x, y, z up) = (x, -z, y) of glTF; see tools/feature_shapes.py",
                 color=list(COL_CONCRETE), iron=list(COL_STEEL), frame=list(COL_PAINT),
                 palette=[list(c) for c in PALETTE]),
            "tools/forma_features.py", bands=LOD_BANDS)
