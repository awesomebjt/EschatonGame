"""
forma_trees.py  --  the park and forest trees, modelled in Forma at four LODs.

    python3 forma_trees.py [--out ../assets/models/trees] [--species oak,birch] [--jobs 8]
                           [--preview previews/]

Five trees from tree_species.py: English oak, sugar maple, Japanese maple, silver
birch and flowering cherry. Each is planned once in Python (trunk, limbs, twigs
and foliage masses, seeded per species) and then modelled at every LOD from that
one plan, so the coarse versions keep the fine one's silhouette:

    LOD0   lofted trunk with root flare, crooked limbs, twigs into every foliage
           mass; foliage is the union of every mass and the small lumps on its
           outer face (~5-6k triangles)
    LOD1   coarser trunk and limbs, no twigs; foliage masses and a third of the
           lumps (~1.2k)
    LOD2   five-sided trunk (and limbs where they show below the crown); the
           foliage masses joined by a core (~200-400)
    LOD3   three-sided trunk; one sphere per limb's cluster of masses on a core,
           decimated to ~50

Every solid goes through `forma eval --strict` (watertight, manifold). Foliage is
one boolean union per LOD, so no hidden faces are left inside the crown; that
matters twice, for the triangle count and for the engine's shadow pass, which
draws the crown straight down and keeps the lowest surface. Bark is the trunk
lofted and unioned with its limbs where Forma manages it, or the pieces side by
side where it doesn't.

Smooth normals, colour and ambient occlusion are added here. Foliage normals lean
toward the crown envelope's own normal, so the crown shades as one soft volume
rather than as a bag of spheres; occlusion darkens the crown's core and underside.

Output, under --out:

    index.json              what the engine reads: species -> glbs, LOD bands, stats
    <NN>_<name>/lod<k>.glb  engine-ready mesh per LOD
    <NN>_<name>/tree.forma  the Forma-Pipe sources, per LOD and part

glb conventions: glTF Y-up; tree-local (x, y horizontal, z up, origin where the
trunk meets the ground) is (x, -z, y) of glTF, as for the buildings. One primitive
per material, `bark` and `leaf`; POSITION, NORMAL and COLOR_0 (unsigned byte,
normalised). COLOR_0's rgb is the surface colour; its alpha carries the material
and occlusion: bark is 0-127 (occlusion * 127), foliage 128-255 (128 + occlusion * 127).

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
from tree_species import SPECIES  # noqa: E402

LOD_COUNT = 4
# Band ends in metres for LOD0..2 (LOD3 runs to the haze). Trees are smaller than
# buildings and come by the hundred thousand in the forests, so their bands are tighter.
LOD_BANDS = [40.0, 120.0, 400.0]
# Foliage triangle targets per LOD.
LEAF_TARGET = [4600, 760, 170, 44]
LEAF_SEGS = [14, 8, 6, 6]           # sphere segments for the masses
LUMP_SEGS = [10, 6, None, None]     # lumps only at LOD0/1
LUMP_SHARE = [1.0, 0.35, 0.0, 0.0]   # fraction of each mass's lumps kept
TRUNK_SIDES = [14, 7, 5, 3]
LIMB_SIDES = [9, 5, 4, None]        # no limbs at LOD3
BATCH = 60                          # Forma caps a batch placement at 64 points


# --------------------------------------------------------------------------- #
# Small vector helpers
# --------------------------------------------------------------------------- #
def v_add(a, b): return (a[0] + b[0], a[1] + b[1], a[2] + b[2])
def v_sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def v_mul(a, s): return (a[0] * s, a[1] * s, a[2] * s)
def v_len(a): return math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])


def v_unit(a):
    n = v_len(a)
    return (0.0, 0.0, 1.0) if n < 1e-9 else v_mul(a, 1.0 / n)


def v_lerp(a, b, t): return v_add(a, v_mul(v_sub(b, a), t))


def perpendicular(d, rng):
    """A random unit vector perpendicular to d."""
    a = (1.0, 0.0, 0.0) if abs(d[0]) < 0.9 else (0.0, 1.0, 0.0)
    u = v_unit((d[1] * a[2] - d[2] * a[1], d[2] * a[0] - d[0] * a[2], d[0] * a[1] - d[1] * a[0]))
    w = (d[1] * u[2] - d[2] * u[1], d[2] * u[0] - d[0] * u[2], d[0] * u[1] - d[1] * u[0])
    t = rng.uniform(0, 2 * math.pi)
    return v_add(v_mul(u, math.cos(t)), v_mul(w, math.sin(t)))


# --------------------------------------------------------------------------- #
# The plan: one per species, every LOD is modelled from it
# --------------------------------------------------------------------------- #
class Segment:
    """A tapered branch piece from p0 (radius r0) to p1 (radius r1). level 0 is a
    limb or leader branch, 1 its outer half, 2 a twig (LOD0 only)."""
    def __init__(self, p0, p1, r0, r1, level):
        self.p0, self.p1, self.r0, self.r1, self.level = p0, p1, r0, r1, level


class Plan:
    def __init__(self, sp):
        self.sp = sp
        self.rng = random.Random(sp.seed)
        self.stems = []       # per stem: [(z, cx, cy, r), ...] trunk sections, z ascending
        self.segments = []    # Segment
        self.clumps = []      # (centre, radius, cluster)
        self.lumps = []       # (centre, radius, clump index, keep order in [0, 1))
        self.clusters = []    # (centre, radius) per cluster, the LOD3 crown
        self.env_c = (0.0, 0.0, sp.crown_centre)
        self.env_a = sp.crown_radius
        self.env_h = sp.crown_half_height
        self.build()

    # -- crown envelope -------------------------------------------------------
    def sample_clumps(self):
        sp, rng = self.sp, self.rng
        rmin, rmax = sp.clump_radius
        sq = sp.clump_squash
        out, tries = [], 0
        while len(out) < sp.clumps and tries < 20000:
            tries += 1
            r = rng.uniform(rmin, rmax)
            a = self.env_a - 0.75 * r
            h = self.env_h - 0.75 * r * sq
            phi = rng.uniform(0, 2 * math.pi)
            if sp.shape == "tiers":
                tiers = (0.18, 0.52, 0.84)
                widths = (1.0, 0.82, 0.5)
                k = rng.choices(range(3), weights=(1.0, 0.9, 0.5))[0]
                f = math.sqrt(rng.uniform(0.08, 1.0)) * widths[k]
                z = sp.crown_base + r * sq * 0.8 + tiers[k] * (sp.height - sp.crown_base - 1.6 * r * sq)
                z += rng.uniform(-0.25, 0.25)
                c = (math.cos(phi) * a * f, math.sin(phi) * a * f, z)
            else:
                # Directions over the envelope, biased to its shell: the core of a
                # crown is branches and shade, the leaves are outside. The envelope
                # is two half-ellipsoids, so it reaches down to the crown base and
                # up to the top whatever the centre.
                lo = {"dome": -0.85, "oval": -0.9, "narrow": -0.95, "vase": -0.55}[sp.shape]
                uz = rng.uniform(lo, 1.0)
                f = 1.0 - 0.45 * rng.random() ** 2
                if sp.shape == "vase":
                    f = 1.0 - 0.3 * rng.random() ** 2
                    if uz > 0.55 and rng.random() < 0.6:   # the vase's top is broad and flat
                        uz = rng.uniform(0.2, 0.55)
                s = math.sqrt(max(0.0, 1.0 - uz * uz))
                top = sp.height - self.env_c[2] - 0.8 * r * sq
                bot = self.env_c[2] - sp.crown_base - 0.5 * r * sq
                vert = top if uz > 0 else bot
                if sp.shape in ("dome", "vase") and uz > 0:
                    vert *= 0.9
                c = (math.cos(phi) * s * a * f, math.sin(phi) * s * a * f,
                     self.env_c[2] + uz * vert * f)
            # Keep the foliage between the crown base and the top.
            z_lo = sp.crown_base + 0.55 * r * sq
            z_hi = sp.height - 1.05 * r * sq
            c = (c[0], c[1], min(max(c[2], z_lo), z_hi))
            if any(v_len(v_sub(c, o[0])) < 0.75 * (r + o[1]) for o in out):
                continue
            out.append((c, r))
        return out

    def kmeans(self, pts, k):
        """Lloyd's with farthest-point seeding; returns labels and centroids."""
        pts = np.asarray(pts)
        cent = [pts[0]]
        for _ in range(1, k):
            d = np.min([np.sum((pts - c) ** 2, axis=1) for c in cent], axis=0)
            cent.append(pts[int(np.argmax(d))])
        cent = np.array(cent)
        for _ in range(30):
            lab = np.argmin(((pts[:, None, :] - cent[None]) ** 2).sum(-1), axis=1)
            for j in range(k):
                if (lab == j).any():
                    cent[j] = pts[lab == j].mean(axis=0)
        return lab, cent

    # -- the tree ---------------------------------------------------------------
    def trunk_path(self, base, top_z, r_base, lean, wiggle):
        """Sections of a gently leaning, tapering trunk with a root flare."""
        rng = self.rng
        zs = [0.0, 0.12, 0.35, 0.7, 1.2]
        z = 1.2
        while z < top_z - 0.8:
            z += min(1.8, max(0.8, (top_z - 1.2) / 5))
            zs.append(min(z, top_z))
        if zs[-1] < top_z:
            zs.append(top_z)
        zs = [z for z in zs if z <= top_z + 1e-6]
        ph = rng.uniform(0, 2 * math.pi)
        out = []
        for z in zs:
            t = z / max(top_z, 1e-6)
            flare = 1.0 + 0.5 * math.exp(-z / 0.3)
            r = r_base * flare * (1.0 - 0.32 * t)
            off = v_mul(lean, t ** 1.4)
            cx = base[0] + off[0] + wiggle * math.sin(ph + 2.1 * z) * t
            cy = base[1] + off[1] + wiggle * math.cos(ph + 1.7 * z) * t
            out.append((base[2] + z, cx, cy, r))
        return out

    @staticmethod
    def at_height(stem, z):
        for (z0, x0, y0, r0), (z1, x1, y1, r1) in zip(stem, stem[1:]):
            if z0 <= z <= z1:
                t = (z - z0) / max(z1 - z0, 1e-9)
                return (x0 + t * (x1 - x0), y0 + t * (y1 - y0), z), r0 + t * (r1 - r0)
        z1, x1, y1, r1 = stem[-1]
        return (x1, y1, z1), r1

    def limb(self, start, r0, target, reach, crook, droop=0.0):
        """Two tapered segments from start toward target, with a kink."""
        rng = self.rng
        d = v_sub(target, start)
        end = v_add(start, v_mul(d, reach))
        mid = v_lerp(start, end, rng.uniform(0.42, 0.58))
        mid = v_add(mid, v_mul(perpendicular(v_unit(d), rng), crook * v_len(v_sub(end, start))))
        if droop:
            end = v_add(end, (0.0, 0.0, -droop * v_len(v_sub(end, start))))
        rm, r1 = r0 * 0.72, r0 * 0.42
        self.segments.append(Segment(start, mid, r0, rm, 0))
        self.segments.append(Segment(mid, end, rm, r1, 1))
        return end, r1

    def build(self):
        sp, rng = self.sp, self.rng
        clumps = self.sample_clumps()
        k = min(sp.limbs, len(clumps))
        lab, cent = self.kmeans([c for c, _ in clumps], k)

        # Stems.
        tips = []   # (point, radius, cluster) where each cluster's twigs start
        if sp.stems > 1:
            stem_top = sp.crown_base + 0.6
            for s in range(sp.stems):
                a = 2 * math.pi * (s + rng.uniform(-0.15, 0.15)) / sp.stems
                tilt = math.radians(rng.uniform(14, 26))
                lean = (math.sin(tilt) * math.cos(a) * stem_top, math.sin(tilt) * math.sin(a) * stem_top, 0.0)
                base = (0.12 * math.cos(a), 0.12 * math.sin(a), 0.0)
                self.stems.append(self.trunk_path(base, stem_top, sp.trunk_radius, lean, 0.06))
        else:
            top = sp.split if sp.split > 0 else sp.height * 0.86
            lean_a = rng.uniform(0, 2 * math.pi)
            lean_m = (0.25 if sp.split > 0 else 0.4) * rng.uniform(0.5, 1.0)
            lean = (lean_m * math.cos(lean_a), lean_m * math.sin(lean_a), 0.0)
            wig = {"oak": 0.12, "cherry": 0.1}.get(sp.name, 0.05)
            self.stems.append(self.trunk_path((0.0, 0.0, 0.0), top, sp.trunk_radius, lean, wig))

        crook = {"oak": 0.16, "cherry": 0.1, "red_maple": 0.1}.get(sp.name, 0.06)
        for j in range(k):
            target = tuple(float(x) for x in cent[j])
            if sp.stems > 1:
                # From the top of the nearest stem.
                tops = [st[-1] for st in self.stems]
                best = min(range(len(tops)), key=lambda s: (tops[s][1] - target[0]) ** 2 + (tops[s][2] - target[1]) ** 2)
                z, x, y, r = tops[best]
                start, r0 = (x, y, z - 0.2), r * 0.8
            elif sp.split > 0:
                z, x, y, r = self.stems[0][-1]
                start = (x, y, z - 0.25)
                r0 = r * 0.85 / (k / 4.0) ** 0.4
            else:
                # Off the leader, low enough to reach the target at the limb's tilt.
                hd = math.hypot(target[0], target[1])
                tilt = math.radians(rng.uniform(*sp.limb_tilt))
                zh = target[2] - hd / math.tan(tilt)
                zh = min(max(zh, sp.crown_base - 0.5), self.stems[0][-1][0] - 1.0)
                start, rl = self.at_height(self.stems[0], zh)
                r0 = rl * 0.62
            # Keep a limb within its species' tilt from vertical.
            d = v_unit(v_sub(target, start))
            tilt = math.degrees(math.acos(max(-1.0, min(1.0, d[2]))))
            lo, hi = sp.limb_tilt
            if tilt < lo or tilt > hi:
                tt = math.radians(min(max(tilt, lo), hi))
                hdir = v_unit((d[0], d[1], 0.0))
                dist = v_len(v_sub(target, start))
                target = v_add(start, v_mul((hdir[0] * math.sin(tt), hdir[1] * math.sin(tt), math.cos(tt)), dist))
            droop = 0.18 if sp.name == "birch" else 0.0
            end, r1 = self.limb(start, max(r0, 0.05), target, 0.8, crook, droop)
            tips.append((end, r1, j))

        # The leader carries on into the crown for leader species.
        if sp.stems == 1 and sp.split <= 0:
            z, x, y, r = self.stems[0][-1]
            self.segments.append(Segment((x, y, z - 0.1), (x * 1.1, y * 1.1, sp.height - 1.6), r, r * 0.4, 0))

        # Twigs, each foliage mass to its cluster's limb tip.
        for (c, r), j in zip(clumps, lab):
            end, r1, _ = tips[int(j)]
            d = v_sub(c, end)
            L = v_len(d)
            if L > 0.9:
                stop = v_add(end, v_mul(d, max(0.0, (L - 0.45 * r)) / L))
                self.segments.append(Segment(end, stop, min(0.11, r1 * 0.7), 0.035, 2))

        self.clumps = [(c, r, int(j)) for (c, r), j in zip(clumps, lab)]
        # Lumps on each mass's outer face, away from the trunk and mostly upward.
        for ci, (c, r, _) in enumerate(self.clumps):
            out = v_unit((c[0], c[1], (c[2] - self.env_c[2]) * 0.6 + 0.4 * r))
            for n in range(self.sp.lumps):
                d = v_unit(v_add(out, v_mul((rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-0.4, 1)), 0.9)))
                lr = r * rng.uniform(0.42, 0.55)
                p = v_add(c, (d[0] * r * 0.78, d[1] * r * 0.78, d[2] * r * 0.78 * self.sp.clump_squash))
                self.lumps.append((p, lr, ci, (n + rng.random()) / max(1, self.sp.lumps)))

        # One low sphere per cluster for LOD3, sized to cover its masses.
        for j in range(k):
            members = [(c, r) for c, r, l in self.clumps if l == j]
            if not members:
                continue
            m = np.mean([c for c, _ in members], axis=0)
            rad = max(v_len(v_sub(c, tuple(m))) + 0.7 * r for c, r in members)
            self.clusters.append((tuple(float(x) for x in m), min(rad, 0.75 * self.sp.crown_radius)))


