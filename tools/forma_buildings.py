"""
forma_buildings.py  --  realistic LOD0 building exteriors, modelled in Forma.

    python3 forma_buildings.py [--out ../assets/models/buildings] [--types Cube,Court80] [--jobs 8]

For every type in the generator's catalogue this models the exterior in Forma-Pipe,
evaluates every piece with `forma eval --strict` (watertight, manifold), and packs
the result into one engine-ready glb. The engine draws it as the LOD0 exterior in
place of the greybox from prototypes.py; LOD1 and coarser are unchanged.

The models are built from prototypes.BuildingPlan, the plan every other LOD, the
glazing, the interior and the collision shell come from, so they agree by
construction on:

    footprint and height    the outer wall face is the footprint; nothing exceeds H
    window bays             same centres, same 1 x 2 m arched openings, same sills
    doors                   same positions and sizes, left open (the player walks in)
    courtyard               same pillar positions, carriage passage and wing depth
    wall thickness          inner face 1 cm short of WALL_T, where the interior's
                            plaster begins (so the two never z-fight)

What they add is the architecture: rusticated ground floor, plinth, quoins, string
courses, moulded window surrounds with keystones, hoods and pediments, a balcony
with an iron railing on the etage noble (and the top floor of tall types), a
bracketed main cornice, window casements, door surrounds, an arcaded courtyard.

Window glass is not modelled: prototypes.py's LOD0 glazing sits 8 cm behind the
outer face and carries the interior-mapping shader. Casements here sit just in
front of it, 3.5 to 7.5 cm back.

How it is built
---------------
Everything is a *unit*: a small Forma solid in a canonical frame, either wall-local
(x along the wall from its start corner, -y outward, z up) or building-local. A unit
is evaluated once and placed as many times as the plan needs, by rotating about Z
and translating here in Python. Only solids that genuinely need booleans get them:
each wall slab is a mitred prism with its own openings and rustication cut out, an
ornament like a window surround is cut once and then instanced. Two things forced
this. Forma's batch placement (`cut(u, at=[...])` with many points) comes out
non-manifold with a few dozen arched cutters, and applying the same cuts one at a
time to a whole building is quadratic (minutes per type). Per wall it is ~0.2-1 s.
Overlapping instances are not unioned; hidden faces inside the stone cost a few
triangles and nothing else.

Output, under --out:

    index.json               what the engine reads: type -> glb, materials, stats
    <NN>_<name>/lod0.glb     engine-ready mesh
    <NN>_<name>/units.forma  every unit's Forma-Pipe source, with its placement count

glb conventions: glTF Y-up, (x, y, z)_gltf = (x, z, -y) of building-local (X along
the street, Y into the block, Z up, origin at the middle of the street edge, as in
prototypes.py). One primitive per material, named for it; POSITION, NORMAL and
TEXCOORD_0 in metres on the wall-phased scheme prototypes.py uses, so the facade
shader's masonry lines up with LOD1. Tangents are left out: each face's is its
horizontal direction, (-n.y, n.x, 0) normalised, or +X on near-horizontal faces.

Needs the `forma` CLI on PATH (or --forma). Plain CPython + numpy otherwise.
"""

import argparse
import concurrent.futures as cf
import json
import math
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import prototypes as pt  # noqa: E402  (pulls in paris_city as pt.pc)

pc = pt.pc

# --------------------------------------------------------------------------- #
# Materials, matched by name in the engine (src/world/building_models.cpp). The
# engine takes facade colour from the manifest's building material, the rest from here.
# --------------------------------------------------------------------------- #
MATERIALS = [
    ("facade", (0.80, 0.74, 0.62), 0.85),   # wall masonry
    ("trim",   (0.88, 0.84, 0.75), 0.75),   # dressed limestone: mouldings, surrounds, cornice
    ("roof",   (0.40, 0.44, 0.48), 0.55),   # zinc
    ("iron",   (0.07, 0.08, 0.08), 0.45),   # wrought iron railings
    ("frame",  (0.74, 0.73, 0.68), 0.60),   # painted casements
]
MAT_INDEX = {name: i for i, (name, _, _) in enumerate(MATERIALS)}

# Facade numbers not in prototypes.py. Projections stay within BALCONY_OUT of the
# wall face; nothing rises above the type's height.
W, R = pt.WINDOW_W, pt.ARCH_R
RECT = pt.WINDOW_H - pt.ARCH_R              # window jamb height, sill to springline
SURROUND = 0.15                             # moulded band round each window
CUT_OUT, CUT_IN = 1.0, 0.3                  # opening cutters: outward reach, inward reach
PLINTH_H = 0.7
COURSE_H = 0.22                             # string course
CORNICE = [  # (outset, from, to), metres down from the roofline
    (0.10, 1.00, 0.79),
    (0.04, 0.80, 0.44),
    (0.22, 0.45, 0.29),
    (0.45, 0.30, 0.00),
]
BALCONY_OUT = 0.75
RAIL_W = 0.69                               # railing line, out from the wall face
BALUSTER_PITCH = 0.24
MODILLION_PITCH = 1.0
ROOF_DROP = 0.05                            # roof plate sits this far below the cornice top
QUOIN_COURSE = 0.55
GROOVE_PITCH = 0.5                          # ground-floor rustication
CASEMENT = (0.035, 0.075)                   # casement depth range behind the wall face
SEGS = 16                                   # full-circle segments: 8 per arch, like LOD0
VARIANTS = 6                                # op orders to try before giving up on a unit


# --------------------------------------------------------------------------- #
# Forma-Pipe text helpers
# --------------------------------------------------------------------------- #
def f(x):
    s = f"{x:.4f}".rstrip("0").rstrip(".")
    return "0" if s in ("-0", "") else s


def P(p):
    return "(" + ",".join(f(c) for c in p) + ")"


def plist(pts):
    return "[" + ",".join(P(p) for p in pts) + "]"


def offset_quad(q, w):
    """Positive w grows the quad outward, negative shrinks it (mitred corners)."""
    out = pc.inset_quad(q, -w)
    if out is None:
        raise ValueError(f"cannot offset footprint by {w}")
    return out


