"""
factories.py  --  the factory sheds' prototypes, for prototypes.py.

Long halls clad in corrugated steel (factory_city.py places them): a block-work plinth, a
ribbon of windows under the eaves, big doors at both ends, some of them open, and loading
docks down the sides. The hall within is real, with its steel frame and machines, and the
player can walk in at one end and out at the other. Four roofs:

    gable     one or more pitched roofs side by side, ventilators along the ridges
    monitor   the same with a glazed lantern along each ridge
    barrel    one curved roof
    saw       a row of north lights across the hall

    cladding  is the `facade` material: the engine gives factories one of the steel finishes
              (paris_city.FACADES, use="factory") and fs_building draws the corrugations.
              uvs are metres, u across the ribs and v along them: up a wall, down a roof's
              slope. The rooflights are drawn there too, across the ribs of a roof
    windows   M_GLASS; the doors that are shut are M_ROOF, whose seams read as slats

As for the towers, there are no Forma models: this is LOD0 as well.
"""

import math
import zlib

import paris_city as pc
import prototypes as pt
from towers import (M_FACADE, M_FRAME, M_IRON, M_ROOF, M_TRIM, _block, _flat, _quad, _side, _tan,
                    _walls)

M_GLASS = 6                 # world::k_mat_glass

BAY_MAX = 34.0              # widest single roof
PITCH = 0.15                # rise over run
VENT = 0.7                  # a ventilator's height over the ridge
LANTERN = 1.3               # a monitor's
TOOTH, TOOTH_PITCH = 2.7, 14.0
BARREL = 0.17               # rise over width
PLINTH = 1.0
RIBBON = (2.0, 0.8)         # the windows' sill and head below the eaves
DOOR_W, DOOR_H = 5.0, 5.2
INNER = 0.3                 # wall thickness, liner included
FRAME_PITCH = 10.0          # the steel frames, along the hall
DOCK_PITCH = 24.0

STYLES = {
    "Shed20x100": "barrel", "Shed20x160": "gable", "Shed20x240": "gable",
    "Works32x110": "barrel", "Works32x180": "monitor", "Works32x260": "gable",
    "Mill45x130": "gable", "Mill45x200": "monitor", "Mill45x300": "gable",
    "Plant60x100": "saw", "Plant60x170": "saw", "Plant60x240": "gable", "Plant60x300": "monitor",
    "Hall80x140": "saw", "Hall80x220": "gable", "Hall80x300": "monitor",
    "Depot100x120": "gable", "Depot100x180": "monitor", "Depot100x240": "gable", "Depot100x300": "gable",
}