# --------------------------------------------------------------------------- #
# Forma-Pipe sources
# --------------------------------------------------------------------------- #
def f(x):
    s = f"{x:.3f}".rstrip("0").rstrip(".")
    return "0" if s in ("-0", "") else s


def P(p):
    return "(" + ",".join(f(c) for c in p) + ")"


def circle(cx, cy, r, n, phase=0.0, flute=0.0):
    pts = []
    for k in range(n):
        a = phase + 2 * math.pi * k / n
        rr = r * (1.0 + flute * math.cos(5 * a + 0.7 * math.sin(3 * a)))
        pts.append((cx + rr * math.cos(a), cy + rr * math.sin(a)))
    return "[" + ",".join(f"({f(x)},{f(y)})" for x, y in pts) + "]"


def stem_source(stem, sides, flute):
    if sides <= 6:
        z0, x0, y0, r0 = stem[0]
        z1, x1, y1, r1 = stem[-1]
        r0 = stem[min(3, len(stem) - 1)][3] * 1.1   # skip the flare at this resolution
        return cone_source((x0, y0, z0), (x1, y1, z1), r0, r1, sides)
    secs = stem if sides >= 12 else stem[::2] + ([stem[-1]] if (len(stem) - 1) % 2 else [])
    body = ",".join(f"({f(z)},{circle(x, y, r, sides, 0.3, flute)})" for z, x, y, r in secs)
    return f"loft([{body}])"


