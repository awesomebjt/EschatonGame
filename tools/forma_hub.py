"""
forma_hub.py  --  the hubs at the apexes (hub_shapes.py), modelled in Forma at four LODs.

    python3 forma_hub.py [--out ../assets/models/hub] [--jobs 6] [--types shell,drum,spar,props]

Four parts, in hub-local metres: z along the axis from the apex into the habitat, x and y
across it (world/hub.h places them). The north end is the shell, the drum and the spar; the south the
works and the spar.

    shell   fixed to the habitat, from the apex to the bulkhead: the hull and its hoops, the apex
            wall and its hatch, the docking bay's lining and lamps, the avenue's beam in the bay,
            the ring closing the gap at the shell's end and the collar round it
    drum    turning about z: the steel wall with its hatch and portholes, the floor, the bulkhead
            with its doorways and glass, the glass ceiling over the Control Can and the gates, the
            gates' glass wall with its doorways, and in the hangar, which turns in the open past the
            shell's end, its skin, the trap doors' holes in its floor, the harness beams' rails, and
            the glass end round the opening
    spar    fixed to the habitat, beyond the hub: the dark cap on the light column's end, and the
            three trusses with their conduits that hold it from the collar

    works   the Heat Works at the south apex (docs/decisions/0032): the wall, the frame, the stacks of
            exchanger plates, and beyond them the glass gallery, the garden and the tunnel between them
            and the window. Their pipes are tools/brine_pipes.py's

And the bays' moving parts, in bay 0 (the drum's +x), shut and holding a craft at rest, for the engine
to place in every bay and move with its craft (game/craft.h), two LODs (the hub's first two):

    leaf_a, leaf_b    a trap door's leaves, sliding apart round the floor inside its thickness
    harness           the beam, its carriages, and the harness hanging from it: riding the rails
    gate_a, gate_b    the glass leaves of the gate's doorway, sliding apart in the glass wall

And of a berth at the Heat Works' gallery, at the works' +x (GALLERY_PARTS):

    berth_a, berth_b  the glass leaves of its doorway, sliding apart in the gallery's end glass

And the ferry's (hub_shapes.FERRY_PARTS):

    hatch_a, hatch_b  the outer hatch, two half discs that slide apart in the apex wall, along x
    lobby_a, lobby_b  the leaves of its doorway in the steel wall, at the drum's +x, sliding apart in the wall

    LOD0   to 300 m   everything
    LOD1   to 1.5 km  without the small parts (portholes, lamps, hoops, mullions)
    LOD2   to 6 km    what shows from outside: the hull, the glass end, the floor and walls behind it
    LOD3   beyond     the same, coarser

And the furniture of the Control Can and the hangar's gates (hub_interior.py: the props, their layout,
what one walks into), one LOD each, for the engine to lay on the drum's floor. The bay's containers
and arms are still to come: docs/decisions/0015-hubs-at-the-apexes.md.

Output, under --out: index.json (materials, LOD bands, part -> glbs, prop -> glb), NN_<part>/lod<k>.glb
as forma_bridges.py writes them, with this file's materials, props/NN_<prop>/lod0.glb, and
interior.json (hub_interior.py). Glass is the last material, so its triangles come last: the engine
draws them blended, after the rest.
"""

import argparse
import json
import math
import os
import shutil
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma_bridges as fbr  # noqa: E402
import forma_buildings as fb  # noqa: E402
import hub_interior as hi  # noqa: E402
import hub_shapes as hs  # noqa: E402
import forma_tubes as tubes  # noqa: E402
from forma_bridges import box, upright  # noqa: E402
from forma_buildings import f, plist  # noqa: E402

# Matched by name in the engine (world::HubMaterial, in this order).
MATERIALS = [
    ("hull",  (0.80, 0.80, 0.78), 0.55),    # the shell's outside: pale plate, like the caps'
    ("plate", (0.52, 0.54, 0.55), 0.60),    # linings and walls inside
    ("deck",  (0.33, 0.34, 0.35), 0.70),    # floors
    ("steel", (0.36, 0.38, 0.41), 0.45),    # structure: the steel wall, hoops, the avenue's beam
    ("frame", (0.86, 0.62, 0.10), 0.50),    # painted: hatch rims, mullions, the bulkhead's coping
    ("hatch", (0.90, 0.90, 0.88), 0.50),    # coloured per end by the engine (the manifest's hubs.ends)
    ("lamp",  (1.00, 0.97, 0.90), 0.30),    # lit panels
    ("dark",  (0.11, 0.11, 0.12), 0.35),    # the light column's cap, monitors, the consoles' desks
    ("wood",  (0.55, 0.38, 0.22), 0.60),    # benches, counters, tables
    ("fabric", (0.22, 0.32, 0.42), 0.90),   # seats, partitions
    ("paint", (0.84, 0.84, 0.82), 0.70),    # walls and desks inside: off-white
    ("accent", (0.66, 0.14, 0.11), 0.50),   # the vending machines
    ("screen", tubes.GREEN, 0.20),          # lit by itself: the glass of a monitor
    ("plant", (0.22, 0.42, 0.17), 0.90),
    ("amber", tubes.AMBER, 0.20),           # ... of one that somebody works at
    ("glass", (0.62, 0.70, 0.74), 0.05),    # last: drawn blended
]
# The runner and the glb writer are the buildings'; they read the materials from there.
fb.MATERIALS = MATERIALS
fb.MAT_INDEX = {name: i for i, (name, _, _) in enumerate(MATERIALS)}

PARTS = ["shell", "drum", "spar"]
BAY_PARTS = ["leaf_a", "leaf_b", "harness", "gate_a", "gate_b"]   # moved by the engine, two LODs
LAST_PARTS = ["works"]           # after the bays', so that their folders keep their numbers
GALLERY_PARTS = ["berth_a", "berth_b"]                          # moved by the engine too, two LODs
FERRY_PARTS = ["hatch_a", "hatch_b", "lobby_a", "lobby_b"]      # likewise, the ferry's
LOD_BANDS = [300.0, 1500.0, 6000.0]
SEGS = (192, 96, 48, 24)            # round the axis, per LOD
NORTH = next(e["inward"] for e in hs.ENDS if e["cargo"])    # the drum is the north hub's: the way its map runs about z


def instance(model, meshes):
    """forma_buildings.instance, with one more kind of placement: a 3 x 3 rotation in place of the
    heading, for the trusses, which lean."""
    out = {}
    for key, turn, p in model.placements:
        pos, nrm, idx = meshes[key]
        if len(idx) == 0:
            continue
        if np.ndim(turn) == 0:
            c, s = math.cos(math.radians(turn)), math.sin(math.radians(turn))
            rot = np.array([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]])
        else:
            rot = np.asarray(turn, dtype=float)
        tri = pos[idx] @ rot.T + np.array(p)
        vn = nrm[idx].mean(axis=1) @ rot.T
        out.setdefault(model.units[key].material, []).append((tri, vn))
    return {m: (np.concatenate([t for t, _ in v]), np.concatenate([n for _, n in v])) for m, v in out.items()}


fb.instance = instance          # forma_bridges.build calls it through the module


def tube(ro, ri, z0, z1, n):
    """A ring about the axis: radii ro > ri, from z0 to z1, n sides (a vertex on +x)."""
    return f"cyl({f(ro)}, {f(z1 - z0)}, segs={n}, z0={f(z0)})", f"cyl({f(ri)}, {f(z1 - z0 + 2)}, segs={n}, z0={f(z0 - 1)})"


def disc(r, z0, z1, n):
    return f"cyl({f(r)}, {f(z1 - z0)}, segs={n}, z0={f(z0)})"


def arc(r0, r1, a0, a1, z0, z1, lod):
    """An annular piece about the axis from a0 to a1 degrees, counter-clockwise, radii r0 < r1, from
    z0 to z1, in steps no coarser than the LOD's rings round the axis."""
    n = max(2, math.ceil(SEGS[lod] * (a1 - a0) / 360.0))
    a = [math.radians(a0 + (a1 - a0) * k / n) for k in range(n + 1)]
    pts = [(r1 * math.cos(t), r1 * math.sin(t)) for t in a] + [(r0 * math.cos(t), r0 * math.sin(t)) for t in reversed(a)]
    return f"extrude2d({plist(pts)}, {f(z0)}, {f(z1)})"


def paint_r(lod):
    """How far out paint on the floor can lie: inside the floor's facets, which sag from its circle
    between corners."""
    return hs.FLOOR_R * math.cos(math.pi / SEGS[lod]) - 0.004


def sector(r0, r1, half_deg, z0, z1, n):
    """An annular sector about +x, from -half_deg to +half_deg, counter-clockwise."""
    a = [math.radians(-half_deg + 2 * half_deg * k / n) for k in range(n + 1)]
    pts = [(r1 * math.cos(t), r1 * math.sin(t)) for t in a] + [(r0 * math.cos(t), r0 * math.sin(t)) for t in reversed(a)]
    return f"extrude2d({plist(pts)}, {f(z0)}, {f(z1)})"


