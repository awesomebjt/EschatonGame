"""
forma_props.py  --  the parks' props, modelled in Forma at four LODs.

    python3 forma_props.py [--jobs 6]        writes assets/models/props/

prop_shapes.py has each prop's size and collision; paths.py places them (world/props.bin). The benches
are wooden slats on two cast-iron sides with armrests; the rest is the clearings'.

    LOD0   to 25 m    every slat, legs, armrests and the iron's foot bars
    LOD1   to 80 m    seat and back as single boards, the sides as legs and an arm
    LOD2   to 250 m   seat, back and two side blocks
    LOD3   beyond     a seat block and a back (the engine stops drawing benches at 600 m)

glb conventions and the command line are forma_bridges.py's. Materials: `iron` the sides, `frame`
the wood (index.json's frame colour), `trim` unused.
"""

import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma_bridges as fbr  # noqa: E402
import forma_buildings as fb  # noqa: E402
import prop_shapes as ps  # noqa: E402
from forma_bridges import box  # noqa: E402

COL_STONE = (0.80, 0.79, 0.76)      # unused by the bench; the module renderer wants one
COL_IRON = (0.11, 0.12, 0.12)       # cast iron, painted black
COL_WOOD = (0.52, 0.35, 0.20)       # oiled hardwood: brown reads against the grass, green wouldn't
LOD_BANDS = [25.0, 80.0, 250.0]
PALETTE = [(0.33, 0.25, 0.18), (0.71, 0.56, 0.38), (0.47, 0.48, 0.46), (0.36, 0.38, 0.35), (0.10, 0.09, 0.09),      # bark, cut wood, stone, moss, ash
           (0.20, 0.38, 0.12), (0.93, 0.92, 0.88), (0.93, 0.76, 0.20), (0.55, 0.36, 0.78), (0.84, 0.30, 0.34)]      # stalks, and four flowers
fb.MATERIALS = fb.MATERIALS[:5] + [(f"p{k}", c, 0.8) for k, c in enumerate(PALETTE)]
fb.MAT_INDEX = {name: i for i, (name, _, _) in enumerate(fb.MATERIALS)}


