"""
towers.py  --  the skyscrapers' prototypes, for prototypes.py.

A tower is a stack of tiers, each set back from the one below, on a ground storey of dressed
stone, and crowned in glass: a hipped lantern, a steep pointed spire, or an octagonal lantern
under a needle held by flying ribs. Postmodern: curtain walls of tinted glass between slim
stone or metal fins, with Gothic pinnacles at every setback's corners and finials along its
parapet, and every so often a double storey of lancets (fs_building's tower_strip draws those).
Every LOD band, the lobby and the collision shell come from the one TowerPlan.

    walls     fins a bay apart run up the whole tier, and between them, set back, is a strip
              of glass. LOD0 and 1 have the piers; the strip is one quad to the top of the
              tier, on which the shader draws the floors (fs_building's tower_strip). So a
              hundred storeys cost no more than one. LOD2 and 3 are flat, and the shader
              draws the piers too, from the same uvs.
    uvs       metres: u along the wall, a whole number of bays at each pier's middle, and v up
              from the ground. FACADE below is the pattern's numbers, for the shader.
    material  in the tangent's w: 1 + world::BuildingMaterial, as in the Forma models.

There are no Forma models for towers: the geometry here is LOD0 as well.
"""

import math

import paris_city as pc
import prototypes as pt

BAY = 4.0               # pier to pier
PIER = 0.6              # a fin's width: the walls are mostly glass
FLOOR = 4.0
GROUND = 8.0            # the ground storey: shopfronts and the lobby
SILL, HEAD = 0.9, 3.5   # of the windows, above each floor
SHOP_SILL, SHOP_HEAD = 0.5, 6.6
RELIEF = 0.35           # how far the strips lie behind the fins
RELIEF_GROUND = 0.25    # less there: the player collides with the piers' plane
PARAPET = 1.4           # above a tier's roof
CORNER = 1.5            # least width of a corner pier
DOOR_W, DOOR_H = 2.0, 3.6
LOBBY_H = 7.4
BELT = 0.6              # height of the band over the ground storey

M_FACADE, M_TRIM, M_ROOF, M_IRON, M_FRAME, M_STRIP = range(6)       # world::BuildingMaterial

FACADE = dict(bay=BAY, pier=PIER, floor=FLOOR, ground=GROUND, sill=SILL, head=HEAD,
              shop_sill=SHOP_SILL, shop_head=SHOP_HEAD, relief=RELIEF)

# Per type: the tiers as (roof, inset in x, inset in y), metres from the footprint on either
# side, and what stands on the last roof up to the type's full height.
SHAPES = {
    "Loft60":      ([(44, 0, 0), (56, 4, 4)], "box"),
    "Slab72":      ([(56, 0, 0), (68, 6, 4)], "box"),
    "Block80":     ([(52, 0, 0), (68, 4, 4), (76, 10, 8)], "box"),
    "Point92":     ([(68, 0, 0), (80, 3, 3)], "pyramid"),
    "Slab104":     ([(60, 0, 0), (84, 8, 0), (96, 16, 5)], "box"),
    "Shaft120":    ([(72, 0, 0), (96, 4, 4), (108, 8, 8)], "pyramid"),
    "Block136":    ([(56, 0, 0), (96, 6, 0), (124, 10, 5)], "box"),
    "Office152":   ([(48, 0, 0), (88, 6, 5), (128, 12, 9), (144, 16, 13)], "box"),
    "Point164":    ([(92, 0, 0), (132, 4, 4), (148, 8, 8)], "pyramid"),
    "Slab180":     ([(60, 0, 0), (120, 10, 0), (160, 18, 6), (172, 24, 10)], "box"),
    "Shaft196":    ([(108, 0, 0), (160, 4, 4), (176, 8, 8)], "pyramid"),
    "Ziggurat212": ([(52, 0, 0), (92, 5, 5), (132, 10, 9), (168, 15, 13), (192, 20, 17)], "pyramid"),
    "Tower224":    ([(88, 0, 0), (168, 5, 5), (196, 9, 9), (208, 13, 13)], "pyramid"),
    "Slab240":     ([(72, 0, 0), (168, 10, 4), (216, 18, 8), (228, 24, 12)], "box"),
    "Tower260":    ([(84, 0, 0), (192, 6, 6), (232, 11, 11), (244, 15, 15)], "pyramid"),
    "Block280":    ([(64, 0, 0), (140, 7, 4), (224, 13, 9), (256, 19, 14)], "pyramid"),
    "Tower300":    ([(100, 0, 0), (220, 6, 6), (260, 11, 11), (272, 15, 15)], "spire"),
    "Tower332":    ([(72, 0, 0), (160, 6, 5), (264, 12, 10), (296, 17, 15)], "spire"),
    "Spire364":    ([(88, 0, 0), (220, 5, 5), (292, 10, 10), (312, 14, 14), (324, 18, 18)], "spire"),
    "Spire400":    ([(72, 0, 0), (152, 7, 7), (264, 14, 14), (320, 20, 20), (340, 24, 24), (352, 28, 28)],
                    "spire"),
}


