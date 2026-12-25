"""
figure_people.py  --  the people: eight of them, dressed differently, each standing, and some seated or driving.

Every body is made standing straight with its arms at its sides, 1.76 m tall, feet at z = 0, from ring
surfaces (figure_kit.rings) that Forma cuts necklines and hairlines into. Then it is posed: each part belongs
to a chain of joints (CHAINS in `pose`), bent about one after the other, the last one first, over a few
centimetres of cloth. So a person sitting is the one standing, sat down.

Nearest first, the LODs have fingers, faces and folds in the cloth; the same body with fewer rings and no
face; a dozen coarse tubes; and three blocks, which is what a few pixels can show.
"""

import math

import numpy as np

import figure_kit as fk
from figure_kit import GLOW, HAIR, PLAIN, SKIN, TINT_A, TINT_B, TINT_C, ball, block, carve, forma, rings, sweep

HIP, KNEE, ANKLE = 0.93, 0.52, 0.085           # heights of the joints
SHOULDER, ELBOW, WRIST = 1.405, 1.125, 0.865
LEG_X = 0.092
SEAT = HIP - 0.095                             # a seat's height under the hips of a body still standing

WHITE, DARK, LEATHER = (0.88, 0.88, 0.85), (0.07, 0.07, 0.08), (0.27, 0.16, 0.10)
ONE = (1.0, 1.0, 1.0)


