"""
forma_kit.py  --  what the shops, eateries and lobbies are put together from (forma_shops.py,
forma_eateries.py, forma_lobbies.py): the letters of their signs, and a forma_bridges.Module of pieces.

A piece is named by its shape and size, so that the same box anywhere in a model is one Forma solid placed
again and again. Every piece says for itself what each LOD keeps.
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma_bridges as fbr  # noqa: E402
import forma_tubes as tubes  # noqa: E402
import forma_buildings as fb  # noqa: E402
from forma_bridges import box, upright  # noqa: E402
from forma_buildings import f  # noqa: E402

# Letters as strokes on a grid 0.5 wide and 0.62 tall: boxes (x0, z0, x1, z1), or polygons.
LW, LH, S = 0.50, 0.62, 0.105
_l, _r = (0, 0, S, LH), (LW - S, 0, LW, LH)
_t, _b, _m = (0, LH - S, LW, LH), (0, 0, LW, S), (0, LH / 2 - S / 2, LW - 0.06, LH / 2 + S / 2)
_mm = (0, LH / 2 - S / 2, LW, LH / 2 + S / 2)
_cx0, _cx1 = LW / 2 - S / 2, LW / 2 + S / 2
_ur, _lr, _ul = (LW - S, LH / 2, LW, LH), (LW - S, 0, LW, LH / 2), (0, LH / 2, S, LH)


def _w(up):
    """The two inner strokes of an M (or, turned over, of a W)."""
    z = (LH, LH * 0.30) if up else (0.0, LH * 0.70)
    return [[(0, z[0]), (S * 1.15, z[0]), (_cx1, z[1]), (_cx0, z[1])], [(LW, z[0]), (LW - S * 1.15, z[0]), (_cx0, z[1]), (_cx1, z[1])]]


LETTERS = {
    "A": [_l, _r, _t, _mm],
    "B": [_l, (0, LH - S, LW - 0.09, LH), (0, 0, LW - 0.03, S), (0, LH / 2 - S / 2, LW - 0.07, LH / 2 + S / 2),
          (LW - S - 0.05, LH / 2, LW - 0.05, LH - 0.06), (LW - S, 0.06, LW, LH / 2 - 0.03)],
    "C": [_l, _t, _b],
    "D": [_l, (0, LH - S, LW - 0.09, LH), (0, 0, LW - 0.09, S), (LW - S, 0.08, LW, LH - 0.08)],
    "E": [_l, _t, _b, _m], "F": [_l, _t, _m],
    "G": [_l, _t, _b, _lr, (LW * 0.5, LH / 2 - S / 2, LW, LH / 2 + S / 2)],
    "H": [_l, _r, _mm], "I": [(_cx0, 0, _cx1, LH)],
    "J": [_r, _b, (0, 0, S, LH * 0.35)],
    "K": [_l, [(S, LH * 0.42), (S, LH * 0.62), (LW - S * 1.3, LH), (LW, LH)], [(S * 1.6, LH * 0.55), (S * 2.6, LH * 0.66), (LW, 0), (LW - S * 1.3, 0)]],
    "L": [_l, _b], "M": [_l, _r, *_w(True)],
    "N": [_l, _r, [(S * 0.6, LH), (0, LH), (LW - S * 0.6, 0), (LW, 0)]],
    "O": [_l, _r, _t, _b], "P": [_l, _t, _mm, _ur],
    "R": [_l, _t, (0, LH / 2 - S / 2, LW, LH / 2 + S / 2), (LW - S, LH / 2, LW, LH),
          [(LW * 0.42, LH / 2), (LW - S * 1.15, 0), (LW, 0), (LW * 0.42 + S * 1.2, LH / 2)]],
    "S": [_t, _mm, _b, _ul, _lr], "T": [_t, (_cx0, 0, _cx1, LH)], "U": [_l, _r, _b],
    "V": [[(0, LH), (S * 1.2, LH), (_cx1, 0), (_cx0, 0)], [(LW, LH), (LW - S * 1.2, LH), (_cx0, 0), (_cx1, 0)]],
    "W": [_l, _r, *_w(False)],
    "X": [[(0, 0), (S * 1.25, 0), (LW, LH), (LW - S * 1.25, LH)], [(LW - S * 1.25, 0), (LW, 0), (S * 1.25, LH), (0, LH)]],
    "Y": [[(0, LH), (S * 1.2, LH), (_cx1, LH * 0.42), (_cx0, LH * 0.42)], [(LW, LH), (LW - S * 1.2, LH), (_cx0, LH * 0.42), (_cx1, LH * 0.42)],
          (_cx0, 0, _cx1, LH * 0.46)],
}


# A module set's last two colours, for the glass of its monitors.
TUBES = [(*tubes.GREEN, 2.0), (*tubes.AMBER, 2.0)]


def materials(palette):
    """The set's materials, for forma_buildings to write: its five, the palette's, and glass."""
    fb.MATERIALS = fb.MATERIALS[:5] + [(f"p{k}", c[:3], 0.5) for k, c in enumerate(palette)] + [("glass", (0.8, 0.9, 0.9), 0.1)]
    fb.MAT_INDEX = {name: i for i, (name, _, _) in enumerate(fb.MATERIALS)}


def turn(p, heading, at):
    c, s = math.cos(math.radians(heading)), math.sin(math.radians(heading))
    return (at[0] + c * p[0] - s * p[1], at[1] + s * p[0] + c * p[1])


def _n(v):
    return str(int(round(v * 1000))).replace("-", "m")


class Kit(fbr.Module):
    """`where`: the frame that pieces are put in, (x, y, heading), for one that faces another way."""

    def __init__(self, lod):
        self.lod = lod
        self.units, self.placements = {}, []
        self.where = (0.0, 0.0, 0.0)
        self.people = []                     # (x, y, heading, seat's height or None) of whoever is in it

    def put(self, key, expr, mat, at=(0.0, 0.0, 0.0), heading=0.0):
        if key not in self.units:
            self.units[key] = fb.Unit(key, mat, expr)
        x, y = turn(at[:2], self.where[2], self.where[:2])
        self.placements.append((key, heading + self.where[2], (x, y, at[2] if len(at) > 2 else 0.0)))

    # -- primitives -------------------------------------------------------------------------------
    def bx(self, mat, x0, x1, y0, y1, z0, z1, at=None, h=0.0):
        """A box; `at` and `h` place and turn the frame its numbers are in."""
        w, d, t = x1 - x0, y1 - y0, z1 - z0
        p = ((x0 + x1) / 2, (y0 + y1) / 2)
        if at is not None or h:
            p = turn(p, h, at or (0.0, 0.0))
        z = z0 + (at[2] if at is not None and len(at) > 2 else 0.0)
        self.put(f"b_{mat}_{_n(w)}_{_n(d)}_{_n(t)}", box(-w / 2, w / 2, -d / 2, d / 2, 0.0, t), mat, (*p, z), h)

    def cy(self, mat, r, x, y, z0, z1, segs=8, r1=None):
        """A cylinder, or a cone up to r1."""
        if r1 is None:
            self.put(f"c_{mat}_{_n(r)}_{_n(z1 - z0)}_{segs}", f"cyl({f(r)}, {f(z1 - z0)}, segs={segs}, z0=0)", mat, (x, y, z0))
        else:
            self.put(f"k_{mat}_{_n(r)}_{_n(r1)}_{_n(z1 - z0)}_{segs}",
                     f"cone({f(r)}, {f(max(r1, 0.004))}, {f(z1 - z0)}, segs={segs}, z0=0)", mat, (x, y, z0))

    def flat(self, mat, x0, x1, y0, y1, z0, z1):
        """A level slab in strips under 4 m: the engine bends modules onto the cylinder by the vertex."""
        n = max(1, math.ceil((x1 - x0) / 4.0 - 1e-6))
        w = (x1 - x0) / n
        for k in range(n):
            self.bx(mat, x0 + k * w, x0 + (k + 1) * w, y0, y1, z0, z1)

    def text(self, word, at, mat, heading=0.0, height=LH, width=None, deep=0.06, stack=False):
        """A word of raised letters, its middle at `at`, standing `deep` out of the plane toward -y, no wider
        than `width`."""
        n, pitch = len(word), 0.66
        scale = height / LH
        if width and not stack:
            scale = min(scale, width / (pitch * (n - 1) + LW))
        for k, ch in enumerate(word):
            if ch == " ":
                continue
            cx = 0.0 if stack else (k - (n - 1) / 2) * pitch * scale
            cz = ((n - 1) / 2 - k) * 0.78 * scale if stack else 0.0
            for q, s in enumerate(LETTERS[ch]):
                if isinstance(s, tuple):
                    s = [(s[0], s[1]), (s[2], s[1]), (s[2], s[3]), (s[0], s[3])]
                pts = [((x - LW / 2) * scale, (z - LH / 2) * scale) for x, z in s]
                area = sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(pts, pts[1:] + pts[:1]))
                p = turn((cx, 0.0), heading, at)
                self.put(f"t{_n(scale)}_{_n(deep)}_{ch}{q}_{mat}", upright(pts if area > 0 else pts[::-1], -deep, 0.02), mat,
                         (p[0], p[1], at[2] + cz), heading)

    def tube(self, mat, x, y, z, w, h, deep, heading=0.0, case="p5", dark="p5"):
        """A monitor (forma_tubes), the middle of its glass at (x, y, z), which faces -y turned by `heading`."""
        for name, expr, slot in tubes.parts(w, h, deep, self.lod):
            m = dict(case=case, dark=dark, glass=mat)[slot]
            self.put(f"tube_{name}_{m}_{_n(w)}_{_n(h)}_{_n(deep)}", expr, m, (x, y, z), heading)

    # -- things that are everywhere ----------------------------------------------------------------
    def person(self, x, y, h, seat=None):
        """Someone standing, or on a seat at that height, facing `h` (degrees from x). Not part of the model: street_life.py puts one of
        tools/figures.py's people there, with the rest of the city's."""
        px, py = turn((x, y), self.where[2], self.where[:2])
        self.people.append((px, py, h + self.where[2], seat))

    def plant(self, x, y, pot, leaf, size=1.0, r=0.28):
        segs = (10, 6, 4, 4)[self.lod]
        self.cy(pot, r * 0.8, x, y, 0.02, 0.5 * size, segs, r1=r)
        if self.lod >= 2:
            self.cy(leaf, r * 1.3, x, y, 0.45 * size, 1.6 * size, 4, r1=0.05)
            return
        for k in range(5 if self.lod == 0 else 2):
            a = 2.4 * k
            dx, dy = 0.45 * r * math.cos(a), 0.45 * r * math.sin(a)
            self.cy(leaf, r * 0.75, x + dx, y + dy, (0.45 + 0.13 * k) * size, (0.95 + 0.17 * k) * size, 6, r1=0.03)