def _rect(x0, y0, x1, y1):
    return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]


def _walls(rect):
    return pt.BuildingPlan._walls(_rect(*rect), outward=True)


def _tan(d, mat):
    return (d[0], d[1], 0.0, 1.0 + mat)


class TowerPlan:
    def __init__(self, type_index, btype):
        self.index, self.name, self.height = type_index, btype.name, float(btype.H)
        self.courtyard = False
        self.footprint = pt.built_footprint(btype)
        x0, y0 = self.footprint[0]
        x1, y1 = self.footprint[2]
        tiers, self.top = SHAPES[btype.name]
        self.tiers = []                         # (rect, z of its foot, z of its roof)
        z = 0.0
        for roof, ix, iy in tiers:
            assert roof % FLOOR == 0 and roof > z, f"{self.name}: a tier's roof is not on a floor"
            self.tiers.append(((x0 + ix, y0 + iy, x1 - ix, y1 - iy), z, float(roof)))
            z = float(roof)
        assert z + PARAPET < self.height, f"{self.name}: no room for the top"
        wall = _walls(self.tiers[0][0])[0]
        n, m = self.layout(wall["length"])
        middle = [n // 2 - 1, n // 2, n // 2 + 1] if n % 2 else [n // 2 - 1, n // 2]
        self.doors = [m + (k + 0.5) * BAY for k in middle if 0 <= k < n]

    @staticmethod
    def layout(L):
        """(bays, width left of the first) of a wall L long."""
        n = max(1, int((L - 2.0 * CORNER) // BAY))
        return n, (L - n * BAY) / 2.0

    def as_dict(self):
        return dict(type=self.index, name=self.name, height=self.height, courtyard=False, tower=True,
                    footprint=[[round(x, 3), round(y, 3)] for x, y in self.footprint],
                    tiers=[dict(rect=[round(v, 3) for v in r], foot=a, roof=b) for r, a, b in self.tiers],
                    top=self.top, doors=[round(u, 3) for u in self.doors])


# --------------------------------------------------------------------------- #
# Pieces
# --------------------------------------------------------------------------- #
def _quad(mesh, frame, u0, v0, u1, v1, w, mat, plain=False):
    """A piece of wall at w out from the frame. plain: no uvs, for LODs whose material would
    draw the old city's windows on it."""
    pts = [frame.xyz(u0, v0, w), frame.xyz(u1, v0, w), frame.xyz(u1, v1, w), frame.xyz(u0, v1, w)]
    uvs = [(0.0, 0.0)] * 4 if plain else [frame.uv(u0, v0), frame.uv(u1, v0), frame.uv(u1, v1), frame.uv(u0, v1)]
    mesh.poly(pts, frame.n, _tan(frame.d, mat), uvs)


def _side(mesh, frame, u, v0, v1, w0, w1, mat, sign):
    """The face at u between w0 (back) and w1 (front), looking along the wall: sign +1 or -1."""
    p = [frame.xyz(u, v0, w1), frame.xyz(u, v0, w0), frame.xyz(u, v1, w0), frame.xyz(u, v1, w1)]
    uv = [(w1, v0), (w0, v0), (w0, v1), (w1, v1)]
    if sign < 0:
        p, uv = p[::-1], uv[::-1]
    mesh.poly(p, (frame.d[0] * sign, frame.d[1] * sign, 0.0), _tan(frame.n, mat), uv)


def _flat(mesh, frame, u0, u1, w0, w1, z, up, mat):
    """A level face from w0 (back) to w1 (front)."""
    p = [frame.xyz(u0, z, w1), frame.xyz(u1, z, w1), frame.xyz(u1, z, w0), frame.xyz(u0, z, w0)]
    uv = [(u0, w1), (u1, w1), (u1, w0), (u0, w0)]
    if not up:
        p, uv = p[::-1], uv[::-1]
    mesh.poly(p, (0.0, 0.0, 1.0 if up else -1.0), _tan(frame.d, mat), uv)


def _block(mesh, frame, u0, u1, v0, v1, w0, w1, mat, under=False, back=False):
    """A box on a wall: front, sides and top, and its underside and back if they show."""
    _quad(mesh, frame, u0, v0, u1, v1, w1, mat)
    _side(mesh, frame, u0, v0, v1, w0, w1, mat, -1.0)
    _side(mesh, frame, u1, v0, v1, w0, w1, mat, 1.0)
    _flat(mesh, frame, u0, u1, w0, w1, v1, True, mat)
    if under:
        _flat(mesh, frame, u0, u1, w0, w1, v0, False, mat)
    if back:
        p = [frame.xyz(u1, v0, w0), frame.xyz(u0, v0, w0), frame.xyz(u0, v1, w0), frame.xyz(u1, v1, w0)]
        mesh.poly(p, (-frame.n[0], -frame.n[1], 0.0), _tan(frame.d, mat),
                  [frame.uv(u1, v0), frame.uv(u0, v0), frame.uv(u0, v1), frame.uv(u1, v1)])


def _plate(mesh, rect, z, mat, up=True):
    p = [(x, y, z) for x, y in _rect(*rect)]
    if not up:
        p = p[::-1]
    mesh.poly(p, (0.0, 0.0, 1.0 if up else -1.0), (1.0, 0.0, 0.0, 1.0 + mat), [(q[0], q[1]) for q in p])


def _pyramid(mesh, rect, z0, rect1, z1, mat):
    """Four sloping faces from rect at z0 to rect1 at z1 (a point if that has no size)."""
    a, b = _rect(*rect), _rect(*rect1)
    for k in range(4):
        q = (k + 1) % 4
        pts = [(*a[k], z0), (*a[q], z0), (*b[q], z1), (*b[k], z1)]
        d = pt.norm3((a[q][0] - a[k][0], a[q][1] - a[k][1], 0.0))
        out = (d[1], -d[0])
        run = (b[k][0] - a[k][0]) * out[0] + (b[k][1] - a[k][1]) * out[1]
        n = pt.norm3((out[0] * (z1 - z0), out[1] * (z1 - z0), -run))
        uv = [((p[0] - a[k][0]) * d[0] + (p[1] - a[k][1]) * d[1], p[2]) for p in pts]
        if math.dist(pts[2], pts[3]) < 1e-3:
            pts, uv = pts[:3], uv[:3]
        mesh.poly(pts, n, _tan(d, mat), uv)


def _mast(mesh, cx, cy, r0, z0, r1, z1, sides, mat):
    for k in range(sides):
        a0, a1 = (2.0 * math.pi * (k + q + 0.5) / sides for q in (0, 1))
        am = (a0 + a1) / 2.0
        pts = [(cx + r0 * math.cos(a0), cy + r0 * math.sin(a0), z0), (cx + r0 * math.cos(a1), cy + r0 * math.sin(a1), z0),
               (cx + r1 * math.cos(a1), cy + r1 * math.sin(a1), z1), (cx + r1 * math.cos(a0), cy + r1 * math.sin(a0), z1)]
        n = pt.norm3((math.cos(am) * (z1 - z0), math.sin(am) * (z1 - z0), r0 - r1))
        d = (-math.sin(am), math.cos(am))
        mesh.poly(pts, n, _tan(d, mat), [(0.0, z0), (2 * r0, z0), (2 * r0, z1), (0.0, z1)])


# --------------------------------------------------------------------------- #
# Exterior
# --------------------------------------------------------------------------- #
def _tier_wall(shell, frame, L, z0, z1, lod, doors=(), door_glass=None):
    """One side of a tier (its roof at z1), or of the ground storey, which is stone and has no
    parapet of its own."""
    n, m = TowerPlan.layout(L)
    frame.u_offset = -m
    ground = z0 == 0.0
    mat = M_TRIM if ground else M_FACADE
    top = z1 if ground else z1 + PARAPET
    if lod >= 2:
        if lod == 3:                            # the pattern to the corners: one quad
            _quad(shell, frame, 0.0, z0, L, top, 0.0, M_STRIP)
            return
        _quad(shell, frame, 0.0, z0, m, top, 0.0, mat, plain=True)
        _quad(shell, frame, L - m, z0, L, top, 0.0, mat, plain=True)
        _quad(shell, frame, m, z0, L - m, top if ground else z1, 0.0, M_STRIP)
        if not ground:
            _quad(shell, frame, m, z1, L - m, top, 0.0, mat, plain=True)
        return
    back = -(RELIEF_GROUND if ground else RELIEF)
    head = z1 - 0.8 if ground else z1 - 0.4
    half = PIER / 2.0
    _quad(shell, frame, 0.0, z0, m + half, top, 0.0, mat)
    _quad(shell, frame, L - m - half, z0, L, top, 0.0, mat)
    for k in range(n):
        u0, u1 = m + k * BAY + half, m + (k + 1) * BAY - half
        if k:
            _quad(shell, frame, u0 - PIER, z0, u0, top, 0.0, mat)
        _side(shell, frame, u0, z0, head, back, 0.0, mat, 1.0)
        _side(shell, frame, u1, z0, head, back, 0.0, mat, -1.0)
        _quad(shell, frame, u0, head, u1, top, 0.0, mat)
        _flat(shell, frame, u0, u1, back, 0.0, head, False, mat)
        uc = (u0 + u1) / 2.0
        if not any(abs(uc - d) < 0.1 for d in doors):
            _quad(shell, frame, u0, z0, u1, head, back, M_STRIP)
            continue
        d0, d1 = uc - DOOR_W / 2.0, uc + DOOR_W / 2.0
        _quad(shell, frame, u0, 0.0, d0, DOOR_H, back, M_TRIM)
        _quad(shell, frame, d1, 0.0, u1, DOOR_H, back, M_TRIM)
        _quad(shell, frame, u0, DOOR_H, u1, head, back, M_STRIP)
        _side(shell, frame, d0, 0.0, DOOR_H, back - 0.35, back, M_FRAME, 1.0)
        _side(shell, frame, d1, 0.0, DOOR_H, back - 0.35, back, M_FRAME, -1.0)
        _flat(shell, frame, d0, d1, back - 0.35, back, DOOR_H, False, M_FRAME)
        _quad(door_glass, frame, d0, 0.0, d1, DOOR_H, back - 0.1, M_FACADE)


def _finials(shell, frame, L, z, lod, room):
    """Every fourth fin runs on over the parapet into a slim finial, the same from both ends."""
    if lod or room < 3.2:
        return
    n, m = TowerPlan.layout(L)
    for k in range(4, n - 3, 4):
        u = m + (k if n % 2 == 0 or k <= n // 2 else k - 1) * BAY
        c = frame.xyz(u, z, -PIER / 2)
        _mast(shell, c[0], c[1], PIER * 0.6, z, 0.04, z + 3.2, 4, M_FACADE)


def _pinnacles(shell, rect, z, room, lod):
    """A Gothic pinnacle at each of a tier's corners, standing on the parapet: a shaft, then a
    tall pointed cap. `room`: how high it may go before it would pass the tower's top."""
    if lod >= 2 or room < 2.0:
        return
    x0, y0, x1, y1 = rect
    h = min(max(0.05 * min(x1 - x0, y1 - y0), 4.0), 9.0, room)
    r = 0.9 if h > 5.0 else 0.6
    for cx, cy in ((x0 + r, y0 + r), (x1 - r, y0 + r), (x1 - r, y1 - r), (x0 + r, y1 - r)):
        _mast(shell, cx, cy, r, z, r, z + 0.35 * h, 4, M_TRIM)
        _mast(shell, cx, cy, r * 1.15, z + 0.35 * h, 0.03, z + h, 4, M_TRIM)


def _roof(shell, rect, z, lod):
    """A tier's roof: at LOD0 behind its parapet, farther off level with the parapet's top."""
    if lod:
        _plate(shell, rect, z + PARAPET, M_ROOF)
        return
    t = 0.45
    x0, y0, x1, y1 = rect
    inner = (x0 + t, y0 + t, x1 - t, y1 - t)
    _plate(shell, inner, z, M_ROOF)
    for w in _walls(rect):
        f, L = w["frame"], w["length"]
        p = [f.xyz(0.0, z + PARAPET, 0.0), f.xyz(L, z + PARAPET, 0.0), f.xyz(L - t, z + PARAPET, -t), f.xyz(t, z + PARAPET, -t)]
        shell.poly(p, (0.0, 0.0, 1.0), _tan(f.d, M_TRIM), [(q[0], q[1]) for q in p])
        p = [f.xyz(L - t, z, -t), f.xyz(t, z, -t), f.xyz(t, z + PARAPET, -t), f.xyz(L - t, z + PARAPET, -t)]
        shell.poly(p, (-f.n[0], -f.n[1], 0.0), _tan(f.d, M_FACADE), [(L - t, z), (t, z), (t, z + PARAPET), (L - t, z + PARAPET)])


def _top(shell, plan, lod):
    rect, _, z = plan.tiers[-1]
    H, foot = plan.height, z if lod == 0 else z + PARAPET
    x0, y0, x1, y1 = rect
    cx, cy, hx, hy = (x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) / 2, (y1 - y0) / 2

    def box(k, za, zb, mat, roof=True):
        r = (cx - hx * k, cy - hy * k, cx + hx * k, cy + hy * k)
        for w in _walls(r):
            _quad(shell, w["frame"], 0.0, za, w["length"], zb, 0.0, mat, plain=lod >= 2 and mat != M_STRIP)
        if roof:
            _plate(shell, r, zb, M_ROOF)
        return r

    def at(k):
        return (cx - hx * k, cy - hy * k, cx + hx * k, cy + hy * k)

    s = H - z
    if plan.top == "box":
        # A glass lantern under a hipped glass roof, a ridge along the longer side.
        r = box(0.70, foot, z + 0.45 * s, M_STRIP, roof=False)
        ridge = (cx - hx * 0.45, cy - 0.02, cx + hx * 0.45, cy + 0.02) if hx > hy else \
                (cx - 0.02, cy - hy * 0.45, cx + 0.02, cy + hy * 0.45)
        _pyramid(shell, r, z + 0.45 * s, ridge, H, M_STRIP)
    elif plan.top == "pyramid":
        # A steep pointed spire of glass on a short stone drum, with a metal tip.
        r = box(0.80, foot, z + 2.6, M_TRIM, roof=False)
        if lod:
            _pyramid(shell, r, z + 2.6, at(0.0), H, M_STRIP)
        else:
            _pyramid(shell, r, z + 2.6, at(0.05), H - 2.4, M_STRIP)
            _mast(shell, cx, cy, min(hx, hy) * 0.05 * 1.4, H - 2.4, 0.04, H, 4, M_IRON)
    else:
        # A stone step, an octagonal glass lantern, a glass cone, and a needle held by four ribs.
        box(0.74, foot, z + 0.10 * s, M_TRIM)
        rl = min(hx, hy) * 0.55
        sides = 8 if lod < 2 else 4
        _mast(shell, cx, cy, rl, z + 0.10 * s, rl, z + 0.34 * s, sides, M_STRIP)
        _mast(shell, cx, cy, rl * 1.04, z + 0.34 * s, rl * 0.30, z + 0.55 * s, sides, M_STRIP)
        if lod < 2:
            _mast(shell, cx, cy, rl * 0.30, z + 0.55 * s, rl * 0.10, z + 0.80 * s, sides, M_IRON)
            _mast(shell, cx, cy, rl * 0.10, z + 0.80 * s, 0.05, H, sides, M_IRON)
            # The ribs: thin triangles from the step's corners up to the needle.
            for kx, ky in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                bx, by = cx + kx * hx * 0.70, cy + ky * hy * 0.70
                tx, ty = cx + kx * rl * 0.12, cy + ky * rl * 0.12
                zb, zt = z + 0.10 * s, z + 0.70 * s
                d = pt.norm3((-(ty - by), tx - bx, 0.0))
                for sg in (1.0, -1.0):
                    o = (d[0] * 0.12 * sg, d[1] * 0.12 * sg)
                    pts = [(bx + o[0], by + o[1], zb), (bx + o[0] + (tx - bx) * 0.15, by + o[1] + (ty - by) * 0.15, zb),
                           (tx + o[0], ty + o[1], zt)]
                    e = pt.cross3([pts[1][q] - pts[0][q] for q in range(3)], [pts[2][q] - pts[0][q] for q in range(3)])
                    if e[0] * d[0] * sg + e[1] * d[1] * sg < 0.0:
                        pts = pts[::-1]
                    shell.poly(pts, (d[0] * sg, d[1] * sg, 0.0), _tan((d[1], -d[0]), M_IRON), [(q[0], q[2]) for q in pts])
        else:
            _mast(shell, cx, cy, rl * 0.30, z + 0.55 * s, 0.1, H, sides, M_IRON)


def _disc(mesh, cx, cy, r, z, sides, mat):
    p = [(cx + r * math.cos(2 * math.pi * (k + 0.5) / sides), cy + r * math.sin(2 * math.pi * (k + 0.5) / sides), z)
         for k in range(sides)]
    mesh.poly(p, (0.0, 0.0, 1.0), (1.0, 0.0, 0.0, 1.0 + mat), [(q[0], q[1]) for q in p])


def _portal(shell, plan, frame):
    """The street entrance: a canopy over the doors between two stepped buttresses."""
    u0, u1 = plan.doors[0] - BAY / 2.0, plan.doors[-1] + BAY / 2.0
    for u, sg in ((u0, -1.0), (u1, 1.0)):
        for k, (w, reach, h) in enumerate(((0.55, 0.9, 10.0), (0.95, 0.6, 12.0), (1.35, 0.3, 14.0))):
            a, b = (u - sg * 0.35, u + sg * w)
            _block(shell, frame, min(a, b), max(a, b), 0.0, h, 0.0, reach, M_TRIM)
    _block(shell, frame, u0 + 0.35, u1 - 0.35, 4.3, 4.65, 0.0, 2.2, M_IRON, under=True)
    _block(shell, frame, u0 + 0.35, u1 - 0.35, 4.65, 5.0, 0.0, 1.9, M_TRIM)


def emit_exterior(plan, lod):
    shell, door_glass = pt.Mesh(), pt.Mesh()
    for k, (rect, z0, z1) in enumerate(plan.tiers):
        for wi, w in enumerate(_walls(rect)):
            f, L = w["frame"], w["length"]
            foot = z0
            if k == 0:
                if lod < 3:
                    _tier_wall(shell, f, L, 0.0, GROUND, lod, plan.doors if wi == 0 else (), door_glass)
                    foot = GROUND
                    if lod == 0:
                        _block(shell, f, -0.2, L + 0.2, GROUND, GROUND + BELT, 0.0, 0.2, M_TRIM, under=True)
            elif lod:
                foot = z0 + PARAPET             # from the roof as this LOD has it
            _tier_wall(shell, f, L, foot, z1, lod)
            room = plan.height - z1 - PARAPET - 0.5 if k == len(plan.tiers) - 1 else 12.0
            _finials(shell, f, L, z1 + PARAPET, lod, room)
            if k == 0 and wi == 0 and lod == 0:
                _portal(shell, plan, f)
        _roof(shell, rect, z1, lod)
        # The last tier's pinnacles must stay under the crown's top.
        room = plan.height - z1 - PARAPET - 0.5 if k == len(plan.tiers) - 1 else 12.0
        _pinnacles(shell, rect, z1 + PARAPET, room, lod)
    _top(shell, plan, lod)
    return shell, door_glass


# --------------------------------------------------------------------------- #
# Lobby and collision
# --------------------------------------------------------------------------- #
def _core(plan):
    """The lifts and stairs in the middle of the lobby."""
    x0, y0, x1, y1 = plan.tiers[0][0]
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2 + 0.06 * (y1 - y0)
    hx, hy = 0.24 * (x1 - x0), 0.22 * (y1 - y0)
    return cx - hx, cy - hy, cx + hx, cy + hy


def _columns(plan):
    x0, y0, x1, y1 = plan.tiers[0][0]
    c0, d0, c1, d1 = _core(plan)
    xs = [(x0 + c0) / 2, (x1 + c1) / 2]
    ys = [(y0 + d0) / 2, (y1 + d1) / 2]
    n = max(2, int(round((x1 - x0) / 14.0)))
    row = [xs[0] + (xs[1] - xs[0]) * k / (n - 1) for k in range(n)]
    return [(x, y) for y in ys for x in row]


INNER = RELIEF_GROUND + 0.35        # the lobby's walls, in from the piers' faces
COLUMN = 0.45                       # half a column


def emit_interior(plan):
    """The lobby: the walls within, open at the doors, a ceiling, the lift core, columns."""
    mesh = pt.Mesh()
    x0, y0, x1, y1 = plan.tiers[0][0]
    for wi, w in enumerate(_walls(plan.tiers[0][0])):
        f, L = w["frame"], w["length"]

        def panel(u0, v0, u1, v1):
            if u1 - u0 > 1e-4:
                p = [f.xyz(u1, v0, -INNER), f.xyz(u0, v0, -INNER), f.xyz(u0, v1, -INNER), f.xyz(u1, v1, -INNER)]
                mesh.poly(p, (-f.n[0], -f.n[1], 0.0), _tan(f.d, M_FACADE), [(u1, v0), (u0, v0), (u0, v1), (u1, v1)])
        u = INNER
        for d in plan.doors if wi == 0 else ():
            panel(u, 0.0, d - DOOR_W / 2, LOBBY_H)
            panel(d - DOOR_W / 2, DOOR_H, d + DOOR_W / 2, LOBBY_H)
            u = d + DOOR_W / 2
        panel(u, 0.0, L - INNER, LOBBY_H)
    _plate(mesh, (x0 + INNER, y0 + INNER, x1 - INNER, y1 - INNER), LOBBY_H, M_FACADE, up=False)
    posts = [(x - COLUMN, y - COLUMN, x + COLUMN, y + COLUMN) for x, y in _columns(plan)]
    for r in [_core(plan)] + posts:
        for w in _walls(r):
            _quad(mesh, w["frame"], 0.0, 0.0, w["length"], LOBBY_H, 0.0, M_FACADE)
    return mesh


def emit_collision(plan):
    mesh = pt.Mesh()
    rect, _, roof = plan.tiers[0]
    for wi, w in enumerate(_walls(rect)):
        f, L, u = w["frame"], w["length"], 0.0
        for d in plan.doors if wi == 0 else ():
            pt._slab(mesh, f, u, d - DOOR_W / 2, 0.0, roof, thickness=INNER)
            pt._slab(mesh, f, d - DOOR_W / 2, d + DOOR_W / 2, DOOR_H, roof, thickness=INNER)
            u = d + DOOR_W / 2
        pt._slab(mesh, f, u, L, 0.0, roof, thickness=INNER)
    for r, z0, z1 in ([(_core(plan), 0.0, LOBBY_H)]
                      + [((x - COLUMN, y - COLUMN, x + COLUMN, y + COLUMN), 0.0, LOBBY_H) for x, y in _columns(plan)]
                      + [(r, a, b) for r, a, b in plan.tiers[1:]]):
        for w in _walls(r):
            _quad(mesh, w["frame"], 0.0, z0, w["length"], z1, 0.0, M_FACADE)
    _plate(mesh, (rect[0] + INNER, rect[1] + INNER, rect[2] - INNER, rect[3] - INNER), LOBBY_H, M_FACADE, up=False)
    for r, _, z in plan.tiers:
        _plate(mesh, r, z, M_ROOF)
    # The top as a box over its middle: only something falling ever meets it.
    r, _, z = plan.tiers[-1]
    cx, cy, k = (r[0] + r[2]) / 2, (r[1] + r[3]) / 2, 0.5 if plan.top == "box" else 0.2
    t = (cx - (r[2] - cx) * k, cy - (r[3] - cy) * k, cx + (r[2] - cx) * k, cy + (r[3] - cy) * k)
    for w in _walls(t):
        _quad(mesh, w["frame"], 0.0, z, w["length"], plan.height, 0.0, M_FACADE)
    _plate(mesh, t, plan.height, M_ROOF)
    return mesh


def emit(plan):
    """[(lod, part, mesh)] of one tower."""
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
    """What the loader and the renderer take for granted."""
    problems = []
    x0, y0, x1, y1 = plan.tiers[0][0]
    for lod, part, m in meshes:
        where = f"{plan.name} LOD{lod} {pt.PART_NAMES[part]}"
        b = m.aabb()
        if part in (pt.PART_EXTERIOR, pt.PART_COLLISION):
            if abs(b[5] - plan.height) > 0.05:
                problems.append(f"{where}: {b[5]:.2f} m tall, not {plan.height:.0f}")
            if b[0] < x0 - 0.25 or b[3] > x1 + 0.25 or b[4] > y1 + 0.25 or b[1] < y0 - 2.3:
                problems.append(f"{where}: stands out of its plot")
        for tri in m.f:
            p = [m.v[i][0] for i in tri]
            n = pt.cross3([p[1][k] - p[0][k] for k in range(3)], [p[2][k] - p[0][k] for k in range(3)])
            nn = m.v[tri[0]][1]
            if n[0] * nn[0] + n[1] * nn[1] + n[2] * nn[2] <= 0.0:
                problems.append(f"{where}: a face is wound against its normal")
                break
    return problems