def step(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def bend(X, pivot, axis, deg, w=1.0):
    """Turned about `axis` ("x": what hangs below the pivot swings forward) through `pivot`."""
    a = np.radians(deg) * w * np.ones(len(X))
    c, s = np.cos(a), np.sin(a)
    i, j = {"x": (1, 2), "y": (0, 2), "z": (0, 1)}[axis]
    d = X - np.asarray(pivot)
    Y = d.copy()
    Y[:, i], Y[:, j] = d[:, i] * c - d[:, j] * s, d[:, i] * s + d[:, j] * c
    return Y + np.asarray(pivot)


def pose(X, chain, p, arm_x):
    """The points X of a part on `chain`, moved from standing straight to the pose p."""
    z, side = X[:, 2].copy(), {"l": -1.0, "r": 1.0}.get(chain[-1], 0.0)
    if chain in ("leg_l", "leg_r", "skirt"):
        q = p.get(chain, p.get("leg_r")) if chain != "skirt" else p["leg_r"]
        hip, knee, splay = q
        at = side * LEG_X
        if chain != "skirt":
            X = bend(X, (at, 0, ANKLE), "x", p.get("toe", 0.0) - hip + knee, 1 - step(0.075, 0.13, z))
        X = bend(X, (at, 0, KNEE), "x", -knee, 1 - step(KNEE - 0.06, KNEE + 0.06, z))
        X = bend(X, (at, 0, HIP), "x", hip, 1 - step(HIP - 0.06, HIP + 0.03, z) if chain == "skirt" else 1.0)
        return bend(X, (at, 0, HIP), "z", -side * splay) if side else X
    if chain in ("arm_l", "arm_r"):
        flex, out, elbow, twist = p[chain]
        at = side * arm_x
        X = bend(X, (at, 0, ELBOW), "x", elbow, 1 - step(ELBOW - 0.05, ELBOW + 0.05, z))
        X = bend(X, (at, 0, SHOULDER), "z", side * twist, 1 - step(ELBOW, SHOULDER - 0.04, z))
        X = bend(X, (at, 0, SHOULDER), "x", flex)
        X = bend(X, (at, 0, SHOULDER), "y", side * out)
    if chain == "head":
        w = step(1.47, 1.56, z)
        X = bend(X, (0, -0.01, 1.50), "x", -p.get("nod", 0.0), w)
        X = bend(X, (0, -0.01, 1.50), "z", p.get("look", 0.0), w)
    if chain != "hips":
        X = bend(X, (0, 0, HIP + 0.02), "x", p.get("lean", 0.0), step(HIP, HIP + 0.20, z) if chain == "torso" else 1.0)
    return X


# Legs are (hip, knee, knees apart), arms (forward, out, elbow, turned in), in degrees; +lean is back.
STAND = dict(leg_l=(4, 9, 6), leg_r=(0, 0, 5), arm_l=(3, 7, 12, 8), arm_r=(-2, 7, 14, 10), look=8)
POCKETS = dict(leg_l=(0, 0, 6), leg_r=(5, 10, 8), arm_l=(-16, 13, 38, 28), arm_r=(-16, 13, 38, 28), look=-12, nod=4, pockets=True)
PHONE = dict(leg_l=(0, 0, 5), leg_r=(4, 9, 7), arm_l=(1, 6, 12, 8), arm_r=(16, 6, 104, 34), nod=20, look=-6)
AKIMBO = dict(leg_l=(0, 0, 7), leg_r=(5, 11, 12), arm_l=(3, 7, 14, 10), arm_r=(-20, 44, 82, 62), look=14)
BAG = dict(leg_l=(0, 0, 4), leg_r=(3, 8, 5), arm_l=(-4, 12, 40, 18), arm_r=(2, 7, 16, 10), look=-10)
SIT = dict(leg_l=(87, 87, 5), leg_r=(87, 87, 6), arm_l=(17, 6, 58, 24), arm_r=(19, 5, 54, 22), lean=3, look=6, nod=3)
SIT_READ = dict(leg_l=(87, 90, 4), leg_r=(87, 82, 4), arm_l=(14, 5, 62, 40), arm_r=(24, 5, 88, 30), lean=2, nod=20)
SIT_BACK = dict(leg_l=(88, 74, 11), leg_r=(88, 90, 9), arm_l=(12, 9, 52, 20), arm_r=(16, 8, 50, 14), lean=11, look=-22)
DRIVE = dict(leg_l=(97, 47, 6), leg_r=(96, 42, 4), toe=30, arm_l=(48, 2, 46, 12), arm_r=(48, 2, 46, 12), lean=20, nod=17)
RIDE = dict(leg_l=(97, 48, 5), leg_r=(96, 44, 7), toe=26, arm_l=(14, 6, 58, 26), arm_r=(16, 6, 54, 24), lean=20, nod=14, look=18)

# For the engine to walk (vs_figure.sc's `walk`): straight legs under the hips, the arms bent a little.
WALK = dict(leg_l=(0, 0, 0), leg_r=(0, 0, 0), arm_l=(4, 6, 20, 8), arm_r=(4, 6, 20, 8))
LIMBS = dict(leg_l=1, leg_r=2, arm_l=3, arm_r=4)       # taken off a walker's vertices' code, in hundredths

# What each wears. `top`: jacket (open to a V), open (to the hem), coat, or knit; `legs`: trousers, skirt, dress.
PEOPLE = dict(
    jacket=dict(build="m", top="open", legs="trousers", hair="short", shoes=WHITE, shirt=(0.95, 0.95, 0.93)),
    blouse=dict(build="f", top="knit", legs="skirt", hair="long", shoes=DARK, bag=LEATHER, sleeve="short"),
    suit=dict(build="m", top="jacket", legs="trousers", hair="short", shoes=DARK, shirt=(0.93, 0.93, 0.95), tie=True, match=True),
    bob=dict(build="f", top="knit", legs="trousers", hair="bob", shoes=DARK),
    hoodie=dict(build="m", top="knit", legs="trousers", hair="short", shoes=WHITE, hood=True, beanie=True, pack=True),
    coat=dict(build="f", top="coat", legs="trousers", hair="bun", shoes=LEATHER, scarf=True),
    elder=dict(build="b", top="open", legs="trousers", hair="bald", shoes=LEATHER, shirt=(0.80, 0.84, 0.90), glasses=True),
    dress=dict(build="f", top="knit", legs="dress", hair="pony", shoes=WHITE, sleeve="short"),
)
POSES = dict(
    person_stand=dict(jacket=STAND, blouse=BAG, suit=PHONE, bob=AKIMBO, hoodie=POCKETS, coat=STAND, elder=STAND, dress=PHONE),
    person_sit=dict(jacket=SIT_BACK, blouse=SIT, suit=SIT, bob=SIT_READ, hoodie=SIT_READ, elder=SIT),
    person_drive=dict(jacket=DRIVE, suit=DRIVE, bob=DRIVE, elder=DRIVE),
    person_walk=dict(jacket=WALK, suit=WALK, bob=WALK, hoodie=WALK, elder=WALK),     # in trousers: skirts don't swing
)

# Rows of (z, cx, cy, half width, front, back, squareness), lowest first; an arm's cx is toward the body.
TORSO = dict(
    m=[(0.86, 0, 0, .176, .112, .120, .88), (0.95, 0, 0, .173, .112, .120, .88), (1.07, 0, 0, .160, .110, .106, .88),
       (1.20, 0, 0, .172, .118, .112, .88), (1.31, 0, 0, .187, .122, .122, .85), (1.385, 0, -.004, .187, .102, .118, .85),
       (1.435, 0, -.010, .150, .078, .094, .9), (1.475, 0, -.012, .082, .060, .066), (1.492, 0, -.012, .070, .058, .060)],
    f=[(0.86, 0, 0, .174, .104, .126, .92), (0.95, 0, 0, .168, .104, .120, .92), (1.07, 0, 0, .134, .096, .092, .92),
       (1.18, 0, 0, .144, .112, .098, .92), (1.265, 0, .004, .157, .136, .104, .92), (1.34, 0, 0, .165, .108, .108, .88),
       (1.39, 0, -.004, .162, .086, .102, .88), (1.435, 0, -.010, .128, .070, .084, .92), (1.475, 0, -.012, .070, .054, .060), (1.488, 0, -.012, .062, .052, .056)],
    b=[(0.86, 0, 0, .186, .128, .124, .9), (0.95, 0, .006, .190, .152, .124, .9), (1.07, 0, .012, .188, .166, .114, .9),
       (1.20, 0, .006, .186, .146, .116, .88), (1.31, 0, 0, .187, .124, .122, .86), (1.385, 0, -.006, .184, .098, .120, .86),
       (1.435, 0, -.014, .148, .074, .096, .9), (1.475, 0, -.016, .082, .058, .066), (1.492, 0, -.016, .070, .056, .060)])
ARM_X = dict(m=0.203, f=0.178, b=0.203)
SLEEVE = [(0.850, 0, 0, .033, .036, .036), (0.875, 0, 0, .034, .038, .038), (0.99, 0, 0, .042, .046, .044), (1.09, 0, 0, .046, .050, .050),
          (1.16, 0, 0, .048, .052, .052), (1.26, 0, 0, .052, .060, .058), (1.33, .004, 0, .052, .066, .066), (1.375, .014, 0, .049, .064, .066),
          (1.405, .030, -.002, .043, .056, .060), (1.428, .052, -.006, .032, .044, .050), (1.440, .072, -.010, .012, .018, .022)]
ARM = [(0.850, 0, 0, .023, .028, .028), (0.90, 0, 0, .025, .030, .030), (1.02, 0, 0, .035, .040, .038), (1.12, 0, 0, .036, .038, .040),
       (1.20, 0, 0, .040, .044, .044), (1.30, 0, 0, .043, .048, .048)]
TROUSERS = [(0.062, 0, .004, .056, .066, .060), (0.10, 0, .002, .057, .066, .062), (0.25, 0, -.004, .061, .066, .070), (0.40, 0, -.002, .064, .068, .072),
            (0.52, 0, 0, .066, .074, .068), (0.66, 0, 0, .076, .082, .082), (0.80, 0, 0, .087, .096, .100), (0.90, 0, 0, .088, .098, .106), (0.955, 0, 0, .074, .084, .090)]
LEG = [(0.06, 0, -.004, .031, .036, .036), (0.11, 0, -.004, .031, .036, .038), (0.26, 0, -.006, .045, .046, .058), (0.37, 0, -.004, .052, .048, .062),
       (0.46, 0, 0, .049, .050, .052), (0.53, 0, 0, .051, .058, .050), (0.66, 0, 0, .064, .068, .066), (0.82, 0, 0, .080, .086, .090), (0.94, 0, 0, .080, .086, .092)]
HEAD = [(1.512, 0, .010, .026, .044, .016), (1.522, 0, .008, .043, .066, .034), (1.545, 0, .004, .055, .080, .052), (1.575, 0, 0, .064, .086, .070),
        (1.605, 0, 0, .070, .086, .084), (1.640, 0, 0, .074, .083, .094), (1.680, 0, -.002, .0745, .086, .098), (1.712, 0, -.005, .0665, .074, .091),
        (1.738, 0, -.008, .0510, .055, .073), (1.756, 0, -.011, .0300, .032, .045), (1.762, 0, -.012, .010, .012, .016)]
NECK = [(1.43, 0, -.016, .056, .050, .052), (1.49, 0, -.012, .051, .050, .052), (1.55, 0, -.006, .050, .052, .054)]


class Body:
    # How many round, and how many rings along, for each LOD.
    LIMB = ((14, 22), (7, 7), (5, 4))
    TRUNK = ((28, 18), (12, 8), (7, 5))
    SKULL = ((26, 20), (10, 8), (6, 5))

    def __init__(self, wears, p, lod):
        self.w, self.p, self.lod = wears, p, lod
        self.build = wears["build"]
        self.arm_x = ARM_X[self.build]
        self.parts = []                     # (V, F, rgb, code, crease)
        self.dress()

    # -- putting parts in --------------------------------------------------------------------------
    def add(self, solid, chain, rgb, code, crease=60.0, folds=0.0):
        V, F = solid
        if folds and self.lod == 0:
            V = self.creased(V, chain, folds)
        self.parts.append((pose(np.asarray(V, float), chain, self.p, self.arm_x), F, rgb, code, crease, LIMBS.get(chain, 0)))

    def creased(self, V, chain, amount):
        """Folds in the cloth: rings of it pushed out and in where a joint gathers it."""
        side = {"l": -1.0, "r": 1.0}.get(chain[-1], 0.0)
        joints = {"a": ((ELBOW, .10), (0.90, .06), (1.34, .05)), "l": ((KNEE, .10), (0.13, .09), (0.88, .06))}.get(chain[0], ((1.07, .09), (0.92, .05)))
        cx = side * (self.arm_x if chain[0] == "a" else LEG_X if side else 0.0)
        d = V[:, :2] - (cx, 0)
        r = np.maximum(np.linalg.norm(d, axis=1), 1e-6)
        th, z = np.arctan2(d[:, 1], d[:, 0]), V[:, 2]
        near = sum(np.exp(-((z - j) / w) ** 2) for j, w in joints)
        wave = np.sin(z * 74 + 1.9 * np.sin(th + side) + 1.3 * np.sin(2 * th + 1)) + 0.6 * np.sin(z * 47 - 2 * th)
        out = V.copy()
        out[:, :2] += d / r[:, None] * (amount * near * wave)[:, None]
        return out

    def limb(self, rows, chain, rgb, code, x, segs=None, folds=0.0, crease=60.0, stations=None):
        n, m = self.LIMB[self.lod]
        rows = [(r[0], x - math.copysign(r[1], x), *r[2:]) for r in rows]
        self.add(rings(rows, stations or m, segs or n), chain, rgb, code, crease, folds)

    def trunk(self, rows, chain, rgb, code, cut=None, grow=0.0, folds=0.0, stations=None):
        n, m = self.TRUNK[self.lod]
        rows = [(z, x, y, a + grow, f + grow, b + grow, *q) for z, x, y, a, f, b, *q in rows]
        s = rings(rows, stations or m, n)
        if cut is not None and self.lod < 2:
            s = carve(s, [cut])
        self.add(s, chain, rgb, code, 50.0, folds)

    @staticmethod
    def wedge(pts, y0, y1):
        """A prism along y with the outline pts (x, z)."""
        a = sum(p[0] * q[1] - q[0] * p[1] for p, q in zip(pts, pts[1:] + pts[:1]))
        pts = pts if a < 0 else pts[::-1]
        return fk.grid_solid(np.array([[(x, y, z) for x, z in pts] for y in (y0, y1)], float))

    # -- the person ---------------------------------------------------------------------------------
    def dress(self):
        w, lod = self.w, self.lod
        self.legs()
        self.top()
        self.arms()
        self.head()
        if lod < 2:
            self.carries()

    def legs(self):
        w, lod = self.w, self.lod
        bare = w["legs"] != "trousers"
        seated = self.p["leg_r"][0] > 45
        cloth = TINT_A if w["legs"] == "dress" or w.get("match") else TINT_B
        thin = 0.93 if self.build == "f" else 1.0
        for s, chain in ((-1, "leg_l"), (1, "leg_r")):
            if bare:
                self.limb([r for r in LEG if r[0] < 0.9 or not seated], chain, ONE, SKIN, s * LEG_X * 0.86, stations=(14, 7, 4)[lod])
            else:
                rows = [(r[0], r[1], r[2], r[3] * thin, r[4] * thin, r[5] * thin) for r in TROUSERS]
                self.limb(rows, chain, ONE, cloth, s * LEG_X, folds=0.0042)
            self.shoe(s * LEG_X * (0.86 if bare else 1.0), chain, w["shoes"])
        if bare:
            hem = 0.47 if w["legs"] == "dress" else 0.50
            flare = 0.052 if w["legs"] == "dress" else 0.012
            rows = [(hem, 0, 0, .172 + flare, .118 + flare, .124 + flare, .95), (0.66, 0, 0, .176 + flare * .55, .116 + flare * .5, .128 + flare * .5, .95),
                    (0.82, 0, 0, .177 + flare * .1, .110, .130, .95), (0.95, 0, 0, .168, .106, .122, .95), (1.08, 0, 0, .137, .099, .096, .95)]
            self.trunk(rows, "skirt", ONE, cloth, folds=0.003 if flare > .02 else 0.0)
        else:
            g = 1.0 if self.build != "f" else 0.97
            rows = [(0.795, 0, 0, .060, .050, .070), (0.83, 0, 0, .140 * g, .092, .112), (0.89, 0, 0, .168 * g, .104, .118, .9),
                    (0.97, 0, 0, .163 * g, .108 if self.build != "b" else .14, .116, .9), (1.06, 0, 0, .148 * g, .100, .100, .9)]
            if w["top"] == "knit":                      # hidden under it
                rows = rows[:-1]
            self.trunk(rows, "hips", ONE, cloth, stations=(9, 5, 3)[lod])

    def shoe(self, x, chain, rgb):
        if self.lod == 2:
            self.add(block((x - .042, -.07, 0), (x + .042, .165, .085)), chain, rgb, PLAIN)
            return
        n = (16, 8)[self.lod]
        sole = (0.80, 0.80, 0.78) if rgb == WHITE else (0.05, 0.05, 0.05)
        self.add(rings([(0.0, x, .055, .042, .122, .118, .78), (0.026, x, .055, .045, .127, .121, .78)], 2, n), chain, sole, PLAIN)
        self.add(rings([(0.02, x, .055, .042, .122, .116, .8), (0.045, x, .05, .042, .118, .110, .85), (0.070, x, .02, .040, .108, .080),
                        (0.092, x, .0, .038, .068, .056), (0.125, x, -.006, .036, .046, .046)], (7, 4)[self.lod], n), chain, rgb, PLAIN)

    def top(self):
        w, lod = self.w, self.lod
        rows = TORSO[self.build]
        kind = w["top"]
        if kind == "knit":
            if w["legs"] != "trousers":
                rows = [r for r in rows if r[0] > 1.0]          # tucked into the waistband
                rows = [(rows[0][0] - 0.03, *rows[0][1:])] + rows
            else:                                              # and otherwise over it
                rows = [(z, x, y, a + .014 * (z < 1.0), f + .012 * (z < 1.0), b + .012 * (z < 1.0), *q) for z, x, y, a, f, b, *q in rows]
            self.trunk(rows, "torso", ONE, TINT_A, folds=0.0030 if w["legs"] == "trousers" else 0.0)
        else:
            if lod < 2:
                self.trunk(rows, "torso", w.get("shirt", ONE), PLAIN if "shirt" in w else TINT_C, stations=(12, 6)[lod])
            elif "shirt" in w:                                 # just what shows of it
                low, wide = (1.14, .012) if kind == "jacket" else (0.82, .036)
                self.add(self.wedge([(wide, low), (.052, 1.45), (-.052, 1.45), (-wide, low)], 0.02, 0.138 if self.build == "m" else 0.158), "torso", w["shirt"], PLAIN)
            if kind == "jacket":
                cut = [(0, 1.12), (0.074, 1.60), (-0.074, 1.60)]
            elif kind == "open":
                cut = [(0.050, 0.70), (0.036, 1.10), (0.066, 1.60), (-0.066, 1.60), (-0.036, 1.10), (-0.050, 0.70)]
            else:
                cut = [(0, 1.30), (0.080, 1.60), (-0.080, 1.60)]
            if kind == "coat":
                rows = [(0.50, 0, -.004, .206, .150, .156, .92), (0.66, 0, -.002, .198, .140, .150, .92), (0.80, 0, 0, .188, .126, .140, .92)] + list(rows[1:])
            else:
                rows = [(0.80, 0, 0, .182, .122, .128, .9)] + list(rows[1:])
            self.trunk(rows, "skirt" if kind == "coat" else "torso", ONE, TINT_A, cut=self.wedge(cut, 0.0, 0.4), grow=0.012, folds=0.003)
            if lod == 0:
                front = lambda z: float(fk.curve([r[0] for r in rows], [r[2] + r[4] + 0.012 for r in rows], z))  # noqa: E731
                lapel = {"jacket": (1.14, 0.0), "coat": (1.31, 0.0)}.get(kind)
                if lapel:
                    for s in (-1, 1):                  # lapels, folded back along the V
                        z = np.linspace(lapel[0], 1.462, 7)
                        x = s * (0.010 + (z - lapel[0]) * 0.154)
                        wide = np.interp(z, [lapel[0], 1.36, 1.462], [0.008, 0.026, 0.014])
                        P = [[(x[k] + s * dx * wide[k], front(z[k]) * (1 - 1.6 * (abs(x[k]) + dx * wide[k]) ** 2) + dy, z[k]) for dx, dy in
                              (((0, -.012), (1, -.012), (1, .003), (0, .006)) if s > 0 else ((1, -.012), (0, -.012), (0, .006), (1, .003)))] for k in range(7)]
                        self.add(fk.grid_solid(np.array(P)), "torso", (0.80,) * 3, TINT_A, 30.0)
                    for z in ((1.09, 1.00) if kind == "jacket" else (1.24, 1.12, 1.00)):
                        self.add(ball((0.012, front(z) - .001, z), .008, 8, 4, (1, .4, 1)), "torso", (0.08, 0.07, 0.07), PLAIN)
        if w.get("tie") and lod < 2:
            shirt = TORSO[self.build]
            z = np.array([1.13, 1.18, 1.30, 1.40, 1.445, 1.455])
            y = fk.curve([r[0] for r in shirt], [r[2] + r[4] for r in shirt], z)
            wide = [0.022, 0.025, 0.021, 0.015, 0.012, 0.015]
            P = [[(-a, b - .01, c), (a, b - .01, c), (a * .7, b + .005, c), (-a * .7, b + .005, c)] for a, b, c in zip(wide, y, z)]
            self.add(fk.grid_solid(np.array(P)), "torso", (0.45, 0.10, 0.12), PLAIN, 30.0)
        if w.get("hood"):
            n = (16, 7, 5)[lod]
            a = np.linspace(math.radians(-62), math.radians(242), (11, 6, 4)[lod])
            self.add(sweep([(0.088 * math.cos(t), -.018 - 0.082 * math.sin(t), 1.462 + 0.018 * math.sin(t)) for t in a],
                           [0.026 + 0.022 * max(0.0, math.sin(t)) for t in a], n), "torso", (0.93,) * 3, TINT_A)
        if w.get("scarf"):
            self.add(rings([(1.445, 0, -.012, .080, .078, .080), (1.462, 0, -.010, .098, .096, .094), (1.49, 0, -.010, .097, .097, .092),
                            (1.515, 0, -.012, .078, .080, .076)], (7, 4, 3)[lod], (24, 10, 6)[lod]), "torso", ONE, TINT_C)
            if lod < 2:
                z = np.linspace(1.20, 1.475, (8, 4)[lod])       # one end hanging down the coat
                y = fk.curve([r[0] for r in TORSO[self.build]], [r[2] + r[4] for r in TORSO[self.build]], z) + 0.016 + 0.022 * step(1.40, 1.475, z)
                self.add(fk.grid_solid(np.array([[(.018, b - .012, c), (.082, b - .020, c), (.082, b - .003, c), (.018, b + .006, c)] for b, c in zip(y, z)])),
                         "torso", (0.92,) * 3, TINT_C, 40.0)
        elif w["top"] != "knit" and lod == 0:          # a shirt's collar
            self.add(rings([(1.462, 0, -.012, .080, .071, .070), (1.502, 0, -.012, .062, .058, .056)], 3, 22), "torso", w.get("shirt", ONE), PLAIN if "shirt" in w else TINT_C)

    def arms(self):
        w, lod = self.w, self.lod
        k = 0.88 if self.build == "f" else 1.0
        over = 0.004 if w["top"] in ("jacket", "coat", "open") else 0.0
        for s, chain in ((-1, "arm_l"), (1, "arm_r")):
            x = s * self.arm_x
            if w.get("sleeve") == "short":
                self.limb([(r[0], r[1], r[2], *(q * k for q in r[3:])) for r in ARM], chain, ONE, SKIN, x, stations=(12, 6, 4)[lod])
                rows = [(z, a, b, c * k + .003, d * k + .003, e * k + .003) for z, a, b, c, d, e in SLEEVE if z > 1.2]
                rows = [(1.205, *rows[0][1:])] + rows
                self.limb(rows, chain, ONE, TINT_A, x, stations=(9, 5, 4)[lod])
            else:
                rows = [(z, a, b, c * k + over, d * k + over, e * k + over) for z, a, b, c, d, e in SLEEVE]
                self.limb(rows, chain, ONE, TINT_A, x, folds=0.0036)
                if lod == 0 and "shirt" in w and w["top"] == "jacket":
                    self.limb([(0.838, 0, 0, .030, .033, .033), (0.87, 0, 0, .030, .033, .033)], chain, w["shirt"], PLAIN, x, stations=2)
            if not self.p.get("pockets"):
                self.hand(s, x, chain, k)

    def hand(self, s, x, chain, k):
        """Palm to the thigh, the thumb in front, the fingers a little curled in."""
        if self.lod == 2:
            return self.add(block((x - .018, -.034, .74), (x + .018, .034, .87)), chain, ONE, SKIN)
        if self.lod == 1:
            return self.add(rings([(0.70, x - s * .022, .002, .010, .022, .024), (0.76, x - s * .008, .002, .015, .040, .036), (0.83, x, 0, .016, .036, .034),
                                   (0.875, x, 0, .018, .024, .024)], 4, 6), chain, ONE, SKIN)
        self.add(rings([(0.768, x - s * .002, .002, .011, .037 * k, .037 * k, .85), (0.795, x, .002, .015, .041 * k, .038 * k, .85), (0.83, x, .001, .016, .036 * k, .034 * k),
                        (0.858, x, 0, .017, .026, .026), (0.885, x, 0, .019, .025, .025)], 7, 12), chain, ONE, SKIN)
        for q, (y, length, r) in enumerate(((.029, .070, .0088), (.0100, .080, .0092), (-.0090, .074, .0088), (-.0270, .058, .0078))):
            t = np.linspace(0, 1, 6)
            bendy = 0.034 + 0.006 * q
            path = [(x - s * bendy * u * u, y * k * (1 + .06 * u), .778 - length * u * (1 - .12 * u)) for u in t]
            self.add(sweep(path, [r * k, r * k, r * .97 * k, r * .92 * k, r * .82 * k, r * .45 * k], 7, closed_up=(0, 1, 0)), chain, ONE, SKIN)
        t = np.linspace(0, 1, 6)
        self.add(sweep([(x - s * (.004 + .020 * u), (.022 + .034 * u - .010 * u * u) * k, .842 - .072 * u) for u in t],
                       [.0125, .0125, .0110, .0105, .0095, .005], 8, closed_up=(1, 0, 0)), chain, ONE, SKIN)

    def head(self):
        w, lod = self.w, self.lod
        n, m = self.SKULL[lod]
        k = 0.955 if self.build == "f" else 1.0
        rows = [(z, x, y, a * k, f * (0.97 if self.build == "f" else 1.0), b, *q) for z, x, y, a, f, b, *q in HEAD]
        self.add(rings(rows, m, n), "head", ONE, SKIN, 80.0)
        self.add(rings(NECK if self.build != "f" else [(z, x, y, a * .86, f * .88, b * .88) for z, x, y, a, f, b in NECK], (5, 3, 2)[lod], (18, 8, 5)[lod]), "head", (0.95,) * 3, SKIN)
        if lod == 0:
            self.face(rows)
        self.hair(rows)

    def face(self, rows):
        front = lambda x, z: self.surface(rows, x, z)  # noqa: E731
        female = self.build == "f"
        # Brow and cheeks, then the nose.
        self.add(rings([(1.600, 0, .070, .0135, .024, .010), (1.606, 0, .072, .0165, .0275, .010), (1.616, 0, .072, .0140, .0270, .010), (1.632, 0, .072, .0085, .0195, .010),
                        (1.650, 0, .072, .0072, .0130, .010), (1.664, 0, .072, .0085, .0095, .010)], 11, 12), "head", ONE, SKIN, 80.0)
        for s in (-1, 1):
            x, z = s * .0315, 1.6425
            y = front(x, z)
            self.add(ball((x, y - .0060, z), .0140, 12, 7, (1, .62, .56)), "head", (0.90, 0.89, 0.87), PLAIN)
            self.add(ball((x, y - .0006, z), .0062, 10, 5, (1, .60, 1.05)), "head", (0.13, 0.09, 0.07), PLAIN)
            # The lids, a ridge over and a thinner one under.
            for dz, r, shade in ((.0083, .0046, (0.80 if not female else 0.45,) * 3), (-.0078, .0030, (0.92,) * 3)):
                t = np.linspace(-1, 1, 7)
                self.add(sweep([(x + .0165 * u, front(x + .0165 * u, z) - .0012, z + dz * (1 - .62 * u * u)) for u in t], [r * .4, r * .8, r, r, r, r * .8, r * .4], 6), "head", shade, SKIN)
            t = np.linspace(-1, 1, 6)
            self.add(sweep([(x + s * .001 + .0195 * u, front(x + .0195 * u, 1.664) + .0008, 1.6640 + .0038 * (1 - u * u) - s * u * .0022) for u in t],
                           np.array([.0014, .0030, .0036, .0036, .0030, .0014]) * (0.72 if female else 1.0), 6), "head", (0.9,) * 3, HAIR)
            self.add(ball((s * .0745 * (0.955 if female else 1), -.004, 1.634), .031, 10, 8, (.30, .56, 1.0)), "head", (0.95, 0.90, 0.88), SKIN)
        t = np.linspace(-1, 1, 9)
        for dz, r, shade in ((.0034, .0036, (0.80, 0.56, 0.54)), (-.0036, .0044, (0.86, 0.62, 0.60))):
            shade = shade if female else tuple(0.5 * c + 0.45 for c in shade)
            self.add(sweep([(.0245 * u, front(.0245 * u, 1.574) + .0004, 1.574 + dz * (1 - .75 * u * u)) for u in t],
                           [r * (0.35 + 0.65 * (1 - u * u)) for u in t], 6), "head", shade, SKIN)
        if self.w.get("glasses"):
            for s in (-1, 1):
                a = np.linspace(0, 2 * math.pi, 15)[:-1]
                ring = np.array([(s * .032 + .021 * math.cos(q), .094, 1.642 + .017 * math.sin(q)) for q in a])
                c = ring.mean(0)
                P = np.array([[c + (v - c) * g + (0, y, 0) for g, y in ((1.0, .0016), (1.09, .0016), (1.09, -.0016), (1.0, -.0016))] for v in ring])
                m = len(a)
                F = [t for i in range(m) for j in range(4) for t in
                     ((i * 4 + j, ((i + 1) % m) * 4 + j, ((i + 1) % m) * 4 + (j + 1) % 4), (i * 4 + j, ((i + 1) % m) * 4 + (j + 1) % 4, i * 4 + (j + 1) % 4))]
                self.add((P.reshape(-1, 3), np.array(F)), "head", DARK, PLAIN)
                self.add(sweep([(s * .054, .092, 1.646), (s * .076, .04, 1.646), (s * .080, -.01, 1.644)], .0017, 5), "head", DARK, PLAIN)
            self.add(sweep([(-.012, .095, 1.648), (0, .097, 1.650), (.012, .095, 1.648)], .0017, 5), "head", DARK, PLAIN)

    @staticmethod
    def surface(rows, x, z):
        """The y of the face at (x, z)."""
        a, f, cy = (float(fk.curve([r[0] for r in rows], [r[i] for r in rows], z)) for i in (3, 4, 2))
        return cy + f * math.sqrt(max(0.0, 1 - (x / a) ** 2))

    def hair(self, rows):
        w, lod = self.w, self.lod
        n, m = self.SKULL[lod]
        kind = w["hair"]
        thick = dict(short=.009, bald=.0035, long=.015, bob=.017, bun=.010, pony=.011)[kind]
        cap = [(z + (thick if z > 1.70 else 0.0), x, y, a + thick, f + thick * .8, b + thick, *q) for z, x, y, a, f, b, *q in rows if z > 1.56]
        if w.get("beanie"):
            top = [(z + (.012 if z > 1.70 else 0), x, y - .003, a + .013, f + .012, b + .014, *q) for z, x, y, a, f, b, *q in rows if z > 1.645]
            self.add(rings(top, (10, 6, 3)[lod], n), "head", ONE, TINT_C)
            if lod < 2:
                self.add(rings([(1.660, 0, -.003, .092, .103, .116), (1.700, 0, -.004, .091, .100, .114)], 3, n), "head", (0.86,) * 3, TINT_C)
        if lod == 2:
            if w.get("beanie"):
                return
            low = 1.69 if kind != "bald" else 1.60
            if kind != "bald":
                self.add(rings([r for r in cap if r[0] > low - .02], 3, n), "head", ONE, HAIR)
            self.add(block((-.066, -.106, 1.44 if kind == "long" else 1.52 if kind in ("bob", "pony") else 1.58), (.066, -.03, 1.70 if kind != "bald" else 1.66)), "head", ONE, HAIR)
            return
        # The cap, open for the face: a slanted cut that runs from the hairline down in front of the ears.
        solid = rings(cap, m, n)
        line, ear = dict(short=(1.708, .012), bald=(2.0, -.012), long=(1.712, .034), bob=(1.690, .036), bun=(1.716, .010), pony=(1.714, .010))[kind]
        low = 1.60 if kind in ("short", "bun", "pony", "bald") else 1.5
        side = [(ear + .010, 1.40), (ear + .002, 1.655), (ear + .026, line - .014), (.30, line + .012), (.30, 1.40)]
        face = fk.grid_solid(np.array([[(x, y, z) for y, z in side] for x in (-.3, .3)], float))
        cuts = [face]
        if kind in ("short", "bun", "pony", "bald"):   # round the ears and up the nape
            under = [(-.030, 1.40), (-.030, 1.650), (.30, 1.655), (.30, 1.40)] if kind != "bald" else [(-.025, 1.40), (-.025, 1.66), (.30, 1.67), (.30, 1.40)]
            cuts.append(fk.grid_solid(np.array([[(x, y, z) for y, z in under] for x in (-.31, .31)], float)))
        if kind == "bald":
            cuts.append(block((-.3, -.3, 1.682), (.3, .3, 1.9)))
        if w.get("beanie"):
            cuts.append(block((-.3, -.3, 1.672), (.3, .3, 1.9)))
        self.add(carve(solid, cuts), "head", ONE, HAIR, 45.0)
        if kind == "long":
            fall = [(1.345, 0, -.112, .060, .020, .016), (1.40, 0, -.105, .088, .040, .024), (1.48, 0, -.070, .094, .046, .046), (1.56, 0, -.040, .092, .048, .064), (1.66, 0, -.030, .089, .050, .078)]
            self.add(rings(fall, (12, 6)[lod], (20, 9)[lod]), "head", (0.94,) * 3, HAIR)
        if kind == "bob":
            fall = [(1.520, 0, -.030, .086, .050, .070), (1.545, 0, -.028, .096, .058, .084), (1.60, 0, -.026, .095, .056, .086), (1.67, 0, -.022, .090, .054, .084)]
            self.add(rings(fall, (9, 5)[lod], (22, 9)[lod]), "head", (0.96,) * 3, HAIR)
        if kind == "bun":
            self.add(ball((0, -.128, 1.715), .040, (14, 7)[lod], (9, 5)[lod], (1, .85, .95)), "head", (0.92,) * 3, HAIR)
        if kind == "pony":
            t = np.linspace(0, 1, (9, 5)[lod])
            self.add(sweep([(0, -.098 - .075 * math.sin(2.2 * u), 1.712 + .012 * u - .245 * u * u) for u in t], [.016 + .020 * math.sin(math.pi * min(1, u * .9 + .12)) for u in t], (10, 6)[lod], (1, 0, 0)),
                     "head", (0.94,) * 3, HAIR)

    def carries(self):
        w, lod, p = self.w, self.lod, self.p
        seated = p["leg_r"][0] > 45
        if p in (PHONE, SIT_READ):                     # a phone in the right hand, its screen to the face
            x = self.arm_x - .030
            V, F = forma("a = box(0.010, 0.072, 0.150) | bevel(all, 0.002)")
            self.add((V + (x, .012, .755), F), "arm_r", (0.05, 0.05, 0.06), PLAIN)
            self.add((block((x - .0062, -.021, .686), (x - .0052, .045, .824))), "arm_r", (0.50, 0.62, 0.78), GLOW)
        if seated:
            return
        if w.get("bag"):
            x, y = -.245, -.045
            V, F = forma("a = box(0.085, 0.27, 0.20) | bevel(all, 0.02, segs=2)" if lod == 0 else "a = box(0.085, 0.27, 0.20)")
            self.add((V + (x, y, .915), F), "torso", w["bag"], PLAIN)
            strap = [(x + .02, y - .08, 1.00), (x + .035, y - .06, 1.20), (-.150, y - .035, 1.40), (-.118, -.012, 1.462), (-.146, .055, 1.40), (x + .05, y + .10, 1.20), (x + .02, y + .09, 1.00)]
            t = np.linspace(0, 6, (19, 7)[lod])
            self.add(sweep(fk.curve(np.arange(7), strap, t), .0085, (6, 4)[lod], (1, 0, 0)), "torso", tuple(c * .8 for c in w["bag"]), PLAIN)
        if w.get("pack"):
            V, F = forma("a = box(0.29, 0.15, 0.42) | bevel(all, 0.045, segs=3)" if lod == 0 else "a = box(0.29, 0.15, 0.42) | bevel(all, 0.045)")
            self.add((V + (0, -.195, 1.215), F), "torso", (0.62,) * 3, TINT_B)
            if lod == 0:
                V, F = forma("a = box(0.21, 0.05, 0.17) | bevel(all, 0.018, segs=2)")
                self.add((V + (0, -.275, 1.12), F), "torso", (0.52,) * 3, TINT_B)
            for s in (-1, 1):
                path = [(s * .085, -.13, 1.38), (s * .098, -.06, 1.452), (s * .110, .045, 1.420), (s * .125, .112, 1.32), (s * .140, .098, 1.18), (s * .165, -.02, 1.08), (s * .130, -.12, 1.06)]
                self.add(sweep(fk.curve(np.arange(7), path, np.linspace(0, 6, (17, 7)[lod])), .016, (8, 4)[lod], (1, 0, 0), flat=.45), "torso", (0.5,) * 3, TINT_B)


def far_off(p, build="m"):
    """Three blocks: legs, coat and head (and, sitting, the shins)."""
    ax, out = ARM_X[build], []
    seated = p["leg_r"][0] > 45
    level = dict(p, look=0, leg_l=p["leg_r"])
    if seated:
        out.append((pose(block((-.15, -.085, KNEE + .02), (.15, .085, HIP + .06))[0], "skirt", dict(level, leg_r=(p["leg_r"][0], 0, 0)), ax), TINT_B))
        knee = block((-.14, -.06, .02), (.14, .06, KNEE + .06))
        V = bend(knee[0], (0, 0, KNEE), "x", -p["leg_r"][1])
        out.append((bend(V, (0, 0, HIP), "x", p["leg_r"][0]), TINT_B))
    else:
        out.append((block((-.15, -.08, 0), (.15, .08, .88))[0], TINT_B))
    torso = block((-.235, -.105, .86), (.235, .105, 1.47))[0]
    torso[4:, 0] *= 0.80
    out.append((pose(torso, "torso", level, ax), TINT_A))
    out.append((pose(block((-.075, -.095, 1.47), (.075, .085, 1.68))[0], "head", level, ax), SKIN))
    out.append((pose(block((-.082, -.10, 1.66), (.082, .085, 1.765))[0], "head", level, ax), HAIR))
    return [(V, block((0, 0, 0), (1, 1, 1))[1], ONE, code, 30.0, 0) for V, code in out]


def person(model, who, lod):
    """A Mesh, its origin where the engine puts the model (figures.py), and its parts for Forma to check."""
    p = POSES[model][who]
    parts = far_off(p, PEOPLE[who]["build"]) if lod == 3 else Body(PEOPLE[who], p, lod).parts
    if lod == 3 and p is WALK:              # two legs
        faces = block((0, 0, 0), (1, 1, 1))[1]
        parts = [(block((LEG_X * s - .055, -.08, 0), (LEG_X * s + .055, .08, .90))[0], faces, ONE, TINT_B, 30.0, limb) for s, limb in ((-1, 1), (1, 2))] + parts[1:]
    at = np.zeros(3)
    if model in ("person_stand", "person_walk"):
        at[2] = min(q[0][:, 2].min() for q in parts)
    else:
        at[2] = SEAT
    m = fk.Mesh()
    for V, F, rgb, code, crease, limb in parts:
        m.add(V - at, F, rgb, code - 0.01 * limb * (p is WALK), crease)
    return m, [(q[0], q[1]) for q in parts]