class FactoryPlan:
    def __init__(self, type_index, btype):
        self.index, self.name, self.height = type_index, btype.name, float(btype.H)
        self.courtyard = False
        self.footprint = pt.built_footprint(btype)
        (self.x0, self.y0), (self.x1, self.y1) = self.footprint[0], self.footprint[2]
        self.style = STYLES[btype.name]
        W, L = self.x1 - self.x0, self.y1 - self.y0
        self.bays = 1 if self.style == "barrel" else max(1, math.ceil(W / BAY_MAX))
        self.bw = W / self.bays
        if self.style == "barrel":
            self.rise, top = BARREL * W, VENT
        elif self.style == "saw":
            self.rise, top = TOOTH, 0.0
        else:
            self.rise, top = PITCH * self.bw / 2.0, VENT if self.style == "gable" else LANTERN
        self.eave = self.height - top - self.rise
        assert self.eave >= 4.0, f"{self.name}: {self.eave:.1f} m to the eaves"
        self.door_h = min(DOOR_H, self.eave - 0.7)
        # Bays whose end doors stand open: alike from either end, and never none.
        self.open = {1: [0], 2: [0, 1], 3: [1]}.get(self.bays, [0, self.bays - 1])
        self.teeth = max(1, round(L / TOOTH_PITCH))
        n = max(2, round(L / FRAME_PITCH))
        self.frames = [self.y0 + L * k / n for k in range(1, n)]
        self.machines = self._machines()

    def centre(self, k):
        return self.x0 + (k + 0.5) * self.bw

    def _machines(self):
        """Boxes (x0, y0, x1, y1, height, material) down both sides of each bay's aisle."""
        out = []
        if self.bw / 2.0 < 8.0:
            return out
        y, k = self.y0 + 14.0, 0
        while y + 9.0 < self.y1 - 12.0:
            for b in range(self.bays):
                for sg in (-1, 1):
                    h = zlib.crc32(f"{self.name}|{b}|{sg}|{k}".encode()) / 2 ** 32
                    if h < 0.35:
                        continue
                    c = self.centre(b) + sg * (self.bw / 2.0 - 3.6)
                    out.append((c - 1.5, y, c + 1.5, y + 5.0 + 4.0 * h, 1.4 + 1.4 * (h * 7.0 % 1.0),
                                (M_ROOF, M_TRIM, M_FRAME)[int(h * 31.0) % 3]))
            y += 16.0
            k += 1
        return out

    def profile(self, k, segments=8):
        """Bay k's roof line from its left valley to its right: [(x, z)]."""
        a, b = self.x0 + k * self.bw, self.x0 + (k + 1) * self.bw
        if self.style == "saw":
            return [(a, self.eave), (b, self.eave)]
        if self.style == "barrel":
            # A circular arc of the bay's width and the roof's rise.
            half = self.bw / 2.0
            r = (half * half + self.rise * self.rise) / (2.0 * self.rise)
            t = math.asin(half / r)
            return [(self.centre(k) + r * math.sin(t * (2.0 * q / segments - 1.0)),
                     self.eave + self.rise - r * (1.0 - math.cos(t * (2.0 * q / segments - 1.0))))
                    for q in range(segments + 1)]
        return [(a, self.eave), ((a + b) / 2.0, self.eave + self.rise), (b, self.eave)]

    def as_dict(self):
        return dict(type=self.index, name=self.name, height=self.height, courtyard=False, factory=True,
                    footprint=[[round(x, 3), round(y, 3)] for x, y in self.footprint],
                    style=self.style, bays=self.bays, eave=round(self.eave, 3), door_height=round(self.door_h, 3),
                    doors=[round(self.centre(k), 3) for k in self.open])


# --------------------------------------------------------------------------- #
# Pieces
# --------------------------------------------------------------------------- #
def _face(mesh, pts, mat, uv, d, flip=False):
    """A flat face with its own normal; flip turns it over (the same face seen from below)."""
    if flip:
        pts, uv = pts[::-1], uv[::-1]
    a = [pts[1][k] - pts[0][k] for k in range(3)]
    b = [pts[2][k] - pts[0][k] for k in range(3)]
    mesh.poly(pts, pt.norm3(pt.cross3(a, b)), _tan(d, mat), uv)


def _roof(mesh, plan, segments, mat, drop=0.0, flip=False):
    """The cladding, or `drop` lower and flipped its underside. Counter-clockwise from above."""
    y0, y1 = plan.y0, plan.y1
    if plan.style == "saw":
        tp = (y1 - y0) / plan.teeth
        hi = plan.eave + plan.rise
        for k in range(plan.teeth):
            a, b = y0 + k * tp, y0 + (k + 1) * tp
            run = math.hypot(tp, plan.rise)
            _face(mesh, [(plan.x0, a, hi - drop), (plan.x1, a, hi - drop), (plan.x1, b, plan.eave - drop), (plan.x0, b, plan.eave - drop)],
                  mat, [(plan.x0, 0.0), (plan.x1, 0.0), (plan.x1, run), (plan.x0, run)], (1.0, 0.0), flip)
        return
    for k in range(plan.bays):
        line, s = plan.profile(k, segments), 0.0
        for (xa, za), (xb, zb) in zip(line, line[1:]):
            q = s + math.hypot(xb - xa, zb - za)
            _face(mesh, [(xa, y0, za - drop), (xb, y0, zb - drop), (xb, y1, zb - drop), (xa, y1, za - drop)],
                  mat, [(y0, s), (y0, q), (y1, q), (y1, s)], (0.0, 1.0), flip)
            s = q


