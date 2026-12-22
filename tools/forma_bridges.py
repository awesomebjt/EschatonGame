"""
forma_bridges.py  --  the bridges' Art Deco stonework, modelled in Forma at four LODs.

    python3 forma_bridges.py [--out ../assets/models/bridges] [--types span,pier] [--jobs 8]

A bridge is a row of modules (bridge_shapes.py says what each is; paris_city.Bridge where
they go). All of it is limestone, in one vocabulary of 1930s motifs: stepped (ziggurat)
tops, fluted shafts, slits that step up to the middle of each parapet panel, a streamlined
double cornice, organ-pipe ribs in the spandrels, sunbursts on the abutment pylons.

    LOD0   to 120 m   everything: pierced parapets, flutes cut into the pillars
    LOD1   to 400 m   the same masses; panels solid, flutes and slits left out
    LOD2   to 1200 m  parapet, cornice, arch and stepped pillars as plain blocks
    LOD3   beyond     the silhouette: a parapet, an arch and a pillar

The bands are the buildings'. Every solid goes through `forma eval --strict` (watertight,
manifold); solids overlap where they meet rather than being unioned, so a few faces are
hidden inside the stone.

Output, under --out:

    index.json                 what the engine reads: LOD bands, stone colour, module -> glbs
    <NN>_<name>/lod<k>.glb     engine-ready mesh per LOD
    <NN>_<name>/units.forma    the Forma-Pipe source of every solid, per LOD

glb conventions are the buildings' (forma_buildings.py): glTF Y-up, module-local (x, y, z)
is (x, -z, y) of glTF; POSITION, NORMAL and TEXCOORD_0 in metres; one primitive with the
material `trim`, the buildings' dressed limestone, so the same ashlar is drawn on both.

Needs the `forma` CLI on PATH (or --forma). Plain CPython + numpy otherwise.
"""

import argparse
import json
import math
import os
import shutil
import sys
import time
import types

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bridge_shapes as bs  # noqa: E402
import forma_buildings as fb  # noqa: E402
from forma_buildings import P, f, plist  # noqa: E402

pc = bs.pc
LOD_BANDS = [120.0, 400.0, 1200.0]
LODS = 4
PANEL = 3.0                         # parapet panel, post to post
SLITS = [0.30, 0.40, 0.50, 0.58, 0.50, 0.40, 0.30]     # heights, stepping up to the middle
SLIT_W, SLIT_PITCH = 0.13, 0.31
ARCH_SEGS = [20, 10, 6, 4]
H = bs.HALF


def box(x0, x1, y0, y1, z0, z1):
    return (f"box({f(x1 - x0)}, {f(y1 - y0)}, {f(z1 - z0)}, "
            f"at=({f((x0 + x1) / 2)},{f((y0 + y1) / 2)},0), z0={f(z0)})")


def upright(pts, y0, y1):
    """A polygon in (x, z), counter-clockwise, run from y0 to y1."""
    # rot(90,0,0) turns the polygon's y into z and the extrusion's z into -y.
    return f"extrude2d({plist(pts)}, {f(-y1)}, {f(-y0)}) | rot(90,0,0)"


