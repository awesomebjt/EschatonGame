"""
forma_diner.py  --  the corner diner, modelled in Forma at four LODs.

    python3 forma_diner.py [--jobs 6]        writes assets/models/diner/

diner_shapes.py has every place and size; diners.py picks the corners. Three modules, all drawn from the
one point (diner_shapes.AT):

    diner_room      floor, partitions, ceiling, counter, booths, stools and tables: lit by its own lamps
    diner_front     the shopfronts' frames and glass, awnings, neon signs, and the blade at the corner
    diner_terrace   the tables on the pavement

    LOD0   to 30 m    everything: chair legs, crockery, bottles, menu boards; real glass
    LOD1   to 90 m    the same pieces as plain blocks; the glass still there
    LOD2   to 280 m   what a window shows from over the road: floor, counter, rows of booths; no glass
    LOD3   beyond     no room at all: a lit pane in each window, the signs and awnings as slabs. The panes
                      stand just in front of the wall, so they cover the arched windows the shader draws
                      on the building's own coarse LODs, which know nothing of the shop

glb conventions and the command line are forma_bridges.py's. Materials: `frame` the signs' enamel, `iron`
the building's side of the partitions, `glass` the panes (a blended pass of their own), and the palette
below; a fourth number is a colour's own light, for what the room's lamps light and for the neon.
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import diner_shapes as ds  # noqa: E402
import forma_bridges as fbr  # noqa: E402
import forma_buildings as fb  # noqa: E402
from forma_bridges import box, upright  # noqa: E402
from forma_buildings import f  # noqa: E402

IN = 0.50                   # what the room's lamps add to anything in it
PALETTE = [
    (0.70, 0.07, 0.06, IN),      # p0 red vinyl
    (0.93, 0.86, 0.70, IN),      # p1 cream walls
    (0.06, 0.06, 0.07, IN),      # p2 black tiles, menu boards
    (0.92, 0.91, 0.87, IN),      # p3 white tiles, table tops
    (0.70, 0.73, 0.76, IN),      # p4 chrome, indoors
    (0.20, 0.56, 0.54, IN),      # p5 teal panels
    (1.00, 0.16, 0.10, 1.6),     # p6 red neon
    (0.55, 0.92, 1.00, 1.2),     # p7 ice-blue neon
    (1.00, 0.86, 0.62, 1.2),     # p8 lamps
    (0.72, 0.10, 0.08, 0.0),     # p9 red canvas
    (0.90, 0.87, 0.80, 0.0),     # p10 white canvas
    (0.66, 0.68, 0.70, 0.0),     # p11 steel, outdoors
    (0.17, 0.36, 0.13, 0.0),     # p12 planting
    (0.46, 0.26, 0.13, IN),      # p13 coffee, pies, syrup
    (0.50, 0.49, 0.47, IN),      # p14 the tiles' average
    (0.80, 0.60, 0.38, 0.85),    # p15 a window seen from far off
]
COL_STONE = (0.80, 0.79, 0.76)
COL_IRON = (0.16, 0.16, 0.17)
COL_ENAMEL = (0.10, 0.30, 0.32)
LOD_BANDS = [30.0, 90.0, 280.0]

fb.MATERIALS = fb.MATERIALS[:5] + [(f"p{k}", c[:3], 0.5) for k, c in enumerate(PALETTE)] + [("glass", (0.8, 0.9, 0.9), 0.1)]
fb.MAT_INDEX = {name: i for i, (name, _, _) in enumerate(fb.MATERIALS)}

# Letters as strokes on a grid 0.5 wide and 0.62 tall: boxes (x0, z0, x1, z1), or polygons.
LW, LH, S = 0.50, 0.62, 0.105
_l, _r = (0, 0, S, LH), (LW - S, 0, LW, LH)
_t, _b, _m = (0, LH - S, LW, LH), (0, 0, LW, S), (0, LH / 2 - S / 2, LW - 0.06, LH / 2 + S / 2)
LETTERS = {
    "D": [_l, (0, LH - S, LW - 0.09, LH), (0, 0, LW - 0.09, S), (LW - S, 0.08, LW, LH - 0.08)],
    "I": [(LW / 2 - S / 2, 0, LW / 2 + S / 2, LH)],
    "N": [_l, _r, [(S * 0.6, LH), (0, LH), (LW - S * 0.6, 0), (LW, 0)]],
    "E": [_l, _t, _b, _m],
    "R": [_l, _t, (0, LH / 2 - S / 2, LW, LH / 2 + S / 2), (LW - S, LH / 2, LW, LH),
          [(LW * 0.42, LH / 2), (LW - S * 1.15, 0), (LW, 0), (LW * 0.42 + S * 1.2, LH / 2)]],
    "C": [_l, _t, _b], "O": [_l, _r, _t, _b], "F": [_l, _t, _m],
}


def cyl(r, z0, z1, segs):
    return f"cyl({f(r)}, {f(z1 - z0)}, segs={segs}, z0={f(z0)})"


def cone(r0, r1, z0, z1, segs):
    return f"cone({f(r0)}, {f(r1)}, {f(z1 - z0)}, segs={segs}, z0={f(z0)})"


class Diner(fbr.Module):
    def put(self, key, expr, mat, at=(0.0, 0.0, 0.0), heading=0.0):
        """A solid in the building's axes, placed relative to the modules' own origin."""
        if key not in self.units:
            self.units[key] = fb.Unit(key, mat, expr)
        self.placements.append((key, heading, (at[0] - ds.AT[0], at[1] - ds.AT[1], at[2] if len(at) > 2 else 0.0)))

    def flat(self, key, x0, x1, y0, y1, z0, z1, mat):
        """A level slab in strips under 4 m, since the engine bends modules onto the cylinder by the vertex."""
        n = max(1, math.ceil((x1 - x0) / 4.0))
        w = (x1 - x0) / n
        for k in range(n):
            self.put(key, box(-w / 2, w / 2, y0, y1, z0, z1), mat, at=(x0 + (k + 0.5) * w, 0.0))

    # -- pieces, each about its own middle, facing +y ----------------------------------------------
    def chair(self, x, y, heading, seat, metal):
        lod, z = self.lod, ds.CHAIR_SEAT
        at = (x, y)
        if lod >= 1:
            self.put(f"chair_{seat}", box(-0.19, 0.19, -0.19, 0.19, z - 0.05, z), seat, at, heading)
            self.put(f"chairback_{seat}", box(-0.19, 0.19, -0.22, -0.18, z - (0.45 if lod > 1 else 0.05), 0.86), seat, at, heading)
            if lod == 1:
                self.put(f"chairleg_{metal}", box(-0.16, 0.16, -0.16, 0.16, 0.0, z - 0.05), metal, at, heading)
            return
        self.put(f"seat_{seat}", box(-0.20, 0.20, -0.20, 0.20, z - 0.05, z), seat, at, heading)
        self.put(f"back_{seat}", box(-0.19, 0.19, -0.23, -0.195, 0.62, 0.88), seat, at, heading)
        for sx in (-1, 1):
            px, py = ds.turn((sx * 0.17, 0.0), heading, at)
            self.put(f"legf_{metal}", box(-0.012, 0.012, 0.155, 0.18, 0.0, z - 0.04), metal, (px, py), heading)
            self.put(f"legb_{metal}", box(-0.012, 0.012, -0.215, -0.19, 0.0, 0.86), metal, (px, py), heading)

    def round_table(self, x, y, r, top, metal):
        segs = (16, 8, 4, 4)[self.lod]
        self.put(f"top_{top}_{f(r).replace('.', '_')}", cyl(r, 0.71, 0.74, segs), top, (x, y))
        self.put(f"stem_{metal}", cyl(0.035, 0.02, 0.72, 6 if self.lod == 0 else 4), metal, (x, y))
        if self.lod == 0:
            self.put(f"foot_{metal}", cyl(0.20, 0.02, 0.05, 12), metal, (x, y))
            self.put(f"rim_{metal}", cyl(r + 0.012, 0.715, 0.735, segs), metal, (x, y))
            self.table_set(x, y, 0.74)

    def table_set(self, x, y, z, heading=0.0):
        """Ketchup, mustard's napkins and a pair of mugs."""
        for key, mat, px, py, r, h in (("ketchup", "p0", 0.0, 0.05, 0.028, 0.17), ("syrup", "p13", 0.07, 0.03, 0.03, 0.12)):
            self.put(key, cyl(r, 0.0, h, 8), mat, (*ds.turn((px, py), heading, (x, y)), z))
        self.put("napkins", box(-0.05, 0.05, -0.04, 0.04, 0.0, 0.12), "p4", (*ds.turn((-0.09, 0.04), heading, (x, y)), z))
        for sx in (-1, 1):
            p = (*ds.turn((sx * 0.20, -0.06), heading, (x, y)), z)
            self.put("mug", cyl(0.042, 0.0, 0.09, 8), "p3", p)
            self.put("coffee", cyl(0.034, 0.08, 0.094, 8), "p13", p)

    def text(self, key, word, at, heading, mat, pitch=0.68, scale=1.0, stack=False):
        """Neon letters, the middle of the word at `at`, reading along the heading, standing 6 cm out of the
        plane toward the heading's -y."""
        n = len(word)
        for k, ch in enumerate(word):
            cx = 0.0 if stack else (k - (n - 1) / 2) * pitch
            cz = ((n - 1) / 2 - k) * pitch if stack else 0.0
            for q, s in enumerate(LETTERS[ch]):
                if isinstance(s, tuple):
                    s = [(s[0], s[1]), (s[2], s[1]), (s[2], s[3]), (s[0], s[3])]
                pts = [((x - LW / 2) * scale, (z - LH / 2) * scale) for x, z in s]
                area = sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(pts, pts[1:] + pts[:1]))
                pts = pts if area > 0 else pts[::-1]
                p = ds.turn((cx, 0.0), heading, at)
                self.put(f"{key}_{ch}{q}", upright(pts, -0.06, 0.02), mat, (p[0], p[1], at[2] + cz), heading)

    # -- the room -------------------------------------------------------------------------------------
    def diner_room(self):
        lod = self.lod
        x0, x1, y0, y1, top = ds.X0, ds.X1, ds.Y0, ds.Y1, ds.CEILING
        if lod == 3:
            self.panes()
            return
        self.flat("floor", x0, x1, y0, y1, -0.10, 0.02, "p14" if lod == 2 else "p3")
        self.flat("ceiling", x0, x1, y0, y1, top, top + 0.08, "p1")
        # Partitions: the room's side cream over a teal dado, the building's side plain.
        self.put("back", box(x0, x1, y1 - 0.02, y1 + 0.05, 0.0, top), "p1")
        self.put("back_out", box(x0, x1 + ds.BACKING, y1 + 0.05, y1 + ds.BACKING, 0.0, 4.5), "iron")
        self.put("part", box(x1 - 0.02, x1 + 0.05, y0, y1, 0.0, top), "p1")
        self.put("part_out", box(x1 + 0.05, x1 + ds.BACKING, y0, y1 + 0.05, 0.0, 4.5), "iron")
        # The outer walls' lining, open at the shopfronts.
        for wall, along in ((0, (x0, x1)), (3, (y0, y1))):
            edges = [along[0]]
            for s in ds.SHOPFRONTS:
                if s["wall"] == wall:
                    m = ds.WALL_X + s["u"] if wall == 0 else ds.SIDE_BAY
                    edges += [m - s["width"] / 2, m + s["width"] / 2]
                    self.lining(f"over{wall}", wall, edges[-2], edges[-1], ds.HEAD, top)
                    if s["sill"] > 0:
                        self.lining(f"under{wall}", wall, edges[-2], edges[-1], 0.0, s["sill"], "p5")
            edges.append(along[1])
            for k in range(0, len(edges), 2):
                self.lining(f"pier{wall}", wall, edges[k], edges[k + 1], 0.0, top)
        cx0, cy0, cx1, cy1 = ds.COUNTER
        bx0, by0, bx1, by1 = ds.BACKBAR
        self.put("counter", box(cx0, cx1, cy0, cy1, 0.0, 1.0), "p5")
        self.put("countertop", box(cx0 - 0.05, cx1 + 0.05, cy0 - 0.15, cy1 + 0.08, 1.0, ds.COUNTER_TOP), "p3")
        self.put("backbar", box(bx0, bx1, by0, by1, 0.0, 0.95), "p4")
        self.put("dado", box(x0, x1, y1 - 0.05, y1, 0.0, 1.05), "p5")
        self.put("dado2", box(x1 - 0.05, x1, y0, y1, 0.0, 1.05), "p5")
        # The pass into the kitchen, all light, and the light boxes in the ceiling.
        self.put("pass", box(-21.6, -18.4, y1 - 0.06, y1, 1.25, 2.10), "p8")
        for k in range(5):
            self.put("lightbox", box(-1.3, 1.3, -0.16, 0.16, top - 0.05, top), "p8", (-28.6 + 4.1 * k, 3.9))
        self.jukebox()
        if lod == 2:
            for i, (at, h) in enumerate(ds.booths()):
                for sx in (-1, 1):
                    self.put("boothback", box(-0.08, 0.08, 0.05, ds.BOOTH_OUT, 0.0, 1.12), "p0",
                             ds.turn((sx * 0.97, 0.0), h, at), h)
                self.put("boothtop", box(-0.35, 0.35, 0.05, 1.45, 0.70, 0.76), "p3", at, h)
            self.put("stoolrow", box(ds.STOOLS[0] - 0.1, ds.STOOLS[-1] + 0.1, ds.STOOL_Y - 0.12, ds.STOOL_Y + 0.12, 0.66, 0.76), "p0")
            for x, y in ds.TABLES:
                self.put("table", box(-0.36, 0.36, -0.36, 0.36, 0.70, 0.76), "p3", (x, y))
            return
        # Tiles: black squares on the white, 1.05 m.
        t = (x1 - x0) / 20
        ny = int((y1 - y0) / t)
        for i in range(20):
            for j in range(ny + 1):
                if (i + j) % 2 == 0:
                    a, b = y0 + j * t, min(y0 + (j + 1) * t, y1)
                    self.put("tile" if j < ny else "tile_end", box(0.0, t, 0.0, b - a, 0.0, 0.028), "p2", (x0 + i * t, a))
        for at, h in ds.booths():
            self.booth(at, h)
        for x in ds.STOOLS:
            self.stool(x, ds.STOOL_Y)
        for x, y in ds.TABLES:
            self.round_table(x, y, 0.38, "p3", "p4")
            self.chair(x - ds.CHAIR_OFF, y, -90.0, "p0", "p4")
            self.chair(x + ds.CHAIR_OFF, y, 90.0, "p0", "p4")
        for k, z in enumerate((0.16, 0.52, 0.88) if lod == 0 else (0.52,)):
            self.put(f"band{k}", box(cx0 - 0.01, cx1 + 0.01, cy0 - 0.02, cy0 + 0.02, z, z + 0.05), "p4")
        self.put("rail", box(x0, x1, y1 - 0.07, y1, 1.05, 1.10), "p4")
        self.put("door_kitchen", box(-12.9, -11.9, y1 - 0.06, y1, 0.02, 2.15), "p4")
        # Menu boards over the back bar, coffee machines on it, shelves either side of the pass.
        for x in (-25.0, -23.0, -17.0, -15.0):
            self.put("menu", box(-0.85, 0.85, y1 - 0.08, y1, 2.45, 3.45), "p2", (x, 0.0))
            if lod == 0:
                for k in range(6):
                    w = 0.30 + 0.08 * ((k * 5 + int(-x)) % 4)
                    self.put(f"menu_line{int(w * 100)}", box(0.0, w, y1 - 0.09, y1 - 0.07, 0.0, 0.035), "p8",
                             (x - 0.75, 0.0, 3.25 - 0.13 * k))
                    self.put("menu_price", box(0.0, 0.14, y1 - 0.09, y1 - 0.07, 0.0, 0.035), "p8", (x + 0.55, 0.0, 3.25 - 0.13 * k))
        for x in (-23.4, -16.2):
            self.put("machine", box(-0.45, 0.45, by0 + 0.05, by1 - 0.05, 0.95, 1.50), "p4", (x, 0.0))
            self.put("machine_front", box(-0.38, 0.38, by0 + 0.02, by0 + 0.06, 1.05, 1.28), "p2", (x, 0.0))
        for x in (-25.6, -14.9):
            for z in (1.45, 1.85):
                self.put("shelf", box(-0.8, 0.8, by1 - 0.25, by1 - 0.02, 0.0, 0.03), "p4", (x, 0.0, z))
                if lod == 0:
                    for k in range(8):
                        mat = ("p3", "p0", "p13", "p3", "p5", "p13", "p0", "p3")[(k + int(z * 10)) % 8]
                        self.put(f"jar_{mat}", cyl(0.055, 0.0, 0.17, 8), mat, (x - 0.7 + 0.2 * k, by1 - 0.13, z + 0.03))
        if lod:
            for x, y in self.pendants():
                self.put("pendant", box(-0.13, 0.13, -0.13, 0.13, 2.35, 2.55), "p8", (x, y))
            return
        for x, y in self.pendants():
            self.put("shade", cone(0.21, 0.07, 2.36, 2.56, 12), "p0", (x, y))
            self.put("bulb", cyl(0.15, 2.33, 2.365, 12), "p8", (x, y))
            self.put("flex", box(-0.008, 0.008, -0.008, 0.008, 2.55, top), "p2", (x, y))
        # On the counter: pies under chrome, and places laid.
        for x in (-25.8, -21.0, -15.4):
            self.put("pie", cyl(0.15, 1.10, 1.17, 14), "p13", (x, 6.0))
            self.put("piestand", cyl(0.18, ds.COUNTER_TOP, 1.10, 14), "p4", (x, 6.0))
        for x in ds.STOOLS[::2]:
            self.put("plate", cyl(0.12, 0.0, 0.015, 12), "p4", (x, 5.68, ds.COUNTER_TOP))
            self.put("mug", cyl(0.042, 0.0, 0.09, 8), "p3", (x + 0.2, 5.70, ds.COUNTER_TOP))
        self.put("porthole", f"cyl(0.17, 0.04, segs=16, axis=y, at=(0,{f(y1 - 0.06)},1.6))", "p8", (-12.4, 0.0))
        for k, x in enumerate((-29.0, -27.6)):
            self.put("picture_frame", box(-0.42, 0.42, y1 - 0.05, y1, 1.6, 2.2), "p4", (x - 0.2, 0.0))
            self.put(f"picture{k}", box(-0.37, 0.37, y1 - 0.06, y1, 1.65, 2.15), ("p13", "p5")[k], (x - 0.2, 0.0))

    def pendants(self):
        return ([ds.turn((0.0, 0.85), h, at) for at, h in ds.booths()] + [(x, 5.95) for x in (-25.6, -22.8, -20.0, -17.2, -14.6)])

    def lining(self, key, wall, a, b, z0, z1, mat="p1"):
        if b - a < 0.02:
            return
        t = 0.03
        key = f"{key}_{int(round(abs(a) * 100))}"
        if wall == 0:
            self.put(key, box(a, b, ds.Y0, ds.Y0 + t, z0, z1), mat)
        else:
            self.put(key, box(ds.X0, ds.X0 + t, a, b, z0, z1), mat)

    def booth(self, at, h):
        d, z = ds.BOOTH_OUT, ds.BOOTH_SEAT
        for sx, tag in ((-1, "l"), (1, "r")):
            def b(u0, u1, y0, y1, z0, z1):
                return box(min(sx * u0, sx * u1), max(sx * u0, sx * u1), y0, y1, z0, z1)
            self.put(f"bench{tag}", b(0.45, 0.94, 0.16, d, 0.12, z), "p0", at, h)
            self.put(f"benchback{tag}", b(0.90, 1.04, 0.16, d, 0.0, 1.06), "p0", at, h)
            self.put(f"piping{tag}", b(0.89, 1.05, 0.15, d + 0.01, 1.06, 1.12), "p3", at, h)
            if self.lod == 0:
                self.put(f"kick{tag}", b(0.50, 0.92, 0.18, d - 0.04, 0.0, 0.12), "p2", at, h)
                for k in range(4):              # the backs' upholstered ribs
                    y = 0.24 + 0.33 * k
                    self.put(f"rib{tag}", b(0.865, 0.905, 0.0, 0.27, z + 0.04, 1.02), "p0", ds.turn((0.0, y), h, at), h)
        self.put("table_top", box(-0.35, 0.35, 0.14, 1.45, 0.72, 0.76), "p3", at, h)
        if self.lod == 0:
            self.put("table_edge", box(-0.36, 0.36, 0.14, 1.46, 0.725, 0.75), "p4", at, h)
            self.put("table_leg", box(-0.05, 0.05, 0.95, 1.05, 0.02, 0.72), "p4", at, h)
            for y in (0.42, 1.1):
                self.table_set(*ds.turn((0.0, y), h, at), 0.76, h + 90.0 if y > 1 else h)
        else:
            self.put("table_leg", box(-0.05, 0.05, 0.95, 1.05, 0.02, 0.72), "p4", at, h)

    def stool(self, x, y):
        z = ds.STOOL_SEAT
        if self.lod:
            self.put("stool", cyl(0.18, z - 0.10, z, 6), "p0", (x, y))
            self.put("stoolpost", box(-0.035, 0.035, -0.035, 0.035, 0.02, z - 0.1), "p4", (x, y))
            return
        self.put("stool", cyl(0.18, z - 0.07, z, 16), "p0", (x, y))
        self.put("stoolring", cyl(0.19, z - 0.10, z - 0.05, 16), "p4", (x, y))
        self.put("stoolpost", cyl(0.035, 0.05, z - 0.08, 8), "p4", (x, y))
        self.put("stoolfoot", cone(0.20, 0.06, 0.02, 0.08, 16), "p4", (x, y))

    def jukebox(self):
        at, lod = ds.JUKEBOX, self.lod
        if lod == 2:
            self.put("juke", box(-0.42, 0.42, -0.30, 0.35, 0.0, 1.45), "p8", at)
            return
        n = 16 if lod == 0 else 8
        self.put("juke", box(-0.42, 0.42, -0.28, 0.35, 0.0, 1.05), "p13", at)
        self.put("juke_top", f"cyl(0.42, 0.63, segs={n}, axis=y, at=(0,0.035,1.05))", "p13", at)
        self.put("juke_glow", f"cyl(0.36, 0.66, segs={n}, axis=y, at=(0,0.03,1.05))", "p8", at)
        self.put("juke_disc", f"cyl(0.24, 0.68, segs={n}, axis=y, at=(0,0.03,1.05))", "p2", at)
        self.put("juke_grille", box(-0.24, 0.24, -0.31, -0.2, 0.12, 0.75), "p4", at)
        for sx in (-1, 1):
            self.put("juke_tube", box(-0.045, 0.045, -0.32, -0.2, 0.05, 1.05), "p6", (at[0] + sx * 0.34, at[1]))

    def panes(self):
        """LOD3: what each window shows, dark furniture below and lit walls above."""
        mid = 1.35
        for s in ds.SHOPFRONTS:
            hw = s["width"] / 2
            at, h = ((ds.WALL_X + s["u"], 0.0), 0.0) if s["wall"] == 0 else ((ds.WALL_X, ds.SIDE_BAY), -90.0)
            w = int(hw * 100)
            self.put(f"pane{w}", box(-hw, hw, -0.09, 0.0, mid, ds.HEAD), "p15", at, h)
            self.put(f"low{w}_{int(s['sill'] * 100)}", box(-hw, hw, -0.09, 0.0, s["sill"], mid), "p13", at, h)

    # -- the front ------------------------------------------------------------------------------------
    def diner_front(self):
        lod = self.lod
        z0, z1 = 3.78, 4.72                     # the sign band, on two sides of the corner
        out = 0.28
        xe, ye = ds.X1 + 0.05, 7.10
        self.put("band_front", box(ds.WALL_X - out, xe, -out, 0.0, z0, z1), "frame")
        self.put("band_side", box(ds.WALL_X - out, ds.WALL_X, 0.0, ye, z0, z1), "frame")
        if lod == 3:
            for x in (-28.0, ds.DOOR_X, -15.2):
                self.put("word", box(-1.5, 1.5, -out - 0.05, -out, 4.0, 4.5), "p6", (x, 0.0))
            self.put("word", box(-1.5, 1.5, -out - 0.05, -out, 4.0, 4.5), "p6", (ds.WALL_X, 3.6), -90.0)
            self.awnings()
            self.blade()
            return
        for k, z in enumerate((z0 + 0.05, z1 - 0.09)):
            self.put(f"tube_front{k}", box(ds.WALL_X - out - 0.05, xe, -out - 0.05, -out, z, z + 0.04), "p7")
            self.put(f"tube_side{k}", box(ds.WALL_X - out - 0.05, ds.WALL_X - out, -out, ye, z, z + 0.04), "p7")
        zc = (z0 + z1) / 2
        self.text("n", "DINER", (ds.DOOR_X, -out, zc), 0.0, "p6")
        self.text("s", "COFFEE", (-15.2, -out, zc), 0.0, "p6", pitch=0.62, scale=0.85)
        self.text("n", "DINER", (ds.WALL_X - out, 3.6, zc), -90.0, "p6")
        self.awnings()
        self.blade()
        # The door's canopy, with a tube round its edge.
        self.put("canopy", box(-1.9, 1.9, -0.85, 0.0, 3.57, 3.67), "p11", (ds.DOOR_X, 0.0))
        self.put("canopy_tube", box(-1.92, 1.92, -0.89, -0.83, 3.60, 3.64), "p6", (ds.DOOR_X, 0.0))
        # Frames, and the glass in them.
        for s in ds.SHOPFRONTS:
            at, h = ((ds.WALL_X + s["u"], 0.0), 0.0) if s["wall"] == 0 else ((ds.WALL_X, ds.SIDE_BAY), -90.0)
            hw, lo, w = s["width"] / 2, s["sill"], int(s["width"] * 100)
            tag = f"{w}_{int(lo * 100)}"
            self.put(f"head{tag}", box(-hw, hw, -0.04, 0.11, ds.HEAD - 0.07, ds.HEAD), "p11", at, h)
            door = "door" in s
            posts = [-hw + 0.035, hw - 0.035] + ([-ds.DOOR_W / 2 - 0.035, ds.DOOR_W / 2 + 0.035] if door else
                                                 [-hw / 3, hw / 3])
            for p in posts:
                self.put(f"mullion{int(lo * 100)}", box(-0.035, 0.035, -0.04, 0.11, lo, ds.HEAD - 0.05), "p11",
                         ds.turn((p, 0.0), h, at), h)
            if door:
                self.put("transom", box(-hw, hw, -0.04, 0.11, ds.DOOR_H, ds.DOOR_H + 0.07), "p11", at, h)
                for sx in (-1, 1):
                    self.put("kickplate", box(-0.6, 0.6, -0.02, 0.09, 0.0, 0.35), "p11", (at[0] + sx * 1.4, 0.0))
                    self.put("sidelight", box(-0.6, 0.6, 0.03, 0.045, 0.35, ds.DOOR_H), "glass", (at[0] + sx * 1.4, 0.0))
                    # The two leaves, standing open into the room.
                    x = at[0] + sx * ds.DOOR_W / 2
                    self.put("leaf_glass", box(-0.006, 0.006, 0.14, 0.86, 0.22, 2.90), "glass", (x, 0.0))
                    for k, (a, b, c, d) in enumerate(((0.12, 0.90, 0.0, 0.22), (0.12, 0.90, 2.88, 2.97),
                                                      (0.12, 0.18, 0.0, 2.97), (0.84, 0.90, 0.0, 2.97))):
                        self.put(f"leaf{k}", box(-0.022, 0.022, a, b, c, d), "p11", (x, 0.0))
                self.put("fanlight", box(-hw, hw, 0.03, 0.045, ds.DOOR_H + 0.05, ds.HEAD - 0.05), "glass", at, h)
            else:
                self.put(f"sill{tag}", box(-hw, hw, -0.09, 0.13, lo, lo + 0.06), "p11", at, h)
                self.put(f"glass{w}", box(-hw, hw, 0.03, 0.045, lo + 0.05, ds.HEAD - 0.05), "glass", at, h)
        if lod == 2:
            return
        # A streamlined skirting of red enamel and steel under the windows.
        runs = [((ds.WALL_X - 0.10, ds.DOOR_X - 2.0), 0), ((ds.DOOR_X + 2.0, xe), 0), ((0.0, ye), 3)]
        for (a, b), wall in runs:
            for k, (za, zb, o, mat) in enumerate(((0.0, 0.12, 0.09, "p11"), (0.12, 0.42, 0.075, "p9"), (0.42, 0.48, 0.09, "p11"))):
                e = box(a, b, -o, 0.0, za, zb) if wall == 0 else box(ds.WALL_X - o, ds.WALL_X, a, b, za, zb)
                self.put(f"skirt{k}_{int(round(abs(a) * 10))}", e, mat)

    def awnings(self):
        """Striped canvas over the windows: in the awning's own axes x is out from the wall."""
        prof = [(0.0, 3.60), (1.38, 2.86), (1.38, 2.66), (1.41, 2.66), (1.41, 2.90), (0.0, 3.66)]
        bays = [((x, 0.0), -90.0, 2.15) for k, x in enumerate(ds.FRONT_BAYS) if k != 1] + [((ds.WALL_X, ds.SIDE_BAY), 180.0, 2.25)]
        for at, h, half in bays:
            if self.lod == 3:
                self.put(f"awning{int(half * 100)}", upright(prof[:2] + prof[-2:], -half, half), "p9", at, h)
                continue
            n = 9
            w = 2 * half / n
            for k in range(n):
                mat = "p9" if k % 2 == 0 else "p10"
                self.put(f"stripe{int(half * 100)}_{mat}", upright(prof, -w / 2, w / 2), mat,
                         ds.turn((0.0, -half + (k + 0.5) * w), h, at), h)

    def blade(self):
        """The sign across the corner, facing the junction, so that both streets read it at a slant."""
        at, h, lod = ds.turn((0.0, -0.62), -45.0, (ds.WALL_X, 0.0)), -45.0, self.lod
        z0, z1 = 4.95, 9.10
        self.put("blade", box(-0.46, 0.46, -0.10, 0.10, z0, z1), "frame", at, h)
        if lod == 3:
            self.put("blade_word", box(-0.24, 0.24, -0.15, 0.0, z0 + 0.3, z1 - 0.3), "p6", at, h)
            return
        self.put("blade_cap", f"cyl(0.46, 0.20, segs={(20, 10, 6)[lod]}, axis=y, at=(0,0,{f(z1)}))", "p9", at, h)
        for k, x in enumerate((-0.48, 0.44)):
            self.put(f"blade_edge{k}", box(x, x + 0.04, -0.13, -0.05, z0, z1), "p7", at, h)
        if lod < 2:
            for z in (z0 + 0.4, z1 - 0.5):
                self.put("blade_arm", box(-0.05, 0.05, 0.05, 0.75, 0.0, 0.10), "p11", (*at, z), h)
        self.text("n", "DINER", (*ds.turn((0.0, -0.10), h, at), (z0 + z1) / 2), h, "p6", pitch=0.78, stack=True)

    # -- the terrace ------------------------------------------------------------------------------------
    def diner_terrace(self):
        lod = self.lod
        if lod == 3:
            for k, (x, y) in enumerate(ds.PARASOLS):
                self.put(f"parasol{k % 2}", cone(1.25, 0.05, 2.15, 2.66, 4), ("p9", "p10")[k % 2], (x, y))
            for x, y in ds.CAFE[::2]:
                self.put("cafe", box(-0.8, 1.6, -0.2, 0.2, 0.40, 0.74), "p11", (x, y))
            return
        for x, y in ds.CAFE:
            self.round_table(x, y, 0.30, "p11", "p11")
            self.chair(x - ds.CAFE_OFF, y, -90.0, "p9", "p11")
            self.chair(x + ds.CAFE_OFF, y, 90.0, "p9", "p11")
        for k, (x, y) in enumerate(ds.PARASOLS):
            segs = (8, 8, 6)[lod]
            mat = ("p9", "p10")[k % 2]
            self.round_table(x, y, 0.42, "p11", "p11")
            self.put(f"parasol_{mat}", cone(1.28, 0.05, 2.18, 2.66, segs), mat, (x, y))
            self.put("pole", box(-0.022, 0.022, -0.022, 0.022, 0.7, 2.75), "p11", (x, y))
            if lod == 0:
                other = ("p10", "p9")[k % 2]
                self.put(f"valance_{other}", cone(1.29, 1.27, 2.10, 2.18, segs), other, (x, y))
            for h in (0.0, 90.0, 180.0, 270.0):
                self.chair(*ds.turn((-ds.PARASOL_OFF, 0.0), h, (x, y)), h - 90.0, "p9", "p11")
        hx, hy, z = ds.PLANTER
        for x, y in ds.PLANTERS:
            self.put("planter", box(-hx, hx, -hy, hy, 0.0, z), "frame", (x, y))
            if lod == 2:
                self.put("hedge", box(-hx + 0.03, hx - 0.03, -hy + 0.03, hy - 0.03, z, z + 0.4), "p12", (x, y))
                continue
            n = 5 if lod == 0 else 3
            for k in range(n):
                p = (x, y - hy + (k + 0.5) * 2 * hy / n)
                r = 0.21 if lod == 0 else 0.26
                self.put("bush", cone(r * 0.75, r, z - 0.05, z + 0.20, 7) + f" | add(cone({f(r)}, 0.06, 0.24, segs=7, z0={f(z + 0.195)}))",
                         "p12", p, 40.0 * k)


if __name__ == "__main__":
    fbr.run(ds.MODULES, "diner", Diner, {},
            dict(note="Modelled in Forma. Placement is world/diners.bin (diners.py); modules are matched by name.",
                 axes="glTF Y-up; module-local (x, y, z up) = (x, -z, y) of glTF; origin tools/diner_shapes.py's AT",
                 color=list(COL_STONE), iron=list(COL_IRON), frame=list(COL_ENAMEL), palette=[list(c) for c in PALETTE]),
            "tools/forma_diner.py", bands=LOD_BANDS)