def _end_profile(mesh, frame, plan, back, segments, mat, w=0.0, flip=False):
    """What stands over an end wall's eaves: the gables, or the barrel's segment."""
    W = plan.x1 - plan.x0
    for k in range(plan.bays):
        line = [(x - plan.x0, z) for x, z in plan.profile(k, segments)]
        if len(line) < 3:
            continue
        if back:                                # that wall runs the other way
            line = [(W - u, z) for u, z in line][::-1]
        pts = [line[0], line[-1]] + line[-2:0:-1]
        _face(mesh, [frame.xyz(u, z, w) for u, z in pts], mat, [frame.uv(u, z) for u, z in pts], frame.d, flip)


def _saw_sides(mesh, plan, mat, inset=0.0, flip=False):
    """The triangles between a sawtooth's teeth and the long walls, and the north lights."""
    tp, hi = (plan.y1 - plan.y0) / plan.teeth, plan.eave + plan.rise
    for k in range(plan.teeth):
        a, b = plan.y0 + k * tp, plan.y0 + (k + 1) * tp
        for x, sg in ((plan.x1 - inset, 1.0), (plan.x0 + inset, -1.0)):
            pts = [(x, a, plan.eave), (x, b, plan.eave), (x, a, hi)]
            uv = [(a, plan.eave), (b, plan.eave), (a, hi)]
            if sg < 0:
                pts, uv = pts[::-1], uv[::-1]
            _face(mesh, pts, mat, uv, (0.0, 1.0), flip)
        ya = a + (0.02 if flip else 0.0)
        _face(mesh, [(plan.x0, ya, plan.eave), (plan.x1, ya, plan.eave), (plan.x1, ya, hi), (plan.x0, ya, hi)], M_GLASS,
              [(plan.x0, plan.eave), (plan.x1, plan.eave), (plan.x1, hi), (plan.x0, hi)], (1.0, 0.0), flip)


def _lantern(mesh, plan, lod):
    """A monitor: a glazed box along each ridge under its own low roof."""
    hw = 0.11 * plan.bw
    y0, y1 = plan.y0 + 4.0, plan.y1 - 4.0
    ridge = plan.eave + plan.rise
    foot, head = ridge - PITCH * hw, plan.height - 0.35
    for k in range(plan.bays):
        c = plan.centre(k)
        for w, wall in enumerate(_walls((c - hw, y0, c + hw, y1))):
            f, L = wall["frame"], wall["length"]
            if w % 2:                           # the long sides, glazed
                _quad(mesh, f, 0.0, foot, L, head, 0.0, M_GLASS)
                if lod == 0:
                    n = max(1, round(L / 3.0))
                    for q in range(n + 1):
                        u = min(max(L * q / n, 0.06), L - 0.06)
                        _quad(mesh, f, u - 0.06, foot, u + 0.06, head, 0.03, M_FRAME)
            else:
                _quad(mesh, f, 0.0, foot, L, head, 0.0, M_FACADE)
        e = hw + (0.25 if lod < 2 else 0.0)
        for a, b, za, zb in ((c - e, c, head, plan.height), (c, c + e, plan.height, head)):
            _face(mesh, [(a, y0 - 0.2, za), (b, y0 - 0.2, zb), (b, y1 + 0.2, zb), (a, y1 + 0.2, za)], M_ROOF,
                  [(y0, 0.0), (y0, e), (y1, e), (y1, 0.0)], (0.0, 1.0))


