"""
forma_marina.py  --  the marinas' docks and boats, modelled in Forma at four LODs.

    python3 forma_marina.py [--jobs 6] [--types yacht]        writes assets/models/marina/

riverwalk_shapes.py has the dimensions, riverwalk.py moors them. z = 0 is the water; a boat's x runs toward its bow, a
dock's out from the quay. As on the riverwalk, each says itself what of it is solid and where one can sit.

p0 is a boat's own colour, one of ACCENTS.
"""

import functools
import hashlib
import math
import os
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma_bridges as fbr  # noqa: E402
import forma_kit as kit  # noqa: E402
import riverwalk_shapes as rs  # noqa: E402
from forma_bridges import upright  # noqa: E402
from forma_riverwalk import Piece, _ccw  # noqa: E402

PALETTE = [
    (0.60, 0.10, 0.08, 0.0),     # p0 the boat's colour (replaced by the instance's)
    (0.60, 0.10, 0.08, 0.0),     # p1 likewise
    (0.05, 0.05, 0.06, 0.0),     # p2 black: boot-top, tyres, instruments
    (0.90, 0.90, 0.87, 0.0),     # p3 white hulls
    (0.72, 0.74, 0.76, 0.0),     # p4 polished steel
    (0.36, 0.13, 0.05, 0.0),     # p5 varnished mahogany
    (0.55, 0.38, 0.22, 0.0),     # p6 teak
    (1.00, 0.84, 0.58, 1.2),     # p7 lamps
    (0.09, 0.13, 0.17, 0.0),     # p8 tinted windows
    (0.88, 0.85, 0.76, 0.0),     # p9 canvas, sails furled
    (0.06, 0.12, 0.26, 0.0),     # p10 navy
    (0.52, 0.52, 0.50, 0.0),     # p11 the docks' concrete
    (0.16, 0.34, 0.12, 0.0),     # p12 planting
    (0.90, 0.36, 0.08, 0.0),     # p13 orange: buoys
    (0.70, 0.60, 0.42, 0.0),     # p14 rope, cushions
    (0.88, 0.66, 0.40, 0.75),    # p15 a lit cabin
]
ACCENTS = [(0.50, 0.07, 0.06), (0.06, 0.16, 0.34), (0.05, 0.27, 0.18), (0.75, 0.48, 0.08),
           (0.10, 0.36, 0.40), (0.62, 0.62, 0.60), (0.72, 0.26, 0.08), (0.09, 0.10, 0.12)]
assert len(ACCENTS) == rs.ACCENTS
LOD_BANDS = [30.0, 90.0, 280.0]
kit.materials(PALETTE)
_FOLDER = tempfile.TemporaryDirectory(prefix="hulls")
SKINS = _FOLDER.name


def skin(rings):
    """The solid between rings of points, each (x, y, z) and as many in each, wound the same way seen from the stern. Forma's own
    loft takes 24 points evenly along each ring instead of those given, which tears a hull whose sections change shape."""
    n, tris = len(rings[0]), []
    for a, b in zip(range(len(rings) - 1), range(1, len(rings))):
        for k in range(n):
            q = (k + 1) % n
            tris += [(a * n + k, b * n + k, b * n + q), (a * n + k, b * n + q, a * n + q)]
    last = (len(rings) - 1) * n
    for k in range(1, n - 1):
        tris += [(0, k, k + 1), (last, last + k + 1, last + k)]
    pts = [p for r in rings for p in r]
    # Outward, whichever way the rings went.
    six = sum(pts[i][0] * (pts[j][1] * pts[k][2] - pts[j][2] * pts[k][1]) - pts[i][1] * (pts[j][0] * pts[k][2] - pts[j][2] * pts[k][0])
              + pts[i][2] * (pts[j][0] * pts[k][1] - pts[j][1] * pts[k][0]) for i, j, k in tris)
    if six < 0:
        tris = [(i, k, j) for i, j, k in tris]
    text = "".join(f"v {x:.4f} {y:.4f} {z:.4f}\n" for x, y, z in pts) + "".join(f"f {i + 1} {j + 1} {k + 1}\n" for i, j, k in tris)
    path = os.path.join(SKINS, hashlib.sha1(text.encode()).hexdigest()[:16] + ".obj")
    with open(path, "w") as fh:
        fh.write(text)
    return f'load("{path}")'


