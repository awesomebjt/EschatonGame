"""
forma_maglev.py  --  the maglev lines' guideway, modelled in Forma at four LODs.

    python3 forma_maglev.py [--out ../assets/models/maglev] [--types span,long] [--jobs 8]

Pale cast concrete, streamlined where the bridges are carved: a haunched girder under a thin
deck with three speed lines along its edge, on fluted pillars that step out to carry it. A
guide beam either way, with steel guide rails down its flanks. Where a road or a roundabout
is too wide for a plain span, the deck hangs from two bowstring arches.

Dimensions and collision: maglev_shapes.py. Everything else, LOD bands and glb conventions
included, is as in forma_bridges.py, whose Module and build this uses. Materials: `trim` is
the concrete, `iron` the rails and hangers; index.json has a colour for each.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma_bridges as fbr  # noqa: E402
import maglev_shapes as ms  # noqa: E402
from forma_bridges import box, upright  # noqa: E402

COL_CONCRETE = (0.90, 0.90, 0.88)
COL_STEEL = (0.30, 0.33, 0.36)
RIB_PITCH = ms.SPAN / 8.0


class Guideway(fbr.Module):
    def deck(self, half):
        lod = self.lod
        if lod == 3:
            self.solid("deck", box(-half, half, -ms.DECK, ms.DECK, ms.DECK_BOTTOM, -0.35))
            self.solid("girder", box(-half, half, -ms.GIRDER, ms.GIRDER, -2.4, -1.2))
            return
        n = (16, 8, 4)[lod]
        xs = [-half + 2.0 * half * k / n for k in range(n + 1)]
        profile = [(x, ms.girder_z(x, half)) for x in xs]
        y0, y1, top = ms.KERB
        self.solid("girder", upright(profile + [(half, -1.2), (-half, -1.2)], -ms.GIRDER, ms.GIRDER))
        self.solid("deck", box(-half, half, -ms.DECK, ms.DECK, ms.DECK_BOTTOM, ms.DECK_TOP))
        for side, y in (("l", ms.TRACK_Y), ("r", -ms.TRACK_Y)):
            self.solid(f"track{side}", box(-half, half, y - ms.TRACK, y + ms.TRACK, ms.DECK_TOP - 0.05, 0.0))
        self.solid("kerb", box(-half, half, y0, y1, ms.DECK_TOP - 0.05, top), both=True)
        # The motor's windings, a dark band down the middle of either beam.
        self.solid("stator", box(-half, half, ms.TRACK_Y - 0.38, ms.TRACK_Y + 0.38, -0.05, 0.02), both=True, mat="iron")
        if lod == 2:
            return
        for k, y in enumerate((ms.TRACK_Y + ms.TRACK, ms.TRACK_Y - ms.TRACK)):
            self.solid(f"rail{k}", box(-half, half, y - 0.07, y + 0.07, -0.44, -0.10), both=True, mat="iron")
        # Brackets under the deck's edges, in step along the whole line.
        m = max(1, int(round(2.0 * half / RIB_PITCH)))
        at = [(-half + 2.0 * half * (k + 0.5) / m, 0, 0) for k in range(m)]
        self.solid("bracket", box(-0.2, 0.2, ms.GIRDER - 0.1, 3.3, -1.95, ms.DECK_BOTTOM + 0.05), at, both=True)
        self.solid("bracket2", box(-0.2, 0.2, 3.2, 4.2, -1.65, ms.DECK_BOTTOM + 0.05), at, both=True)
        if lod == 0:
            for k, z in enumerate((-0.55, -0.80, -1.05)):
                self.solid(f"line{k}", box(-half, half, ms.DECK - 0.1, ms.DECK + 0.06, z - 0.055, z + 0.055), both=True)
            self.solid("flank", box(-half, half, ms.GIRDER - 0.1, ms.GIRDER + 0.07, -1.75, -1.6), both=True)

    def span(self):
        self.deck(ms.SPAN / 2.0)

    def long(self):
        lod, half = self.lod, ms.LONG / 2.0
        self.deck(half)
        reach = half - 0.8                  # the arches spring just inside the pillars
        n = (24, 14, 8, 6)[lod]
        y0, y1 = ms.ARCH_Y

        def z(x):
            return ms.DECK_TOP + ms.ARCH_RISE * (1.0 - (x / reach) ** 2)
        xs = [-reach + 2.0 * reach * k / n for k in range(n + 1)]
        under = [(x, z(x) - ms.ARCH_T * (1.0 - 0.45 * (1.0 - (x / reach) ** 2)) - 0.1) for x in xs]
        self.solid("arch", upright([*under, *((x, z(x)) for x in reversed(xs))], y0, y1), both=True)
        for k, x in enumerate((0.0, 0.26, 0.5)):        # ties across, above the trains
            at = [(x * reach, 0, 0), (-x * reach, 0, 0)] if x else [(0, 0, 0)]
            if lod < 3 or k == 1:
                self.solid(f"tie{k}", box(-0.35, 0.35, -y0 - 0.1, y0 + 0.1, z(x * reach) - 0.55, z(x * reach) - 0.12), at)
        if lod == 3:
            return
        m = 10 if lod < 2 else 5
        for k in range(m):
            x = (k + 0.5) / m * 0.86 * reach
            w = 0.07 if lod < 2 else 0.12
            self.solid(f"hanger{k}", box(-w, w, 4.3 - w, 4.3 + w, ms.DECK_TOP - 0.1, z(x) - 0.3),
                       [(x, 0, 0), (-x, 0, 0)], both=True, mat="iron")

    def post(self, name):
        lod, g = self.lod, -ms.height(name)
        if lod == 3:
            self.solid("shaft", box(-ms.SHAFT_X, ms.SHAFT_X, -ms.SHAFT_Y, ms.SHAFT_Y, g - ms.FOOT, ms.SHAFT_TOP))
            self.solid("head", box(-1.15, 1.15, -2.6, 2.6, -5.0, ms.GIRDER_END + 0.04))
            return
        self.fluted("shaft", 0.0, ms.SHAFT_X, ms.SHAFT_Y, g - ms.FOOT, ms.SHAFT_TOP, 4, g + 2.0, ms.SHAFT_TOP - 0.7,
                    both=False)
        for k, (hx, hy, z0, z1) in enumerate(ms.HEADS):
            self.solid(f"head{k}", box(-hx, hx, -hy, hy, z0 - 0.02, z1))
        for k, (hx, hy, h) in enumerate(ms.PLINTH):
            self.solid(f"plinth{k}", box(-hx, hx, -hy, hy, g - ms.FOOT, g + h))
        if lod == 2:
            return
        self.solid("collar", box(-ms.SHAFT_X - 0.12, ms.SHAFT_X + 0.12, -ms.SHAFT_Y - 0.12, ms.SHAFT_Y + 0.12,
                                 ms.SHAFT_TOP - 0.55, ms.SHAFT_TOP - 0.2))
        # A fin up either face, across the line, from plinth to head.
        self.solid("fin", box(-0.28, 0.28, ms.SHAFT_Y - 0.1, ms.SHAFT_Y + 0.22, g + 1.5, -4.9), both=True)

    def pillar(self):
        self.post("pillar")

    def tall(self):
        self.post("tall")


if __name__ == "__main__":
    fbr.run(ms.gc.LINE_MODULES, "maglev", Guideway, dict(span=ms.SPAN / 2.0, long=ms.LONG / 2.0),
            dict(note="Maglev guideway modelled in Forma. Placement is world/maglev.bin "
                      "(grid_city.plan_lines); modules are matched by name.",
                 axes="glTF Y-up; module-local (x along the line, y across, z up from the running "
                      "surface) = (x, -z, y) of glTF",
                 color=list(COL_CONCRETE), iron=list(COL_STEEL)),
            "tools/forma_maglev.py")