def _vents(mesh, plan):
    """Ventilators along the ridges, to the type's full height."""
    ridge = plan.eave + plan.rise
    L = plan.y1 - plan.y0
    n = max(2, round(L / 20.0))
    for k in range(plan.bays):
        c = plan.centre(k)
        for q in range(n):
            y = plan.y0 + L * (q + 0.5) / n
            r = (c - 0.6, y - 1.1, c + 0.6, y + 1.1)
            for wall in _walls(r):
                _quad(mesh, wall["frame"], 0.0, ridge - 0.15, wall["length"], plan.height, 0.0, M_ROOF)
            _face(mesh, [(r[0], r[1], plan.height), (r[2], r[1], plan.height), (r[2], r[3], plan.height), (r[0], r[3], plan.height)],
                  M_ROOF, [(r[1], r[0]), (r[1], r[2]), (r[3], r[2]), (r[3], r[0])], (0.0, 1.0))


# --------------------------------------------------------------------------- #
# Exterior
# --------------------------------------------------------------------------- #
def _long_wall(shell, f, L, plan, lod):
    E = plan.eave
    s, h = E - RIBBON[0], E - RIBBON[1]
    foot = 0.0
    if lod < 3:
        _quad(shell, f, 0.0, 0.0, L, PLINTH, 0.0, M_TRIM)
        foot = PLINTH
    _quad(shell, f, 0.0, foot, L, s, 0.0, M_FACADE)
    _quad(shell, f, 0.0, h, L, E, 0.0, M_FACADE)
    if lod >= 2:
        _quad(shell, f, 0.0, s, L, h, 0.0, M_GLASS)
        return
    m, back = 2.0, -0.12                        # corner piers, and how far the glass lies back
    _quad(shell, f, 0.0, s, m, h, 0.0, M_FACADE)
    _quad(shell, f, L - m, s, L, h, 0.0, M_FACADE)
    _quad(shell, f, m, s, L - m, h, back, M_GLASS)
    _side(shell, f, m, s, h, back, 0.0, M_FRAME, 1.0)
    _side(shell, f, L - m, s, h, back, 0.0, M_FRAME, -1.0)
    _flat(shell, f, m, L - m, back, 0.0, s, True, M_FRAME)
    _flat(shell, f, m, L - m, back, 0.0, h, False, M_FRAME)
    docks = [L * (k + 0.5) / max(1, round(L / DOCK_PITCH)) for k in range(max(1, round(L / DOCK_PITCH)))]
    if E >= 6.5:
        for u in docks:
            _block(shell, f, u - 1.9, u + 1.9, 0.0, 4.1, 0.0, 0.07, M_FRAME)
            _quad_slats(shell, f, u - 1.7, 0.0, u + 1.7, 3.9, 0.08)
    if lod:
        return
    n = max(1, round((L - 2 * m) / 3.0))
    for k in range(1, n):                       # glazing bars
        u = m + (L - 2 * m) * k / n
        _quad(shell, f, u - 0.05, s, u + 0.05, h, back + 0.03, M_FRAME)
    for k, u in enumerate(docks):
        if E >= 6.5:
            _block(shell, f, u - 2.6, u + 2.6, 4.25, 4.45, 0.0, 1.6, M_FRAME, under=True)
        v = u + DOCK_PITCH / 2.0
        if v < L - 1.0:                         # a downpipe between docks, and here and there a door
            _block(shell, f, v - 0.08, v + 0.08, 0.0, E - 0.1, 0.0, 0.16, M_FRAME)
            if k % 2 == 0:
                _block(shell, f, v + 0.8, v + 1.9, 0.0, 2.2, 0.0, 0.06, M_IRON)
    if plan.style != "saw":
        _block(shell, f, 0.0, L, E - 0.18, E + 0.06, 0.0, 0.2, M_FRAME, under=True)      # the gutter


