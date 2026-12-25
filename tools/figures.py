"""
figures.py  --  the people, pigeons and cars: the life in the streets, the stations, the vehicles and the air.

    python3 figures.py [--out ../assets/models/figures] [--only person_stand,car] [--jobs N]

Needs the `forma` CLI (figure_kit.py). ~20 s. The people are in figure_people.py, the cars in figure_cars.py, the
pigeons, a handful of flat faces, here. Model-local metres are laid out as map space is: x to the right, y
forward, z up.

    person_stand    standing, origin between the feet; eight people
    person_sit      sitting (train, craft and park seats), origin on the seat under the hips, the feet on a
                    floor 0.46 m below; six of them
    person_drive    sitting back in a car seat, hands on the wheel, origin as person_sit's, the feet on a floor
                    0.17 m below; four
    person_walk     standing straight, for the engine to walk: a vertex's alpha less 0.01, 0.02, 0.03 or 0.04 is on
                    the left or right leg or arm; five people
    pigeon          wings out, origin in the middle of the body; 0.33 m long, 0.64 m across
    car, van        on their wheels, origin on the ground under the middle; two cars, one van (the pod)

Every vertex's COLOR_0 is a colour, and its alpha says what that is of (figure_kit.py's codes; shaders/
vs_figure.sc): the figure's own top, trousers, skin, hair or paint, chosen by its seed, times the colour; or
the colour as it is, plain, shining, or alight. The colours carry the shade that a thing casts on itself.

index.json lists each model's variants (whichever the seed picks), their LODs' glbs, a car's glass, the bands
where the LODs change, and the cars' seats (where a person_drive sits: x, y, z and the way they face, as the
trains' and craft's seats).
"""

import argparse
import concurrent.futures as cf
import json
import math
import os
import time

import numpy as np

import figure_cars as fc
import figure_kit as fk
import figure_people as fp
from figure_kit import PLAIN, WING

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "models", "figures")
WING_ROOT = 0.035                    # m off a pigeon's middle where its wings hinge


# --------------------------------------------------------------------------- #
# Pigeons
# --------------------------------------------------------------------------- #
class Flat:
    """Flat polygons, for the pigeons."""

    def __init__(self):
        self.v = []             # (x, y, z, nx, ny, nz, r, g, b, a)
        self.i = []

    def poly(self, pts, rgb, code, flip=False):
        """A flat convex polygon, its normal from the winding (counter-clockwise seen from outside)."""
        if flip:
            pts = pts[::-1]
        ax, ay, az = (pts[1][k] - pts[0][k] for k in range(3))
        bx, by, bz = (pts[2][k] - pts[0][k] for k in range(3))
        n = (ay * bz - az * by, az * bx - ax * bz, ax * by - ay * bx)
        ln = math.sqrt(sum(c * c for c in n)) or 1.0
        n = tuple(c / ln for c in n)
        base = len(self.v)
        for p in pts:
            self.v.append((*p, *n, *rgb, code))
        for k in range(1, len(pts) - 1):
            self.i += [base, base + k, base + k + 1]

    def two_sided(self, pts, rgb, code):
        self.poly(pts, rgb, code)
        self.poly(pts, rgb, code, flip=True)

    def arrays(self):
        v = np.array(self.v)[np.array(self.i).reshape(-1, 3)]
        return v[..., :3], v[..., 3:6], v[..., 6:10]


PIGEON_GREY = (0.52, 0.55, 0.60)
PIGEON_NECK = (0.33, 0.44, 0.40)
PIGEON_WING = (0.60, 0.63, 0.67)
PIGEON_BAR = (0.20, 0.21, 0.24)
PIGEON_FOOT = (0.75, 0.30, 0.28)