def ring(outer, inner, z0, z1):
    return f"extrude2d({plist(outer)}, {f(z0)}, {f(z1)}, holes=[{plist(inner)}])"


def arch(half_w, rect, y, depth, z0=0.0):
    """An arched shape in the x-z plane: jambs from z0 up to `rect`, semicircular head,
    `depth` thick along y, centred on y."""
    return (f"box({f(2 * half_w)}, {f(depth)}, {f(rect - z0)}, at=(0,{f(y)},0), z0={f(z0)})"
            f" | add(cyl({f(half_w)}, {f(depth)}, segs={SEGS}, axis=y, at=(0,{f(y)},{f(rect)})))")


def cutter(half_w, rect, z0=0.0):
    """Opening cutter: reaches CUT_OUT outside the wall face and CUT_IN inside it."""
    return arch(half_w, rect, (CUT_IN - CUT_OUT) / 2.0, CUT_OUT + CUT_IN, z0)


WINDOW_CUT = cutter(W / 2.0, RECT)


def door_cut(d):
    # Down below ground, so the cut clears the plinth and the curvature sink.
    return cutter(d["width"] / 2.0, d["height"] - d["radius"], z0=-0.5)


def shop_cut(s):
    """A shopfront's opening, square-headed; one that comes down to the ground also clears the plinth."""
    z0 = s["sill"] if s["sill"] > 0.0 else -0.5
    return (f"box({f(s['width'])}, {f(CUT_OUT + CUT_IN)}, {f(s['sill'] + s['height'] - z0)}, "
            f"at=(0,{f((CUT_IN - CUT_OUT) / 2.0)},0), z0={f(z0)})")


class Unit:
    """A Forma solid: `base | op | op ...`. A run of consecutive adds (or cuts)
    commutes, and Forma's booleans, though robust, are not order-independent, so
    text(variant) reorders within runs and the driver retries until --strict passes."""

    def __init__(self, key, material, base):
        self.key, self.material, self.base = key, material, base
        self.defs = {}                   # helper name -> expression
        self.ops = []                    # (kind, text)

    def add(self, expr, at=None):
        self._op("add", expr, at)
        return self

    def cut(self, expr, at=None):
        self._op("cut", expr, at)
        return self

    def _op(self, kind, expr, at):
        name = next((k for k, v in self.defs.items() if v == expr), None)
        if name is None:
            name = f"h{len(self.defs) + 1}"
            self.defs[name] = expr
        if at is None:
            self.ops.append((kind, f"{kind}({name})"))
        else:
            # One instance per op: batch placement goes non-manifold, see the docstring.
            for p in at:
                self.ops.append((kind, f"{kind}({name}, at=[{P(p)}])"))

    def text(self, variant=0):
        runs = []
        for kind, op in self.ops:
            if runs and runs[-1][0] == kind:
                runs[-1][1].append(op)
            else:
                runs.append((kind, [op]))
        ops = []
        for k, (_, run) in enumerate(runs):
            run = list(run)
            if variant == 1:
                run.reverse()
            elif variant > 1:
                random.Random(variant * 7919 + k).shuffle(run)
            ops += run
        mname, rgb, rough = MATERIALS[MAT_INDEX[self.material]]
        lines = [f"{k} = {v}" for k, v in self.defs.items()]
        lines.append(f"{self.key} = {self.base}")
        lines += [f"  | {op}" for op in ops]
        lines.append(f'  | mat("{mname}", color={P(rgb)}, metallic={"0.6" if mname == "iron" else "0"}, '
                     f"roughness={f(rough)})")
        return "\n".join(lines) + "\n"