class Props(fbr.Module):
    def bench(self):
        lod, h = self.lod, ps.BENCH_HALF
        z, d = ps.SEAT_Z, ps.SEAT_DEPTH
        b0, b1 = ps.BACK_Y
        if lod == 3:
            self.solid("seat", box(-h, h, 0.0, d, 0.0, z), mat="frame")
            self.solid("back", box(-h, h, b0, b1, z, ps.BACK_TOP), mat="frame")
            return
        sides = [(-h + 0.07, 0.0, 0.0), (h - 0.07, 0.0, 0.0)]
        if lod == 2:
            self.solid("seat", box(-h + 0.12, h - 0.12, 0.0, d, z - 0.06, z), mat="frame")
            self.solid("back", box(-h + 0.12, h - 0.12, b0, b1, z + 0.08, ps.BACK_TOP), mat="frame")
            self.solid("side", box(-0.05, 0.05, 0.0, ps.FOOT, 0.0, ps.ARM_Z), sides, mat="iron")
            return
        # The iron sides: a leg at the front, one at the back rising into the backrest's post, a rail
        # under the seat and an armrest.
        self.solid("leg_front", box(-0.03, 0.03, 0.03, 0.09, 0.0, ps.ARM_Z), sides, mat="iron")
        self.solid("leg_back", box(-0.03, 0.03, b0, b1, 0.0, ps.BACK_TOP), sides, mat="iron")
        self.solid("arm", box(-0.035, 0.035, -0.02, b0 + 0.02, ps.ARM_Z - 0.045, ps.ARM_Z), sides, mat="iron")
        if lod == 1:
            self.solid("seat", box(-h + 0.04, h - 0.04, 0.0, d, z - 0.04, z), mat="frame")
            self.solid("back", box(-h + 0.04, h - 0.04, b0 - 0.03, b0, z + 0.1, ps.BACK_TOP), mat="frame")
            return
        self.solid("rail", box(-0.03, 0.03, 0.0, b1, z - 0.09, z - 0.04), sides, mat="iron")
        self.solid("foot", box(-0.04, 0.04, -0.02, ps.FOOT, 0.0, 0.035), sides, mat="iron")
        # Five seat slats and three in the back, a finger's gap between.
        n, gap = 5, 0.016
        w = (d - gap * (n - 1)) / n
        for k in range(n):
            y = k * (w + gap)
            self.solid(f"slat{k}", box(-h, h, y, y + w, z - 0.035, z), mat="frame")
        for k, (z0, z1) in enumerate(((z + 0.10, z + 0.18), (z + 0.21, z + 0.29), (z + 0.32, ps.BACK_TOP))):
            self.solid(f"board{k}", box(-h, h, b0 - 0.03, b0, z0, z1), mat="frame")

    def log(self):
        h, r = ps.LOG_HALF, ps.LOG_R
        n = (12, 8, 6, 4)[self.lod]
        zc = ps.LOG_Z - 0.75 * r                        # its top is hewn off flat
        round_ = f"cyl({fb.f(r)}, {fb.f(2 * h)}, segs={n}, axis=x) | move(0,{fb.f(r)},{fb.f(zc)})"
        self.solid("trunk", round_ + (f" | cut(box({fb.f(3 * h)}, 2, 1, at=(0,0,0), z0={fb.f(ps.LOG_Z)}))" if self.lod < 2 else ""), mat="p0")
        if self.lod < 2:
            self.solid("top", box(-h + 0.02, h - 0.02, r * 0.45, r * 1.55, ps.LOG_Z - 0.03, ps.LOG_Z + 0.006), mat="p1")
            self.solid("end", f"cyl({fb.f(r * 0.86)}, 0.02, segs={n}, axis=x) | move(0,{fb.f(r)},{fb.f(zc - 0.02)})", [(-h, 0.0, 0.0), (h, 0.0, 0.0)], mat="p1")
        if self.lod == 0:
            self.solid("knot", f"cone(0.10, 0.06, 0.22, segs=7) | rot(-70,0,0) | move(0.6,{fb.f(2 * r - 0.03)},0.3)", mat="p0")

    def stone(self, key, x, y, r, z, mat, rng):
        """A lump of rock: a loft of uneven rings."""
        n = (9, 7, 5, 4)[self.lod]
        levels = ((0.0, 1.0), (0.4, 1.02), (0.8, 0.72), (1.0, 0.35)) if self.lod < 2 else ((0.0, 1.0), (1.0, 0.5))
        k = [rng.uniform(0.84, 1.12) for _ in range(9)]
        secs = []
        for u, s in levels:
            pts = ", ".join(f"({fb.f(x + r * s * k[q] * math.cos(2 * math.pi * q / n))}, {fb.f(y + r * s * k[q] * math.sin(2 * math.pi * q / n))})" for q in range(n))
            secs.append(f"({fb.f(-0.08 + (z + 0.08) * u)}, [{pts}])")
        self.solid(key, "loft([" + ", ".join(secs) + "])", mat=mat)

    def hearth(self):
        rng = random.Random(3)
        n = 9 if self.lod < 2 else 5
        for q in range(n):
            a = 2 * math.pi * q / n
            self.stone(f"s{q}", ps.HEARTH_R * 0.82 * math.cos(a), ps.HEARTH_R * 0.82 * math.sin(a), 0.2 if n == 9 else 0.3, rng.uniform(0.16, 0.24), "p2", rng)
        self.solid("ash", f"cyl({fb.f(ps.HEARTH_R * 0.7)}, 0.10, segs=9, z0=-0.05)", mat="p4")
        if self.lod == 0:
            for q in range(3):
                self.solid(f"stick{q}", f"cyl(0.05, 0.8, segs=6, axis=x) | rot(0,{8 + 5 * q},{60 * q}) | move(0,0,{0.1 + 0.05 * q})", mat="p4" if q else "p0")

    def boulders(self):
        rng = random.Random(5)
        for q, (x, y, r, z) in enumerate(ps.BOULDERS):
            self.stone(f"b{q}", x, y, r, z, "p2" if q != 1 else "p3", rng)

    def flowers(self):
        """Stalks with a head each: four colours in drifts."""
        rng = random.Random(8)
        n = (70, 34, 14, 5)[self.lod]
        big = (1.0, 1.5, 2.3, 3.6)[self.lod]
        for q in range(n):
            a, r = rng.uniform(0, 2 * math.pi), ps.FLOWERS_R * math.sqrt(rng.random())
            x, y, z = r * math.cos(a), r * math.sin(a), rng.uniform(0.16, 0.36)
            if self.lod < 2:
                self.solid(f"stalk{q}", f"cone(0.014, 0.008, {fb.f(z + 0.05)}, segs=3, z0=-0.05) | move({fb.f(x)},{fb.f(y)},0)", mat="p5")
                if q % 3 == 0:
                    self.solid(f"leaf{q}", f"cone(0.07, 0.01, {fb.f(z * 0.7)}, segs=4, z0=-0.02) | move({fb.f(x + 0.05)},{fb.f(y)},0)", mat="p5")
            c = 6 + int(2 * (math.sin(2.1 * x + 0.5) + math.cos(2.4 * y)) + rng.uniform(1.0, 3.0)) % 4
            self.solid(f"head{q}", f"cone({fb.f(0.045 * big)}, {fb.f(0.02 * big)}, {fb.f(0.035 * big)}, segs={6 if self.lod == 0 else 4}, z0={fb.f(z)}) | move({fb.f(x)},{fb.f(y)},0)", mat=f"p{c}")


if __name__ == "__main__":
    fbr.run(ps.PROPS, "props", Props, {},
            dict(note="Modelled in Forma. Placement is world/props.bin (paths.py); props are matched by name.",
                 axes="glTF Y-up; module-local (x, y, z up) = (x, -z, y) of glTF; see tools/prop_shapes.py",
                 color=list(COL_STONE), iron=list(COL_IRON), frame=list(COL_WOOD), palette=[list(c) for c in PALETTE]),
            "tools/forma_props.py", bands=LOD_BANDS)