def cone_source(p0, p1, r0, r1, sides):
    d = v_sub(p1, p0)
    L = v_len(d)
    u = v_unit(d)
    theta = math.degrees(math.acos(max(-1.0, min(1.0, u[2]))))
    phi = math.degrees(math.atan2(u[1], u[0]))
    return (f"cone({f(r0)},{f(max(r1, 0.01))},{f(L)},segs={sides},z0=0) | rot(0,{f(theta)},{f(phi)})"
            f" | move({f(p0[0])},{f(p0[1])},{f(p0[2])})")


def bark_pieces(plan, lod):
    """Forma expressions for the bark at one LOD: stems first, then limbs."""
    sp = plan.sp
    sides = TRUNK_SIDES[lod]
    flute = 0.05 if sp.name == "oak" and lod == 0 else 0.0
    stems = plan.stems
    if lod >= 2:
        # Coarse crowns sit a little higher and tighter: run the trunk up into them.
        reach = min(sp.crown_centre, sp.height * 0.7)
        stems = [st + [(reach, st[-1][1], st[-1][2], st[-1][3] * 0.6)] if st[-1][0] < reach else st
                 for st in stems]
    pieces = [stem_source(st, sides, flute) for st in stems]
    limb_sides = LIMB_SIDES[lod]
    if limb_sides:
        for s in plan.segments:
            if s.level == 2 and lod > 0:
                continue
            # At LOD2 only what shows below the crown: split and multi-stem limbs.
            if lod == 2 and (s.level > 0 or (sp.split <= 0 and sp.stems == 1)):
                continue
            n = 5 if s.level == 2 else limb_sides
            pieces.append(cone_source(s.p0, s.p1, s.r0, s.r1, n))
    return pieces