# --------------------------------------------------------------------------- #
# The model
# --------------------------------------------------------------------------- #
class Model:
    """Units and their placements for one building type."""

    def __init__(self, plan):
        self.plan = plan
        self.H = plan.height
        self.fp = plan.footprint
        self.nf = len(plan.floors)
        self.walls = plan.walls
        # A CCW footprint's outward normal is the right normal of each wall, which is
        # exactly where rotating the local -y axis by the wall's heading puts it.
        self.heading = [math.degrees(math.atan2(w["frame"].d[1], w["frame"].d[0])) for w in self.walls]
        floors = {2} | ({self.nf - 1} if self.nf >= 5 else set())
        self.balcony_floors = sorted(b for b in floors if 0 < b < self.nf)
        self.units = {}                  # key -> Unit
        self.placements = []             # (key, heading degrees, (x, y, z))
        self.build()

    # -- bookkeeping -------------------------------------------------------
    def unit(self, key, material, base):
        if key not in self.units:
            self.units[key] = Unit(key, material, base)
        return self.units[key]

    def place(self, key, heading, points):
        for p in points:
            self.placements.append((key, heading, tuple(float(c) for c in p)))

    def at(self, wi, u, z, w=0.0):
        return self.walls[wi]["frame"].xyz(u, z, w)

    def windows(self, wi, floor):
        """Bay centres open on a wall at a floor, as prototypes.emit_exterior opens them."""
        return [u for u in self.plan.bays[wi]
                if not (floor == 0 and self.plan.openings_blocked(wi, u))]

    @staticmethod
    def to_local(pts, origin, heading):
        c, s = math.cos(math.radians(heading)), math.sin(math.radians(heading))
        return [(c * (x - origin[0]) + s * (y - origin[1]), -s * (x - origin[0]) + c * (y - origin[1]))
                for x, y in pts]

    def floor_variant(self, fi):
        if fi == 0:
            return "ground"
        if fi == 2:
            return "pediment"
        if fi == 3 or (fi == 1 and self.nf <= 4):
            return "hood"
        if fi == self.nf - 1:
            return "plain"
        return "key"

    # -- everything ----------------------------------------------------------
    def build(self):
        self.facade()
        self.trim_rings()
        self.window_trim()
        self.quoins()
        self.modillions()
        self.balcony_consoles()
        self.door_trim()
        if self.plan.courtyard:
            self.passage_tunnel()
            self.arcade()
        self.roof()
        self.iron()
        self.frames()

    # -- facade: one mitred slab per wall, openings and rustication cut ---------
    def facade(self):
        # 1 cm short of WALL_T: the interior part's plaster is a face at exactly WALL_T,
        # and a coincident inner face here would z-fight with it from inside the rooms.
        inner = offset_quad(self.fp, -(pt.WALL_T - 0.01))
        for wi, wall in enumerate(self.walls):
            a, L = wall["a"], wall["length"]
            poly = self.to_local([self.fp[wi], self.fp[(wi + 1) % 4], inner[(wi + 1) % 4], inner[wi]],
                                 a, self.heading[wi])
            u = self.unit(f"wall{wi}", "facade", f"extrude2d({plist(poly)}, 0, {f(self.H - ROOF_DROP)})")
            for d in (self.plan.doors if wi == 0 else []):
                u.cut(door_cut(d), [(d["u"], 0.0, 0.0)])
            for s in self.plan.shop_openings(wi):
                u.cut(shop_cut(s), [(s["u"], 0.0, 0.0)])
            u.cut(WINDOW_CUT, [(b, 0.0, fl + pt.WINDOW_SILL)
                               for fi, fl in enumerate(self.plan.floors) for b in self.windows(wi, fi)])
            # Rusticated ground floor: shallow channels, at 0.8 + 0.5k m so each sits at
            # least 10 cm from every sill, springline and crown (a channel grazing an
            # arch's apex leaves slivers the booleans can't close).
            groove = f"box({f(L + 2)}, 0.075, 0.035, at=({f(L / 2)},-0.0125,0), z0=0)"
            z, zs = PLINTH_H + 0.1, []
            while z < pt.STORY - 0.5:
                zs.append((0.0, 0.0, z))
                z += GROOVE_PITCH
            u.cut(groove, zs)
            self.place(u.key, self.heading[wi], [(a[0], a[1], 0.0)])

    # -- trim: dressed stone -------------------------------------------------
    def trim_rings(self):
        fp, H = self.fp, self.H
        inside = offset_quad(fp, -0.02)
        plinth = self.unit("plinth", "trim", ring(offset_quad(fp, 0.06), inside, 0.0, PLINTH_H))
        for d in self.plan.doors:                       # the street wall's heading is 0
            plinth.cut(door_cut(d), [self.at(0, d["u"], 0.0)])
        for wi, h in enumerate(self.heading):
            for s in self.plan.shop_openings(wi):
                plinth.cut(shop_cut(s) + f" | rot(0,0,{f(h)})", [self.at(wi, s["u"], 0.0)])
        self.place("plinth", 0.0, [(0, 0, 0)])

        self.unit("course", "trim", ring(offset_quad(fp, 0.06), inside, 0.0, COURSE_H))
        self.place("course", 0.0, [(0, 0, fl - 0.02) for fi, fl in enumerate(self.plan.floors)
                                   if fi > 0 and fi not in self.balcony_floors])
        if self.balcony_floors:
            self.unit("balcony", "trim", ring(offset_quad(fp, BALCONY_OUT), inside, 0.0, 0.18))
            self.place("balcony", 0.0, [(0, 0, self.plan.floors[b] - 0.02) for b in self.balcony_floors])
        for k, (out, top, bot) in enumerate(CORNICE):
            self.unit(f"cornice{k}", "trim", ring(offset_quad(fp, out), inside, H - top, H - bot))
            self.place(f"cornice{k}", 0.0, [(0, 0, 0)])

    def window_trim(self):
        surround = arch(W / 2 + SURROUND, RECT, -0.04, 0.10)
        sill = f"box({f(W + 0.5)}, 0.2, 0.12, at=(0,-0.08,0), z0=-0.12)"
        corbels = (f"box(0.12, 0.12, 0.2, at=({f(-(W / 2 + 0.12))},-0.05,0), z0=-0.31)"
                   f" | add(box(0.12, 0.12, 0.2, at=({f(W / 2 + 0.12)},-0.05,0), z0=-0.31))")
        crown = RECT + R
        key = f"box(0.24, 0.14, 0.42, at=(0,-0.06,0), z0={f(crown - 0.1)})"
        hood = (f"box({f(W + 0.9)}, 0.22, 0.14, at=(0,-0.1,0), z0={f(crown + 0.32)})"
                f" | add(box(0.16, 0.16, 0.36, at=({f(-(W / 2 + 0.3))},-0.07,0), z0={f(crown - 0.04)}))"
                f" | add(box(0.16, 0.16, 0.36, at=({f(W / 2 + 0.3)},-0.07,0), z0={f(crown - 0.04)}))")
        # Triangular pediment over an entablature, stood up in the wall plane:
        # rot(90,0,0) turns polygon y into z and runs the extrusion out along -y.
        hw, base = W / 2 + 0.5, crown + 0.32
        ped = (f"box({f(2 * hw)}, 0.22, 0.14, at=(0,-0.1,0), z0={f(base)})"
               f" | add(extrude2d([({f(-hw)},0),({f(hw)},0),(0,0.48)], -0.02, 0.18) | rot(90,0,0)"
               f" | move(0,0,{f(base + 0.12)}))")
        extras = {"ground": [], "plain": [], "key": [corbels, key],
                  "hood": [corbels, key, hood], "pediment": [corbels, ped]}
        used = {self.floor_variant(fi) for fi in range(self.nf)}
        for v, adds in extras.items():
            if v not in used:
                continue
            u = self.unit(f"win_{v}", "trim", surround)
            u.add(sill)
            for e in adds:
                u.add(e)
            u.cut(WINDOW_CUT)
        for wi in range(len(self.walls)):
            for fi, fl in enumerate(self.plan.floors):
                self.place(f"win_{self.floor_variant(fi)}", self.heading[wi],
                           [self.at(wi, b, fl + pt.WINDOW_SILL) for b in self.windows(wi, fi)])

    def quoins(self):
        """Alternating long and short blocks up each corner, clear of the first window
        surround on the wall. The far end of a wall is the next wall's start, so its
        bond is offset by one course."""
        z_top = self.H - CORNICE[0][1] - 0.05
        for wi, wall in enumerate(self.walls):
            L, bays = wall["length"], self.plan.bays[wi]
            room = (bays[0] - W / 2 - SURROUND - 0.1) if bays else L / 2 - 1.0
            long_ = min(0.9, room)
            if long_ < 0.35:
                continue
            for size, ln in (("L", long_), ("S", max(0.3, long_ * 0.6))):
                for side, cx in ((0, ln / 2), (1, -ln / 2)):
                    self.unit(f"quoin{wi}{size}{side}", "trim",
                              f"box({f(ln)}, 0.11, {f(QUOIN_COURSE - 0.05)}, at=({f(cx)},-0.025,0), z0=0)")
            z, n = PLINTH_H + 0.03, 0
            while z + QUOIN_COURSE <= z_top:
                a, b = ("L", "S") if n % 2 == 0 else ("S", "L")
                self.place(f"quoin{wi}{a}0", self.heading[wi], [self.at(wi, 0.0, z)])
                self.place(f"quoin{wi}{b}1", self.heading[wi], [self.at(wi, L, z)])
                z += QUOIN_COURSE
                n += 1

    def modillions(self):
        """Brackets under the cornice's corona."""
        top, bot = CORNICE[2][1], CORNICE[2][2]
        self.unit("modillion", "trim", f"box(0.14, 0.42, {f(top - bot + 0.14)}, at=(0,-0.2,0), z0=0)")
        for wi, wall in enumerate(self.walls):
            n = int(wall["length"] // MODILLION_PITCH)
            if n < 2:
                continue
            step = wall["length"] / n
            self.place("modillion", self.heading[wi],
                       [self.at(wi, step * (k + 0.5), self.H - top - 0.14) for k in range(n)])

    def balcony_consoles(self):
        if not self.balcony_floors:
            return
        self.unit("console", "trim", "box(0.22, 0.62, 0.4, at=(0,-0.3,0), z0=0)").add(
            "box(0.22, 0.3, 0.3, at=(0,-0.15,0), z0=-0.3)")
        for wi, wall in enumerate(self.walls):
            L, bays = wall["length"], self.plan.bays[wi]
            us = sorted({round(b + s * pt.BAY / 2.0, 3) for b in bays for s in (-1, 1)})
            us = [u for u in us if 0.4 <= u <= L - 0.4] or [L / 2.0]
            self.place("console", self.heading[wi],
                       [self.at(wi, u, self.plan.floors[b] - 0.42) for b in self.balcony_floors for u in us])

    def door_trim(self):
        for d in self.plan.doors:
            hw, rect = d["width"] / 2.0, d["height"] - d["radius"]
            pil = 0.35 if d["kind"] == "carriage" else 0.3
            key = f"door_{d['kind']}"
            u = self.unit(key, "trim", f"box({f(pil)}, 0.14, {f(rect)}, at=({f(-(hw + pil / 2))},-0.05,0), z0=0)")
            if not u.ops:
                u.add(f"box({f(pil)}, 0.14, {f(rect)}, at=({f(hw + pil / 2)},-0.05,0), z0=0)")
                u.add(f"cyl({f(d['radius'] + pil)}, 0.12, segs={SEGS}, axis=y, at=(0,-0.04,{f(rect)}))")
                u.add(f"box(0.32, 0.18, 0.55, at=(0,-0.07,0), z0={f(d['height'] - 0.2)})")
                u.add(f"box({f(2 * (hw + pil) + 0.5)}, 0.26, 0.18, at=(0,-0.11,0), "
                      f"z0={f(d['height'] + pil + 0.12)})")
                u.cut(door_cut(d))
            self.place(key, self.heading[0], [self.at(0, d["u"], 0.0)])

    # -- courtyard -------------------------------------------------------------
    def passage_tunnel(self):
        """Walls and ceiling of the carriage passage through the street wing, from the
        street face to the courtyard arcade, as prototypes._passage lines it."""
        pw, ph, t = pt.PASSAGE_W, pt.PASSAGE_H, pt.WALL_T
        depth = pc.COURTYARD_WALL - pt.PILLAR / 2.0 + 0.02
        u = self.unit("tunnel", "facade",
                      f"box({f(t)}, {f(depth)}, {f(ph + 0.2)}, at=({f(-(pw / 2 + t / 2))},{f(depth / 2)},0), z0=0)")
        u.add(f"box({f(t)}, {f(depth)}, {f(ph + 0.2)}, at=({f(pw / 2 + t / 2)},{f(depth / 2)},0), z0=0)")
        u.add(f"box({f(pw + 2 * t)}, {f(depth)}, 0.2, at=(0,{f(depth / 2)},0), z0={f(ph)})")
        self.place("tunnel", self.heading[0], [self.at(0, self.walls[0]["length"] / 2.0, 0.0)])

    def arcade(self):
        """The inner ring is an arcade: a basket arch between each pair of the plan's
        pillars on every floor, with a parapet on the upper galleries."""
        H, half = self.H, pt.PILLAR / 2.0
        band_out = offset_quad(self.fp, -(pc.COURTYARD_WALL - half))
        band_in = offset_quad(self.fp, -(pc.COURTYARD_WALL + half))
        spring, rise = 3.0, 1.2
        for j, wall in enumerate(pt.BuildingPlan._walls(self.plan.inner, outward=False)):
            a, L = wall["a"], wall["length"]
            heading = math.degrees(math.atan2(wall["frame"].d[1], wall["frame"].d[0]))
            poly = self.to_local([band_out[j], band_out[(j + 1) % 4], band_in[(j + 1) % 4], band_in[j]],
                                 a, heading)
            u = self.unit(f"arcade{j}", "trim", f"extrude2d({plist(poly)}, 0, {f(H - ROOF_DROP)})")
            n = pt.arcade_bays(j, L)
            pitch = L / n
            # On a tapered courtyard the band's ends are mitred at a slant; keep the end
            # arches off the mitre face, or the cut leaves a sliver of it.
            lo_lim = max(poly[0][0], poly[3][0]) + 0.15
            hi_lim = min(poly[1][0], poly[2][0]) - 0.15
            for k in range(n):
                lo = max(pitch * k + half, lo_lim)
                hi = min(pitch * (k + 1) - half, hi_lim)
                ow = round(hi - lo, 3)
                if ow < 1.0:
                    continue
                for z0, floors in ((-0.5, self.plan.floors[:1]), (1.0, self.plan.floors[1:])):
                    shape = (f"box({f(ow)}, 1.2, {f(spring - z0)}, z0={f(z0)})"
                             f" | add(cyl({f(ow / 2)}, 1.2, segs=24, axis=y) | scale(1,1,{f(rise / (ow / 2))})"
                             f" | move(0,0,{f(spring)}))")
                    u.cut(shape, [((lo + hi) / 2.0, 0.0, fl) for fl in floors])
            self.place(u.key, heading, [(a[0], a[1], 0.0)])
        lip = offset_quad(self.fp, -(pc.COURTYARD_WALL + half - 0.02))
        self.unit("court_cornice", "trim",
                  ring(lip, offset_quad(self.fp, -(pc.COURTYARD_WALL + half + 0.3)), H - 0.5, H))
        self.place("court_cornice", 0.0, [(0, 0, 0)])
        self.unit("court_course", "trim",
                  ring(lip, offset_quad(self.fp, -(pc.COURTYARD_WALL + half + 0.06)), 0.0, 0.2))
        self.place("court_course", 0.0, [(0, 0, fl) for fl in self.plan.floors[1:]])

    # -- roof, iron, casements ---------------------------------------------------
    def roof(self):
        outer = offset_quad(self.fp, -(pt.WALL_T - 0.01))
        top = self.H - ROOF_DROP
        if self.plan.courtyard:
            inner = offset_quad(self.fp, -(pc.COURTYARD_WALL + pt.PILLAR / 2.0 - 0.01))
            self.unit("roof", "roof", ring(outer, inner, top - 0.4, top))
        else:
            self.unit("roof", "roof", f"extrude2d({plist(outer)}, {f(top - 0.4)}, {f(top)})")
        self.place("roof", 0.0, [(0, 0, 0)])

    def iron(self):
        if not self.balcony_floors:
            return
        fp = self.fp
        levels = [self.plan.floors[b] for b in self.balcony_floors]
        self.unit("rail_top", "iron", ring(offset_quad(fp, RAIL_W + 0.025), offset_quad(fp, RAIL_W - 0.025), 0, 0.06))
        self.unit("rail_bottom", "iron", ring(offset_quad(fp, RAIL_W + 0.02), offset_quad(fp, RAIL_W - 0.02), 0, 0.04))
        self.place("rail_top", 0.0, [(0, 0, z + 1.06) for z in levels])
        self.place("rail_bottom", 0.0, [(0, 0, z + 0.24) for z in levels])
        self.unit("baluster", "iron", f"box(0.022, 0.022, 0.84, at=(0,{f(-RAIL_W)},0), z0=0)")
        for wi, wall in enumerate(self.walls):
            n = max(1, int(wall["length"] // BALUSTER_PITCH))
            step = wall["length"] / n
            self.place("baluster", self.heading[wi],
                       [self.at(wi, step * (k + 0.5), z + 0.24) for z in levels for k in range(n)])
        self.unit("post", "iron", "box(0.06, 0.06, 0.92, z0=0)")
        self.place("post", 0.0, [(x, y, z + 0.2) for z in levels for x, y in offset_quad(fp, RAIL_W)])

    def frames(self):
        y0, y1 = CASEMENT
        y, d, bar = (y0 + y1) / 2.0, y1 - y0, 0.07
        u = self.unit("casement", "frame", arch(W / 2, RECT, y, d))
        u.cut(arch(W / 2 - bar, RECT, y, 0.3, z0=bar))
        u.add(f"box(0.05, {f(d)}, {f(RECT + R - bar)}, at=(0,{f(y)},0), z0={f(bar / 2)})")
        u.add(f"box({f(W - bar)}, {f(d)}, 0.05, at=(0,{f(y)},0), z0={f(RECT - 0.025)})")
        for wi in range(len(self.walls)):
            self.place("casement", self.heading[wi],
                       [self.at(wi, b, fl + pt.WINDOW_SILL)
                        for fi, fl in enumerate(self.plan.floors) for b in self.windows(wi, fi)])


# --------------------------------------------------------------------------- #
# Forma evaluation and glb I/O
# --------------------------------------------------------------------------- #
def run_forma(forma, unit, out_glb):
    """Evaluates a unit with --strict, retrying op orders until the result is
    watertight and manifold. Returns (seconds, source that succeeded, variant)."""
    t0 = time.time()
    errors = []
    variants = VARIANTS if len(unit.ops) > 1 else 1
    for variant in range(variants):
        text = unit.text(variant)
        if os.path.exists(out_glb):
            os.remove(out_glb)
        r = subprocess.run([forma, "eval", "--strict", "--out", out_glb, "-"], input=text,
                           capture_output=True, text=True)
        rows = [ln for ln in r.stdout.splitlines() if ln.startswith(f"- {unit.key}:")]
        ok = (r.returncode == 0 and r.stdout.startswith("OK") and os.path.exists(out_glb)
              and rows and all("WT=ok" in ln and " NM=0 " in ln for ln in rows))
        if ok:
            return time.time() - t0, text, variant
        errors.append(((r.stdout + r.stderr).strip().splitlines() or ["?"])[0])
    raise RuntimeError(f"forma failed on unit {unit.key} in all {variants} op orders: {errors}")


def read_glb(path):
    """Positions, normals and triangle indices of the first primitive in a glb."""
    data = open(path, "rb").read()
    magic, _, _ = struct.unpack_from("<4sII", data, 0)
    assert magic == b"glTF", path
    jlen, _ = struct.unpack_from("<I4s", data, 12)
    doc = json.loads(data[20:20 + jlen])
    blen, _ = struct.unpack_from("<I4s", data, 20 + jlen)
    blob = data[28 + jlen:28 + jlen + blen]
    prim = doc["meshes"][0]["primitives"][0]

    def acc(i):
        a = doc["accessors"][i]
        bv = doc["bufferViews"][a["bufferView"]]
        comps = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
        dtype = {5126: np.float32, 5125: np.uint32, 5123: np.uint16}[a["componentType"]]
        off = bv.get("byteOffset", 0) + a.get("byteOffset", 0)
        arr = np.frombuffer(blob, dtype=dtype, count=a["count"] * comps, offset=off)
        return arr.reshape(a["count"], comps) if comps > 1 else arr

    pos = acc(prim["attributes"]["POSITION"]).astype(np.float64)
    nrm = acc(prim["attributes"]["NORMAL"]).astype(np.float64)
    idx = acc(prim["indices"]).astype(np.int64).reshape(-1, 3)
    return pos, nrm, idx


def evaluate_units(model, forma, jobs):
    """Runs every unit through Forma, in parallel. Returns key -> (pos, nrm, idx), and
    key -> (source, variant, seconds)."""
    tmp = tempfile.mkdtemp(prefix="forma_")
    try:
        def work(u):
            path = os.path.join(tmp, f"{u.key}.glb")
            dt, text, variant = run_forma(forma, u, path)
            return u.key, read_glb(path), text, variant, dt

        meshes, sources = {}, {}
        with cf.ThreadPoolExecutor(max_workers=jobs) as ex:
            for key, mesh, text, variant, dt in ex.map(work, model.units.values()):
                meshes[key] = mesh
                sources[key] = (text, variant, dt)
        return meshes, sources
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def instance(model, meshes):
    """Places every unit; returns material -> (triangles (T, 3, 3), normals (T, 3))."""
    out = {}
    for key, heading, p in model.placements:
        pos, nrm, idx = meshes[key]
        if len(idx) == 0:
            continue
        c, s = math.cos(math.radians(heading)), math.sin(math.radians(heading))
        rot = np.array([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]])
        tri = pos[idx] @ rot.T + np.array(p)
        vn = nrm[idx].mean(axis=1) @ rot.T
        out.setdefault(model.units[key].material, []).append((tri, vn))
    return {m: (np.concatenate([t for t, _ in v]), np.concatenate([n for _, n in v])) for m, v in out.items()}


def surface_frames(plan, tri, vn):
    """Per triangle: unit normal, tangent and metric UVs on prototypes.py's scheme.
    Faces on a wall plane use that wall's phased u; other upright faces use their own
    horizontal direction; near-horizontal faces use plan coordinates."""
    fn = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
    ln = np.linalg.norm(fn, axis=1)
    keep = ln > 1e-12
    fn[keep] /= ln[keep, None]
    flip = (fn * vn).sum(axis=1) < 0           # orient like forma's flat normals
    fn[flip] *= -1

    T = len(tri)
    tan = np.zeros((T, 3))
    uv = np.zeros((T, 3, 2))
    horiz = np.abs(fn[:, 2]) > 0.7
    tan[horiz] = (1.0, 0.0, 0.0)
    uv[horiz] = tri[horiz][:, :, :2]

    side = ~horiz
    t = np.stack([-fn[:, 1], fn[:, 0], np.zeros(T)], axis=1)
    t[side] /= np.maximum(np.linalg.norm(t[side], axis=1)[:, None], 1e-9)
    tan[side] = t[side]
    uv[side, :, 0] = (tri[side] * t[side][:, None, :]).sum(axis=2)
    uv[side, :, 1] = tri[side][:, :, 2]

    centroid = tri.mean(axis=1)
    for wall in plan.walls:
        fr = wall["frame"]
        d = np.array([fr.d[0], fr.d[1], 0.0])
        n = np.array([fr.n[0], fr.n[1], 0.0])
        o = np.array([fr.o[0], fr.o[1], 0.0])
        rel = centroid - o
        on = side & ((fn @ n) > 0.95) & (np.abs(rel @ n) < 1.0)
        on &= (rel @ d > -1.0) & (rel @ d < wall["length"] + 1.0)
        if on.any():
            tan[on] = d
            uv[on, :, 0] = (tri[on] - o) @ d + fr.u_offset
            uv[on, :, 1] = tri[on][:, :, 2]
    return fn, tan, uv, keep


def pack(plan, tri, vn):
    """Welded vertex and index arrays: (N, 12) float32 [pos, nrm, tan.xyz, 1, uv], (M, 3)."""
    fn, tan, uv, keep = surface_frames(plan, tri, vn)
    tri, fn, tan, uv = tri[keep], fn[keep], tan[keep], uv[keep]
    T = len(tri)
    v = np.zeros((T * 3, 12), dtype=np.float32)
    v[:, 0:3] = tri.reshape(-1, 3)
    v[:, 3:6] = np.repeat(fn, 3, axis=0)
    v[:, 6:9] = np.repeat(tan, 3, axis=0)
    v[:, 9] = 1.0
    v[:, 10:12] = uv.reshape(-1, 2)
    # Flat shading keeps each planar face's corners identical: weld them.
    q = np.round(v.astype(np.float64) * 1e4).astype(np.int64)
    _, first, inverse = np.unique(q, axis=0, return_index=True, return_inverse=True)
    order = np.argsort(first)
    remap = np.empty_like(order)
    remap[order] = np.arange(len(order))
    verts = v[first[order]]
    tris = remap[inverse.reshape(-1)].astype(np.uint32).reshape(-1, 3)
    good = (tris[:, 0] != tris[:, 1]) & (tris[:, 1] != tris[:, 2]) & (tris[:, 0] != tris[:, 2])
    return verts, tris[good]


def write_glb(path, parts, name):
    """parts: [(material index, verts (N, 12) building-local Z-up, tris (M, 3))].
    Writes glTF Y-up: (x, y, z)_gltf = (x, z, -y)_local, for positions, normals, tangents."""
    def to_gltf(a):
        return np.stack([a[:, 0], a[:, 2], -a[:, 1]], axis=1)

    bin_ = bytearray()
    views, accessors, prims, materials = [], [], [], []

    def push(arr, target, typ, ctype, minmax=False):
        while len(bin_) % 4:
            bin_.append(0)
        raw = np.ascontiguousarray(arr).tobytes()
        views.append(dict(buffer=0, byteOffset=len(bin_), byteLength=len(raw), target=target))
        bin_.extend(raw)
        a = dict(bufferView=len(views) - 1, componentType=ctype, count=int(arr.shape[0]), type=typ)
        if minmax:
            a["min"] = [float(x) for x in arr.min(axis=0)]
            a["max"] = [float(x) for x in arr.max(axis=0)]
        accessors.append(a)
        return len(accessors) - 1

    for mi, verts, tris in parts:
        mname, rgb, rough = MATERIALS[mi]
        materials.append(dict(name=mname, pbrMetallicRoughness=dict(
            baseColorFactor=[*rgb, 1.0], metallicFactor=0.6 if mname == "iron" else 0.0,
            roughnessFactor=rough)))
        p = to_gltf(verts[:, 0:3]).astype(np.float32)
        n = to_gltf(verts[:, 3:6]).astype(np.float32)
        uv = verts[:, 10:12].astype(np.float32)
        # No TANGENT: every face's tangent is its horizontal direction, (-n.y, n.x, 0)
        # normalised, or +X on near-horizontal faces, which the loader rebuilds exactly.
        attrs = dict(POSITION=push(p, 34962, "VEC3", 5126, True), NORMAL=push(n, 34962, "VEC3", 5126),
                     TEXCOORD_0=push(uv, 34962, "VEC2", 5126))
        ind = push(tris.reshape(-1).astype(np.uint32), 34963, "SCALAR", 5125)
        prims.append(dict(attributes=attrs, indices=ind, material=len(materials) - 1, mode=4))

    while len(bin_) % 4:
        bin_.append(0)
    doc = dict(asset=dict(version="2.0", generator="eschaton tools/forma_buildings.py"),
               scene=0, scenes=[dict(nodes=[0])], nodes=[dict(mesh=0, name=name)],
               meshes=[dict(name=name, primitives=prims)], materials=materials,
               buffers=[dict(byteLength=len(bin_))], bufferViews=views, accessors=accessors)
    js = json.dumps(doc, separators=(",", ":")).encode()
    while len(js) % 4:
        js += b" "
    total = 12 + 8 + len(js) + 8 + len(bin_)
    with open(path, "wb") as fh:
        fh.write(struct.pack("<4sII", b"glTF", 2, total))
        fh.write(struct.pack("<I4s", len(js), b"JSON") + js)
        fh.write(struct.pack("<I4s", len(bin_), b"BIN\0") + bytes(bin_))


# --------------------------------------------------------------------------- #
# Checks: the model must stand exactly where the plan says
# --------------------------------------------------------------------------- #
def check(plan, parts):
    problems = []
    allv = np.concatenate([v[:, 0:3] for _, v, _ in parts])
    if allv[:, 2].max() > plan.height + 1e-3:
        problems.append(f"rises to {allv[:, 2].max():.3f} m, above its height {plan.height}")
    if allv[:, 2].min() < -0.6:
        problems.append(f"reaches {allv[:, 2].min():.3f} m below ground")
    limit = offset_quad(plan.footprint, BALCONY_OUT + 0.05)
    for k in range(4):
        a, b = np.array(limit[k]), np.array(limit[(k + 1) % 4])
        d = b - a
        n = np.array([d[1], -d[0]]) / np.linalg.norm(d)
        out = ((allv[:, :2] - a) @ n).max()
        if out > 1e-3:
            problems.append(f"projects {out:.3f} m past the balcony line on side {k}")
    facade = [v for mi, v, _ in parts if mi == MAT_INDEX["facade"]][0]
    fv = facade[:, 0:3]
    for wi, wall in enumerate(plan.walls):
        o, n = np.array(wall["frame"].o[:2]), np.array(wall["frame"].n[:2])
        if ((fv[:, :2] - o) @ n).max() > 1e-3:
            problems.append(f"facade pokes outside wall {wi}")
    return problems


def check_openings(plan, parts):
    """Every window and door the plan opens is open in the facade: a ray along the wall
    normal through the opening's centre meets no facade triangle within the wall."""
    problems = []
    facade = [(v, t) for mi, v, t in parts if mi == MAT_INDEX["facade"]][0]
    tri = facade[0][facade[1]][:, :, 0:3].astype(np.float64)
    e1, e2 = tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0]

    def blocked(origin, direction):
        pv = np.cross(direction, e2)
        det = (e1 * pv).sum(axis=1)
        ok = np.abs(det) > 1e-12
        inv = np.where(ok, 1.0 / np.where(ok, det, 1.0), 0.0)
        tv = origin - tri[:, 0]
        u = (tv * pv).sum(axis=1) * inv
        qv = np.cross(tv, e1)
        v = (qv * direction).sum(axis=1) * inv
        t = (qv * e2).sum(axis=1) * inv
        return bool((ok & (u >= 0) & (v >= 0) & (u + v <= 1) & (t > 0) & (t < 0.6)).any())

    for wi, wall in enumerate(plan.walls):
        fr = wall["frame"]
        inward = -np.array([fr.n[0], fr.n[1], 0.0])
        for fi, fl in enumerate(plan.floors):
            for b in plan.bays[wi]:
                if fi == 0 and plan.openings_blocked(wi, b):
                    continue
                o = np.array(fr.xyz(b, fl + pt.WINDOW_SILL + 1.0, 0.3))
                if blocked(o, inward):
                    problems.append(f"window wall {wi} floor {fi} at {b:.2f} is not open")
        for s in plan.shop_openings(wi):
            if blocked(np.array(fr.xyz(s["u"] + 0.3, 1.5, 0.3)), inward):
                problems.append(f"shopfront wall {wi} at {s['u']:.2f} is not open")
        if wi == 0:
            for d in plan.doors:
                o = np.array(fr.xyz(d["u"], 1.0, 0.3))
                if blocked(o, inward):
                    problems.append(f"{d['kind']} at {d['u']:.2f} is not open")
    return problems


# --------------------------------------------------------------------------- #
# Driver
# --------------------------------------------------------------------------- #
def slug(ti, name):
    return f"{ti:02d}_{name.lower()}"


def build_type(ti, btype, out_dir, forma, jobs):
    plan = pt.BuildingPlan(ti, btype)
    model = Model(plan)
    folder = os.path.join(out_dir, slug(ti, btype.name))
    os.makedirs(folder, exist_ok=True)

    meshes, sources = evaluate_units(model, forma, jobs)
    placed = instance(model, meshes)
    parts, stats = [], {}
    for mname, _, _ in MATERIALS:
        if mname in placed:
            verts, tris = pack(plan, *placed[mname])
            parts.append((MAT_INDEX[mname], verts, tris))
            stats[mname] = int(len(tris))

    counts = {}
    for key, _, _ in model.placements:
        counts[key] = counts.get(key, 0) + 1
    with open(os.path.join(folder, "units.forma"), "w") as fh:
        fh.write(f"# Forma-Pipe source for building type {ti} ({btype.name}), generated by\n"
                 f"# tools/forma_buildings.py from prototypes.BuildingPlan. Do not edit: regenerate.\n"
                 f"# Each unit is evaluated on its own with `forma eval --strict`, then placed by the\n"
                 f"# generator (rotation about Z, translation) the number of times shown.\n")
        for key, u in model.units.items():
            text, variant, _ = sources[key]
            fh.write(f"\n# ---- unit {key}: {u.material}, placed {counts.get(key, 0)}x, op order {variant}\n{text}")
    glb = os.path.join(folder, "lod0.glb")
    write_glb(glb, parts, btype.name)
    problems = check(plan, parts) + check_openings(plan, parts)
    entry = dict(type=ti, name=btype.name, lod0=f"{os.path.basename(folder)}/lod0.glb",
                 source=f"{os.path.basename(folder)}/units.forma",
                 height=plan.height, courtyard=plan.courtyard,
                 footprint=[[round(x, 3), round(y, 3)] for x, y in plan.footprint],
                 triangles=sum(stats.values()), vertices=int(sum(len(v) for _, v, _ in parts)),
                 parts=stats, units=len(model.units), placements=len(model.placements))
    return entry, problems


def main():
    ap = argparse.ArgumentParser()
    here = os.path.dirname(os.path.abspath(__file__))
    ap.add_argument("--out", default=os.path.join(here, "..", "assets", "models", "buildings"))
    ap.add_argument("--types", default="", help="comma-separated names or indices (default: all)")
    ap.add_argument("--forma", default=shutil.which("forma") or "forma")
    # Sustained load on every core has crashed the development machine (see
    # export_chunks.py), so the forma processes stay on 3/4 of the logical CPUs.
    max_jobs = max(1, (os.cpu_count() or 4) * 3 // 4)
    ap.add_argument("--jobs", type=int, default=max_jobs,
                    help="parallel forma processes (default and ceiling: 3/4 of the logical CPUs)")
    a = ap.parse_args()
    if a.jobs > max_jobs:
        print(f"--jobs {a.jobs} clamped to {max_jobs} (3/4 of the logical CPUs)", file=sys.stderr)
    a.jobs = max(1, min(a.jobs, max_jobs))
    out_dir = os.path.abspath(a.out)
    os.makedirs(out_dir, exist_ok=True)

    wanted = {t.strip().lower() for t in a.types.split(",") if t.strip()}
    index_path = os.path.join(out_dir, "index.json")
    entries = {}
    if os.path.exists(index_path):
        entries = {e["type"]: e for e in json.load(open(index_path)).get("types", [])}

    problems_all = []
    for ti, bt in enumerate(pc.ALL_TYPES):
        if bt not in pc.BUILDING_TYPES + pc.DINER_TYPES:
            continue                # the towers and factories are drawn from their prototypes
        if wanted and bt.name.lower() not in wanted and str(ti) not in wanted:
            continue
        t0 = time.time()
        entry, problems = build_type(ti, bt, out_dir, a.forma, a.jobs)
        entries[ti] = entry
        problems_all += [f"{bt.name}: {p}" for p in problems]
        size = os.path.getsize(os.path.join(out_dir, entry["lod0"]))
        print(f"  {ti:2d} {bt.name:<14} {int(entry['height']):>3} m  {entry['triangles']:>7} tris  "
              f"{entry['vertices']:>7} verts  {size / 1e6:5.2f} MB  {time.time() - t0:5.1f} s  "
              + " ".join(f"{k}={v}" for k, v in entry["parts"].items()), flush=True)

    index = dict(
        version=1,
        generator="tools/forma_buildings.py",
        note="LOD0 building exteriors modelled in Forma. They replace only (lod 0, part exterior); "
             "glazing, door glazing, interiors and collision still come from world/prototypes*.bin.",
        lod=0, part="exterior",
        axes="glTF Y-up; building-local (x along the street, y into the block, z up) = (x, -z, y) of glTF",
        materials=[dict(name=n, color=list(c), roughness=r) for n, c, r in MATERIALS],
        types=[entries[k] for k in sorted(entries)],
    )
    with open(index_path, "w") as fh:
        json.dump(index, fh, indent=1)
    print(f"  {len(index['types'])} types, {sum(e['triangles'] for e in index['types'])} triangles "
          f"-> {index_path}")
    if problems_all:
        print("  CHECKS:")
        for p in problems_all:
            print("   -", p)
        sys.exit(1)
    print("  checks clean")


if __name__ == "__main__":
    main()