class Hub(fbr.Module):
    def ring(self, key, ro, ri, z0, z1, mat, n=None):
        n = n or SEGS[self.lod]
        outer, inner = tube(ro, ri, z0, z1, n)
        return self.solid(key, outer, mat=mat).cut(inner)

    def around(self, key, expr, count, mat, start=0.0):
        """One solid, turned about the axis to `count` even places from `start` degrees."""
        if key not in self.units:
            self.units[key] = fb.Unit(key, mat, expr)
        for k in range(count):
            self.placements.append((key, start + 360.0 * k / count, (0.0, 0.0, 0.0)))
        return self.units[key]

    def hatch(self, key, z_face, toward, door=True):
        """A hatch closing a hole of HATCH_R in a wall whose face is at z_face, seen from `toward`
        (+1 or -1 along z): the door a little recessed, and a painted rim round it. `door`: False
        for the rim alone, on a wall's other face."""
        lod, n = self.lod, max(24, SEGS[self.lod] // 4)
        r, rim_out, proud = hs.HATCH_RIM
        z = z_face - toward * 0.1
        if door:
            self.solid(f"{key}_door", disc(r + 0.05, min(z, z - toward * 0.35), max(z, z - toward * 0.35), n),
                       mat="hatch")
        if lod < 3:
            self.ring(f"{key}_rim", rim_out, r, min(z_face, z_face + toward * proud) - 0.02,
                      max(z_face, z_face + toward * proud), "frame", n)

    # -- the shell ---------------------------------------------------------------------------
    def shell(self):
        lod, n = self.lod, SEGS[self.lod]
        # The hull runs a little beyond the apex, into the cap, so no gap shows where they meet.
        self.ring("hull", hs.SHELL_R, hs.HULL_IN, -0.6, hs.SHELL_L, "hull")
        self.ring("bearing", hs.SHELL_R, hs.DRUM_R - 0.05, *hs.BEARING_Z, "steel")
        # The collar round the shell's end, which the spar's trusses stand on, and its gussets.
        r0, r1, c0, c1 = hs.COLLAR
        self.ring("collar", r1, r0, c0, c1, "steel")
        if lod < 2:
            gusset = upright([(r0, c0 - 8.0), (r1 - 0.5, c0 + 0.02), (r0, c0 + 0.02)], -0.2, 0.2)
            self.around("gusset", gusset, 24, "steel", 7.5)
        if lod < 2:
            for k in range(int(hs.SHELL_L // hs.RIB_PITCH)):
                z = hs.RIB_PITCH * (k + 0.5)
                self.ring(f"hoop{k}", hs.SHELL_R + 0.35, hs.SHELL_R - 0.05, z - 0.4, z + 0.4, "steel")
        if lod > 1:
            return
        # Inside: the bay, closed at the apex by a wall round the hatch.
        self.ring("lining", hs.HULL_IN + 0.02, hs.SHELL_R - hs.SHELL_T, 0.0, hs.BAY_L + 0.2, "plate")
        apex = self.solid("apex", disc(hs.HULL_IN, -0.4, hs.APEX_T, n), mat="plate")
        apex.cut(disc(hs.HATCH_R, -1.0, hs.APEX_T + 1.0, max(24, n // 4)))
        self.hatch("outer", hs.APEX_T, 1, door=False)       # its leaves are hatch_a and hatch_b
        # The lock beyond it, that the ferry waits in.
        ln = max(24, n // 4)
        self.ring("lock", hs.LOCK_R + 0.3, hs.LOCK_R, -hs.LOCK_L, -0.38, "plate", ln)
        self.solid("lock_end", disc(hs.LOCK_R + 0.3, -hs.LOCK_L - 0.3, -hs.LOCK_L + 0.02, ln), mat="hatch")
        if lod == 0:
            for k in range(6):
                z = -hs.LOCK_L + 2.0 + 4.2 * k
                self.ring(f"lock_rib{k}", hs.LOCK_R + 0.02, hs.LOCK_R - 0.14, z - 0.2, z + 0.2, "steel", ln)
                self.ring(f"lock_lamp{k}", hs.LOCK_R + 0.02, hs.LOCK_R - 0.06, z + 1.4, z + 1.6, "lamp", ln)
        # The ferry's rails round the lining, each in a painted border.
        for k, y in enumerate(hs.FERRY_RAILS):
            z = hs.FERRY_Z[1] + y
            w0, w1 = z - hs.FERRY_RAIL[0], z + hs.FERRY_RAIL[1]
            r = hs.SHELL_R - hs.SHELL_T
            self.ring(f"ferry_rail{k}", r + 0.02, hs.FERRY_REST + 0.005, w0, w1, "steel")
            if lod == 0:
                for j, (a, b) in enumerate(((w0 - 0.25, w0 - 0.05), (w1 + 0.05, w1 + 0.25))):
                    self.ring(f"ferry_edge{k}{j}", r + 0.02, r - 0.02, a, b, "frame")
        x0, x1 = hs.RAIL_Z[0], hs.STEEL_Z[0] - 0.1
        self.solid("beam", box(-hs.RAIL / 2, hs.RAIL / 2, -hs.RAIL / 2, hs.RAIL / 2, x0, x1), mat="steel")
        if lod == 0:
            r = hs.SHELL_R - hs.SHELL_T
            for k, z in enumerate((15.0, 35.0, 55.0, 75.0)):
                self.ring(f"lamps{k}", r + 0.02, r - 0.12, z - 0.3, z + 0.3, "lamp")

    # -- the drum ----------------------------------------------------------------------------
    def drum(self):
        lod, n = self.lod, SEGS[self.lod]
        z0, z1 = hs.STEEL_Z
        steel = self.solid("steel_wall", disc(hs.DRUM_R, z0, z1, n), mat="steel")
        if lod < 2:
            steel.cut(disc(hs.HATCH_R, z0 - 1.0, z1 + 1.0, max(24, n // 4)))
        door = 360.0 * hs.FERRY_SECTOR / hs.DOORS * NORTH      # the ferry's doorway: the drum's map runs the other way round
        gw, gh, _ = hs.FERRY_GATE
        top = hs.FLOOR_R - gh
        if lod < 2:
            steel.cut(box(top, hs.FLOOR_R, -gw / 2, gw / 2, z0 - 1.0, z1 + 1.0) + f" | rot(0,0,{f(door)})")
            for j, (key, b) in enumerate((("l", (top - 0.14, hs.FLOOR_R + 0.01, -gw / 2 - 0.14, -gw / 2)),
                                          ("r", (top - 0.14, hs.FLOOR_R + 0.01, gw / 2, gw / 2 + 0.14)),
                                          ("t", (top - 0.14, top, -gw / 2 - 0.02, gw / 2 + 0.02)))):
                self.around(f"lobby_frame_{key}", box(*b, z1 - 0.02, z1 + 0.12), 1, "frame", door)
        if lod == 0:
            self.around("lobby_lamp", box(top - 0.30, top - 0.22, -gw / 2, gw / 2, z1 - 0.02, z1 + 0.06), 1, "lamp", door)
            row = [math.radians(hs.PORTHOLE_ARC * (k / (hs.PORTHOLES - 1) - 0.5)) for k in range(hs.PORTHOLES)]
            row += [math.radians(door) + s * d / hs.PORTHOLE_AT for d in hs.FERRY_PORTS for s in (-1.0, 1.0)]
            at = [(hs.PORTHOLE_AT * math.cos(t), hs.PORTHOLE_AT * math.sin(t), 0.5 * (z0 + z1)) for t in row]
            steel.cut(f"cyl({f(hs.PORTHOLE_R)}, 3, segs=24)", at=at)
            outer, inner = tube(hs.PORTHOLE_R + 0.18, hs.PORTHOLE_R, z0 - 0.08, z1 + 0.08, 24)
            rim = fb.Unit("porthole_rim", "frame", outer).cut(inner)
            pane = fb.Unit("porthole_glass", "glass", disc(hs.PORTHOLE_R + 0.02, 0.5 * (z0 + z1) - 0.02, 0.5 * (z0 + z1) + 0.02, 24))
            for u in (rim, pane):
                self.units[u.key] = u
                for x, y, _ in at:
                    self.placements.append((u.key, 0.0, (x, y, 0.0)))
        if lod < 2:
            self.hatch("inner", z1, 1)
            self.hatch("inner_bay", z0, -1, door=False)
        # The floor, the whole length of the drum, with a trap door in each bay of the hangar.
        outer, inner = tube(hs.DRUM_R, hs.FLOOR_R, z1 - 0.02, hs.DRUM_Z[1], n)
        floor = self.solid("floor", outer, mat="deck").cut(inner)
        if lod < 2:
            self.trapdoors(floor)
        # The bulkhead: steel two storeys up from the floor, with doorways; glass above.
        b0, b1 = hs.BULKHEAD_Z - hs.BULKHEAD_T / 2, hs.BULKHEAD_Z + hs.BULKHEAD_T / 2
        half = 180.0 / hs.DOORS
        seg = max(4, n // hs.DOORS)
        foot = self.around("bulkhead", sector(hs.BULKHEAD_SOLID, hs.DRUM_R, half, b0, b1, seg), hs.DOORS, "steel")
        if lod < 2:
            foot.cut(box(hs.FLOOR_R - hs.DOOR_H, hs.FLOOR_R + 0.02, -hs.DOOR_W / 2, hs.DOOR_W / 2, b0 - 1.0, b1 + 1.0))
        if lod < 3:
            self.solid("bulkhead_glass", disc(hs.BULKHEAD_SOLID + 0.05, hs.BULKHEAD_Z - hs.GLASS_T / 2,
                                              hs.BULKHEAD_Z + hs.GLASS_T / 2, n // 2), mat="glass")
        # The hangar's end: glass round the opening on the axis.
        g0, g1 = hs.END_Z - hs.GLASS_T / 2, hs.END_Z + hs.GLASS_T / 2
        self.ring("end_glass", hs.DRUM_R, hs.OPENING_R, g0, g1, "glass")
        if lod < 3:     # the band round the hangar's end, where its skin meets the glass
            self.ring("end_band", hs.DRUM_R + 0.3, hs.FLOOR_R - 0.3, hs.END_Z - 0.5, hs.DRUM_Z[1] + 0.1, "steel", n // 2)
        # The ceiling: glass over the Control Can and the gates, meeting the bulkhead's steel; steel
        # ribs and lamps under it. The gates' glass wall closes it off from the bays.
        c0, c1 = hs.STEEL_Z[1], hs.GATE_Z
        if lod < 3:
            self.ring("ceiling", hs.CEILING_R + hs.GLASS_T, hs.CEILING_R, c0, c1, "glass", n // 2)
            gate = self.ring("gate_glass", hs.FLOOR_R + 0.02, hs.CEILING_R + 0.3, hs.GATE_Z - hs.GLASS_T / 2,
                             hs.GATE_Z + hs.GLASS_T / 2, "glass", n // 2)
            if lod < 2:     # the gates' doorways, closed by their leaves (gate_a, gate_b)
                doorway = box(hs.FLOOR_R - hs.GATE_H, hs.FLOOR_R + 0.5, -hs.GATE_W / 2, hs.GATE_W / 2,
                              hs.GATE_Z - 1.0, hs.GATE_Z + 1.0)
                for k in range(hs.DOORS):
                    gate.cut(doorway + f" | rot(0,0,{f(360.0 * k / hs.DOORS)})")
        if lod > 1:
            return
        self.hangar()
        rib = box(hs.CEILING_R + hs.GLASS_T, hs.CEILING_R + 0.3, -0.08, 0.08, c0, c1)
        self.around("ceiling_rib", rib, hs.CEILING_RIBS, "steel", 180.0 / hs.CEILING_RIBS)
        if lod == 0:
            lamp = box(hs.CEILING_R + 0.3, hs.CEILING_R + 0.34, -0.06, 0.06, c0 + 0.5, c1 - 0.5)
            self.around("ceiling_lamp", lamp, hs.CEILING_RIBS // 4, "lamp", 180.0 / hs.CEILING_RIBS)
            k, z = 0, c0 + hs.CEILING_HOOP
            while z < c1 - 1.0:
                if abs(z - hs.BULKHEAD_Z) > 1.0:
                    self.ring(f"ceiling_hoop{k}", hs.CEILING_R + 0.25, hs.CEILING_R + hs.GLASS_T, z - 0.06,
                              z + 0.06, "steel", n // 2)
                k, z = k + 1, z + hs.CEILING_HOOP
        self.ring("end_rim", hs.OPENING_R + 0.6, hs.OPENING_R, hs.END_Z - 0.3, hs.END_Z + 0.3, "frame", n // 2)
        self.ring("coping", hs.BULKHEAD_SOLID + 0.25, hs.BULKHEAD_SOLID - 0.15, b0 - 0.1, b1 + 0.1, "frame", n // 2)
        self.solid("boss", disc(1.2, b0 - 0.15, b1 + 0.15, max(24, n // 4)), mat="frame")
        if lod > 0:
            return
        bars = [(hs.OPENING_R + 0.3, hs.DRUM_R - 0.05, g0 - 0.12, g1 + 0.12, "end"),
                (1.1, hs.BULKHEAD_SOLID - 0.05, hs.BULKHEAD_Z - 0.12, hs.BULKHEAD_Z + 0.12, "bulk")]
        for r0, r1, za, zb, key in bars:
            self.around(f"{key}_mullion", box(r0, r1, -0.09, 0.09, za, zb), hs.MULLIONS, "frame", 180.0 / hs.MULLIONS)
        for k, r in enumerate((24.0, 36.0)):
            self.ring(f"end_hoop{k}", r + 0.09, r - 0.09, g0 - 0.12, g1 + 0.12, "frame", n // 2)
        self.ring("bulk_hoop", 22.0 + 0.09, 22.0 - 0.09, hs.BULKHEAD_Z - 0.12, hs.BULKHEAD_Z + 0.12, "frame", n // 2)
        # Lamps round the steel wall's hatch and along the bulkhead's coping, both sides.
        self.ring("wall_lamps", 12.3, 12.0, z1 - 0.02, z1 + 0.06, "lamp", n // 2)
        self.ring("coping_lamps", hs.BULKHEAD_SOLID - 0.15, hs.BULKHEAD_SOLID - 0.35, b0 - 0.05, b1 + 0.05, "lamp", n // 2)

    def trapdoors(self, floor):
        """A trap door in each bay of the hangar: the hole in the floor, a hazard border painted round
        it on the floor, a steel frame round it on the skin and a lamp at each corner outside. Its
        leaves are parts of their own (leaf_a, leaf_b), which the engine slides apart."""
        lod = self.lod
        z0, z1 = hs.TRAPDOOR_Z
        half = math.degrees(hs.TRAPDOOR_HALF / hs.FLOOR_R)
        for k in range(hs.DOORS):
            a = 360.0 * k / hs.DOORS
            floor.cut(arc(hs.FLOOR_R - 0.1, hs.DRUM_R + 0.1, a - half, a + half, z0, z1, lod))

        def border(key, r0, r1, w, mat):
            dw = math.degrees(w / hs.FLOOR_R)
            self.around(f"{key}_side", arc(r0, r1, half, half + dw, z0 - w, z1 + w, lod), hs.DOORS, mat)
            self.around(f"{key}_side2", arc(r0, r1, -half - dw, -half, z0 - w, z1 + w, lod), hs.DOORS, mat)
            self.around(f"{key}_end", arc(r0, r1, -half, half, z0 - w, z0, lod), hs.DOORS, mat)
            self.around(f"{key}_end2", arc(r0, r1, -half, half, z1, z1 + w, lod), hs.DOORS, mat)

        r1 = paint_r(lod)
        border("hazard", r1 - 0.015, r1, 0.45, "frame")
        border("frame_out", hs.DRUM_R - 0.01, hs.DRUM_R + 0.15, 0.4, "steel")
        if lod == 0:
            dl = math.degrees(0.35 / hs.FLOOR_R)
            out = math.degrees(0.4 / hs.FLOOR_R)
            for j, (sg, z) in enumerate(((1, z0), (1, z1 - 0.35), (-1, z0), (-1, z1 - 0.35))):
                lo = half + out + 0.5 * dl if sg > 0 else -half - out - 1.5 * dl
                self.around(f"door_lamp{j}", arc(hs.DRUM_R + 0.15, hs.DRUM_R + 0.3, lo, lo + dl, z, z + 0.35, lod),
                            hs.DOORS, "lamp")

    def leaf(self, side):
        """A trap door's leaf in bay 0, closed, `side` +1 the one toward +y, -1 the other: deck plate
        inside the floor's thickness, and its half of the craft's marks painted on it."""
        lod = self.lod
        z0, z1 = hs.TRAPDOOR_Z
        half = math.degrees(hs.TRAPDOOR_HALF / hs.FLOOR_R)

        def span(a0, a1):           # degrees from the middle line toward this leaf's side
            return (a0, a1) if side > 0 else (-a1, -a0)
        r0, r1 = hs.LEAF_R
        self.solid("leaf", arc(r0, r1, *span(0.0, half), z0, z1, lod), mat="deck")
        p1 = r0 - 0.001 if lod else r0 - 0.002
        p0 = p1 - 0.015
        line = math.degrees(0.15 / hs.FLOOR_R)
        self.solid("centreline", arc(p0, p1, *span(0.0, line), z0 + 1.2, z1 - 1.2, lod), mat="paint")
        bar = math.degrees(2.5 / hs.FLOOR_R)
        for j, z in enumerate((hs.BAY_MID - 6.0, hs.BAY_MID, hs.BAY_MID + 6.0)):
            self.solid(f"bar{j}", arc(p0, p1, *span(0.0, bar), z - 0.15, z + 0.15, lod), mat="paint")

    def leaf_a(self):
        self.leaf(1)

    def leaf_b(self):
        self.leaf(-1)

    def harness(self):
        """Bay 0's harness beam where it holds a craft on its doors, with the harness hanging from it:
        the beam, its carriages on the rails, a spreader on four cables, four clamps on the craft's lugs.
        The engine moves it all along the rails, radially."""
        lod = self.lod
        b0, b1 = hs.BEAM_R
        w = hs.BEAM_HALF
        za, zb = hs.BEAM_Z
        self.solid("beam", box(b0, b1, -w, w, za, zb), mat="steel")
        for j, z in enumerate((za, zb - 1.2)):
            self.solid(f"carriage{j}", box(b0 - 0.35, b1 + 0.35, -0.9, 0.9, z, z + 1.2), mat="frame")
        h = hs.HARNESS_R
        cx, cy = hs.CLAMP_AT
        lx = cy + 1.0
        for j, y in enumerate((-cx - 0.7, cx + 0.5)):
            self.solid(f"spreader{j}", box(h - 0.2, h + 0.2, y, y + 0.2, hs.BAY_MID - lx - 0.2, hs.BAY_MID + lx + 0.2),
                       mat="frame")
        for j, z in enumerate((hs.BAY_MID - lx - 0.2, hs.BAY_MID + lx - 0.2)):
            self.solid(f"spreader_end{j}", box(h - 0.2, h + 0.2, -cx - 0.7, cx + 0.7, z, z + 0.4), mat="frame")
        for j, (y, z) in enumerate((y, z) for y in (-cx, cx) for z in (hs.BAY_MID - cy, hs.BAY_MID + cy)):
            self.solid(f"clamp{j}", box(h + 0.2, h + 0.2 + hs.CLAMP, y - 0.12, y + 0.12, z - 0.25, z + 0.25),
                       mat="steel")
            if lod == 0:
                self.solid(f"cable{j}", box(b1, h - 0.2, y - 0.03, y + 0.03, z - 0.03, z + 0.03), mat="steel")

    def gate_leaf(self, side):
        """One of the two glass leaves of bay 0's gate, shut, `side` +1 toward +y: they slide apart round
        the glass wall."""
        g = hs.GATE_W / 2
        y0, y1 = (0.0, g + 0.02) if side > 0 else (-g - 0.02, 0.0)
        t = hs.GATE_LEAF
        top = hs.FLOOR_R - hs.GATE_H
        self.solid("pane", box(top + 0.06, hs.FLOOR_R - 0.02, y0, y1, hs.GATE_Z - t, hs.GATE_Z + t), mat="glass")
        edge = (y1 - 0.06, y1) if side > 0 else (y0, y0 + 0.06)
        self.solid("edge", box(top + 0.04, hs.FLOOR_R - 0.01, *edge, hs.GATE_Z - t - 0.01, hs.GATE_Z + t + 0.01),
                   mat="steel")
        self.solid("rail", box(top + 0.04, top + 0.1, y0, y1, hs.GATE_Z - t - 0.01, hs.GATE_Z + t + 0.01), mat="steel")
        self.solid("kick", box(hs.FLOOR_R - 0.12, hs.FLOOR_R - 0.01, y0, y1, hs.GATE_Z - t - 0.01, hs.GATE_Z + t + 0.01),
                   mat="steel")

    def gate_a(self):
        self.gate_leaf(1)

    def gate_b(self):
        self.gate_leaf(-1)

    def hangar(self):
        """The hangar's furnishings that turn with it (LOD 0-1): hoops round its skin, the gates'
        posts and doorways, and over each bay a harness beam riding rails on the bulkhead and the
        glass end, parked low, its harness hanging where a craft's roof will be."""
        lod, n = self.lod, SEGS[self.lod]
        for k, z in enumerate((hs.SHELL_L + 2.5, hs.TRAPDOOR_Z[0] - 1.5, hs.TRAPDOOR_Z[1] + 1.3)):
            self.ring(f"skin_hoop{k}", hs.DRUM_R + 0.3, hs.DRUM_R - 0.01, z - 0.3, z + 0.3, "steel", n // 2)
        # The gates' wall: a post every 3.75 degrees, a doorway between the two either side of each
        # bay's middle line, framed and closed with glass.
        gz = hs.GATE_Z
        self.around("gate_post", box(hs.CEILING_R + 0.3, hs.FLOOR_R + 0.01, -0.06, 0.06, gz - 0.1, gz + 0.1),
                    96, "steel", 1.875)
        if lod == 0:
            self.ring("gate_transom", hs.FLOOR_R - hs.GATE_H - 0.04, hs.FLOOR_R - hs.GATE_H - 0.16,
                      gz - 0.08, gz + 0.08, "steel", n // 2)
        g = hs.GATE_W / 2
        top = hs.FLOOR_R - hs.GATE_H
        for j, y in enumerate((-g - 0.08, g)):
            self.around(f"gate_jamb{j}", box(top - 0.12, hs.FLOOR_R + 0.01, y, y + 0.08, gz - 0.14, gz + 0.14),
                        hs.DOORS, "frame")
        self.around("gate_head", box(top - 0.2, top, -g - 0.08, g + 0.08, gz - 0.14, gz + 0.14), hs.DOORS, "frame")
        # The beams' rails. The beams themselves, and their harnesses, are a part of their own (harness).
        face_b = hs.BULKHEAD_Z + hs.BULKHEAD_T / 2
        face_e = hs.END_Z - hs.GLASS_T / 2
        for key, (r0, r1), z in (("rail_bulk", hs.RAIL_R["bulk"], face_b), ("rail_end", hs.RAIL_R["end"], face_e)):
            s = 1.0 if key == "rail_bulk" else -1.0
            self.around(key, box(r0, r1, -0.3, 0.3, min(z, z + s * 0.35), max(z, z + s * 0.35)), hs.DOORS, "steel")


    # -- the Heat Works ----------------------------------------------------------------------
    def works(self):
        lod, n = self.lod, SEGS[self.lod]
        r0, r1 = hs.WORKS_FRAME
        b0, b1 = hs.BANK_R
        z0, z1 = hs.BANK_Z
        half = hs.BANK_HALF
        each = 360.0 / hs.WORKS_BANKS
        c_in, c_out, g0, g1 = hs.GALLERY
        mid, garden = hs.GARDEN

        # The wall at the apex, whole but for the window, and what passes it: the radiators' own lines from
        # each stack, and the hot loop's (brine_pipes.py).
        wall = self.solid("wall", disc(r1, -0.6, 1.4, n), mat="plate")
        if lod < 3:
            wall.cut(disc(hs.WINDOW_R, 0.05, 3.0, max(24, n // 4)))
        self.around("longeron", box(r0, r1, -0.6, 0.6, 0.0, hs.SHELL_L), hs.WORKS_BANKS, "hull", each / 2)
        rc0, rc1, c0, c1 = hs.COLLAR
        self.ring("collar", rc1, r0 - 1.0, c0, c1, "steel")
        for k, z in enumerate(hs.WORKS_HOOPS):
            self.ring(f"hoop{k}", r1 - 0.05, r0 - 0.4, z - 0.5, z + 0.5, "hull", n)

        # The stacks: thin plates standing out of a dark core.
        if lod == 3:
            self.ring("stacks", b1, b0, z0, z1, "dark", n)
        else:
            steps = (4, 2, 1)[lod]
            self.around("core", sector(b0 + 0.5, b1 - 0.8, half - 0.9, z0, z1, steps), hs.WORKS_BANKS, "dark")
            self.around("stack_end", sector(b0 - 0.4, b1 + 1.2, half + 0.5, z0 - 1.2, z0 + 0.02, steps), hs.WORKS_BANKS, "steel")
            self.around("stack_top", sector(b0 - 0.4, b1 + 1.2, half + 0.5, z1 - 0.02, z1 + 1.2, steps), hs.WORKS_BANKS, "steel")
            self.around("manifold", box(b1 - 1.0, b1 + 1.0, -1.3, 1.3, z0 + 6.0, z1 - 6.0), hs.WORKS_BANKS, "plate")
        if lod < 2:
            pitch, thick = ((1.9, 0.45), (3.8, 1.1))[lod]
            count = int((z1 - z0) / pitch)
            self.units["plate"] = fb.Unit("plate", "steel", sector(b0, b1, half, -thick / 2, thick / 2, (3, 1)[lod]))
            for k in range(hs.WORKS_BANKS):
                for i in range(count):
                    self.placements.append(("plate", each * k, (0.0, 0.0, z0 + (z1 - z0) * (i + 0.5) / count)))
            for j, r in enumerate((24.0, 36.0)):
                self.around(f"line{j}", f"cyl(1.3, {f(z0 + 0.5)}, segs={(16, 8)[lod]}, at=({f(r)},0,0), z0=0.5)", hs.WORKS_BANKS, "paint")
                self.around(f"sleeve{j}", f"cyl(2.0, 1.2, segs={(16, 8)[lod]}, at=({f(r)},0,0), z0=1.3)", hs.WORKS_BANKS, "steel")
            self.around("wall_rib", box(9.0, r0 + 0.1, -0.35, 0.35, 1.3, 2.4), hs.WORKS_BANKS, "steel", each / 2)
            self.around("gusset", upright([(r1 - 0.05, c0 - 8.0), (rc1 - 0.5, c0 + 0.02), (r1 - 0.05, c0 + 0.02)], -0.2, 0.2),
                        2 * hs.WORKS_BANKS, "steel", each / 4)
            # Catwalks round the stacks, with a rail.
            for k, z in enumerate((54.0, 92.0)):
                self.ring(f"walk{k}", r0 - 0.3, b1 + 1.6, z + 0.5, z + 0.62, "deck", n)
                self.ring(f"rail{k}", b1 + 1.75, b1 + 1.6, z + 1.5, z + 1.6, "frame", n)
        if lod == 0:
            # Braces between the longerons, crossed, but where the ring stands.
            for k, (a, b) in enumerate(((4.0, 28.0), (28.0, 54.0), (54.0, 80.0), (126.5, 147.0))):
                for j, turn in enumerate((-1.0, 1.0)):
                    t = math.radians(each / 2)
                    r = r1 - 0.7 - 0.25 * j
                    self.around(f"brace{k}{j}", "tube([(%s,%s,%s),(%s,%s,%s)], r=0.2, segs=6)" % tuple(
                        f(v) for v in (r * math.cos(t), -turn * r * math.sin(t), a, r * math.cos(t), turn * r * math.sin(t), b)),
                        hs.WORKS_BANKS, "steel")

        # The window at the apex. render::SkyWindow draws the sky just before this disc; from afar it is the dark.
        w = hs.WINDOW_R
        ends = max(24, n // 4)
        if lod < 3:
            self.solid("space", disc(w + 0.1, 0.02, 0.12, ends), mat="dark")
            self.ring("porch", w + 1.2, w + 0.5, 0.6, 9.0, "hull", ends)
            self.ring("porch_end", w + 1.2, hs.TUNNEL_R - 0.1, 8.7, 9.0, "hull", ends)
        if lod < 2:
            self.solid("pane", disc(w + 0.05, 0.62, 0.70, ends), mat="glass")
            self.ring("pane_rim", w + 0.02, w - 0.25, 0.5, 0.95, "steel", ends)
            self.ring("pane_ring", 3.1, 2.9, 0.55, 0.85, "steel", ends)
            self.around("pane_bar", box(2.9, w, -0.1, 0.1, 0.55, 0.85), 8, "steel")

        # The tunnel along the axis, from there to the garden.
        g_near = mid - math.sqrt(garden ** 2 - hs.TUNNEL_R ** 2)
        self.ring("tunnel", hs.TUNNEL_R, hs.TUNNEL_R - 0.25, 8.8, g_near + 0.2, "hull", ends)
        if lod < 2:
            for k in range(8):
                z = 15.0 + 10.0 * k
                self.ring(f"tunnel_hoop{k}", hs.TUNNEL_R + 0.25, hs.TUNNEL_R - 0.05, z - 0.2, z + 0.2, "steel", ends)
                if lod == 0:
                    self.ring(f"tunnel_lamp{k}", hs.TUNNEL_R - 0.24, hs.TUNNEL_R - 0.32, z + 4.8, z + 5.2, "lamp", ends)

        # The garden: a sphere of glass on white ribs, its beds a band round its middle.
        around = max(24, n // 4) if lod < 2 else 24
        rows = (24, 16, 10, 6)[lod]
        open_ = math.asin(hs.TUNNEL_R / garden)
        def bow(r):
            return [(r * math.sin(a), mid - r * math.cos(a))
                    for a in (open_ + (math.pi - open_) * k / rows for k in range(rows + 1))]
        inner = [(max(r, 0.0), z) for r, z in bow(garden - 0.12)]
        outer = [(max(r, 0.0), z) for r, z in bow(garden)]
        inner[-1], outer[-1] = (0.0, inner[-1][1]), (0.0, outer[-1][1])
        glass = self.solid("garden", f"revolve({plist(outer + inner[::-1])}, segs={around})", mat="glass")
        # Forma closes a profile's ends to the axis: open again, into the tunnel.
        glass.cut(disc(hs.TUNNEL_R - 0.3, g_near - 1.0, g_near + 1.0, ends))
        rib = 0.16 if lod < 2 else 0.3
        for k, a in enumerate((25.0, 50.0, 75.0, 105.0, 130.0, 155.0) if lod < 3 else (90.0,)):
            t = math.radians(a)
            r, z = garden * math.sin(t), mid - garden * math.cos(t)
            self.ring(f"parallel{k}", r + rib, r - rib, z - rib, z + rib, "hull", around)
        steps = (16, 10, 6, 4)[lod]
        arc_ = [(garden * math.sin(a), mid - garden * math.cos(a)) for a in (open_ + (math.pi - open_ - 0.02) * k / steps for k in range(steps + 1))]
        self.around("meridian", f"tube([{','.join(f'({f(r)},0,{f(z)})' for r, z in arc_)}], r={f(rib * 1.15)}, segs={(6, 4, 4, 4)[lod]})",
                    (24, 12, 12, 6)[lod], "hull", (7.5, 15.0, 15.0, 0.0)[lod])     # clear of the passages' mouths
        bed = self.ring("bed", garden - 0.9, garden - 1.4, mid - 6.0, mid + 6.0, "deck", around)
        if lod == 0:
            for k, z in enumerate((mid - 6.2, mid + 6.2)):
                self.ring(f"bed_lamp{k}", garden - 1.3, garden - 1.6, z - 0.15, z + 0.15, "lamp", around)

        # The gallery: a floor outward, in two walks with a strip of glass between, glass all round the rest,
        # on ribs; lamps along its edges.
        s0, s1 = mid - 4.5, mid + 6.5
        for k, (a, b) in enumerate(((g0 - 0.3, s0), (s1, g1 + 0.3))):
            self.ring(f"gallery_floor{k}", c_out + 0.6, c_out, a, b, "wood", n)
            self.ring(f"gallery_skin{k}", c_out + 0.7, c_out + 0.55, a, b, "hull", n)
            edge = b if k == 0 else a
            self.ring(f"strip_lamp{k}", c_out + 0.45, c_out + 0.12, edge - 0.12, edge + 0.12, "lamp", n)
        self.ring("strip", c_out + 0.32, c_out + 0.2, s0, s1, "glass", n)
        self.around("strip_rib", box(c_out + 0.1, c_out + 0.65, -0.15, 0.15, s0, s1), (48, 24, 24, 12)[lod], "hull")
        ceiling = self.ring("gallery_glass", c_in, c_in - 0.12, g0, g1, "glass", n)
        for k, z in enumerate((g0, g1)):
            glass_end = self.ring(f"gallery_end{k}", c_out + 0.05, c_in - 0.12, z - 0.05, z + 0.05, "glass", n)
            self.ring(f"gallery_top{k}", c_in + 0.05, c_in - 0.45, z - 0.3, z + 0.3, "hull", n)
            inside = 0.45 if z == g0 else -0.45
            self.ring(f"gallery_lamp{k}", c_in + 0.35, c_in + 0.06, min(z, z + inside), max(z, z + inside), "lamp", n)
        if lod < 3:
            count = (48, 24, 24)[lod]
            for k, z in enumerate((g0, g1)):
                self.around(f"gallery_post{k}", box(c_in - 0.1, c_out + 0.1, -0.1, 0.1, z - 0.15, z + 0.15), count, "hull")
            # Half a bay round from the passages, whose mouths come between two.
            self.around("gallery_rib", box(c_in - 0.3, c_in - 0.05, -0.12, 0.12, g0, g1), count, "hull", 180.0 / count)
        if lod == 0:
            for k in (1, 3):
                z = g0 + (g1 - g0) * k / 4
                self.ring(f"gallery_hoop{k}", c_in - 0.1, c_in - 0.25, z - 0.08, z + 0.08, "hull", n)
            for k, z in enumerate((g0 + 0.5, g1 - 0.5)):
                self.ring(f"hand{k}", c_out - 1.05, c_out - 1.12, z - 0.04, z + 0.04, "steel", n)

        # The passages between them, open at both ends.
        r_in, r_out = garden - 1.45, c_in + 0.05
        for k, at in enumerate(hs.SPOKES if lod < 3 else ()):
            segs, t = (24, 12, 8)[lod], math.radians(at)
            def bore(r, a, b, z=mid):
                return (f"cyl({f(r)}, {f(b - a)}, segs={segs}, axis=x, at=({f((a + b) / 2)},0,0)) | rot(0, 0, {f(at)})"
                        f" | move(0, 0, {f(z)})")
            self.solid(f"spoke{k}", bore(2.2, r_in, r_out), mat="hull").cut(bore(2.0, r_in - 1.0, r_out + 1.0))
            for wall in (glass, bed, ceiling):
                wall.cut(bore(2.1, r_in - 1.0, r_out + 1.0))
        self.berths(glass_end)

    def berths(self, glass_end):
        """The craft's berths at the gallery's city side: a doorway in its end glass, and a hood from there to
        the nose of a craft standing in one. The doorway's leaves are parts of their own (berth_a, berth_b)."""
        lod = self.lod
        if lod > 2:
            return
        _, floor, _, g1 = hs.GALLERY
        half, top, mouth = hs.BERTH_HALF, hs.BERTH_TOP, hs.BERTH_HOOD
        for at in hs.BERTH_AT:
            glass_end.cut(box(top, floor - 0.02, -half, half, g1 - 0.5, g1 + 0.5) + f" | rot(0,0,{f(at)})")
        r0, r1, w, z, thick = hs.BERTH_SIGN
        for at in hs.BERTH_AT:
            self.around("berth_sign", box(r0, r1, -w, w, z + 0.01, z + thick), 1, "dark", at)
        t = 0.14
        hood = box(top - t, floor + t, -half - t, half + t, g1 - 0.06, mouth)
        for k, at in enumerate(hs.BERTH_AT):
            unit = self.around("hood", hood, 1, "hull", at)
            if not k:
                unit.cut(box(top, floor, -half, half, g1 - 1.0, mouth + 1.0))
            unit = self.around("hood_lip", box(top - 0.3, floor + 0.3, -half - 0.3, half + 0.3, mouth - 0.12, mouth), 1, "frame", at)
            if not k:
                unit.cut(box(top - 0.01, floor + 0.01, -half - 0.01, half + 0.01, mouth - 1.0, mouth + 1.0))
            if lod == 0:
                for j, sg in enumerate((-1.0, 1.0)):        # lamps down both its sides, inside
                    y = sg * (half - 0.03)
                    self.around(f"hood_lamp{j}", box(top + 0.3, floor - 0.6, min(y, y + sg * 0.05), max(y, y + sg * 0.05),
                                                     g1 + 0.9, g1 + 1.05), 1, "lamp", at)

    def berth_leaf(self, side):
        """One of the two glass leaves of a berth's doorway, shut, `side` +1 toward +y."""
        t, top, floor, z = hs.GATE_LEAF, hs.BERTH_TOP, hs.GALLERY[1], hs.GALLERY[3]
        y0, y1 = (0.0, hs.BERTH_HALF + 0.02) if side > 0 else (-hs.BERTH_HALF - 0.02, 0.0)
        self.solid("pane", box(top + 0.05, floor - 0.02, y0, y1, z - t, z + t), mat="glass")
        edge = (y0, y0 + 0.07) if side > 0 else (y1 - 0.07, y1)
        self.solid("edge", box(top + 0.03, floor - 0.02, *edge, z - t - 0.02, z + t + 0.02), mat="frame")
        for j, x in enumerate((top + 0.03, floor - 0.12)):
            self.solid(f"rail{j}", box(x, x + 0.1, y0, y1, z - t - 0.01, z + t + 0.01), mat="steel")

    def hatch_leaf(self, side):
        """Half the outer hatch, shut, `side` +1 toward +x, with a lip where the two meet."""
        z0, z1 = hs.HATCH_LEAF
        r = hs.HATCH_R + 0.1
        x0, x1 = (0.0, r + 1.0) if side > 0 else (-r - 1.0, 0.0)
        half = box(x0, x1, -r - 1.0, r + 1.0, z0 - 1.0, z1 + 1.0)
        self.solid("leaf", f"{disc(r, z0, z1, 48)} | intersect({half})", mat="hatch")
        a, b = (0.0, 0.3) if side > 0 else (-0.3, 0.0)
        self.solid("lip", box(a, b, -r + 0.25, r - 0.25, z1 - 0.01, z1 + 0.04), mat="frame")
        self.solid("bar", box(*sorted((side * 0.8, side * 3.6)), -0.12, 0.12, z1 - 0.01, z1 + 0.05), mat="steel")

    def hatch_a(self):
        self.hatch_leaf(1)

    def hatch_b(self):
        self.hatch_leaf(-1)

    def lobby_leaf(self, side):
        """One of the leaves of the ferry's doorway, shut, `side` +1 toward +y: steel, with a window at eye height."""
        gw, gh, t = hs.FERRY_GATE
        z, top = 0.5 * (hs.STEEL_Z[0] + hs.STEEL_Z[1]), hs.FLOOR_R - gh
        y0, y1 = (0.0, gw / 2 + 0.05) if side > 0 else (-gw / 2 - 0.05, 0.0)
        c = side * gw / 4
        window = (hs.FLOOR_R - 1.85, hs.FLOOR_R - 1.25, c - 0.2, c + 0.2)
        self.solid("leaf", box(top - 0.04, hs.FLOOR_R - 0.01, y0, y1, z - t, z + t), mat="paint").cut(box(*window, z - 1.0, z + 1.0))
        self.solid("pane", box(window[0] - 0.02, window[1] + 0.02, window[2] - 0.02, window[3] + 0.02, z - 0.01, z + 0.01), mat="glass")
        e0, e1 = sorted((0.0, side * 0.05))
        self.solid("edge", box(top - 0.04, hs.FLOOR_R - 0.01, e0, e1, z - t - 0.01, z + t + 0.01), mat="dark")
        self.solid("kick", box(hs.FLOOR_R - 0.22, hs.FLOOR_R - 0.01, y0, y1, z - t - 0.012, z + t + 0.012), mat="steel")

    def lobby_a(self):
        self.lobby_leaf(1)

    def lobby_b(self):
        self.lobby_leaf(-1)

    def berth_a(self):
        self.berth_leaf(1)

    def berth_b(self):
        self.berth_leaf(-1)

    # -- the spar ----------------------------------------------------------------------------
    def spar(self):
        lod, n = self.lod, SEGS[self.lod]
        z0, z1, r = hs.CAP_Z[0], hs.CAP_Z[1], hs.CAP_R
        # The cap: a drum of dark metal over the column's last metres, chamfered toward the hub.
        prof = [(0.0, z0), (r - 2.5, z0), (r, z0 + 2.0), (r, z1 - 1.5), (r - 1.0, z1), (0.0, z1)]
        self.solid("cap", f"revolve({plist(prof)}, segs={n // 2})", mat="dark")
        if lod < 2:
            for k, z in enumerate((z0 + 5.0, z0 + 10.0, z0 + 15.0)):
                self.ring(f"cap_hoop{k}", r + 0.25, r - 0.1, z - 0.3, z + 0.3, "steel", n // 2)
            self.around("cap_rib", box(7.0, r - 2.6, -0.25, 0.25, z0 - 0.3, z0 + 0.05), 24, "steel", 7.5)
            self.solid("boss", disc(6.0, z0 - 1.6, z0 + 0.05, max(24, n // 4)), mat="dark")
        # The trusses, each in its own frame: z along it from the foot, x round the hub, y inward
        # (mostly); a triangle of chords with a flat face outward, braced in every bay.
        fr, fz = hs.TRUSS_FOOT
        hr, hz = hs.TRUSS_HEAD
        length = math.hypot(hr - fr, hz - fz)
        bays = max(2, round(length / hs.TRUSS_BAY / 2) * 2)
        bay = length / bays
        c = hs.TRUSS_SIDE / math.sqrt(3.0)
        chords = [(c * math.cos(math.radians(a)), c * math.sin(math.radians(a))) for a in (-30.0, 90.0, 210.0)]
        frames = []
        for k in range(hs.TRUSSES):
            phi = math.radians(hs.TRUSS_AT + 360.0 * k / hs.TRUSSES)
            er = np.array([math.cos(phi), math.sin(phi), 0.0])
            et = np.array([-math.sin(phi), math.cos(phi), 0.0])
            foot = fr * er + np.array([0.0, 0.0, fz])
            d = (hr * er + np.array([0.0, 0.0, hz]) - foot) / length
            frames.append((np.stack([et, np.cross(d, et), d], axis=1), foot, math.degrees(phi)))

        def place(key, at=0.0):
            for rot, foot, _ in frames:
                self.placements.append((key, rot, tuple(foot + rot[:, 2] * at)))

        def unit(key, expr, mat):
            self.units[key] = fb.Unit(key, mat, expr)

        def member(a, b, rad, segs):
            return f"tube([{','.join(f'({f(x)},{f(y)},{f(z)})' for x, y, z in (a, b))}], r={f(rad)}, segs={segs})"

        # Where each truss stands on the collar and meets the cap: a shoe and a plate.
        self.around("shoe", box(fr - 2.4, min(fr + 1.8, hs.COLLAR[1] - 0.1), -3.8, 3.8, hs.COLLAR[3] - 0.05, fz + 0.1),
                    hs.TRUSSES, "steel", hs.TRUSS_AT)
        self.around("plate", box(hr - 4.0, hr + 3.5, -3.8, 3.8, hz - 0.2, z0 + 0.05), hs.TRUSSES, "steel", hs.TRUSS_AT)
        if lod == 3:
            ys = [y for _, y in chords]
            unit("beam", box(-hs.TRUSS_SIDE / 2, hs.TRUSS_SIDE / 2, min(ys), max(ys), -0.3, length + 0.3), "steel")
            place("beam")
            return
        segs = (8, 6, 4)[lod]
        for i, (x, y) in enumerate(chords):
            unit(f"chord{i}", member((x, y, -0.3), (x, y, length + 0.3), hs.CHORD_R, segs), "steel")
            place(f"chord{i}")
        cy = chords[0][1]
        for j, x in enumerate(hs.CONDUITS):
            unit(f"conduit{j}", member((x, cy, -0.2), (x, cy, length + 0.2), hs.CONDUIT_R, (12, 8, 6)[lod]), "hull")
            place(f"conduit{j}")
        if lod > 1:
            return
        # Struts round the chords at every node; diagonals zigzag up each face, two bays a unit.
        for i in range(3):
            a, b = chords[i], chords[(i + 1) % 3]
            unit(f"strut{i}", member((*a, 0.0), (*b, 0.0), hs.BRACE_R, 6), "steel")
            if lod == 0:
                unit(f"diag{i}a", member((*a, 0.0), (*b, bay), hs.BRACE_R, 6), "steel")
                unit(f"diag{i}b", member((*b, bay), (*a, 2 * bay), hs.BRACE_R, 6), "steel")
        for node in range(bays + 1):
            for i in range(3):
                if lod == 0 or node % 2 == 0:
                    place(f"strut{i}", node * bay)
                if lod == 0 and node % 2 == 0 and node < bays:
                    place(f"diag{i}a", node * bay)
                    place(f"diag{i}b", node * bay)
        # Clamps from the outer chords to the conduits.
        for j, x in enumerate(hs.CONDUITS if lod == 0 else ()):
            sx = 1.0 if x > 0 else -1.0
            x0, x1 = sorted((chords[0][0] * sx, x - sx * hs.CONDUIT_R))
            unit(f"arm{j}", box(x0, x1, cy - 0.12, cy + 0.12, -0.15, 0.15), "steel")
            outer, inner = tube(hs.CONDUIT_R + 0.14, hs.CONDUIT_R - 0.05, -0.2, 0.2, 12)
            self.units[f"band{j}"] = fb.Unit(f"band{j}", "frame", outer).cut(inner)
            for node in range(hs.CLAMP_EVERY // 2, bays, hs.CLAMP_EVERY):
                place(f"arm{j}", node * bay)
                for rot, foot, _ in frames:
                    self.placements.append((f"band{j}", rot, tuple(foot + rot @ np.array([x, cy, node * bay]))))


class Prop(fbr.Module):
    """One piece of furniture (hub_interior.PROPS): local x across it, its front toward -y, standing
    on z = 0 at its middle. Dimensions match the collision boxes there."""

    def b(self, key, x0, x1, y0, y1, z0, z1, mat, at=((0.0, 0.0, 0.0),)):
        return self.solid(key, box(x0, x1, y0, y1, z0, z1), points=at, mat=mat)

    def c(self, key, r, z0, z1, mat, segs=12, at=((0.0, 0.0, 0.0),)):
        return self.solid(key, f"cyl({f(r)}, {f(z1 - z0)}, segs={segs}, z0={f(z0)})", points=at, mat=mat)

    def turned(self, key, expr, mat, headings):
        self.units[key] = fb.Unit(key, mat, expr)
        for h in headings:
            self.placements.append((key, h, (0.0, 0.0, 0.0)))

    def bench(self):
        self.b("seat", -1.2, 1.2, -0.32, 0.18, 0.41, 0.47, "wood")
        self.b("back", -1.2, 1.2, 0.18, 0.26, 0.52, 0.95, "wood")
        sides = ((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0))
        self.b("leg", -0.03, 0.03, -0.28, 0.24, 0.0, 0.41, "steel", sides)
        self.b("post", -0.03, 0.03, 0.19, 0.25, 0.41, 0.95, "steel", sides)

    def vending(self):
        self.b("body", -0.5, 0.5, -0.36, 0.40, 0.0, 1.9, "accent")
        self.b("window", -0.44, 0.10, -0.372, -0.355, 0.62, 1.80, "lamp")      # what it sells, against the light
        self.b("shelf", -0.44, 0.10, -0.40, -0.36, -0.01, 0.01, "dark", [(0.0, 0.0, 0.62 + 0.236 * k) for k in range(6)])
        for q, mat in enumerate(("accent", "frame", "fabric", "plant", "wood")):
            self.b(f"goods{q}", -0.035, 0.035, -0.395, -0.365, 0.01, 0.15, mat,
                   [(-0.38 + 0.105 * k, 0.0, 0.62 + 0.236 * r) for r in range(5) for k in range(5) if (k + 2 * r) % 5 == q])
        self.b("keys", 0.16, 0.44, -0.39, -0.35, 0.95, 1.55, "dark")
        self.b("slot", -0.40, 0.10, -0.39, -0.35, 0.12, 0.42, "dark")

    def table(self):
        self.c("top", 0.4, 0.70, 0.75, "wood", 16)
        self.c("stem", 0.04, 0.02, 0.70, "steel", 8)
        self.c("foot", 0.24, 0.0, 0.02, "steel", 12)

    def chair(self):
        self.b("seat", -0.22, 0.22, -0.22, 0.20, 0.41, 0.46, "fabric")
        self.b("back", -0.21, 0.21, 0.17, 0.22, 0.46, 0.88, "fabric")
        self.b("leg", -0.015, 0.015, -0.015, 0.015, 0.0, 0.41, "steel",
               [(x, y, 0.0) for x in (-0.19, 0.19) for y in (-0.19, 0.19)])

    def counter(self):
        self.b("body", -2.0, 2.0, -0.35, 0.40, 0.0, 0.98, "wood")
        self.b("top", -2.0, 2.0, -0.42, 0.42, 0.98, 1.05, "paint")

    def desk(self):
        self.b("top", -0.8, 0.8, -0.4, 0.4, 0.70, 0.75, "paint")
        self.b("side", -0.02, 0.02, -0.38, 0.38, 0.0, 0.70, "steel", ((-0.78, 0.0, 0.0), (0.78, 0.0, 0.0)))
        self.b("modesty", -0.76, 0.76, 0.30, 0.33, 0.25, 0.70, "steel")
        self.tube("amber", 0.0, 0.0, 1.02, 0.40, 0.31, 0.38)
        self.b("foot", -0.15, 0.15, 0.08, 0.32, 0.75, 0.86, "dark")
        self.b("keyboard", -0.22, 0.22, -0.30, -0.12, 0.75, 0.785, "paint")
        self.b("keys", -0.20, 0.20, -0.285, -0.135, 0.785, 0.795, "dark")

    def office_chair(self):
        self.b("seat", -0.25, 0.25, -0.25, 0.22, 0.44, 0.52, "fabric")
        self.b("back", -0.23, 0.23, 0.20, 0.27, 0.58, 1.06, "fabric")
        self.b("spine", -0.03, 0.03, 0.22, 0.28, 0.48, 0.62, "dark")
        self.c("post", 0.03, 0.08, 0.44, "steel", 8)
        self.turned("leg", box(-0.30, 0.30, -0.025, 0.025, 0.03, 0.08), "dark", (0.0, 60.0, 120.0))

    def partition(self):
        self.b("panel", -0.8, 0.8, -0.03, 0.03, 0.0, 1.35, "fabric")
        self.b("rail", -0.8, 0.8, -0.035, 0.035, 1.35, 1.40, "steel")

    def console(self):
        self.b("base", -1.5, 1.5, -0.45, 0.50, 0.0, 0.76, "steel")
        self.b("desk", -1.5, 1.5, -0.50, 0.50, 0.76, 0.80, "dark")
        self.b("panel", -1.5, 1.5, 0.05, 0.50, 0.80, 1.10, "steel")
        # Lamps and switches, a row of each, and three tubes over them.
        for q, mat in enumerate(("dark", "frame", "accent", "lamp")):
            self.b(f"lights{q}", -0.025, 0.025, 0.035, 0.05, 0.98, 1.02, mat, [(-1.35 + 0.1 * k, 0.0, 0.0) for k in range(28) if (k * k + 3 * k) % 7 % 4 == q])
        self.b("switch", -0.008, 0.008, 0.015, 0.05, 0.88, 0.92, "paint", [(-1.35 + 0.1 * k, 0.0, 0.0) for k in range(28)])
        self.tube("amber", 0.0, 0.10, 1.36, 0.54, 0.40, 0.42, ((-0.95, 0.0, 0.0), (0.0, 0.0, 0.0), (0.95, 0.0, 0.0)))

    def display(self):
        """A bank of nine tubes in a rack, a metre by 0.72 to each: fs_hub tells them apart by that."""
        self.b("post", -0.04, 0.04, 0.0, 0.45, 0.0, 2.92, "steel", [(-1.5 + k, 0.0, 0.0) for k in range(4)])
        self.b("shelf", -1.54, 1.54, 0.0, 0.45, -0.02, 0.02, "steel", [(0.0, 0.0, 0.72 * k) for k in (1, 2, 3, 4)])
        self.b("foot", -0.10, 0.10, -0.30, 0.45, 0.0, 0.06, "steel", ((-1.5, 0.0, 0.0), (1.5, 0.0, 0.0)))
        for r in range(3):
            for k in (-1, 0, 1):
                self.tube("screen", float(k), 0.02, 0.72 * (r + 1.5), 0.72, 0.54, 0.42, key=f"bank{r}{k + 1}")

    def planter(self):
        self.b("pot", -0.5, 0.5, -0.5, 0.5, 0.0, 0.6, "wood")
        self.solid("leaves", "cone(0.42, 0.15, 0.6, segs=8, z0=0.6)", mat="plant")
        self.solid("top", "cone(0.36, 0.05, 0.55, segs=8, z0=1.15)", mat="plant")

    def wall(self):
        self.b("wall", -1.0, 1.0, -0.10, 0.10, 0.0, 3.0, "paint")
        self.b("skirting", -1.0, 1.0, -0.11, 0.11, 0.0, 0.12, "dark")

    def wall_door(self):
        self.b("jamb", -0.4, 0.4, -0.10, 0.10, 0.0, 3.0, "paint", ((-0.8, 0.0, 0.0), (0.8, 0.0, 0.0)))
        self.b("lintel", -0.6, 0.6, -0.10, 0.10, 2.30, 3.0, "paint")
        self.b("frame", -0.04, 0.04, -0.12, 0.12, 0.0, 2.30, "steel", ((-0.62, 0.0, 0.0), (0.62, 0.0, 0.0)))
        self.b("head", -0.66, 0.66, -0.12, 0.12, 2.26, 2.34, "steel")

    def glass_wall(self):
        self.b("pane", -0.97, 0.97, -0.02, 0.02, 0.10, 2.95, "glass")
        self.b("post", -1.0, -0.94, -0.05, 0.05, 0.0, 3.0, "steel")
        self.b("sill", -1.0, 1.0, -0.05, 0.05, 0.0, 0.10, "steel")
        self.b("head", -1.0, 1.0, -0.05, 0.05, 2.95, 3.0, "steel")

    def reception(self):
        self.b("body", -1.8, 1.8, -0.30, 0.35, 0.0, 1.0, "wood")
        self.b("top", -1.85, 1.85, -0.38, 0.38, 1.0, 1.08, "paint")
        self.b("band", -1.7, 1.7, -0.31, -0.30, 0.55, 0.70, "frame")
        self.tube("amber", 0.0, 0.0, 1.27, 0.40, 0.28, 0.32, ((0.0, 0.10, 0.0),), turn=180.0)

    def board(self):
        self.b("post", -0.075, 0.075, -0.10, 0.10, 0.0, 3.2, "steel", ((-1.565, 0.0, 0.0), (1.565, 0.0, 0.0)))
        self.b("panel", -1.5, 1.5, -hi.BOARD_T, hi.BOARD_T, 2.0, 3.2, "dark")
        self.hood(1.5, hi.BOARD_T, 3.2)

    def tube(self, mat, x, y, z, w, h, deep, at=((0.0, 0.0, 0.0),), turn=0.0, key="tube"):
        """A monitor (forma_tubes), the middle of its glass at (x, y, z), facing -y, or turned from it."""
        for name, expr, slot in tubes.parts(w, h, deep, 0, (x, y, z)):
            k = f"{key}_{name}"
            self.units[k] = fb.Unit(k, dict(case="paint", dark="dark", glass=mat)[slot], expr)
            for p in at:
                self.placements.append((k, turn, p))

    def hood(self, half, deep, top, sides=(-1, 1)):
        """Over a board: a steel lip, and the lamp under it that lights the cards."""
        lo, hi_ = (-deep - 0.15 if -1 in sides else -deep), (deep + 0.15 if 1 in sides else deep)
        self.b("hood", -half - 0.04, half + 0.04, lo, hi_, top - 0.01, top + 0.05, "steel")
        for s in sides:
            self.b(f"strip{(s + 1) // 2}", -half + 0.05, half - 0.05, *sorted((s * (deep + 0.07), s * (deep + 0.13))), top - 0.04, top - 0.01, "lamp")

    # The game's cards and wheels go on these (hub_interior.SCREENS).
    def departures(self):
        self.b("post", -0.10, 0.10, -0.12, 0.12, 0.0, 3.55, "steel", ((-2.35, 0.0, 0.0), (2.35, 0.0, 0.0)))
        self.b("foot", -0.16, 0.16, -0.45, 0.45, 0.0, 0.06, "steel", ((-2.35, 0.0, 0.0), (2.35, 0.0, 0.0)))
        self.b("panel", -2.30, 2.30, -hi.DEPARTURES_T, hi.DEPARTURES_T, 1.25, 3.55, "dark")
        self.b("lip", -2.34, 2.34, -hi.DEPARTURES_T - 0.025, hi.DEPARTURES_T + 0.025, 1.21, 1.27, "steel")
        self.hood(2.30, hi.DEPARTURES_T, 3.55)

    def door_sign(self):
        self.b("panel", -1.75, 1.75, -hi.SIGN_T, 0.05, 3.30, 4.10, "dark")
        self.hood(1.75, hi.SIGN_T, 4.10, (-1,))
        self.b("arm", -0.05, 0.05, 0.04, 0.13, 3.40, 4.00, "steel", ((-1.3, 0.0, 0.0), (1.3, 0.0, 0.0)))

    def gate_sign(self):
        self.b("panel", -1.45, 1.45, -hi.SIGN_T, 0.05, 2.92, 3.52, "dark")
        self.hood(1.45, hi.SIGN_T, 3.52, (-1,))
        self.b("arm", -0.05, 0.05, 0.04, 0.20, 3.45, 3.51, "steel", ((-1.2, 0.0, 0.0), (1.2, 0.0, 0.0)))

    def cabinet(self):
        self.b("body", -0.6, 0.6, -0.25, 0.25, 0.0, 1.9, "plate")
        self.b("split", -0.005, 0.005, -0.255, -0.25, 0.05, 1.85, "dark")
        self.b("handle", -0.015, 0.015, -0.28, -0.25, 0.85, 1.05, "steel", ((-0.06, 0.0, 0.0), (0.06, 0.0, 0.0)))

    def gate(self):
        self.b("body", -0.6, 0.6, -0.30, 0.30, 0.0, 1.0, "paint")
        self.b("top", -0.62, 0.62, -0.32, 0.32, 1.0, 1.06, "dark")
        self.tube("screen", 0.0, -0.12, 1.25, 0.38, 0.28, 0.36)


def main():
    tool = "tools/forma_hub.py"
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description=tool)
    ap.add_argument("--out", default=os.path.join(here, "..", "assets", "models", "hub"))
    ap.add_argument("--types", default="", help="comma-separated: parts, or `props` (default: all)")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4) * 3 // 8))
    ap.add_argument("--forma", default=shutil.which("forma") or "forma")
    a = ap.parse_args()
    jobs = max(1, min(a.jobs, (os.cpu_count() or 4) * 3 // 4))
    want = [t for t in a.types.split(",") if t] or PARTS + BAY_PARTS + LAST_PARTS + GALLERY_PARTS + FERRY_PARTS + ["props"]
    out = os.path.abspath(a.out)
    os.makedirs(out, exist_ok=True)
    index_path = os.path.join(out, "index.json")
    old, props = {}, {}
    if os.path.exists(index_path):
        doc = json.load(open(index_path))
        old = {e["name"]: e for e in doc["modules"]}
        props = {e["name"]: e for e in doc.get("props", [])}
    fbr.LODS = 4
    for ti, name in enumerate(PARTS):
        if name in want:
            t0 = time.time()
            old[name] = fbr.build(ti, name, out, a.forma, jobs, Hub, {}, tool)
            print(f"{name:9s} {' / '.join(str(l['triangles']) for l in old[name]['lods'])} triangles, "
                  f"{time.time() - t0:.1f} s")
    for ti, name in enumerate(LAST_PARTS):
        if name in want:
            t0 = time.time()
            old[name] = fbr.build(len(PARTS) + len(BAY_PARTS) + ti, name, out, a.forma, jobs, Hub, {}, tool)
            print(f"{name:9s} {' / '.join(str(l['triangles']) for l in old[name]['lods'])} triangles, "
                  f"{time.time() - t0:.1f} s")
    # The bays' and the berths' moving parts are drawn only near (the hub's LOD0 and 1): two LODs.
    fbr.LODS = 2
    moved = {n: len(PARTS) + k for k, n in enumerate(BAY_PARTS)}
    moved |= {n: len(PARTS) + len(BAY_PARTS) + len(LAST_PARTS) + k for k, n in enumerate(GALLERY_PARTS + FERRY_PARTS)}
    for name, number in moved.items():
        if name in want:
            t0 = time.time()
            old[name] = fbr.build(number, name, out, a.forma, jobs, Hub, {}, tool)
            print(f"{name:9s} {' / '.join(str(l['triangles']) for l in old[name]['lods'])} triangles, "
                  f"{time.time() - t0:.1f} s")
    if "props" in want:
        # The furniture is drawn only near (the hub's LOD0), so it has the one LOD.
        fbr.LODS = 1
        t0 = time.time()
        folder = os.path.join(out, "props")
        shutil.rmtree(folder, ignore_errors=True)
        props = {}
        for ti, name in enumerate(hi.PROP_NAMES):
            e = fbr.build(ti, name, folder, a.forma, jobs, Prop, {}, tool)
            for lod in e["lods"]:
                lod["glb"] = "props/" + lod["glb"]
            props[name] = e
        print(f"props     {sum(e['lods'][0]['triangles'] for e in props.values())} triangles in "
              f"{len(props)} props, {time.time() - t0:.1f} s")
    missing = [n for n in PARTS + BAY_PARTS + LAST_PARTS + GALLERY_PARTS + FERRY_PARTS if n not in old] + [n for n in hi.PROP_NAMES if n not in props]
    if missing:
        sys.exit(f"no model yet for {', '.join(missing)}; run without --types")
    doc = dict(version=1, generator=tool,
               note="The hub at the north apex (shell, drum, spar) and the Heat Works at the south (works, spar), "
                    "modelled in Forma from tools/hub_shapes.py. The props are the drums' furniture, laid out "
                    "by interior.json.",
               axes="glTF Y-up; hub-local (x, y across the axis, z along it from the apex inward) "
                    "= (x, -z, y) of glTF; a prop's local (x across, y back, z up) likewise",
               materials=[dict(name=n, color=list(c), roughness=r) for n, c, r in MATERIALS],
               lod_bands=LOD_BANDS, modules=[old[n] for n in PARTS + BAY_PARTS + LAST_PARTS + GALLERY_PARTS + FERRY_PARTS],
               props=[props[n] for n in hi.PROP_NAMES])
    with open(index_path + ".tmp", "w") as fh:
        json.dump(doc, fh, indent=1)
    os.replace(index_path + ".tmp", index_path)
    print(f"wrote {hi.write(out)}")


if __name__ == "__main__":
    main()