def pigeon(lod):
    m = Flat()
    sides = 6 if lod == 0 else 4
    # The body: rings along y, tail to breast, then the head.
    rings = [(-0.13, 0.018, 0.005), (-0.06, 0.050, 0.0), (0.03, 0.058, 0.0), (0.08, 0.042, 0.012)]
    if lod == 1:
        rings = [(-0.13, 0.02, 0.005), (0.0, 0.055, 0.0), (0.08, 0.04, 0.012)]

    def ring(y, r, z):
        return [(r * math.cos(2 * math.pi * (k + 0.5) / sides), y, z + r * 0.85 * math.sin(2 * math.pi * (k + 0.5) / sides))
                for k in range(sides)]
    rs = [ring(*q) for q in rings]
    for a, b, q in zip(rs, rs[1:], rings[1:]):
        col = PIGEON_NECK if q[0] > 0.06 else PIGEON_GREY
        for k in range(sides):
            n = (k + 1) % sides
            m.poly([a[k], a[n], b[n], b[k]][::-1], col, PLAIN)
    m.poly(rs[0], PIGEON_GREY, PLAIN)
    # The head: a small pyramid-capped prism on the breast, and a beak.
    hz, hy = 0.035, 0.115
    top = (0.0, hy - 0.005, hz + 0.045)
    for k in range(sides):
        n = (k + 1) % sides
        m.poly([rs[-1][k], rs[-1][n], top], PIGEON_GREY, PLAIN)
    m.poly([(-0.008, hy + 0.01, hz + 0.022), (0.008, hy + 0.01, hz + 0.022), (0.0, hy + 0.04, hz + 0.015)], (0.85, 0.80, 0.70), PLAIN)
    m.poly([(-0.008, hy + 0.01, hz + 0.022), (0.0, hy + 0.04, hz + 0.015), (0.008, hy + 0.01, hz + 0.022)], (0.85, 0.80, 0.70), PLAIN)
    # The tail: a fan behind, dark at its end.
    m.two_sided([(-0.02, -0.12, 0.004), (0.02, -0.12, 0.004), (0.045, -0.20, -0.004), (-0.045, -0.20, -0.004)], PIGEON_GREY, PLAIN)
    if lod == 0:
        m.two_sided([(-0.045, -0.20, -0.004), (0.045, -0.20, -0.004), (0.05, -0.22, -0.006), (-0.05, -0.22, -0.006)], PIGEON_BAR, PLAIN)
    # The wings, from WING_ROOT out, flapped by the shader.
    for sx in (-1, 1):
        r, t = sx * WING_ROOT, sx * 0.32
        e = sx * 0.20
        if lod == 0:
            m.two_sided([(r, 0.05, 0.01), (e, 0.03, 0.01), (e, -0.07, 0.01), (r, -0.07, 0.01)], PIGEON_WING, WING)
            m.two_sided([(e, 0.03, 0.01), (t, -0.02, 0.008), (t, -0.06, 0.008), (e, -0.07, 0.01)], PIGEON_BAR, WING)
            m.two_sided([(sx * 0.08, -0.02, 0.0105), (sx * 0.17, -0.025, 0.0105), (sx * 0.17, -0.04, 0.0105), (sx * 0.08, -0.035, 0.0105)],
                        PIGEON_BAR, WING)
        else:
            m.two_sided([(r, 0.05, 0.01), (t, -0.02, 0.008), (t, -0.06, 0.008), (r, -0.07, 0.01)], PIGEON_WING, WING)
    if lod == 0:
        for sx in (-1, 1):
            m.two_sided([(sx * 0.02, -0.03, -0.04), (sx * 0.02, -0.07, -0.04), (sx * 0.02, -0.05, -0.065)], PIGEON_FOOT, PLAIN)
    return m


# --------------------------------------------------------------------------- #
# Name, its variants, and how far each LOD but the last reaches, m.
MODELS = [
    ("person_stand", list(fp.POSES["person_stand"]), [11.0, 40.0, 130.0]),
    ("person_sit", list(fp.POSES["person_sit"]), [8.0, 32.0, 110.0]),
    ("person_drive", list(fp.POSES["person_drive"]), [7.0, 32.0]),
    ("pigeon", ["pigeon"], [40.0]),
    ("car", [s.name for s in fc.SHAPES["car"]], [22.0, 85.0, 260.0]),
    ("van", [s.name for s in fc.SHAPES["van"]], [22.0, 85.0, 260.0]),
    ("person_walk", list(fp.POSES["person_walk"]), [11.0, 40.0, 130.0]),
]