def _quad_slats(mesh, f, u0, v0, u1, v1, w):
    """A roller shutter: M_ROOF's seams run along uv.y, so they lie level with u and v swapped."""
    p = [f.xyz(u0, v0, w), f.xyz(u1, v0, w), f.xyz(u1, v1, w), f.xyz(u0, v1, w)]
    mesh.poly(p, f.n, _tan(f.d, M_ROOF), [(v0, u0), (v0, u1), (v1, u1), (v1, u0)])


def _end_wall(shell, door_glass, f, L, plan, lod, back):
    E, dh = plan.eave, plan.door_h
    u = 0.0

    def panel(a, b):
        if b - a < 1e-4:
            return
        if lod < 3:
            _quad(shell, f, a, 0.0, b, PLINTH, 0.0, M_TRIM)
        _quad(shell, f, a, PLINTH if lod < 3 else 0.0, b, E, 0.0, M_FACADE)

    for k in range(plan.bays) if lod < 3 else ():
        c = (k + 0.5) * plan.bw                 # alike from either end, so back or front is one
        d0, d1 = c - DOOR_W / 2.0, c + DOOR_W / 2.0
        panel(u, d0)
        _quad(shell, f, d0, dh, d1, E, 0.0, M_FACADE)
        u = d1
        if k not in plan.open:
            _quad_slats(shell, f, d0, 0.0, d1, dh, -0.1 if lod < 2 else 0.0)
        elif lod >= 2:
            _quad(shell, f, d0, 0.0, d1, dh, 0.0, M_IRON)
        else:
            _quad(door_glass, f, d0, 0.0, d1, dh, -0.2, M_FACADE)
        if lod < 2:
            _side(shell, f, d0, 0.0, dh, -INNER, 0.0, M_FRAME, 1.0)
            _side(shell, f, d1, 0.0, dh, -INNER, 0.0, M_FRAME, -1.0)
            _flat(shell, f, d0, d1, -INNER, 0.0, dh, False, M_FRAME)
        if lod == 0:                            # the shutter's box, bollards, and a door for people
            _block(shell, f, d0 - 0.2, d1 + 0.2, dh, min(dh + 0.6, E - 0.05), 0.0, 0.45, M_FRAME, under=True)
            for b in (d0 - 0.5, d1 + 0.5):
                _block(shell, f, b - 0.12, b + 0.12, 0.0, 1.1, 0.5, 0.74, M_IRON, back=True)
            if plan.bw > 16.0:
                _block(shell, f, d1 + 1.8, d1 + 2.9, 0.0, 2.2, 0.0, 0.06, M_IRON)
    panel(u, L)
    seg = (8, 6, 4, 4)[lod]
    _end_profile(shell, f, plan, back, seg, M_FACADE)
    if lod == 0 and plan.style in ("gable", "monitor") and plan.rise > 1.2:
        for k in range(plan.bays):
            c = (k + 0.5) * plan.bw
            _block(shell, f, c - 0.9, c + 0.9, E - 0.1, E + 0.7, 0.0, 0.05, M_IRON)


def emit_exterior(plan, lod):
    shell, door_glass = pt.Mesh(), pt.Mesh()
    for wi, w in enumerate(_walls((plan.x0, plan.y0, plan.x1, plan.y1))):
        if wi % 2:
            _long_wall(shell, w["frame"], w["length"], plan, lod)
        else:
            _end_wall(shell, door_glass, w["frame"], w["length"], plan, lod, wi == 2)
    _roof(shell, plan, (8, 6, 4, 4)[lod], M_FACADE)
    if plan.style == "saw":
        _saw_sides(shell, plan, M_FACADE)
    elif plan.style == "monitor":
        _lantern(shell, plan, lod)
    elif lod < 3:
        _vents(shell, plan)
    return shell, door_glass


# --------------------------------------------------------------------------- #
# The hall and collision
# --------------------------------------------------------------------------- #
def _post(mesh, x, y, h, z, mat):
    for w in _walls((x - h, y - h, x + h, y + h)):
        _quad(mesh, w["frame"], 0.0, 0.0, w["length"], z, 0.0, mat)