class Marina(Piece):
    def __init__(self, name, lod):
        super().__init__(name, lod)
        getattr(self, name)()

    # -- the docks ----------------------------------------------------------------------------------
    def deck(self, L, W, cleats):
        z = rs.DOCK_Z
        self.solid(0.0, L, -W / 2, W / 2, -1.5, z)
        self.flat("p11", 0.05, L - 0.05, -W / 2 + 0.08, W / 2 - 0.08, -0.45, z - 0.12)
        if self.lod == 0:
            n = round(L / 0.5)
            for k in range(n):
                self.bx("p6", L * k / n + 0.012, L * (k + 1) / n - 0.012, -W / 2, W / 2, z - 0.05, z)
            self.flat("p11", 0.0, L, -W / 2 + 0.03, W / 2 - 0.03, z - 0.12, z - 0.03)
        else:
            self.flat("p6", 0.0, L, -W / 2, W / 2, z - 0.12, z)
        if self.lod < 2:
            for s in (-1, 1):
                self.flat("p2", 0.0, L, *sorted((s * W / 2, s * (W / 2 + 0.05))), z - 0.2, z - 0.06)
                for x in cleats:
                    self.bx("p4", x - 0.13, x + 0.13, s * (W / 2 - 0.14) - 0.03, s * (W / 2 - 0.14) + 0.03, z + 0.05, z + 0.09)
                    self.bx("p4", x - 0.05, x + 0.05, s * (W / 2 - 0.14) - 0.025, s * (W / 2 - 0.14) + 0.025, z, z + 0.05)

    def dock(self):
        self.deck(rs.DOCK, rs.DOCK_W, (1.0, 5.0))

    def head(self):
        self.deck(rs.DOCK, 3.2, (1.0, 5.0))

    def finger(self):
        self.deck(rs.FINGER, rs.FINGER_W, (2.0, 6.5))

    def pile(self):
        self.solid(-0.17, 0.17, -0.17, 0.17, -5.0, 2.0)
        self.cy("p6", 0.17, 0.0, 0.0, -6.5, 1.95, (10, 6, 5, 4)[self.lod])
        self.cy("p3", 0.20, 0.0, 0.0, 1.95, 2.2, (10, 6, 5, 4)[self.lod], r1=0.03)

    # -- hulls --------------------------------------------------------------------------------------
    def hull(self, mat, L, B, free, bow, draught=0.45, stern=0.88, flare=0.80, stripe="p0"):
        """L long with its middle at x = 0: `free` m of freeboard aft and `bow` at the stem; `stripe`: its rubbing strake."""
        if self.lod == 3:
            pts = [(-L / 2, -B * stern / 2), (L * 0.15, -B / 2), (L / 2, 0.0), (L * 0.15, B / 2), (-L / 2, B * stern / 2)]
            from forma_buildings import plist
            self.put("hull3", f"extrude2d({plist(pts)}, -0.2, {free:.3f})", mat, (0.0, 0.0, 0.0))
            return
        self.beam = lambda x: B / 2 * (stern + (1.0 - stern) * math.sin(math.pi * (x / L + 0.5)) if x < 0 else 1.0 - 0.96 * (2.0 * x / L) ** 2.4)
        n = (14, 9, 4)[self.lod]
        rings, rub = [], []
        for k in range(n + 1):
            q = k / n
            x = L * (q - 0.5)
            top, h = self.beam(x), free + (bow - free) * max(0.0, (q - 0.3) / 0.7) ** 1.8
            d = -draught * (1.0 - 0.9 * max(0.0, (q - 0.6) / 0.4) ** 1.5)
            low, mid, at = top * flare * 0.72, top * (flare + (1 - flare) * 0.5), d + 0.55 * (h - d)
            rings.append([(x, y, z) for y, z in ((-low, d), (low, d), (mid, at), (top, h), (-top, h), (-mid, at))])
            x, out = (L + 0.05) * (q - 0.5), top + 0.025
            rub.append([(x, y, z) for y, z in ((-out, h - 0.25), (out, h - 0.25), (out, h - 0.13), (-out, h - 0.13))])
        self.put(f"hull{self.lod}", skin(rings), mat)
        if stripe:
            self.put(f"rub{self.lod}", skin(rub), stripe)

    def side(self, pts, w, mat, key, y=0.0):
        """A profile in (x, z), w across."""
        self.put(f"{key}{self.lod}", upright(pts if _ccw(pts) else pts[::-1], -w / 2, w / 2), mat, (0.0, y, 0.0))

    def rails(self, pts, h, mat="p4"):
        """Stanchions and a wire round the foredeck."""
        if self.lod >= 2:
            return
        for (x0, y0, z0), (x1, y1, z1) in zip(pts, pts[1:]):
            self.put(f"wire_{kit._n(x0)}_{kit._n(y0)}", f"tube([({x0:.3f},{y0:.3f},{z0 + h:.3f}), ({x1:.3f},{y1:.3f},{z1 + h:.3f})], r=0.014)", mat)
        for x, y, z in pts:
            self.cy(mat, 0.014, x, y, z - 0.05, z + h, 5)

    def fenders(self, xs, z):
        if self.lod < 2:
            for x in xs:
                for s in (-1, 1):
                    self.cy("p3", 0.09, x, s * (self.beam(x) + 0.05), z - 0.55, z - 0.05, 7)

    # -- boats --------------------------------------------------------------------------------------
    def cruiser(self):
        L, B = rs.BOATS["cruiser"]
        self.hull("p3", L, B, 1.0, 1.55, 0.6)
        self.solid(-L / 2, L * 0.28, -B / 2, B / 2, -0.5, 0.8)
        self.solid(L * 0.28, L * 0.44, -B / 4, B / 4, -0.5, 1.3)
        # Cockpit aft, the cabin with its raked screens, a flying bridge over it.
        self.flat("p6", -L / 2 + 0.15, -2.2, -B / 2 + 0.2, B / 2 - 0.2, 0.9, 1.06)
        self.side([(-2.2, 0.9), (2.5, 1.12), (1.6, 1.72), (0.7, 2.45), (-2.5, 2.45)], B * 0.72, "p3", "cabin")
        self.solid(-2.3, 1.3, -B * 0.36, B * 0.36, 0.8, 2.45)
        self.side([(-2.0, 1.60), (1.55, 1.66), (0.84, 2.28), (-2.2, 2.28)], B * 0.72 + 0.05, "p8", "glass_side")
        if self.lod < 3:
            self.side([(0.76, 2.42), (1.60, 1.76), (1.66, 1.79), (0.82, 2.46)], B * 0.62, "p8", "screen")
            self.side([(-3.4, 2.45), (0.6, 2.45), (0.4, 2.62), (-3.4, 2.58)], B * 0.78, "p3", "fly")
            for s in (-1, 1):
                self.bx("p4", -3.3, -3.24, s * B * 0.35 - 0.03, s * B * 0.35 + 0.03, 1.0, 2.5)
            self.bx("p14", -1.6, -0.9, -0.9, 0.9, 2.6, 2.95)
            self.side([(0.0, 2.6), (0.35, 2.6), (0.12, 3.05), (0.05, 3.05)], 1.7, "p8", "flyscreen")
        if self.lod < 2:
            self.side([(-2.5, 2.55), (-2.1, 2.55), (-2.3, 3.7), (-2.6, 3.7)], 0.25, "p3", "arch")
            self.cy("p3", 0.3, -2.45, 0.0, 3.7, 3.9, 10)
            self.bx("p14", -L / 2 + 0.3, -L / 2 + 0.9, -1.1, 1.1, 1.06, 1.45)
        self.rails([(1.6, -1.45, 1.2), (3.2, -1.05, 1.32), (4.6, -0.42, 1.48), (5.05, 0.0, 1.52), (4.6, 0.42, 1.48), (3.2, 1.05, 1.32), (1.6, 1.45, 1.2)], 0.55)
        self.fenders((-2.6, 0.6), 0.85)

    def yacht(self):
        L, B = rs.BOATS["yacht"]
        self.hull("p3", L, B, 0.95, 1.3, 0.55, stern=0.72)
        self.solid(-L / 2, L * 0.28, -B / 2, B / 2, -0.5, 0.8)
        self.solid(L * 0.28, L * 0.44, -B / 4, B / 4, -0.5, 1.15)
        if self.lod < 3:
            self.flat("p6", -L / 2 + 0.2, -1.9, -0.95, 0.95, 0.9, 1.0)
        self.side([(-1.9, 0.9), (2.9, 1.1), (2.2, 1.42), (-1.9, 1.62)], 1.9, "p3", "cabin")
        self.solid(-1.9, 2.6, -0.95, 0.95, 0.8, 1.6)
        self.side([(-1.5, 1.22), (1.7, 1.24), (1.6, 1.38), (-1.5, 1.48)], 1.94, "p8", "ports")
        top = 13.2
        self.put(f"mast{self.lod}", f"cyl(0.075, {top - 1.4:.2f}, segs={(8, 6, 4, 4)[self.lod]}, z0=1.4)", "p4", (0.8, 0.0, 0.0))
        self.solid(0.72, 0.88, -0.08, 0.08, 1.4, top)
        # The mainsail furled on its boom, under a cover of the boat's colour.
        self.bx("p4", -3.4, 0.75, -0.05, 0.05, 2.35, 2.45)
        self.bx("p0", -3.3, 0.65, -0.13, 0.13, 2.45, 2.75)
        if self.lod == 3:
            return
        self.bx("p4", 0.78, 0.82, -0.95, 0.95, 7.2, 7.26)
        self.side([(-3.1, 1.75), (-1.7, 1.75), (-1.9, 2.3), (-2.9, 2.3)], 1.7, "p0", "hood")
        if self.lod < 2:
            r = 0.012 if self.lod == 0 else 0.018
            wires = [((4.85, 0, 1.35), (0.85, 0, 12.9)), ((-4.8, 0, 1.0), (0.75, 0, 13.1))]
            for s in (-1, 1):
                wires += [((0.6, s * 1.5, 1.0), (0.8, s * 0.95, 7.23)), ((0.8, s * 0.95, 7.23), (0.8, s * 0.05, 12.8))]
            for k, (a, b) in enumerate(wires):
                self.put(f"stay{k}", f"tube([({a[0]},{a[1]},{a[2]}), ({b[0]},{b[1]},{b[2]})], r={r})", "p4")
            self.put("jib", "tube([(4.75,0,1.6), (1.2,0,11.9)], r=0.07)", "p9")
            self.put("wheel", "torus(0.42, 0.02) | rot(0,90,0)", "p4", (-3.7, 0.0, 1.55))
        self.rails([(1.6, -1.38, 1.0), (3.2, -0.95, 1.12), (4.7, -0.3, 1.25), (4.7, 0.3, 1.25), (3.2, 0.95, 1.12), (1.6, 1.38, 1.0)], 0.55)
        self.fenders((-2.2, 0.4), 0.8)

    def runabout(self):
        """Mahogany, varnished, with a chrome-framed screen."""
        L, B = rs.BOATS["runabout"]
        self.hull("p5", L, B, 0.72, 0.95, 0.3, stern=0.80, stripe="p4")
        self.solid(-L / 2, L * 0.3, -B / 2, B / 2, -0.3, 0.72)
        self.side([(0.4, 0.70), (3.0, 0.86), (2.2, 0.98), (0.4, 0.90)], 1.35, "p5", "foredeck")
        self.flat("p2", -1.9, 0.3, -0.82, 0.82, 0.60, 0.735)
        for x in (-0.55, -1.6):
            self.bx("p14", x - 0.28, x + 0.28, -0.78, 0.78, 0.70, 0.88)
            self.bx("p14", x - 0.38, x - 0.26, -0.78, 0.78, 0.72, 1.15)
            for y in (-0.4, 0.4):
                self.seat(x, y, 0.88, 0.0)
        if self.lod < 3:
            self.side([(0.42, 0.9), (0.48, 0.9), (0.20, 1.28), (0.14, 1.28)], 1.5, "p8", "screen")
        if self.lod < 2:
            self.side([(0.14, 1.27), (0.21, 1.27), (0.20, 1.32), (0.13, 1.32)], 1.55, "p4", "screentop")
            for y in (-0.5, 0.0, 0.5):
                self.bx("p6", 0.6, 2.4, y - 0.01, y + 0.01, 0.90, 1.0)
            self.bx("p4", 2.7, 2.95, -0.04, 0.04, 0.9, 1.02)

    def launch(self):
        """An electric launch: a fringed canopy over two facing benches."""
        L, B = rs.BOATS["launch"]
        self.hull("p10", L, B, 0.68, 1.05, 0.35, stern=0.7, stripe="p6")
        self.solid(-L / 2, L * 0.42, -B / 2 + 0.05, B / 2 - 0.05, -0.4, 0.42)
        self.flat("p6", -2.9, 2.0, -0.95, 0.95, 0.60, 0.71)
        for s in (-1, 1):
            self.solid(-2.8, 1.9, *sorted((s * 1.0, s * 0.55)), 0.42, 0.95)
            self.flat("p14", -2.8, 1.9, *sorted((s * 1.0, s * 0.55)), 0.70, 0.95)
            for x in (-2.3, -1.4, -0.5, 0.4, 1.3):
                self.seat(x, s * 0.76, 0.95, -90.0 * s)
        for x in (-2.9, -0.45, 2.0):
            for s in (-1, 1):
                if self.lod < 3:
                    self.bx("p4", x - 0.025, x + 0.025, s * 1.05 - 0.025, s * 1.05 + 0.025, 0.6, 2.55)
        self.flat("p0", -3.1, 2.2, -1.2, 1.2, 2.55, 2.66)
        self.flat("p9", -2.8, 1.9, -0.8, 0.8, 2.66, 2.74)
        if self.lod < 2:
            for s in (-1, 1):
                self.flat("p9", -3.1, 2.2, *sorted((s * 1.2, s * 1.18)), 2.42, 2.55)
            self.flat("p7", -2.0, 1.2, -0.04, 0.04, 2.5, 2.55)
            self.put("wheel", "torus(0.24, 0.018) | rot(0,65,0)", "p6", (2.35, 0.0, 1.15))

    def rowboat(self):
        L, B = rs.BOATS["rowboat"]
        self.hull("p0", L, B, 0.42, 0.62, 0.15, stern=0.66, stripe="p5")
        self.solid(-L / 2, L * 0.4, -B / 2, B / 2, -0.2, 0.42)
        self.bx("p6", -1.5, 1.0, -0.5, 0.5, 0.40, 0.435)
        if self.lod < 3:
            for x in (-1.2, -0.1, 0.8):
                self.bx("p5", x - 0.12, x + 0.12, -0.56, 0.56, 0.43, 0.50)
        if self.lod < 2:
            for s in (-1, 1):
                self.put(f"oar{s}".replace("-", "m"), f"tube([(-1.6,{0.3 * s},0.53), (1.2,{0.35 * s},0.53)], r=0.022)", "p6")

    def taxi(self):
        """The water taxi: a long glazed saloon, its skipper at the front of it."""
        L, B = rs.BOATS["taxi"]
        self.hull("p3", L, B, 0.85, 1.35, 0.5, stern=0.9)
        self.solid(-L / 2, L * 0.36, -B / 2, B / 2, -0.5, 0.84)
        self.flat("p6", -L / 2 + 0.2, 2.6, -B / 2 + 0.25, B / 2 - 0.25, 0.74, 0.88)
        self.solid(-4.2, 3.6, -1.6, 1.6, 0.8, 2.95)
        # Waist-high sides, glass over them that one sees through, benches in rows and a lit strip along the ceiling.
        for s in (-1, 1):
            self.flat("p3", -4.2, 3.6, *sorted((s * 1.60, s * 1.52)), 0.85, 1.50)
            self.flat("p0", -4.2, 3.6, *sorted((s * 1.63, s * 1.52)), 1.50, 1.57)
            for k in range((7, 7, 4, 2)[self.lod]):
                x = -4.15 + 7.7 * k / ((7, 7, 4, 2)[self.lod] - 1)
                self.bx("p3", x - 0.05, x + 0.05, s * 1.56 - 0.05, s * 1.56 + 0.05, 1.5, 2.75)
        if self.lod == 3:
            self.flat("p14", -3.8, 1.6, -1.45, 1.45, 0.85, 1.5)
        else:
            for x in rs.TAXI_ROWS:
                for s in (-1, 1):
                    self.bx("p14", x - 0.24, x + 0.24, *sorted((s * 1.46, s * 0.42)), 1.18, 1.33)
                    self.bx("p6", x - 0.32, x - 0.24, *sorted((s * 1.46, s * 0.42)), 1.18, 1.85)
                    if self.lod < 2:
                        self.bx("p4", x - 0.2, x + 0.2, *sorted((s * 1.0, s * 0.94)), 0.88, 1.18)
            self.flat("p7", -3.8, 3.2, -0.07, 0.07, 2.66, 2.72)
            self.flat("p15", -4.1, 3.5, -1.5, 1.5, 2.70, 2.73)
        if self.lod < 2:
            self.sb("p6", 3.15, 3.45, -0.55, 0.55, 0.88, 1.75)
            self.put("wheel", "torus(0.26, 0.018) | rot(0,70,0)", "p2", (3.08, 0.0, 1.72))
        self.side([(-4.6, 2.72), (4.1, 2.72), (3.7, 2.95), (-4.4, 2.95)], 3.5, "p0", "roof")
        if self.lod < 3:
            self.text("TAXI", (-0.3, -1.76, 2.83), "p7", height=0.2, deep=0.02)
        self.rails([(3.8, -1.5, 1.05), (5.4, -0.9, 1.2), (6.5, -0.2, 1.32), (6.5, 0.2, 1.32), (5.4, 0.9, 1.2), (3.8, 1.5, 1.05)], 0.6)
        self.fenders((-4.0, 0.0, 3.0), 0.8)

    def houseboat(self):
        """Somebody's home: a timber house on a barge, with a garden on its roof."""
        L, B = rs.BOATS["houseboat"]
        self.hull("p2", L, B, 0.8, 1.15, 0.5, stern=0.92, flare=0.95, stripe="p6")
        self.solid(-L / 2, L * 0.4, -B / 2, B / 2, -0.5, 0.82)
        self.flat("p6", -L / 2 + 0.2, 3.8, -B / 2 + 0.25, B / 2 - 0.25, 0.7, 0.85)
        self.flat("p6", 3.8, 5.4, -1.2, 1.2, 0.7, 0.93)
        self.sb("p0", -5.2, 3.6, -1.65, 1.65, 0.8, 3.0)
        self.flat("p9", -5.5, 4.0, -1.9, 1.9, 3.0, 3.14)
        for s in (-1, 1):
            for x in (-4.0, -1.9, 0.2, 2.3):
                self.bx("p15", x - 0.55, x + 0.55, *sorted((s * 1.63, s * 1.68)), 1.55, 2.6)
                if self.lod < 2:
                    self.bx("p3", x - 0.65, x + 0.65, *sorted((s * 1.63, s * 1.72)), 1.45, 1.55)
                    self.bx("p3", x - 0.03, x + 0.03, *sorted((s * 1.63, s * 1.70)), 1.55, 2.6)
        if self.lod < 3:
            self.bx("p5", 3.58, 3.64, -0.45, 0.45, 0.85, 2.75)
            for x in (-4.4, -2.2, 0.0, 2.2):
                self.bx("p5", x - 0.8, x + 0.8, -1.3, -0.7, 3.14, 3.45)
                self.shrub(x - 0.35, -1.0, 3.4, 0.3, 0.6)
                self.shrub(x + 0.35, -1.0, 3.4, 0.28, 0.45)
            self.cy("p2", 0.09, -3.2, 0.9, 3.1, 4.1, 6)
        self.table(4.7, 0.0, 0.93, (90.0, 270.0), "p5", "p4", "p6")
        self.fenders((-4.0, 0.0, 4.0), 0.8)


@functools.lru_cache(maxsize=None)
def piece(name):
    """The model at its finest, for what it says of itself."""
    return Marina(name, 0)


if __name__ == "__main__":
    fbr.run(rs.MARINA, "marina", Marina, {},
            dict(note="Modelled in Forma. Placement is world/marina.bin (riverwalk.py); modules are matched by name.",
                 axes="glTF Y-up; module-local (x, y, z up) = (x, -z, y) of glTF; origin and axes: tools/riverwalk_shapes.py",
                 color=[0.86, 0.80, 0.68], iron=[0.12, 0.13, 0.14], palette=[list(c) for c in PALETTE], accents=[list(c) for c in ACCENTS]),
            "tools/forma_marina.py", bands=LOD_BANDS)
