"""
forma_props.py  --  the parks' props, modelled in Forma at four LODs.

    python3 forma_props.py [--jobs 6]        writes assets/models/props/

prop_shapes.py has each prop's size and collision; paths.py places them (world/props.bin). The one
prop so far is a park bench: wooden slats on two cast-iron sides with armrests.

    LOD0   to 25 m    every slat, legs, armrests and the iron's foot bars
    LOD1   to 80 m    seat and back as single boards, the sides as legs and an arm
    LOD2   to 250 m   seat, back and two side blocks
    LOD3   beyond     a seat block and a back (the engine stops drawing benches at 600 m)

glb conventions and the command line are forma_bridges.py's. Materials: `iron` the sides, `frame`
the wood (index.json's frame colour), `trim` unused.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma_bridges as fbr  # noqa: E402
import prop_shapes as ps  # noqa: E402
from forma_bridges import box  # noqa: E402

COL_STONE = (0.80, 0.79, 0.76)      # unused by the bench; the module renderer wants one
COL_IRON = (0.11, 0.12, 0.12)       # cast iron, painted black
COL_WOOD = (0.52, 0.35, 0.20)       # oiled hardwood: brown reads against the grass, green wouldn't
LOD_BANDS = [25.0, 80.0, 250.0]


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


if __name__ == "__main__":
    fbr.run(ps.PROPS, "props", Props, {},
            dict(note="Modelled in Forma. Placement is world/props.bin (paths.py); props are matched by name.",
                 axes="glTF Y-up; module-local (x, y, z up) = (x, -z, y) of glTF; see tools/prop_shapes.py",
                 color=list(COL_STONE), iron=list(COL_IRON), frame=list(COL_WOOD)),
            "tools/forma_props.py", bands=LOD_BANDS)