def emit_interior(plan):
    """The hall: a floor, the liner, the frame and machines, and the roof from below."""
    mesh = pt.Mesh()
    x0, y0, x1, y1, E = plan.x0, plan.y0, plan.x1, plan.y1, plan.eave
    # The floor follows the curve of the ground, which rises 0.3 m at 50 m from the middle of
    # this rigid building, and lies just over it.
    n = max(1, math.ceil((x1 - x0) / 6.0))
    lift = [(x, x * x / (2.0 * pc.CYL_RADIUS) + 0.02) for x in (x0 + (x1 - x0) * k / n for k in range(n + 1))]
    for (a, za), (b, zb) in zip(lift, lift[1:]):
        _face(mesh, [(a, y0, za), (b, y0, zb), (b, y1, zb), (a, y1, za)], M_TRIM,
              [(a, y0), (b, y0), (b, y1), (a, y1)], (1.0, 0.0))
    s, h = E - RIBBON[0], E - RIBBON[1]
    for wi, w in enumerate(_walls((x0, y0, x1, y1))):
        f, L = w["frame"], w["length"]

        def panel(u0, v0, u1, v1, mat=M_FACADE):
            if u1 - u0 > 1e-4:
                p = [f.xyz(u1, v0, -INNER), f.xyz(u0, v0, -INNER), f.xyz(u0, v1, -INNER), f.xyz(u1, v1, -INNER)]
                mesh.poly(p, (-f.n[0], -f.n[1], 0.0), _tan(f.d, mat), [(u1, v0), (u0, v0), (u0, v1), (u1, v1)])
        if wi % 2:
            panel(0.0, 0.0, L, s)
            panel(0.0, s, L, h, M_GLASS)
            panel(0.0, h, L, E)
            continue
        u = 0.0
        for k in plan.open:
            c = (k + 0.5) * plan.bw
            panel(u, 0.0, c - DOOR_W / 2, E)
            panel(c - DOOR_W / 2, plan.door_h, c + DOOR_W / 2, E)
            u = c + DOOR_W / 2
        panel(u, 0.0, L, E)
        _end_profile(mesh, f, plan, wi == 2, 8, M_FACADE, w=-INNER, flip=True)
    _roof(mesh, plan, 8, M_FACADE, drop=0.2, flip=True)
    if plan.style == "saw":
        _saw_sides(mesh, plan, M_FACADE, inset=INNER, flip=True)
    for y in plan.frames:
        for k in range(1, plan.bays):
            _post(mesh, x0 + k * plan.bw, y, 0.2, E, M_FRAME)
        for x in (x0 + INNER + 0.2, x1 - INNER - 0.2):
            _post(mesh, x, y, 0.2, E, M_FRAME)
        lines = [plan.profile(k, 6) for k in range(plan.bays)]
        if plan.style == "saw":
            lines = [[(x0, E), (x1, E)]]
        for line in lines:                      # rafters: their undersides and two flanks
            for (xa, za), (xb, zb) in zip(line, line[1:]):
                a0, b0, a1, b1 = za - 0.6, zb - 0.6, za - 0.2, zb - 0.2
                _face(mesh, [(xa, y - 0.12, a0), (xa, y + 0.12, a0), (xb, y + 0.12, b0), (xb, y - 0.12, b0)],
                      M_FRAME, [(0, 0)] * 4, (0.0, 1.0))
                for yy, turn in ((y - 0.12, False), (y + 0.12, True)):
                    _face(mesh, [(xa, yy, a0), (xb, yy, b0), (xb, yy, b1), (xa, yy, a1)], M_FRAME, [(0, 0)] * 4,
                          (1.0, 0.0), turn)
    for a, b, c, d, z, mat in plan.machines:
        for w in _walls((a, b, c, d)):
            _quad(mesh, w["frame"], 0.0, 0.0, w["length"], z, 0.0, mat)
        _face(mesh, [(a, b, z), (c, b, z), (c, d, z), (a, d, z)], mat, [(a, b), (c, b), (c, d), (a, d)], (1.0, 0.0))
    return mesh


