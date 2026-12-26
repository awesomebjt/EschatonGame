"""
forma_lamps.py  --  the street lamps, modelled in Forma at four LODs.

    python3 forma_lamps.py [--jobs 6]        writes assets/models/lamps/

lamp_shapes.py has each lamp's size, collision and light; street_lamps.py places them (world/lamps.bin).
Cast iron painted dark green-black, the old city's kind: a fluted base, a tapering column, a swan-neck
arm and a hanging lantern for the streets; a slim column with a lantern on top for the parks. The light
itself (the glow at the lantern and the pool round it) is the engine's, not the model's.

    LOD0   to 20 m    base mouldings, collars, the arm's curve, the lantern's frame and cap
    LOD1   to 70 m    column, base, a straight arm and a lantern box
    LOD2   to 220 m   a column and a lantern block
    LOD3   beyond     a stick (the engine stops drawing them at 450 m)

glb conventions and the command line are forma_bridges.py's. Materials: `iron` the castings, p0 the
lanterns' glass (index.json's palette).
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma_bridges as fbr  # noqa: E402
import forma_buildings as fb  # noqa: E402
import lamp_shapes as ls  # noqa: E402
from forma_bridges import box  # noqa: E402
from forma_buildings import f, plist  # noqa: E402

COL_STONE = (0.80, 0.79, 0.76)      # unused; the module renderer wants one
COL_IRON = (0.10, 0.13, 0.12)       # cast iron, a green so dark it reads black
PALETTE = [(0.96, 0.90, 0.74)]      # p0: the lanterns' glass, warm even by day
LOD_BANDS = [20.0, 70.0, 220.0]

fb.MATERIALS = fb.MATERIALS[:5] + [(f"p{k}", c, 0.5) for k, c in enumerate(PALETTE)]
fb.MAT_INDEX = {name: i for i, (name, _, _) in enumerate(fb.MATERIALS)}


def frustum(r0, r1, z0, z1, at=(0.0, 0.0), segs=10):
    return f"cone({f(r0)}, {f(r1)}, {f(z1 - z0)}, segs={segs}, z0={f(z0)}) | move({f(at[0])},{f(at[1])},0)"


def tube(pts, r, segs=8):
    return f"tube({plist(pts)}, r={f(r)})"


class Lamps(fbr.Module):
    def _lantern(self, key, cx, cy, z0, z1, w, hang):
        """A four-sided lantern from z0 to z1, w across: glass panes, iron corners, a cap and a finial
        (or the hook it hangs from, if `hang`)."""
        lod = self.lod
        if lod >= 2:
            self.solid(key, box(cx - w / 2, cx + w / 2, cy - w / 2, cy + w / 2, z0, z1), mat="p0")
            return
        # Glass a little inside, tapering out toward the top as old lanterns do.
        g = f"loft([({f(z0)}, {plist(self._sq(cx, cy, w * 0.36))}), ({f(z1)}, {plist(self._sq(cx, cy, w * 0.5))})])"
        self.solid(f"{key}_glass", g, mat="p0")
        self.solid(f"{key}_cap", frustum(w * 0.62, w * 0.12, z1, z1 + w * 0.55, (cx, cy), segs=4 if lod else 8), mat="iron")
        self.solid(f"{key}_sill", box(cx - w * 0.4, cx + w * 0.4, cy - w * 0.4, cy + w * 0.4, z0 - 0.06, z0 + 0.02), mat="iron")
        if lod == 0:
            for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                a = (cx + sx * w * 0.36, cy + sy * w * 0.36, z0)
                b = (cx + sx * w * 0.5, cy + sy * w * 0.5, z1)
                self.solid(f"{key}_rib{sx}{sy}".replace("-", "m"), tube([a, b], 0.018), mat="iron")
            top = z1 + w * 0.55
            if hang:
                self.solid(f"{key}_hook", frustum(0.03, 0.03, top - 0.05, top + 0.25, (cx, cy), segs=6), mat="iron")
            else:
                self.solid(f"{key}_finial", frustum(0.05, 0.0, top - 0.02, top + 0.22, (cx, cy), segs=6), mat="iron")

    @staticmethod
    def _sq(cx, cy, h):
        return [(cx - h, cy - h), (cx + h, cy - h), (cx + h, cy + h), (cx - h, cy + h)]

    def _column(self, r0, r1, base, z1, segs):
        """A fluted base (`base`: half-width, height) and a column tapering from r0 to r1 up to z1."""
        lod = self.lod
        bw, bh = base
        if lod == 3:
            self.solid("stick", box(-r0, r0, -r0, r0, 0.0, z1), mat="iron")
            return
        if lod == 2:
            self.solid("base", box(-bw * 0.8, bw * 0.8, -bw * 0.8, bw * 0.8, 0.0, bh), mat="iron")
            self.solid("column", box(-r1 * 1.2, r1 * 1.2, -r1 * 1.2, r1 * 1.2, bh, z1), mat="iron")
            return
        self.solid("plinth", frustum(bw, bw * 0.92, 0.0, 0.12, segs=8), mat="iron")
        self.solid("base", frustum(bw * 0.78, r0 * 1.15, 0.12, bh, segs=segs), mat="iron")
        self.solid("column", frustum(r0, r1, bh, z1, segs=segs), mat="iron")
        if lod == 0:
            for k, z in enumerate((bh, bh + 0.55, z1 - 0.35)):
                r = r0 + (r1 - r0) * (z - bh) / (z1 - bh)
                self.solid(f"collar{k}", frustum(r * 1.35, r * 1.35, z - 0.05, z + 0.07, segs=segs), mat="iron")

    def street_lamp(self):
        lod = self.lod
        top, arm, hz = ls.STREET_H, ls.STREET_ARM, ls.STREET_HEAD_Z
        self._column(*ls.POST_R, ls.BASE, top - 0.2, segs=12 if lod == 0 else 8)
        if lod == 3:
            self.solid("arm", box(-0.05, 0.05, -arm, 0.0, top - 0.25, top - 0.1), mat="iron")
            return
        w = 0.42
        if lod == 0:
            # The swan neck: up from the column's top, over and down to the lantern's hook.
            pts = [(0.0, 0.0, top - 0.4)]
            for k in range(1, 9):
                a = math.pi * k / 8
                pts.append((0.0, -arm / 2 + arm / 2 * math.cos(a), top - 0.25 + 0.3 * math.sin(a) - 0.05 * (k / 8)))
            pts.append((0.0, -arm, hz + 0.6))
            self.solid("arm", tube(pts, 0.045), mat="iron")
            # A scroll under it, bracing it to the column.
            brace = [(0.0, 0.0, top - 1.2), (0.0, -0.35, top - 0.75), (0.0, -0.75, top - 0.45)]
            self.solid("brace", tube(brace, 0.03), mat="iron")
            self.solid("finial", frustum(0.08, 0.0, top - 0.2, top + 0.0, segs=8), mat="iron")
        else:
            self.solid("arm", box(-0.045, 0.045, -arm, 0.05, top - 0.35, top - 0.22), mat="iron")
            self.solid("drop", box(-0.03, 0.03, -arm - 0.03, -arm + 0.03, hz + 0.25, top - 0.3), mat="iron")
        self._lantern("lantern", 0.0, -arm, hz - 0.3, hz + 0.25, w, hang=True)

    def park_lamp(self):
        lod = self.lod
        h, hz = ls.PARK_H, ls.PARK_HEAD_Z
        self._column(*ls.PARK_POST_R, (0.16, 0.6), hz - 0.32, segs=10 if lod == 0 else 6)
        if lod == 3:
            self.solid("head", box(-0.14, 0.14, -0.14, 0.14, hz - 0.3, h - 0.1), mat="p0")
            return
        self._lantern("lantern", 0.0, 0.0, hz - 0.3, hz + 0.18, 0.34, hang=False)

    def station_lamp(self):
        lod = self.lod
        self.solid("glass", box(-1.1, 1.1, -0.09, 0.09, -0.16, -0.06), mat="p0")
        if lod < 3:
            self.solid("tray", box(-1.15, 1.15, -0.14, 0.14, -0.08, 0.06), mat="iron")
        if lod == 0:
            for k, x in enumerate((-1.13, -0.37, 0.37, 1.13)):
                self.solid(f"rib{k}", box(x - 0.02, x + 0.02, -0.12, 0.12, -0.18, 0.0), mat="iron")

    def dock_lamp(self):
        lod = self.lod
        if lod >= 2:
            self.solid("post", box(-0.07, 0.07, -0.07, 0.07, 0.0, 0.82), mat="iron")
            self.solid("glass", box(-0.07, 0.07, -0.07, 0.07, 0.82, 0.98), mat="p0")
            return
        n = 12 if lod == 0 else 6
        self.solid("foot", frustum(0.13, 0.12, 0.0, 0.05, segs=n), mat="iron")
        self.solid("post", frustum(0.075, 0.07, 0.05, 0.84, segs=n), mat="iron")
        self.solid("glass", frustum(0.065, 0.065, 0.84, 0.98, segs=n), mat="p0")
        self.solid("cap", frustum(0.10, 0.04, 0.98, 1.05, segs=n), mat="iron")


if __name__ == "__main__":
    fbr.run(ls.LAMPS, "lamps", Lamps, {},
            dict(note="Modelled in Forma. Placement is world/lamps.bin (street_lamps.py); lamps are matched by name.",
                 axes="glTF Y-up; module-local (x, y, z up) = (x, -z, y) of glTF; see tools/lamp_shapes.py",
                 color=list(COL_STONE), iron=list(COL_IRON), palette=[list(c) for c in PALETTE]),
            "tools/forma_lamps.py", bands=LOD_BANDS)