class Module:
    """Units and placements for one module at one LOD, as forma_buildings.Model has them."""

    def __init__(self, name, lod):
        self.lod = lod
        self.units, self.placements = {}, []
        getattr(self, name)()

    def solid(self, key, expr, points=((0.0, 0.0, 0.0),), both=False, mat="trim"):
        """One Forma solid, placed at points; `both`: also turned round onto the other side
        (every module is symmetric end to end, so that is its mirror image)."""
        if key not in self.units:
            self.units[key] = fb.Unit(key, mat, expr)
        for heading in (0.0, 180.0) if both else (0.0,):
            c = 1.0 if heading == 0.0 else -1.0
            for x, y, z in points:
                self.placements.append((key, heading, (c * x, c * y, z)))
        return self.units[key]

    # -- shared parts --------------------------------------------------------
    def edge(self, half):
        """One side's footway, parapet and cornice, over a run of 2 * half; mirrored."""
        lod = self.lod
        self.solid("walk", box(-half, half, bs.WALK_IN, H - 0.3, -0.35, bs.WALK_TOP), both=True)
        if lod == 3:
            self.solid("parapet", box(-half, half, H - 0.5, H + 0.12, -0.5, bs.PARAPET_H), both=True)
            return
        self.solid("cornice", box(-half, half, H - 0.5, H + bs.CORNICE_OUT, -0.30, -0.02), both=True)
        if lod == 2:
            self.solid("parapet", box(-half, half, H - 0.5, H, -0.1, bs.PARAPET_H), both=True)
            return
        self.solid("cornice2", box(-half, half, H - 0.5, H + 0.2, -0.54, -0.29), both=True)
        self.solid("plinth", box(-half, half, H - 0.54, H + 0.04, -0.1, 0.34), both=True)
        self.solid("coping", box(-half, half, H - 0.58, H + 0.08, 0.95, 1.07), both=True)
        self.solid("coping2", box(-half, half, H - 0.5, H, 1.06, bs.PARAPET_H), both=True)
        n = int(round(2 * half / PANEL))
        y0, y1 = bs.PARAPET
        if lod == 0:
            u = self.solid("panel", box(-PANEL / 2, PANEL / 2, y0, y1, 0.33, 0.96),
                           [(-half + PANEL * (k + 0.5), 0, 0) for k in range(n)], both=True)
            for k, h in enumerate(SLITS):
                x = (k - (len(SLITS) - 1) / 2) * SLIT_PITCH
                u.cut(box(x - SLIT_W / 2, x + SLIT_W / 2, y0 - 0.2, y1 + 0.2, 0.36, 0.36 + h))
        else:
            self.solid("panel", box(-half, half, y0, y1, 0.33, 0.96), both=True)
        posts = [(-half + PANEL * k, 0, 0) for k in range(1, n)]
        self.solid("post", box(-0.24, 0.24, H - 0.62, H + 0.12, -0.05, 1.24), posts, both=True)
        if lod == 0:
            self.solid("postcap", box(-0.14, 0.14, H - 0.5, H, 1.2, 1.36), posts, both=True)

    def stepped(self, key, y, steps, both=True):
        """A pylon's stepped top (or a plinth): boxes (half x, half y, z0, z1) about y."""
        for k, (hx, hy, z0, z1) in enumerate(steps):
            self.solid(f"{key}{k}", box(-hx, hx, y - hy, y + hy, z0, z1), both=both)

    def fluted(self, key, y, hx, hy, z0, z1, flutes, g0, g1, both=True):
        """A pillar shaft; at LOD0 `flutes` grooves run up each face from g0 to g1."""
        u = self.solid(key, box(-hx, hx, y - hy, y + hy, z0, z1), both=both)
        if self.lod:
            return
        w, d = 0.16, 0.09
        for axis, half in ((0, hx), (1, hy)):
            pitch = 2 * half / (flutes + 1.6)
            for k in range(flutes):
                c = (k - (flutes - 1) / 2) * pitch
                for s in (-1, 1):
                    if axis == 0:
                        face = y + s * hy
                        u.cut(box(c - w / 2, c + w / 2, face - d, face + d, g0, g1))
                    else:
                        face = s * hx
                        u.cut(box(face - d, face + d, y + c - w / 2, y + c + w / 2, g0, g1))

    # -- modules --------------------------------------------------------------
    def span(self):
        lod, half = self.lod, bs.SPAN / 2
        self.edge(half)
        self.solid("slab", box(-half, half, -H + 0.2, H - 0.2, bs.SLAB, -0.06))
        n = ARCH_SEGS[lod]
        xs = [-bs.ARCH_X + 2 * bs.ARCH_X * k / n for k in range(n + 1)]
        arch = [(x, bs.arch_z(x)) for x in xs]
        top = -0.2
        body = [(-half, bs.SPRING), *arch, (half, bs.SPRING), (half, top), (-half, top)]
        self.solid("spandrel", upright(body, H - bs.SPANDREL, bs.FACE), both=True)
        if lod < 3:
            self.solid("rib", upright(body, bs.INNER_Y - bs.RIB / 2, bs.INNER_Y + bs.RIB / 2), both=True)
        if lod > 1:
            return
        # A raised ring round the arch, ribs like organ pipes in the corners, a keystone.
        band = 0.42
        ring = arch + [(x * (1 + band / bs.ARCH_R), bs.arch_z(x) + band * (1 - (x / bs.ARCH_R) ** 2) ** 0.5)
                       for x in reversed(xs)]
        self.solid("ring", upright(ring, H - 0.1, H + 0.1), both=True)
        pipes = [(half - bs.PIER_X - 0.35 - 0.52 * k) for k in range(8)]
        for k, x in enumerate(pipes):
            z0 = bs.arch_z(x - 0.13, band) + 0.12
            if z0 > -0.75:
                continue
            self.solid(f"pipe{k}", box(-0.13, 0.13, H - 0.1, H + 0.08, z0, -0.5),
                       [(x, 0, 0), (-x, 0, 0)], both=True)
        keys = [(0.62, 0.17), (0.40, 0.25), (0.18, 0.33)] if lod == 0 else [(0.5, 0.25)]
        for k, (hx, out) in enumerate(keys):
            self.solid(f"key{k}", box(-hx, hx, H - 0.1, H + out, bs.CROWN - 0.12 + 0.05 * k, -0.25), both=True)

    def pier(self):
        lod = self.lod
        y, hx, hy = H - 0.7, bs.PIER_X, 1.3          # the outer pillars: H - 2.0 to H + 0.6
        yi = bs.INNER_Y
        if lod == 3:
            self.solid("shaft", box(-hx, hx, y - hy, y + hy, bs.FOOT, -0.3), both=True)
            self.solid("top", box(-0.85, 0.85, H - 0.9, H + 0.5, -0.5, 1.9), both=True)
            self.solid("inner", box(-1.0, 1.0, yi - 1.0, yi + 1.0, bs.FOOT, bs.SLAB), both=True)
            return
        self.fluted("shaft", y, hx, hy, bs.FOOT, -0.3, 4, bs.WATER + 1.9, bs.SPRING - 0.35)
        # Plinth: two steps round the foot, standing out of the water.
        self.stepped("plinth", y, [(1.75, 1.85, bs.FOOT, bs.WATER + 0.85),
                                   (1.48, 1.58, bs.WATER + 0.8, bs.WATER + 1.55)][:1 if lod == 2 else 2])
        # Pylon over the parapet.
        tops = [(0.95, 0.70, -0.2, 1.62), (0.70, 0.52, 1.6, 2.02), (0.46, 0.35, 2.0, 2.34),
                (0.22, 0.18, 2.3, 2.62)]
        self.stepped("pylon", H - 0.2, tops[:2] if lod == 2 else tops)
        self.solid("inner", box(-1.0, 1.0, yi - 1.0, yi + 1.0, bs.FOOT, bs.SLAB + 0.02), both=True)
        self.solid("beam", box(-0.75, 0.75, -H + 0.4, H - 0.4, -1.7, bs.SLAB + 0.03))
        if lod == 2:
            return
        self.stepped("capital", y, [(1.32, 1.42, bs.SPRING - 0.28, bs.SPRING + 0.12),
                                    (1.44, 1.54, bs.SPRING - 0.08, bs.SPRING + 0.12)])
        self.stepped("innerfoot", yi, [(1.4, 1.4, bs.FOOT, bs.WATER + 0.85)])
        self.stepped("innercap", yi, [(1.18, 1.18, bs.SPRING - 0.28, bs.SPRING + 0.12)])
        # Three fins up the outer face, the middle one tallest: capital to pylon.
        out = H + 0.6
        for k, (x, w, d, z1) in enumerate(((0.0, 0.17, 0.2, 1.95), (0.46, 0.13, 0.11, 1.25))):
            self.solid(f"fin{k}", box(-w, w, out - 0.6, out + d, bs.SPRING - 0.1, z1),
                       [(x, 0, 0)] if x == 0.0 else [(x, 0, 0), (-x, 0, 0)], both=True)

    def abutment(self):
        lod = self.lod
        self.solid("wall", box(-1.5, 1.0, -H + 0.5, H - 0.5, bs.ABUT_FOOT, bs.ABUT_TOP))
        y = H - 0.1                                  # H - 1.1 to H + 0.9
        if lod == 3:
            self.solid("body", box(-1.7, 1.7, y - 1.0, y + 1.0, bs.ABUT_FOOT, 2.0), both=True)
            self.solid("top", box(-1.05, 1.05, y - 0.65, y + 0.65, 1.9, 3.3), both=True)
            return
        self.fluted("body", y, 1.7, 1.0, bs.ABUT_FOOT, 1.9, 5, 0.35, 1.55)
        tops = [(1.32, 0.80, 1.85, 2.55), (0.96, 0.60, 2.5, 3.1), (0.60, 0.40, 3.05, 3.5), (0.28, 0.2, 3.45, 3.8)]
        self.stepped("top", y, tops[:2] if lod == 2 else tops)
        if lod == 2:
            return
        self.solid("band", box(-1.78, 1.78, y - 1.08, y + 1.08, -0.42, -0.04), both=True)
        # A sunburst on the outer face: rays fanning up from a half disc.
        n = 7 if lod == 0 else 5
        cz, out = -2.75, y + 1.0
        rays = []
        for k in range(n):
            a = math.radians(15.0 + 150.0 * k / (n - 1))
            r1 = 1.95 if k % 2 == (n // 2) % 2 else 1.6
            r1 = min(r1, 1.5 / max(1e-6, abs(math.cos(a))))
            da0, da1 = math.radians(3.0), math.radians(5.6)
            rays.append([(0.5 * math.cos(a - da0 * 2), 0.5 * math.sin(a - da0 * 2)),
                         (r1 * math.cos(a - da1), r1 * math.sin(a - da1)),
                         (r1 * math.cos(a + da1), r1 * math.sin(a + da1)),
                         (0.5 * math.cos(a + da0 * 2), 0.5 * math.sin(a + da0 * 2))])
        for k, ray in enumerate(rays):
            self.solid(f"ray{k}", upright(ray, out - 0.1, out + 0.08), [(0, 0, cz)], both=True)
        seg = 12 if lod == 0 else 6
        disc = [(0.42 * math.cos(math.pi * k / seg), 0.42 * math.sin(math.pi * k / seg)) for k in range(seg + 1)]
        self.solid("sun", upright(disc, out - 0.1, out + 0.12), [(0, 0, cz)], both=True)
        self.solid("sill", box(-1.55, 1.55, out - 0.1, out + 0.12, cz - 0.2, cz + 0.02), both=True)

    def wall(self):
        lod, half = self.lod, bs.WALL / 2
        self.edge(half)
        self.solid("body", box(-half, half, H - 0.7, bs.FACE, bs.WALL_FOOT, -0.1), both=True)
        if lod > 1:
            return
        n = int(round(2 * half / PANEL))
        self.solid("pilaster", box(-0.3, 0.3, H - 0.1, H + 0.12, bs.WALL_FOOT, -0.45),
                   [(-half + PANEL * k, 0, 0) for k in range(1, n)], both=True)
        if lod == 0:                                 # streamlines between the pilasters
            for k, z in enumerate((-0.78, -1.0, -1.22)):
                self.solid(f"line{k}", box(-half, half, H - 0.1, H + 0.06, z - 0.06, z + 0.06), both=True)

    def pylon(self):
        lod, y = self.lod, H - 0.25                  # H - 0.95 to H + 0.45
        if lod == 3:
            self.solid("shaft", box(-0.62, 0.62, y - 0.62, y + 0.62, -1.6, 2.3), both=True)
            return
        self.solid("base", box(-0.8, 0.8, y - 0.8, y + 0.8, -1.6, 0.5), both=True)
        self.fluted("shaft", y, 0.62, 0.62, 0.3, 2.0, 2, 0.75, 1.75)
        tops = [(0.46, 0.46, 1.95, 2.35), (0.30, 0.30, 2.3, 2.65), (0.15, 0.15, 2.6, 2.9)]
        self.stepped("top", y, tops[:1] if lod == 2 else tops)


def build(ti, name, out_dir, forma, jobs, make, halves, tool):
    """One module's glbs. make(name, lod) gives its Module; halves: the exact half-length of
    those that meet end to end."""
    folder = os.path.join(out_dir, f"{ti:02d}_{name}")
    tmp = folder + ".tmp"
    shutil.rmtree(tmp, ignore_errors=True)
    os.makedirs(tmp)
    lods, text = [], [f"# Module {ti} ({name}), generated by {tool}.",
                      "# Do not edit: regenerate. Each solid is evaluated with `forma eval --strict`.", ""]
    flat = types.SimpleNamespace(walls=[])           # no facade walls: plain metric uvs
    for lod in range(LODS):
        m = make(name, lod)
        meshes, sources = fb.evaluate_units(m, forma, jobs)
        parts = [(fb.MAT_INDEX[mat], *fb.pack(flat, tri, vn))
                 for mat, (tri, vn) in sorted(fb.instance(m, meshes).items(), key=lambda q: fb.MAT_INDEX[q[0]])]
        fb.write_glb(os.path.join(tmp, f"lod{lod}.glb"), parts, f"{name}_lod{lod}")
        lo = np.min([v[:, :3].min(axis=0) for _, v, _ in parts], axis=0)
        hi = np.max([v[:, :3].max(axis=0) for _, v, _ in parts], axis=0)
        lods.append(dict(glb=f"{ti:02d}_{name}/lod{lod}.glb", triangles=int(sum(len(t) for _, _, t in parts)),
                         vertices=int(sum(len(v) for _, v, _ in parts)), min=[round(float(v), 3) for v in lo],
                         max=[round(float(v), 3) for v in hi]))
        for key, (src, variant, _) in sources.items():
            n = sum(1 for p in m.placements if p[0] == key)
            text += [f"# ---- lod{lod} {key}, placed {n}x, op order {variant}", src]
    with open(os.path.join(tmp, "units.forma"), "w") as fh:
        fh.write("\n".join(text))
    # The engine stretches and shears modules end to end; a gap would show between them.
    if name in halves:
        half = halves[name]
        for lod in lods:
            assert abs(lod["min"][0] + half) < 1e-3 and abs(lod["max"][0] - half) < 1e-3, (name, lod)
    shutil.rmtree(folder, ignore_errors=True)
    os.replace(tmp, folder)
    return dict(index=ti, name=name, lods=lods)


def run(names, folder, make, halves, doc, tool, bands=LOD_BANDS):
    """The command line of this script and of forma_maglev.py: builds the modules `names`
    into assets/models/<folder> and writes their index.json, `doc` and all."""
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description=tool)
    ap.add_argument("--out", default=os.path.join(here, "..", "assets", "models", folder))
    ap.add_argument("--types", default="", help="comma-separated module names (default: all)")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4) * 3 // 4))
    ap.add_argument("--forma", default=shutil.which("forma") or "forma")
    a = ap.parse_args()
    jobs = max(1, min(a.jobs, (os.cpu_count() or 4) * 3 // 4))
    want = [t for t in a.types.split(",") if t] or names
    out = os.path.abspath(a.out)
    os.makedirs(out, exist_ok=True)
    index_path = os.path.join(out, "index.json")
    old = {}
    if os.path.exists(index_path):
        old = {e["name"]: e for e in json.load(open(index_path))["modules"]}
    for ti, name in enumerate(names):
        if name not in want:
            continue
        t0 = time.time()
        old[name] = build(ti, name, out, a.forma, jobs, make, halves, tool)
        print(f"{name:9s} {' / '.join(str(l['triangles']) for l in old[name]['lods'])} triangles, "
              f"{time.time() - t0:.1f} s")
    missing = [n for n in names if n not in old]
    if missing:
        sys.exit(f"no model yet for {', '.join(missing)}; run without --types")
    doc = dict(version=1, generator=tool, **doc, lod_bands=bands, modules=[old[n] for n in names])
    with open(index_path + ".tmp", "w") as fh:
        json.dump(doc, fh, indent=1)
    os.replace(index_path + ".tmp", index_path)


if __name__ == "__main__":
    run(pc.BRIDGE_MODULES, "bridges", Module, dict(span=bs.SPAN / 2, wall=bs.WALL / 2),
        dict(note="Bridge stonework modelled in Forma. Placement is world/bridges.bin "
                  "(paris_city.Bridge); modules are matched by name.",
             axes="glTF Y-up; module-local (x along the road, y across, z up from the roadway) "
                  "= (x, -z, y) of glTF",
             color=list(pc.COL_BRIDGE)),
        "tools/forma_bridges.py")