def emit_collision(plan):
    mesh = pt.Mesh()
    E = plan.eave
    for wi, w in enumerate(_walls((plan.x0, plan.y0, plan.x1, plan.y1))):
        f, L, u = w["frame"], w["length"], 0.0
        for k in plan.open if wi % 2 == 0 else ():
            d0, d1 = (k + 0.5) * plan.bw - DOOR_W / 2, (k + 0.5) * plan.bw + DOOR_W / 2
            pt._slab(mesh, f, u, d0, 0.0, E, thickness=INNER)
            pt._slab(mesh, f, d0, d1, plan.door_h, E, thickness=INNER)
            u = d1
        pt._slab(mesh, f, u, L, 0.0, E, thickness=INNER)
    _roof(mesh, plan, 4, M_ROOF)
    for y in plan.frames:
        for k in range(1, plan.bays):
            _post(mesh, plan.x0 + k * plan.bw, y, 0.2, E, M_FACADE)
    for a, b, c, d, z, _ in plan.machines:
        for w in _walls((a, b, c, d)):
            _quad(mesh, w["frame"], 0.0, 0.0, w["length"], z, 0.0, M_FACADE)
        _face(mesh, [(a, b, z), (c, b, z), (c, d, z), (a, d, z)], M_FACADE, [(0, 0)] * 4, (1.0, 0.0))
    return mesh


def emit(plan):
    """[(lod, part, mesh)] of one shed."""
    out = []
    for lod in range(len(pt.LOD_BANDS)):
        shell, doors = emit_exterior(plan, lod)
        out.append((lod, pt.PART_EXTERIOR, shell))
        if lod < 2:
            out.append((lod, pt.PART_DOOR_GLAZING, doors))
    out.append((0, pt.PART_INTERIOR, emit_interior(plan)))
    out.append((0, pt.PART_COLLISION, emit_collision(plan)))
    return out


def validate(plan, meshes):
    problems = []
    for lod, part, m in meshes:
        where = f"{plan.name} LOD{lod} {pt.PART_NAMES[part]}"
        b = m.aabb()
        if part == pt.PART_EXTERIOR:
            top = plan.height if lod < 3 or plan.style in ("monitor", "saw") else plan.eave + plan.rise
            if abs(b[5] - top) > 0.05:
                problems.append(f"{where}: {b[5]:.2f} m tall, not {top:.2f}")
            if b[0] < plan.x0 - 1.7 or b[3] > plan.x1 + 1.7 or b[1] < plan.y0 - 0.8 or b[4] > plan.y1 + 0.8:
                problems.append(f"{where}: stands out of its plot")
        elif part == pt.PART_COLLISION and b[5] > plan.height + 0.01:
            problems.append(f"{where}: taller than the shed")
        for tri in m.f:
            p = [m.v[i][0] for i in tri]
            n = pt.cross3([p[1][k] - p[0][k] for k in range(3)], [p[2][k] - p[0][k] for k in range(3)])
            nn = m.v[tri[0]][1]
            if n[0] * nn[0] + n[1] * nn[1] + n[2] * nn[2] <= 0.0:
                problems.append(f"{where}: a face is wound against its normal")
                break
        if part in (pt.PART_EXTERIOR, pt.PART_INTERIOR):
            # Seen from the right side: roofs face up outside and down within.
            want = 1.0 if part == pt.PART_EXTERIOR else -1.0
            tilted = [v for v in m.v if abs(v[1][2]) > 0.75 and v[0][2] > plan.eave + 0.3 and int(v[2][3]) == 1]
            if any(v[1][2] * want < 0.0 for v in tilted):
                problems.append(f"{where}: part of the roof is inside out")
    return problems