def build(job):
    """One variant at one LOD: its entry for the index."""
    out, model, who, lod = job
    name = f"{model}_{who}_lod{lod}" if who != model else f"{model}_lod{lod}"
    glass = None
    if model == "pigeon":
        P, N, C = pigeon(lod).arrays()
    elif model in fc.SHAPES:
        shape = next(s for s in fc.SHAPES[model] if s.name == who)
        m, glass, parts = fc.car(shape, lod)
        fk.check_watertight(parts)
        P, N, C, G = m.arrays()
        if lod < 3:
            shade = fk.occlusion(P, N, np.ones(len(P), bool), floor=0.0, cell=0.03)
            shade[G == fk.GLOW] = 1.0
            C[..., :3] *= shade[..., None]
    else:
        m, parts = fp.person(model, who, lod)
        fk.check_watertight(parts)
        P, N, C, G = m.arrays()
        if lod < 3:
            C[..., :3] *= fk.occlusion(P, N, np.ones(len(P), bool))[..., None]
    entry = dict(glb=name + ".glb", triangles=fk.write_glb(os.path.join(out, name + ".glb"), P, N, C, name))
    if glass:
        entry["glass"] = name + "_glass.glb"
        entry["triangles"] += fk.write_glb(os.path.join(out, entry["glass"]), *glass.arrays()[:3], name + "_glass")
    return (model, who, lod), entry


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[1])
    ap.add_argument("--out", default=OUT)
    ap.add_argument("--only", default="", help="models to build again, by name; the index keeps the rest")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) // 2 - 1))
    a = ap.parse_args()
    t0 = time.time()
    os.makedirs(a.out, exist_ok=True)
    only = [m for m in a.only.split(",") if m]
    path = os.path.join(a.out, "index.json")
    old = {}
    if only:
        with open(path) as f:
            old = {m["name"]: m for m in json.load(f)["models"]}
    jobs = [(a.out, model, who, lod) for model, variants, bands in MODELS for who in variants for lod in range(len(bands) + 1)
            if not only or model in only]
    jobs.sort(key=lambda j: j[3])            # the slow ones first
    with cf.ProcessPoolExecutor(max(1, min(a.jobs, (os.cpu_count() or 2) // 2))) as pool:
        done = dict(pool.map(build, jobs))

    index = dict(version=2, generator="tools/figures.py", note="People, pigeons and cars; model-local x right, y forward, z up.",
                 axes="glTF Y-up; model-local (x, y, z) = (x, -z, y) of glTF",
                 codes={n.lower(): getattr(fk, n) for n in ("PLAIN", "GLOW", "TINT_A", "SHINY", "TINT_B", "GLASS", "SKIN", "TINT_C", "HAIR", "WING")},
                 wing_root=WING_ROOT, models=[])
    for model, variants, bands in MODELS:
        if only and model not in only:
            index["models"].append(old[model])
            continue
        entry = dict(name=model, lod_bands=bands, variants=[dict(name=w, lods=[done[model, w, k] for k in range(len(bands) + 1)]) for w in variants])
        if model in fc.SHAPES:
            s = fc.SHAPES[model][0]
            entry.update(length=s.length, width=s.width, height=s.roof, seats=[[x, y, z, 0.0, 1.0] for x, y, z in s.seats])
        index["models"].append(entry)
        for v in entry["variants"]:
            print(f"  {model:13s} {v['name']:8s} {' / '.join(str(q['triangles']) for q in v['lods'])} triangles")
    with open(path, "w") as f:
        json.dump(index, f, indent=1)
    keep = {q[k] for m in index["models"] for v in m["variants"] for q in v["lods"] for k in ("glb", "glass") if k in q}
    for f in os.listdir(a.out):              # what earlier versions wrote
        if f.endswith(".glb") and f not in keep:
            os.remove(os.path.join(a.out, f))
    print(f"figures: {len(keep)} glbs, {sum(os.path.getsize(os.path.join(a.out, f)) for f in keep) / 1e6:.1f} MB, {time.time() - t0:.0f} s")


if __name__ == "__main__":
    main()
