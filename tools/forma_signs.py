"""
forma_signs.py  --  the street signs' post and blades, modelled in Forma at four LODs.

    python3 forma_signs.py [--jobs 6]        writes assets/models/street_signs/

sign_shapes.py has the sizes; street_signs.py places them (world/street_signs.bin) and the engine writes the
names on the blades (game::SignSystem). glb conventions and the command line are forma_bridges.py's.
Materials: `iron` the post, p0 to p3 the blades, p4 and p5 their edges (index.json's palette).
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma_bridges as fbr  # noqa: E402
import forma_buildings as fb  # noqa: E402
import sign_shapes as sg  # noqa: E402
from forma_bridges import box  # noqa: E402
from forma_buildings import f  # noqa: E402

COL_IRON = (0.10, 0.13, 0.12)       # as the lamps'
# An avenue's blade, a street's, a boulevard's, a road's; the edges of the first three, and of the last.
PALETTE = [(0.03, 0.13, 0.42), (0.02, 0.30, 0.13), (0.42, 0.05, 0.08), (0.93, 0.76, 0.34), (0.86, 0.87, 0.85), (0.16, 0.13, 0.08)]
LOD_BANDS = [15.0, 50.0, 140.0]

fb.MATERIALS = fb.MATERIALS[:5] + [(f"p{k}", c, 0.5) for k, c in enumerate(PALETTE)]
fb.MAT_INDEX = {name: i for i, (name, _, _) in enumerate(fb.MATERIALS)}


class Signs(fbr.Module):
    def _blade(self, kind, z, along_y=False):
        w, t, h = sg.HALF[kind], sg.BLADE_T, sg.BLADE_H
        flat = (lambda d, z0, z1: box(-d, d, -w, w, z0, z1)) if along_y else (lambda d, z0, z1: box(-w, w, -d, d, z0, z1))
        self.solid(kind, flat(t, z, z + h), mat=f"p{sg.BLADES.index(kind)}")
        if self.lod == 0:                # an edge above and below, a little proud of it
            e = 0.012
            for k, z0 in enumerate((z, z + h - e)):
                self.solid(f"{kind}_edge{k}", flat(t + 0.004, z0, z0 + e), mat="p5" if kind == "road" else "p4")

    def post(self):
        lod, r, s0, a0 = self.lod, sg.POST_R, sg.LOW, sg.HIGH
        s1, a1 = s0 + sg.BLADE_H, a0 + sg.BLADE_H
        if lod > 1:
            self.solid("post", box(-r, r, -r, r, 0.0, s0 + 0.02), mat="iron")
            self.solid("neck", box(-0.035, 0.035, -0.035, 0.035, s1 - 0.02, a0 + 0.02), mat="iron")
            return
        segs = 10 if lod == 0 else 6
        self.solid("post", f"cyl({f(r)}, {f(s0 + 0.02)}, segs={segs}, z0=0)", mat="iron")
        self.solid("foot", f"cone({f(2.2 * r)}, {f(1.2 * r)}, 0.22, segs={segs}, z0=0)", mat="iron")
        self.solid("neck", box(-0.035, 0.035, -0.035, 0.035, s1 - 0.02, a0 + 0.02), mat="iron")
        self.solid("saddle", box(-0.09, 0.09, -0.09, 0.09, s0 - 0.05, s0 + 0.01), mat="iron")
        self.solid("finial", f"cone(0.05, 0.0, {f(sg.TOP - a1 + 0.02)}, segs={segs}, z0={f(a1 - 0.02)})", mat="iron")

    def corner(self):
        self.post()
        self._blade("street", sg.LOW)
        self._blade("avenue", sg.HIGH, True)

    def avenue(self):
        self._blade("avenue", 0.0)

    def street(self):
        self._blade("street", 0.0)

    def boulevard(self):
        self._blade("boulevard", 0.0)

    def road(self):
        self._blade("road", 0.0)


if __name__ == "__main__":
    fbr.run(sg.SIGNS, "street_signs", Signs, {},
            dict(note="Modelled in Forma. Placement is world/street_signs.bin (street_signs.py).",
                 axes="glTF Y-up; module-local (x, y, z up) = (x, -z, y) of glTF; see tools/sign_shapes.py",
                 color=[0.8, 0.79, 0.76], iron=list(COL_IRON), palette=[list(c) for c in PALETTE]),
            "tools/forma_signs.py", bands=LOD_BANDS)