def leaf_source(plan, lod, decimate=None, variant=0):
    """One union of every foliage sphere at this LOD. A variant > 0 nudges every
    centre a few cm and changes the batching and order: Forma's union occasionally
    comes out non-manifold where two spheres meet almost tangentially, and a
    slightly different arrangement avoids it."""
    sp = plan.sp
    jr = random.Random(variant * 7919 + lod)

    def nudge(p):
        if not variant:
            return p
        e = 0.015 * variant
        return (p[0] + jr.uniform(-e, e), p[1] + jr.uniform(-e, e), p[2] + jr.uniform(-e, e))
    groups = {}   # (radius, squash) -> [centres]
    # The coarse LODs can't hold flat masses (decimation folds them into shards).
    sq_lod = sp.clump_squash if lod < 2 else max(0.8, sp.clump_squash)
    if lod == 3:
        # One sphere per limb's cluster of masses.
        for c, r in plan.clusters:
            groups.setdefault((round(r * 0.8, 1), sq_lod), []).append(nudge(c))
    else:
        for c, r, _ in plan.clumps:
            groups.setdefault((round(r * 4) / 4, sq_lod), []).append(nudge(c))
    segs = LEAF_SEGS[lod]
    lump_groups = {}
    if LUMP_SEGS[lod]:
        for p, r, _, keep in plan.lumps:
            if keep < LUMP_SHARE[lod]:
                lump_groups.setdefault((round(r * 4) / 4, sp.clump_squash), []).append(nudge(p))

    ops = []
    if lod >= 2:
        # A core joining every mass into one shell: decimation can't take a crown of
        # dozens of separate blobs below a few hundred triangles, and from afar the
        # crown should read as solid anyway.
        a, top, bot = plan.env_a, sp.height - plan.env_c[2], plan.env_c[2] - sp.crown_base
        cz = plan.env_c[2] + 0.25 * (top - bot)
        hz = 0.5 * (top + bot)
        k = 0.62 if lod == 2 else 0.72
        sz = (0.55 if sp.shape == "tiers" else 1.0) * k * hz / max(k * a, 1e-6)
        ops.append((f"sphere({f(k * a)},segs=8) | scale(1,1,{f(sz)})", [(0.0, 0.0, cz)]))
    for (r, sq), pts in sorted(groups.items()):
        ops.append((f"sphere({f(r)},segs={segs})" + (f" | scale(1,1,{f(sq)})" if abs(sq - 1) > 1e-3 else ""), pts))
    for (r, sq), pts in sorted(lump_groups.items()):
        ops.append((f"sphere({f(r)},segs={LUMP_SEGS[lod]})" + (f" | scale(1,1,{f(sq)})" if abs(sq - 1) > 1e-3 else ""), pts))
    if variant % 2:
        ops = ops[::-1]
    batch = max(6, BATCH >> (variant // 2))
    first_expr, first_pts = ops[0]
    lines = [f"leaf = {first_expr} | move({f(first_pts[0][0])},{f(first_pts[0][1])},{f(first_pts[0][2])})"]
    rest = [(first_expr, first_pts[1:])] + ops[1:]
    for expr, pts in rest:
        for i in range(0, len(pts), batch):
            chunk = pts[i:i + batch]
            if chunk:
                lines.append(f"  | add({expr}, at=[{','.join(P(p) for p in chunk)}])")
    if decimate:
        lines.append(f"  | decimate(ratio={decimate:.4f})")
    lines.append('  | mat("leaf")')
    return "\n".join(lines)


# --------------------------------------------------------------------------- #
# Forma evaluation and glb I/O
# --------------------------------------------------------------------------- #
def run_forma(forma, text, out_glb, name):
    if os.path.exists(out_glb):
        os.remove(out_glb)
    r = subprocess.run([forma, "eval", "--strict", "--out", out_glb, "-"], input=text,
                       capture_output=True, text=True)
    rows = [ln for ln in r.stdout.splitlines() if ln.startswith("- ")]
    ok = (r.returncode == 0 and r.stdout.startswith("OK") and os.path.exists(out_glb)
          and rows and all("WT=ok" in ln and " NM=0 " in ln for ln in rows))
    if not ok:
        raise RuntimeError(f"forma failed on {name}: {((r.stdout + r.stderr).strip().splitlines() or ['?'])[0]}")
    return read_glb(out_glb)


def read_glb(path):
    """Positions and triangle indices of every primitive in a glb, concatenated."""
    data = open(path, "rb").read()
    jlen = struct.unpack_from("<I", data, 12)[0]
    doc = json.loads(data[20:20 + jlen])
    blen = struct.unpack_from("<I", data, 20 + jlen)[0]
    blob = data[28 + jlen:28 + jlen + blen]

    def acc(i):
        a = doc["accessors"][i]
        bv = doc["bufferViews"][a["bufferView"]]
        comps = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
        dtype = {5126: np.float32, 5125: np.uint32, 5123: np.uint16}[a["componentType"]]
        off = bv.get("byteOffset", 0) + a.get("byteOffset", 0)
        arr = np.frombuffer(blob, dtype=dtype, count=a["count"] * comps, offset=off)
        return arr.reshape(a["count"], comps) if comps > 1 else arr

    pos, idx = [], []
    base = 0
    for prim in doc["meshes"][0]["primitives"]:
        p = acc(prim["attributes"]["POSITION"]).astype(np.float64)
        i = acc(prim["indices"]).astype(np.int64).reshape(-1, 3) + base
        pos.append(p)
        idx.append(i)
        base += len(p)
    return np.concatenate(pos), np.concatenate(idx)


def weld(pos, idx):
    """Merge coincident vertices (Forma writes flat-shaded corners)."""
    q = np.round(pos * 1e4).astype(np.int64)
    _, first, inverse = np.unique(q, axis=0, return_index=True, return_inverse=True)
    tri = inverse.reshape(-1)[idx]
    good = (tri[:, 0] != tri[:, 1]) & (tri[:, 1] != tri[:, 2]) & (tri[:, 0] != tri[:, 2])
    return pos[first], tri[good]


def smooth_normals(pos, tri):
    fn = np.cross(pos[tri[:, 1]] - pos[tri[:, 0]], pos[tri[:, 2]] - pos[tri[:, 0]])
    vn = np.zeros_like(pos)
    for k in range(3):
        np.add.at(vn, tri[:, k], fn)
    return vn / np.maximum(np.linalg.norm(vn, axis=1, keepdims=True), 1e-12), fn


def creased(pos, tri, crease_deg=55.0):
    """Unwelds corners whose face turns more than crease_deg from the vertex's
    average (cone caps, limb ends), so they keep a hard edge. Returns per-corner
    arrays: positions (T*3, 3), normals (T*3, 3)."""
    vn, fn = smooth_normals(pos, tri)
    fu = fn / np.maximum(np.linalg.norm(fn, axis=1, keepdims=True), 1e-12)
    cos_c = math.cos(math.radians(crease_deg))
    cp = pos[tri].reshape(-1, 3)
    cn = vn[tri].reshape(-1, 3)
    fc = np.repeat(fu, 3, axis=0)
    hard = (cn * fc).sum(axis=1) < cos_c
    cn[hard] = fc[hard]
    return cp, cn


def compact(cp, cn, cc):
    """Welds identical corners back into an indexed mesh."""
    key = np.concatenate([np.round(cp * 1e4), np.round(cn * 1e3), cc.astype(np.float64)], axis=1).astype(np.int64)
    _, first, inverse = np.unique(key, axis=0, return_index=True, return_inverse=True)
    order = np.argsort(first)
    remap = np.empty_like(order)
    remap[order] = np.arange(len(order))
    return cp[first[order]], cn[first[order]], cc[first[order]], remap[inverse.reshape(-1)].reshape(-1, 3)


def shade_leaf(plan, pos, tri, lod):
    """Smooth normals bent toward the envelope's, per-mass colour, occlusion."""
    sp = plan.sp
    vn, _ = smooth_normals(pos, tri)
    c = np.array(plan.env_c)
    ax = np.array([plan.env_a, plan.env_a, plan.env_h])
    rel = (pos - c) / ax
    en = rel / ax
    en /= np.maximum(np.linalg.norm(en, axis=1, keepdims=True), 1e-9)
    w = 0.45 if lod < 2 else 0.6
    n = (1 - w) * vn + w * en
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)

    # Occlusion: the crown's core and underside are in its own shade.
    depth = np.clip(np.linalg.norm(rel, axis=1), 0.0, 1.2)
    zmin, zmax = pos[:, 2].min(), pos[:, 2].max()
    hz = (pos[:, 2] - zmin) / max(zmax - zmin, 1e-6)
    ao = np.clip(0.3 + 0.7 * np.clip(depth / 1.0, 0, 1) ** 1.3, 0, 1) * (0.62 + 0.38 * hz)
    ao = np.clip(ao + 0.12 * np.clip(n[:, 2], 0, 1), 0, 1)

    # Colour per foliage mass (nearest clump centre).
    centres = np.array([cl[0] for cl in plan.clumps])
    rng = random.Random(sp.seed * 7 + 1)
    tints = []
    for _ in plan.clumps:
        base = np.array(sp.leaf_alt if (sp.leaf_alt and rng.random() < sp.leaf_alt_share) else sp.leaf)
        tints.append(base * rng.uniform(0.9, 1.1))
    tints = np.array(tints)
    near = np.argmin(((pos[:, None, :] - centres[None]) ** 2).sum(-1), axis=1)
    rgb = np.clip(tints[near], 0, 1)
    return n, rgb, ao


def shade_bark(plan, cp, cn):
    sp = plan.sp
    rgb = np.tile(np.array(sp.bark), (len(cp), 1))
    # Darker toward the crown, where little light gets in, and right at the ground.
    z = cp[:, 2]
    ao = np.clip(0.95 - 0.35 * np.clip((z - sp.crown_base * 0.6) / max(sp.height * 0.5, 1e-6), 0, 1), 0.5, 1)
    ao *= np.clip(0.75 + 0.25 * z / 0.6, 0.75, 1.0)
    return rgb, ao


def pack_colour(rgb, ao, leaf):
    a = (128 + np.round(ao * 127)) if leaf else np.round(ao * 127)
    out = np.zeros((len(rgb), 4), dtype=np.uint8)
    out[:, :3] = np.clip(np.round(rgb * 255), 0, 255)
    out[:, 3] = np.clip(a, 0, 255)
    return out


def write_glb(path, parts, name):
    """parts: [(material name, positions (N, 3) tree-local Z-up, normals, colours u8 (N, 4), tris)]."""
    def to_gltf(a):
        return np.stack([a[:, 0], a[:, 2], -a[:, 1]], axis=1)

    bin_ = bytearray()
    views, accessors, prims, materials = [], [], [], []

    def push(arr, target, typ, ctype, minmax=False, normalized=False):
        while len(bin_) % 4:
            bin_.append(0)
        raw = np.ascontiguousarray(arr).tobytes()
        views.append(dict(buffer=0, byteOffset=len(bin_), byteLength=len(raw), target=target))
        bin_.extend(raw)
        a = dict(bufferView=len(views) - 1, componentType=ctype, count=int(arr.shape[0]), type=typ)
        if normalized:
            a["normalized"] = True
        if minmax:
            a["min"] = [float(x) for x in arr.min(axis=0)]
            a["max"] = [float(x) for x in arr.max(axis=0)]
        accessors.append(a)
        return len(accessors) - 1

    for mname, p, n, col, tris in parts:
        base = col[:, :3].astype(np.float64).mean(axis=0) / 255.0
        materials.append(dict(name=mname, pbrMetallicRoughness=dict(
            baseColorFactor=[*base, 1.0], metallicFactor=0.0, roughnessFactor=0.9)))
        attrs = dict(POSITION=push(to_gltf(p).astype(np.float32), 34962, "VEC3", 5126, True),
                     NORMAL=push(to_gltf(n).astype(np.float32), 34962, "VEC3", 5126),
                     COLOR_0=push(col.astype(np.uint8), 34962, "VEC4", 5121, normalized=True))
        ind = push(tris.reshape(-1).astype(np.uint32), 34963, "SCALAR", 5125)
        prims.append(dict(attributes=attrs, indices=ind, material=len(materials) - 1, mode=4))

    while len(bin_) % 4:
        bin_.append(0)
    doc = dict(asset=dict(version="2.0", generator="eschaton tools/forma_trees.py"),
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
# One species
# --------------------------------------------------------------------------- #
LEAF_VARIANTS = 8


def model_leaf(plan, lod, forma, tmp):
    """Union, then decimate toward the LOD's target. Returns (pos, tri, source)."""
    name = f"{plan.sp.name}_lod{lod}_leaf"
    path = os.path.join(tmp, name + ".glb")
    errors = []
    for variant in range(LEAF_VARIANTS):
        try:
            src = leaf_source(plan, lod, variant=variant)
            pos, tri = weld(*run_forma(forma, src, path, name))
            break
        except RuntimeError as e:
            errors.append(str(e))
    else:
        raise RuntimeError(f"{name}: no variant came out manifold: {errors[-1]}")
    target = LEAF_TARGET[lod]
    if len(tri) > target * 1.15:
        ratio = target / len(tri)
        for _ in range(3):
            src_d = leaf_source(plan, lod, decimate=ratio, variant=variant)
            p2, t2 = weld(*run_forma(forma, src_d, path, name))
            if len(t2) <= target * 1.15 or ratio < 0.02:
                break
            ratio *= target / len(t2)
        pos, tri, src = p2, t2, src_d
    return pos, tri, src


def model_bark(plan, lod, forma, tmp):
    """Trunk unioned with its limbs where Forma manages, else side by side."""
    name = f"{plan.sp.name}_lod{lod}_bark"
    path = os.path.join(tmp, name + ".glb")
    pieces = bark_pieces(plan, lod)
    union = "bark = " + pieces[0] + "".join(f"\n  | add({p})" for p in pieces[1:]) + '\n  | mat("bark")'
    try:
        pos, tri = weld(*run_forma(forma, union, path, name))
        return pos, tri, union
    except RuntimeError:
        pass
    allp, allt, base, srcs = [], [], 0, []
    for k, p in enumerate(pieces):
        src = f'piece = {p} | mat("bark")'
        pp, tt = weld(*run_forma(forma, src, path, f"{name}_{k}"))
        allp.append(pp)
        allt.append(tt + base)
        base += len(pp)
        srcs.append(src)
    return np.concatenate(allp), np.concatenate(allt), "\n".join(srcs)


def build_species(si, sp, out_dir, forma, jobs):
    t0 = time.time()
    plan = Plan(sp)
    folder = os.path.join(out_dir, f"{si:02d}_{sp.name}")
    os.makedirs(folder, exist_ok=True)
    tmp = tempfile.mkdtemp(prefix=f"forma_tree_{sp.name}_")
    lods, sources, stats = [], [], []
    try:
        with cf.ThreadPoolExecutor(max_workers=max(1, min(jobs, 2 * LOD_COUNT))) as ex:
            leaf_f = [ex.submit(model_leaf, plan, lod, forma, tmp) for lod in range(LOD_COUNT)]
            bark_f = [ex.submit(model_bark, plan, lod, forma, tmp) for lod in range(LOD_COUNT)]
            results = [(leaf_f[k].result(), bark_f[k].result()) for k in range(LOD_COUNT)]
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    for lod, ((lp, lt, lsrc), (bp, bt, bsrc)) in enumerate(results):
        n, rgb, ao = shade_leaf(plan, lp, lt, lod)
        leaf_col = pack_colour(rgb, ao, True)
        lp_c, ln_c, lc_c, lt_c = compact(lp[lt].reshape(-1, 3), n[lt].reshape(-1, 3), leaf_col[lt].reshape(-1, 4))
        cp, cn = creased(bp, bt)
        brgb, bao = shade_bark(plan, cp, cn)
        bp_c, bn_c, bc_c, bt_c = compact(cp, cn, pack_colour(brgb, bao, False))
        parts = [("bark", bp_c, bn_c, bc_c, bt_c), ("leaf", lp_c, ln_c, lc_c, lt_c)]
        glb = os.path.join(folder, f"lod{lod}.glb")
        write_glb(glb, parts, f"{sp.name}_lod{lod}")
        lods.append(dict(glb=f"{os.path.basename(folder)}/lod{lod}.glb",
                         triangles=int(len(bt_c) + len(lt_c)), bark_triangles=int(len(bt_c)),
                         leaf_triangles=int(len(lt_c)), vertices=int(len(bp_c) + len(lp_c))))
        sources.append(f"# ---- LOD{lod} foliage ----\n{lsrc}\n\n# ---- LOD{lod} bark ----\n{bsrc}\n")
        if lod == 0:
            stats = dict(height=float(max(lp[:, 2].max(), bp[:, 2].max())),
                         crown_radius=float(np.hypot(lp[:, 0], lp[:, 1]).max()),
                         crown_bottom=float(lp[:, 2].min()))
        if lod == 0:
            preview_parts = parts

    with open(os.path.join(folder, "tree.forma"), "w") as fh:
        fh.write(f"# {sp.label} ({sp.name}), generated by tools/forma_trees.py. Don't edit; rerun it.\n"
                 f"# Each block is evaluated on its own with `forma eval --strict`.\n\n")
        fh.write("\n".join(sources))
    entry = dict(index=si, name=sp.name, label=sp.label, lods=lods,
                 trunk_radius=sp.trunk_radius, collision_height=sp.collider_height,
                 shadow=sp.shadow, **{k: round(v, 3) for k, v in stats.items()})
    return entry, [r for r in results], plan, time.time() - t0


# --------------------------------------------------------------------------- #
# Preview (matplotlib, optional): the four LODs side by side
# --------------------------------------------------------------------------- #
def preview(path, sp, folder):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from mpl_toolkits.mplot3d.art3d import Poly3DCollection

    fig = plt.figure(figsize=(16, 4.6), dpi=110)
    light = np.array([0.3, -0.5, 0.8])
    light /= np.linalg.norm(light)
    for lod in range(LOD_COUNT):
        ax = fig.add_subplot(1, LOD_COUNT, lod + 1, projection="3d")
        polys, cols = [], []
        data = open(os.path.join(folder, f"lod{lod}.glb"), "rb").read()
        jlen = struct.unpack_from("<I", data, 12)[0]
        doc = json.loads(data[20:20 + jlen])
        blob = data[28 + jlen:]
        def acc(i):
            a = doc["accessors"][i]
            bv = doc["bufferViews"][a["bufferView"]]
            comps = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
            dtype = {5126: np.float32, 5125: np.uint32, 5121: np.uint8}[a["componentType"]]
            arr = np.frombuffer(blob, dtype=dtype, count=a["count"] * comps, offset=bv["byteOffset"])
            return arr.reshape(a["count"], comps) if comps > 1 else arr
        ntri = 0
        for prim in doc["meshes"][0]["primitives"]:
            p = acc(prim["attributes"]["POSITION"]).astype(float)
            p = np.stack([p[:, 0], -p[:, 2], p[:, 1]], axis=1)
            n = acc(prim["attributes"]["NORMAL"]).astype(float)
            n = np.stack([n[:, 0], -n[:, 2], n[:, 1]], axis=1)
            c = acc(prim["attributes"]["COLOR_0"]).astype(float) / 255
            t = acc(prim["indices"]).reshape(-1, 3)
            ntri += len(t)
            a = c[:, 3]
            occ = np.where(a >= 0.5, (a - 0.5) * 2, a * 2)
            lit = (0.45 + 0.55 * np.clip(n @ light, 0, 1)) * (0.4 + 0.6 * occ)
            vc = np.clip(c[:, :3] * lit[:, None] * 1.2, 0, 1)
            polys.extend(p[t])
            cols.extend(vc[t].mean(axis=1))
        pc = Poly3DCollection(polys, facecolors=cols, edgecolors="none")
        ax.add_collection3d(pc)
        r = max(sp.crown_radius * 1.15, sp.height * 0.55)
        ax.set_xlim(-r, r); ax.set_ylim(-r, r); ax.set_zlim(0, 2 * r)
        ax.set_box_aspect((1, 1, 1))
        ax.view_init(elev=8, azim=-60)
        ax.set_axis_off()
        ax.set_title(f"{sp.label} LOD{lod}: {ntri} tris")
    fig.tight_layout()
    fig.savefig(path)
    plt.close(fig)


# --------------------------------------------------------------------------- #
def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--out", default=os.path.join(here, "..", "assets", "models", "trees"))
    ap.add_argument("--species", default="", help="comma-separated names (default: all)")
    ap.add_argument("--forma", default=shutil.which("forma") or "forma")
    max_jobs = max(1, (os.cpu_count() or 4) * 3 // 4)
    ap.add_argument("--jobs", type=int, default=max_jobs,
                    help="parallel forma processes (default and ceiling: 3/4 of the logical CPUs)")
    ap.add_argument("--preview", default="", help="also write <dir>/<name>.png (needs matplotlib)")
    a = ap.parse_args()
    if a.jobs > max_jobs:
        print(f"--jobs {a.jobs} clamped to {max_jobs} (3/4 of the logical CPUs)", file=sys.stderr)
    a.jobs = max(1, min(a.jobs, max_jobs))

    out_dir = os.path.abspath(a.out)
    os.makedirs(out_dir, exist_ok=True)
    wanted = {s for s in a.species.split(",") if s}
    index_path = os.path.join(out_dir, "index.json")
    old = {}
    if wanted and os.path.exists(index_path):
        old = {e["name"]: e for e in json.load(open(index_path)).get("species", [])}

    entries = []
    todo = [(si, sp) for si, sp in enumerate(SPECIES) if not wanted or sp.name in wanted]
    per = max(1, a.jobs // max(1, len(todo)))
    with cf.ThreadPoolExecutor(max_workers=max(1, a.jobs // per)) as ex:
        futs = {sp.name: ex.submit(build_species, si, sp, out_dir, a.forma, per) for si, sp in todo}
        for si, sp in enumerate(SPECIES):
            if sp.name in futs:
                entry, _, plan, dt = futs[sp.name].result()
                tris = "/".join(str(l["triangles"]) for l in entry["lods"])
                print(f"  {sp.label:18s} {tris:>22s} tris  h {entry['height']:.1f} m  "
                      f"crown r {entry['crown_radius']:.1f} m  ({dt:.1f} s)")
                if a.preview:
                    os.makedirs(a.preview, exist_ok=True)
                    preview(os.path.join(a.preview, f"{sp.name}.png"), sp,
                            os.path.join(out_dir, f"{si:02d}_{sp.name}"))
            elif sp.name in old:
                entry = old[sp.name]
            else:
                continue
            entries.append(entry)

    index = dict(version=1, generator="tools/forma_trees.py",
                 note="Park and forest trees modelled in Forma. Placement is world/trees.bin "
                      "(tools/place_trees.py); species are matched by name.",
                 axes="glTF Y-up; tree-local (x, y horizontal, z up) = (x, -z, y) of glTF",
                 colour="COLOR_0 rgb = colour; alpha < 128: bark, occlusion = a / 127; "
                        ">= 128: foliage, occlusion = (a - 128) / 127",
                 lod_bands=LOD_BANDS, species=entries)
    with open(index_path, "w") as fh:
        json.dump(index, fh, indent=1)
    print(f"wrote {index_path}")


if __name__ == "__main__":
    main()
