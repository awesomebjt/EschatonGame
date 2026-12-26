"""
forma_landmarks.py  --  the roundabouts' statues and domed halls, modelled in Forma at four LODs.

    python3 forma_landmarks.py [--jobs 6]        writes assets/models/landmarks/

landmark_shapes.py has what each is, how big and what collides; export_chunks.py places them
(world/landmarks.bin). Five bronze figures, each at two sizes on a stepped stone pedestal:

    goddard     in a three-piece suit, a slim finned rocket upright at his side in his right hand
    edison      in a frock coat, holding a light bulb up in his right hand
    einstein    in a baggy sweater, wild-haired, holding a model atom (three orbits round a nucleus)
                before him in both hands
    astronaut   in a 1960s pressure suit, a neck ring, a chest unit and hoses, holding his helmet before
                him in both hands
    engineer    in a jacket with a stand-up collar, holding a graphics card with two fans out before him

and the domed hall: a buttressed drum of 24 bays with lancet windows, four pointed portals, a cornice,
a pointed dome with twelve ribs and a lantern with a gilt finial. Gothic in its points and buttresses,
Art Deco in its stepped piers.

    LOD0   to 80 m     every part: hands, shoes, hair, the props' details, the window tracery
    LOD1   to 300 m    limbs and props, no hands or tracery
    LOD2   to 1200 m   the figure as a few blocks; the hall's drum, buttresses, windows and dome
    LOD3   beyond      the pedestal and a block; the hall's drum, windows and dome

glb conventions and the command line are forma_bridges.py's. Materials: `trim` the stone (index.json's
colour, the old domes' off-white), and the palette: p0 bronze, p1 the darker bronze of hair and props,
p2 the hall's dark glass, p3 gilt.

The figures are rough, built from tubes and lofts as a sculptor's maquette would be: a face is a
head, a hand a ball. Every figure faces -y; its right hand is at -x.
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma_bridges as fbr  # noqa: E402
import forma_buildings as fb  # noqa: E402
import landmark_shapes as ls  # noqa: E402
from forma_bridges import box  # noqa: E402
from forma_buildings import P, f, plist  # noqa: E402

COL_STONE = (0.93, 0.91, 0.86)      # the old domes' off-white (paris_city.COL_MONUMENT)
PALETTE = [
    (0.50, 0.36, 0.21),             # p0 bronze, a little bright: a statue's shadowed side is most of it
    (0.30, 0.22, 0.14),             # p1 darker bronze: hair, the props
    (0.13, 0.15, 0.18),             # p2 the hall's glass
    (0.83, 0.66, 0.24),             # p3 gilt
]
LOD_BANDS = [80.0, 300.0, 1200.0]

# The palette as materials the glbs name, after the five the engine knows by name.
fb.MATERIALS = fb.MATERIALS[:5] + [(f"p{k}", c, 0.5) for k, c in enumerate(PALETTE)]
fb.MAT_INDEX = {name: i for i, (name, _, _) in enumerate(fb.MATERIALS)}


def ball(r, at, segs=10, rings=5, sz=1.0):
    """A low-polygon sphere (Forma's own has 512 faces), sz times as tall as it is wide."""
    pts = [(r * math.sin(math.pi * k / rings), -r * sz * math.cos(math.pi * k / rings)) for k in range(rings + 1)]
    pts[0], pts[-1] = (0.0, -r * sz), (0.0, r * sz)
    return f"revolve({plist(pts)}, segs={segs}) | move{P(at)}"


def tube(pts, r):
    return f"tube({plist(pts)}, r={f(r)})"


def bar(x0, x1, y0, y1, z0, z1):
    return box(x0, x1, y0, y1, z0, z1)


def frustum(r0, r1, z0, z1, at=(0.0, 0.0), segs=10):
    return f"cone({f(r0)}, {f(r1)}, {f(z1 - z0)}, segs={segs}, z0={f(z0)}) | move({f(at[0])},{f(at[1])},0)"


def ring(r, z0, z1, at=(0.0, 0.0), segs=12):
    return f"cyl({f(r)}, {f(z1 - z0)}, segs={segs}, z0={f(z0)}) | move({f(at[0])},{f(at[1])},0)"


def loft_rect(levels):
    """A body from (z, half x, half y) levels, chamfered at the corners."""
    secs = []
    for z, hx, hy in levels:
        c = 0.3 * min(hx, hy)
        secs.append(f"({f(z)}, {plist([(-hx + c, -hy), (hx - c, -hy), (hx, -hy + c), (hx, hy - c), (hx - c, hy), (-hx + c, hy), (-hx, hy - c), (-hx, -hy + c)])})")
    return "loft([" + ", ".join(secs) + "])"


# Each figure, life size: its arms (right then left, shoulder to wrist), its dress, hair and what it holds.
POSES = {
    "goddard": dict(dress="suit", hair="bald",
                    arms=[[(-0.2, 0.0, 1.40), (-0.25, -0.02, 1.12), (-0.31, -0.06, 0.90)],
                          [(0.2, 0.0, 1.40), (0.24, 0.01, 1.12), (0.25, -0.03, 0.86)]]),
    "edison": dict(dress="frock", hair="side",
                   arms=[[(-0.2, 0.0, 1.40), (-0.33, -0.10, 1.56), (-0.29, -0.20, 1.80)],
                         [(0.2, 0.0, 1.40), (0.25, 0.02, 1.13), (0.22, -0.08, 0.95)]]),
    "einstein": dict(dress="sweater", hair="wild",
                     arms=[[(-0.2, 0.0, 1.40), (-0.25, -0.10, 1.13), (-0.12, -0.28, 1.20)],
                           [(0.2, 0.0, 1.40), (0.25, -0.10, 1.13), (0.12, -0.28, 1.20)]]),
    "astronaut": dict(dress="spacesuit", hair="short",
                      arms=[[(-0.25, 0.0, 1.38), (-0.32, -0.10, 1.10), (-0.20, -0.28, 1.02)],
                            [(0.25, 0.0, 1.38), (0.32, -0.10, 1.10), (0.20, -0.28, 1.02)]]),
    "engineer": dict(dress="jacket", hair="short",
                     arms=[[(-0.2, 0.0, 1.40), (-0.27, -0.12, 1.13), (-0.12, -0.31, 1.27)],
                           [(0.2, 0.0, 1.40), (0.24, 0.0, 1.13), (0.24, -0.05, 0.88)]]),
}


class Landmarks(fbr.Module):
    def steps(self):
        w, back = ls.STEPS_W / 2, ls.STEPS_IN
        if self.lod == 3:
            self.solid("flight", box(-w, w, ls.steps()[1][0], back, ls.STEPS_Z[0], ls.STEPS_Z[1] * 0.7), mat="trim")
            return
        for k, (y, z) in enumerate(ls.steps()[::1 if self.lod < 2 else 2] + ([] if self.lod < 2 else ls.steps()[-1:])):
            self.solid(f"step{k}", box(-w, w, y, back, ls.STEPS_Z[0] - 0.05, z), mat="trim")
        if self.lod < 2:                    # a low wall at either side
            for s in (-1, 1):
                x0, x1 = sorted((s * w, s * (w + 0.4)))
                self.solid("cheek_l" if s < 0 else "cheek_r", box(x0, x1, ls.steps()[0][0] - 0.1, back, ls.STEPS_Z[0] - 0.05, ls.STEPS_Z[1] + 0.28), mat="trim")

    def __getattr__(self, name):
        # Every statue module is built by one method from its name: "<who>_<size>".
        who, _, size = name.rpartition("_")
        if who in ls.STATUES and size in ls.SIZES:
            return lambda: self.statue(who, size)
        raise AttributeError(name)

    def put(self, key, expr, heading=0.0, at=(0.0, 0.0, 0.0), mat="p0"):
        """One solid at one place, turned `heading` degrees about z."""
        if key not in self.units:
            self.units[key] = fb.Unit(key, mat, expr)
        self.placements.append((key, heading, tuple(float(c) for c in at)))

    # -- statues ---------------------------------------------------------------
    def pedestal(self, size):
        z = ls.SIZES[size]
        p, h, q = z["ped"], z["half"], z["plinth"]
        self.put("plinth", bar(-q, q, -q, q, 0.0, p * ls.PLINTH), mat="trim")
        if self.lod == 3:
            self.put("shaft", bar(-h, h, -h, h, 0.0, p), mat="trim")
            return
        # Art Deco: the shaft steps in at its shoulders under a projecting cap.
        self.put("shaft", bar(-h, h, -h, h, p * ls.PLINTH - 0.01, p * 0.86), mat="trim")
        self.put("step", bar(-h * 0.9, h * 0.9, -h * 0.9, h * 0.9, p * 0.86 - 0.01, p * 0.92), mat="trim")
        self.put("cap", bar(-h * 1.06, h * 1.06, -h * 1.06, h * 1.06, p * 0.92 - 0.01, p), mat="trim")
        if self.lod < 2:
            self.put("plaque", bar(-h * 0.55, h * 0.55, -h - 0.03, -h + 0.01, p * 0.48, p * 0.72), mat="p1")

    def statue(self, who, size):
        z = ls.SIZES[size]
        self.pedestal(size)
        k, z0 = z["k"], z["ped"]

        def S(p):                           # life-size figure coordinates to the module's
            return (p[0] * k, p[1] * k, z0 + p[2] * k)

        pose = POSES[who]
        lod = self.lod
        if lod == 3:
            self.put("figure", bar(-0.25 * k, 0.25 * k, -0.15 * k, 0.15 * k, z0, z0 + ls.FIGURE_H * k))
            return
        if lod == 2:
            self.put("legs", bar(-0.18 * k, 0.18 * k, -0.1 * k, 0.1 * k, z0, z0 + 0.95 * k))
            self.put("body", bar(-0.24 * k, 0.24 * k, -0.13 * k, 0.13 * k, z0 + 0.9 * k, z0 + 1.47 * k))
            self.put("head", bar(-0.1 * k, 0.1 * k, -0.1 * k, 0.1 * k, z0 + 1.45 * k, z0 + 1.78 * k))
            self.props(who, S, k, lod)
            return
        suit = pose["dress"] == "spacesuit"
        leg_r = 0.1 if suit else 0.085
        segs = 8 if lod == 0 else 6
        for sx, name in ((-1, "r"), (1, "l")):
            x = 0.1 * sx
            self.put(f"leg_{name}", tube([S((x, 0.0, 0.07)), S((x, -0.01, 0.5)), S((x * 1.05, 0.0, 0.93))], leg_r * k))
            if lod == 0:
                if suit:
                    self.put(f"boot_{name}", bar(*(v * k for v in (x - 0.075, x + 0.075, -0.17, 0.09)), z0, z0 + 0.15 * k))
                else:
                    self.put(f"shoe_{name}", bar(*(v * k for v in (x - 0.055, x + 0.055, -0.15, 0.07)), z0, z0 + 0.08 * k))
            arm = pose["arms"][0 if sx < 0 else 1]
            self.put(f"arm_{name}", tube([S(p) for p in arm], (0.075 if suit else 0.06) * k))
            if lod == 0:
                w = arm[-1]
                d = [w[i] - arm[-2][i] for i in range(3)]
                n = math.sqrt(sum(c * c for c in d)) or 1.0
                hand = tuple(w[i] + d[i] / n * 0.06 for i in range(3))
                self.put(f"hand_{name}", ball((0.06 if suit else 0.046) * k, S(hand), segs=segs, rings=4))
        # The body, by its dress.
        if suit:
            levels = [(0.86, 0.19, 0.13), (1.2, 0.25, 0.16), (1.44, 0.27, 0.15)]
        elif pose["dress"] == "sweater":
            levels = [(0.86, 0.19, 0.12), (1.22, 0.22, 0.14), (1.45, 0.23, 0.12)]
        else:
            levels = [(0.86, 0.17, 0.1), (1.22, 0.2, 0.125), (1.45, 0.225, 0.115)]
        self.put("body", loft_rect([(z0 + zz * k, hx * k, hy * k) for zz, hx, hy in levels]))
        if pose["dress"] == "frock":           # the coat's skirts, to the knee
            self.put("skirts", frustum(0.27 * k, 0.19 * k, z0 + 0.48 * k, z0 + 0.98 * k, segs=segs) + f" | scale(1,0.75,1)")
        if pose["dress"] == "jacket":          # a hem, and the collar turned up
            self.put("hem", bar(-0.2 * k, 0.2 * k, -0.13 * k, 0.13 * k, z0 + 0.84 * k, z0 + 0.98 * k))
            self.put("collar", frustum(0.105 * k, 0.085 * k, z0 + 1.41 * k, z0 + 1.52 * k, segs=segs))
        if suit:
            self.put("neck_ring", ring(0.14 * k, z0 + 1.42 * k, z0 + 1.5 * k, segs=segs + 4))
            if lod == 0:
                self.put("chest_unit", bar(-0.11 * k, 0.11 * k, -0.2 * k, -0.13 * k, z0 + 1.1 * k, z0 + 1.26 * k), mat="p1")
                for sx, name in ((-1, "r"), (1, "l")):
                    self.put(f"hose_{name}", tube([S((0.08 * sx, -0.19, 1.16)), S((0.2 * sx, -0.2, 1.0)),
                                                   S((0.21 * sx, -0.14, 0.9))], 0.018 * k), mat="p1")
        self.put("neck", ring(0.055 * k, z0 + 1.42 * k, z0 + 1.55 * k, segs=segs))
        self.put("head", ball(0.1 * k, S((0.0, -0.01, 1.66)), segs=segs + 2, rings=5, sz=1.15))
        self.hair(pose["hair"], S, k, lod)
        self.props(who, S, k, lod)

    def hair(self, style, S, k, lod):
        if style == "bald":                      # a fringe round the back, and a moustache
            if lod == 0:
                self.put("fringe", ball(0.095 * k, S((0.0, 0.02, 1.64)), segs=8, rings=4, sz=0.5), mat="p1")
                self.put("moustache", bar(-0.035 * k, 0.035 * k, -0.115 * k, -0.09 * k, S((0, 0, 1.6))[2], S((0, 0, 1.62))[2]),
                         mat="p1")
        elif style == "wild":                    # Einstein's: a great cloud of it, and a moustache
            self.put("hair", ball(0.13 * k, S((0.0, 0.03, 1.71)), segs=10, rings=5, sz=0.8), mat="p1")
            if lod == 0:
                for sx, name in ((-1, "r"), (1, "l")):
                    self.put(f"tuft_{name}", ball(0.07 * k, S((0.11 * sx, 0.04, 1.67)), segs=8, rings=4), mat="p1")
                self.put("moustache", bar(-0.045 * k, 0.045 * k, -0.12 * k, -0.09 * k, S((0, 0, 1.59))[2], S((0, 0, 1.62))[2]),
                         mat="p1")
        else:                                    # short, parted at the side (Edison's) or neat
            self.put("hair", ball(0.105 * k, S((0.0, 0.0, 1.71)), segs=10, rings=5, sz=0.6), mat="p1")

    def props(self, who, S, k, lod):
        if who == "goddard":                     # a slim rocket, upright at his right side
            x, y = -0.37, -0.08
            self.put("rocket", ring(0.05 * k, S((0, 0, 0.3))[2], S((0, 0, 1.4))[2], at=(x * k, y * k), segs=10), mat="p1")
            self.put("nose", frustum(0.05 * k, 0.0, S((0, 0, 1.4))[2], S((0, 0, 1.58))[2], at=(x * k, y * k)), mat="p1")
            if lod < 2:
                fin = f"extrude2d({plist([(0, 0), (0.1 * k, 0), (0.0, 0.22 * k)])}, {f(-0.006 * k)}, {f(0.006 * k)}) | rot(90,0,0)"
                for a in (0, 120, 240):
                    self.put(f"fin{a}", fin + f" | move({f(0.045 * k)},0,0)", heading=a,
                             at=(x * k, y * k, S((0, 0, 0.3))[2]), mat="p1")
        elif who == "edison":                    # the bulb up in his right hand
            x, y = -0.285, -0.235
            if lod == 2:
                self.put("bulb", bar((x - 0.06) * k, (x + 0.06) * k, (y - 0.06) * k, (y + 0.06) * k,
                                     S((0, 0, 1.8))[2], S((0, 0, 2.02))[2]), mat="p1")
                return
            self.put("bulb", ball(0.075 * k, S((x, y, 1.95)), segs=10, rings=6, sz=1.1), mat="p1")
            self.put("bulb_base", ring(0.032 * k, S((0, 0, 1.83))[2], S((0, 0, 1.89))[2], at=(x * k, y * k), segs=8), mat="p1")
        elif who == "einstein":                  # the atom: three orbits round a nucleus, held before him
            c = S((0.0, -0.33, 1.27))
            if lod == 2:
                self.put("atom", bar(c[0] - 0.2 * k, c[0] + 0.2 * k, c[1] - 0.03 * k, c[1] + 0.03 * k,
                                     c[2] - 0.2 * k, c[2] + 0.2 * k), mat="p1")
                return
            self.put("nucleus", ball(0.05 * k, c, segs=8, rings=4), mat="p1")
            for a in (0, 60, 120):
                # An ellipse as a polyline: Forma's arc_tube has 192 faces.
                m = 16 if lod == 0 else 10
                pts = [(0.2 * k * math.cos(2 * math.pi * q / m), 0.0, 0.075 * k * math.sin(2 * math.pi * q / m))
                       for q in range(m + 1)]
                pts[-1] = (pts[0][0], 0.0, pts[0][2] + 0.003 * k)    # the ends overlap, never coincide
                self.put(f"orbit{a}", tube(pts, 0.011 * k) + f" | rot(0,{a},0) | move{P(c)}", mat="p1")
        elif who == "astronaut":                 # the helmet, held before him at the waist
            c = S((0.0, -0.36, 1.08))
            if lod == 2:
                self.put("helmet", bar(c[0] - 0.16 * k, c[0] + 0.16 * k, c[1] - 0.16 * k, c[1] + 0.16 * k,
                                       c[2] - 0.15 * k, c[2] + 0.17 * k), mat="p1")
                return
            self.put("helmet", ball(0.165 * k, c, segs=12, rings=6, sz=1.05))
            self.put("visor", ball(0.12 * k, (c[0], c[1] - 0.075 * k, c[2] + 0.02 * k), segs=10, rings=5, sz=0.8), mat="p1")
            self.put("helmet_ring", ring(0.13 * k, c[2] - 0.2 * k, c[2] - 0.13 * k, at=(c[0], c[1]), segs=12))
        elif who == "engineer":                  # the card, held out flat towards whoever looks at him
            c = S((-0.03, -0.36, 1.32))
            w, d, h = 0.29 * k, 0.045 * k, 0.125 * k
            self.put("card", bar(c[0] - w / 2, c[0] + w / 2, c[1] - d / 2, c[1] + d / 2, c[2] - h / 2, c[2] + h / 2), mat="p1")
            if lod == 0:
                for sx, name in ((-1, "a"), (1, "b")):
                    self.put(f"fan_{name}", f"cyl({f(0.045 * k)}, {f(0.02 * k)}, segs=12, axis=y) | "
                                            f"move({f(c[0] + sx * 0.07 * k)},{f(c[1] - d / 2 - 0.005 * k)},{f(c[2])})")
                self.put("bracket", bar(c[0] + w / 2 - 0.005 * k, c[0] + w / 2 + 0.012 * k, c[1] - d / 2, c[1] + d / 2,
                                        c[2] - h / 2 - 0.02 * k, c[2] + h / 2), mat="p0")

    # -- the domed hall ----------------------------------------------------------
    def dome_hall(self):
        lod = self.lod
        R, n = ls.DRUM_R, ls.BAYS
        bay = 360.0 / n
        apo = R * math.cos(math.radians(bay / 2))          # the wall's face, mid-bay
        self.put("base", ring(ls.HALL_R, 0.0, 1.5, segs=48), mat="trim")
        self.put("drum", ring(R, 1.4, ls.DRUM_H, segs=n), heading=0.0, mat="trim")
        # The units below are drawn facing -y and turned out to their bay: heading 90 + its angle.
        portals = {0, 6, 12, 18}
        if lod < 3:
            if lod == 2:
                self.put("buttress", bar(-1.3, 1.3, -(R + 4.5), -(R - 1.0), 1.4, 30.0), mat="trim")
            else:
                # Stepped (Art Deco), each step a little narrower; a pinnacle on top (Gothic).
                self.put("buttress", bar(-1.3, 1.3, -ls.HALL_R + 0.3, -(R - 1.0), 1.4, 14.0)
                         + " | add(" + bar(-1.15, 1.15, -(R + 3.6), -(R - 1.0), 13.9, 26.0) + ")"
                         + " | add(" + bar(-1.0, 1.0, -(R + 2.2), -(R - 1.0), 25.9, 38.6) + ")", mat="trim")
                self.put("pinnacle", f"cone(1.0, 0.0, 8.0, segs=4, z0=38.5) | rot(0,0,45) | move(0,{f(-(R + 1.4))},0)", mat="trim")
            for k in range(n):
                a = bay * k
                self.placements.append(("buttress", 90.0 + a, (0.0, 0.0, 0.0)))
                if lod < 2:
                    self.placements.append(("pinnacle", 90.0 + a, (0.0, 0.0, 0.0)))
        # Lancet windows, mid-bay: dark glass, a mullion and a transom at LOD0.
        lancet = [(-2.6, 8.0), (2.6, 8.0), (2.6, 29.0), (1.6, 32.4), (0.0, 34.5), (-1.6, 32.4), (-2.6, 29.0)]
        self.put("window", f"extrude2d({plist(lancet)}, {f(apo - 0.05)}, {f(apo + 0.25)}) | rot(90,0,0)", mat="p2")
        if lod == 0:
            self.put("mullion", bar(-0.25, 0.25, -(apo + 0.45), -(apo - 0.1), 8.0, 33.8), mat="trim")
            self.put("transom", bar(-2.6, 2.6, -(apo + 0.45), -(apo - 0.1), 20.0, 20.6), mat="trim")
        # The portals: a projecting frame with a pointed gable, a tall dark door within.
        if lod < 3:
            gable = [(-5.5, 0.0), (5.5, 0.0), (5.5, 18.0), (0.0, 25.0), (-5.5, 18.0)]
            self.put("portal", f"extrude2d({plist(gable)}, {f(apo - 0.5)}, {f(apo + 3.5)}) | rot(90,0,0)", mat="trim")
            door = [(-3.0, 1.5), (3.0, 1.5), (3.0, 14.0), (0.0, 18.5), (-3.0, 14.0)]
            self.put("door", f"extrude2d({plist(door)}, {f(apo + 3.45)}, {f(apo + 3.75)}) | rot(90,0,0)", mat="p2")
        for k in range(n):
            a = bay * (k + 0.5)
            if k in portals and lod < 3:
                for key in ("portal", "door"):
                    self.placements.append((key, 90.0 + a, (0.0, 0.0, 0.0)))
                continue
            self.placements.append(("window", 90.0 + a, (0.0, 0.0, 0.0)))
            if lod == 0:
                self.placements.append(("mullion", 90.0 + a, (0.0, 0.0, 0.0)))
                self.placements.append(("transom", 90.0 + a, (0.0, 0.0, 0.0)))
        # The cornice, and the pointed dome on it.
        if lod < 3:
            self.put("cornice", ring(R + 1.2, ls.DRUM_H - 1.5, ls.DRUM_H + 0.3, segs=n), mat="trim")
        prof = ls.dome_profile({0: 10, 1: 8, 2: 6, 3: 4}[lod])
        self.put("dome", f"revolve({plist(prof)}, segs={n if lod < 3 else 16})", mat="trim")
        if lod < 2:
            # Twelve ribs over it, from the cornice to the lantern.
            rib = [(r + 0.55, 0.0, z) for r, z in prof if r > ls.LANTERN_R * 0.8]
            self.put("rib", tube(rib, 0.9), mat="trim")
            for k in range(12):
                self.placements.append(("rib", 30.0 * k, (0.0, 0.0, 0.0)))
        # The lantern: an octagon with dark openings, a spire and a gilt ball.
        zl = ls.DOME_TOP - 1.0
        self.put("lantern", ring(ls.LANTERN_R, zl, zl + 5.5, segs=8), mat="trim")
        self.put("spire", frustum(ls.LANTERN_R * 0.95, 0.2, zl + 5.4, ls.TOP - 0.9, segs=8), mat="trim")
        if lod < 2:
            self.put("opening", bar(-1.2, 1.2, -ls.LANTERN_R - 0.05, -ls.LANTERN_R + 0.5, zl + 1.2, zl + 4.6), mat="p2")
            for k in range(8):
                self.placements.append(("opening", 22.5 + 45.0 * k, (0.0, 0.0, 0.0)))
            self.put("finial", ball(0.6, (0.0, 0.0, ls.TOP - 0.6), segs=8, rings=4), mat="p3")


if __name__ == "__main__":
    fbr.run(ls.LANDMARKS, "landmarks", Landmarks, {},
            dict(note="Modelled in Forma. Placement is world/landmarks.bin (export_chunks.py); matched by name.",
                 axes="glTF Y-up; module-local (x, y, z up) = (x, -z, y) of glTF; see tools/landmark_shapes.py",
                 color=list(COL_STONE), palette=[list(c) for c in PALETTE]),
            "tools/forma_landmarks.py", bands=LOD_BANDS)
