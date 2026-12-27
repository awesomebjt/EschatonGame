"""
ferry.py  --  the ferry between the two cylinders: model, collision boxes, the door (docs/decisions/0052-the-ferry.md).

    python3 ferry.py [--out ../assets/models/ferry] [--jobs 6]     (needs the `forma` CLI; seconds)

A blunt pressure hull, 14 m long and 4 m across, that goes between the hubs outside. In the north hub's bay it runs on
two rails round the lining (hub_shapes.FERRY_*), on shoes under its flat belly, which turn it with the drum; its nose
then meets a doorway in the steel wall, and its door slides aside. So unlike the passenger craft's its door is no ramp,
its floor is level with the drum's, and its windows are small: there is mostly space outside them. Nobody flies it.

Craft-local axes, metres, as the passenger craft's (tools/craft.py): x to its right, y forward (its nose), z up from the
soles of its shoes; the origin between them in its middle. Its index is of the same kind too (src/world/craft_shape.h),
but that its door has a `slide` in place of an angle.
"""

import argparse
import json
import os
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import craft  # noqa: E402
import forma_bridges as fbr  # noqa: E402
import forma_buildings as fb  # noqa: E402
import hub_shapes as hs  # noqa: E402
from forma_bridges import box, upright  # noqa: E402

LENGTH, WIDTH, HEIGHT = hs.FERRY
W = WIDTH / 2
FACE, TAIL = LENGTH / 2, -LENGTH / 2
FLOOR = hs.FERRY_FLOOR
BELLY = 0.30                        # the hull's underside over the soles
CEILING = 2.95
SHELL = 0.14
CHAMFER = 0.75                      # the hull's upper edges, cut off; the lower ones less
CABIN_Y = (-5.6, FACE - 0.30)       # the inside; behind it the machinery
AISLE = 0.45
SEAT = (AISLE, 1.55)
ROW = 0.95
ROWS = [round(-4.8 + ROW * k, 3) for k in range(9)]     # facing forward; room to stand from the last to the door
VESTIBULE = ROWS[-1] + 0.4
DOOR_HALF, DOOR_TOP, DOOR_T = 0.75, FLOOR + 2.15, 0.08
DOOR_TIME = 2.5
DOOR_SLIDE = 2 * DOOR_HALF - 0.35   # as far as the hull's side leaves room for it inside the face: the rest stands in
WINDOW = (0.36, FLOOR + 1.27)       # a porthole: its radius, and its middle, at a sitter's eyes
WINDOWS = [y + 0.30 for y in ROWS]  # which are that far before the seat's middle
SHOES = [(sx * 1.35, y) for y in hs.FERRY_RAILS for sx in (-1.0, 1.0)]
POCKET = (0.17, 0.07, FLOOR + 0.52, FLOOR + 0.74)       # on a seat's back, before whoever sits behind: half its width, how deep, z
POUCH_Z = FLOOR + 0.79              # the middles of the two pouches that stand in it, half out
ACCENT = [(0.62, 0.12, 0.10)] * 4   # the Exit's red
LOD_BANDS = [40.0, 150.0, 600.0]


def porthole(r, x0, x1, n):
    """A disc through a side wall, its middle where a window's is."""
    return f"cyl({r:.4f}, {x1 - x0:.4f}, segs={n}, axis=x, at=({(x0 + x1) / 2:.4f}, 0, {WINDOW[1]:.4f}))"


def section(t=0.0):
    """The hull's cross-section (x, z), t inside it: flat below and at the sides, its upper edges cut off."""
    w, z0, z1, c, b = W - t, BELLY + t, HEIGHT - t, CHAMFER - 0.4 * t, 0.35 - 0.2 * t
    return [(-w + b, z0), (w - b, z0), (w, z0 + b), (w, z1 - c), (w - c, z1), (-w + c, z1), (-w, z1 - c), (-w, z0 + b)]


class Ferry(fbr.Module):
    def body(self):
        lod = self.lod
        hull = self.solid("hull", upright(section(), TAIL + 0.6, FACE), mat="body")
        aft = [(x * 0.8, BELLY + 0.35 + (z - BELLY) * 0.8) for x, z in section()]
        self.solid("aft", upright(aft, TAIL, TAIL + 0.62), mat="skirt")
        band = self.solid("band", upright([(x * 1.006, z) for x, z in section()], TAIL + 0.7, FACE - 0.5), mat="accent")
        band.cut(box(-9, 9, -9, 9, FLOOR + 0.48, 9)).cut(box(-9, 9, -9, 9, -1, FLOOR + 0.28)).cut(upright(section(0.02), -9, 9))
        at = [(0.0, y, 0.0) for y in WINDOWS]
        r, mid = WINDOW
        if lod < 2:
            doorway = box(-DOOR_HALF, DOOR_HALF, FACE - 1.0, FACE + 1.0, FLOOR, DOOR_TOP)
            hull.cut(upright(section(SHELL), CABIN_Y[0], CABIN_Y[1])).cut(doorway)
            hull.cut(porthole(r, -W - 1, W + 1, 28 if lod == 0 else 14), at=at)
            for sx, k in ((-1.0, "l"), (1.0, "r")):
                a, b = sorted((sx * (W - 0.05), sx * (W - 0.09)))
                self.solid(f"window_{k}", porthole(r + 0.03, a, b, 28 if lod == 0 else 14), at, mat="glass")
                if lod == 0:
                    a, b = sorted((sx * (W - 0.02), sx * (W + 0.025)))
                    self.solid(f"surround_{k}", porthole(r + 0.08, a, b, 28), at, mat="metal").cut(porthole(r - 0.006, -9, 9, 28))
                    a, b = sorted((sx * (W - 0.10), sx * (W - SHELL - 0.02)))      # the hole's lining and its rim
                    self.solid(f"rim_{k}", porthole(r + 0.05, a, b, 28), at, mat="liner").cut(porthole(r - 0.012, -9, 9, 28))
            # The collar round the doorway, that meets the wall's.
            self.solid("collar", box(-DOOR_HALF - 0.16, DOOR_HALF + 0.16, FACE - 0.02, FACE + 0.04, FLOOR - 0.12, DOOR_TOP + 0.16),
                       mat="rubber").cut(doorway)
            self.interior()
        else:
            for sx, k in ((-1.0, "l"), (1.0, "r")):
                a, b = sorted((sx * (W - 0.05), sx * (W + 0.01)))
                self.solid(f"window_{k}", porthole(r, a, b, 8), at if lod < 3 else at[::2], mat="window")
        shoes = [(x, y, 0.0) for x, y in SHOES]
        self.solid("shoe", box(-0.32, 0.32, -0.42, 0.42, 0.0, 0.16), shoes, mat="dark")
        self.solid("post", box(-0.18, 0.18, -0.26, 0.26, 0.14, BELLY + 0.05), shoes, mat="metal")
        if lod < 3:
            self.solid("head_lamp", box(-0.35, 0.35, FACE - 0.03, FACE + 0.05, 3.45, 3.58), mat="headlamp")
            jets = [(sx * (W - 0.02), y, 0.0) for sx in (-1.0, 1.0) for y in (-5.9, 5.9)]
            self.solid("jet", box(-0.05, 0.05, -0.16, 0.16, 2.9, 3.2), jets, mat="dark")
            self.solid("tail_lamp", box(-0.2, 0.2, TAIL - 0.03, TAIL + 0.05, 2.0, 2.2), mat="headlamp")

    def interior(self):
        y0, y1 = CABIN_Y
        iw = W - SHELL
        self.solid("floor", box(-iw - 0.02, iw + 0.02, y0 - 0.02, FACE - 0.02, FLOOR - 0.16, FLOOR), mat="floor")
        self.solid("ceiling", box(-iw + 0.35, iw - 0.35, y0, y1, CEILING, CEILING + 0.05), mat="liner")
        self.solid("bulkhead", box(-iw, iw, y0 - 0.02, y0 + 0.03, FLOOR, 3.8), mat="liner")
        self.solid("lamps", box(-0.18, 0.18, y0 + 0.4, y1 - 0.4, CEILING - 0.03, CEILING + 0.01), mat="lamp")
        for sx in (-1.0, 1.0):
            k = "r" if sx > 0 else "l"
            at = [(0.0, y, 0.0) for y in ROWS]
            x0, x1 = sorted((sx * SEAT[0], sx * SEAT[1]))
            self.solid(f"cushion{k}", box(x0, x1, -0.24, 0.24, FLOOR + 0.32, FLOOR + 0.45), at, mat="seat")
            self.solid(f"seatback{k}", box(x0, x1, -0.36, -0.24, FLOOR + 0.35, FLOOR + 1.18), at, mat="seat")
            if self.lod < 2:
                w, deep, z0, z1 = POCKET
                pockets = [(x, y - 0.36, 0.0) for y in ROWS[1:] for x in seat_x(sx)]
                self.solid(f"pocket{k}", box(-w, w, -deep, 0.02, z0, z1), pockets, mat="accent").cut(
                    box(-w + 0.012, w - 0.012, -deep + 0.012, -0.004, z0 + 0.02, z1 + 1))
            a0, a1 = sorted((sx * (SEAT[0] + 0.1), sx * (SEAT[1] - 0.1)))
            self.solid(f"pedestal{k}", box(a0, a1, -0.2, 0.15, FLOOR - 0.01, FLOOR + 0.33), at, mat="metal")
            # A wainscot below the windows and a rail over them, where there is anything to hold in no weight at all.
            b0, b1 = sorted((sx * (iw - 0.10), sx * iw))
            self.solid(f"wainscot{k}", box(b0, b1, y0, y1, FLOOR, WINDOW[1] - WINDOW[0] - 0.12), mat="liner")
            if self.lod == 0:
                r0, r1 = sorted((sx * 1.50, sx * 1.56))
                self.solid(f"rail{k}", box(r0, r1, y0 + 0.2, y1 - 0.2, FLOOR + 1.90, FLOOR + 1.96), mat="yellow")
                h0, h1 = sorted((sx * (SEAT[0] - 0.02), sx * (SEAT[0] + 0.04)))
                self.solid(f"grab{k}", box(h0, h1, -0.33, -0.29, FLOOR + 1.18, FLOOR + 1.26), at, mat="metal")

    def door(self):
        """Shut, just inside the face; it slides to the right."""
        x0, y0, z0, x1, y1, z1 = door_box()
        leaf = self.solid("leaf", box(x0, x1, y0, y1, z0, z1), mat="body")
        wz = (FLOOR + 1.15, FLOOR + 1.75)
        leaf.cut(box(-0.3, 0.3, y0 - 1, y1 + 1, *wz))
        self.solid("pane", box(-0.32, 0.32, (y0 + y1) / 2 - 0.01, (y0 + y1) / 2 + 0.01, wz[0] - 0.02, wz[1] + 0.02),
                   mat="glass" if self.lod < 3 else "window")
        if self.lod < 2:
            self.solid("kick", box(x0, x1, y0 - 0.01, y0 + 0.02, z0, z0 + 0.25), mat="metal")
            self.solid("edge", box(x0, x0 + 0.05, y0 - 0.01, y1 + 0.005, z0, z1), mat="yellow")


def seat_x(sx):
    return [sx * (SEAT[0] + (SEAT[1] - SEAT[0]) * q) for q in (0.25, 0.75)]


def seats():
    return [[round(x, 4), y, round(FLOOR + 0.45, 4), 0.0, 1.0] for y in ROWS for sx in (-1.0, 1.0) for x in seat_x(sx)]


def pouches():
    """(whose seat, 1 for food, x, y, z of its middle) of what is in the pockets: something to drink and something to eat."""
    out = []
    for k, (x, y, *_) in enumerate(seats()):
        if y < ROWS[-1]:
            back = y + ROW - 0.36 - 0.5 * POCKET[1]
            out += [[k, food, round(x + side * 0.08, 4), round(back, 4), round(POUCH_Z, 4)] for food, side in ((0, -1), (1, 1))]
    return out


def door_box():
    return (-DOOR_HALF - 0.04, CABIN_Y[1] + 0.06, FLOOR + 0.005, DOOR_HALF + 0.04, CABIN_Y[1] + 0.06 + DOOR_T, DOOR_TOP + 0.04)


def hull_boxes():
    """What someone in the lounge's doorway walks into: the hull, open down the aisle."""
    y0 = CABIN_Y[0]
    return [(-W, y0, BELLY, W, FACE, FLOOR), (DOOR_HALF, y0, FLOOR, W, FACE, HEIGHT), (-W, y0, FLOOR, -DOOR_HALF, FACE, HEIGHT),
            (-DOOR_HALF, y0, DOOR_TOP, DOOR_HALF, FACE, HEIGHT), (-W, TAIL, BELLY, W, y0, HEIGHT)]


def cabin_boxes():
    y0, y1 = CABIN_Y
    iw = W - SHELL
    out = [(-iw, y0, FLOOR - 0.3, iw, FACE + 0.1, FLOOR), (-iw, y0, CEILING, iw, FACE, CEILING + 0.3), (-W, y0 - 0.2, FLOOR, W, y0, CEILING),
           (-W, y1, FLOOR, -DOOR_HALF, FACE, CEILING), (DOOR_HALF, y1, FLOOR, W, FACE, CEILING),
           (-DOOR_HALF, y1, DOOR_TOP, DOOR_HALF, FACE, CEILING)]
    for sx in (-1.0, 1.0):
        a, b = sorted((sx * (iw - 0.1), sx * (W + 0.2)))
        out.append((a, y0, FLOOR, b, y1, CEILING))
        s0, s1 = sorted((sx * SEAT[0], sx * SEAT[1]))
        for y in ROWS:
            out.append((s0, y - 0.24, FLOOR, s1, y + 0.24, FLOOR + 0.45))
            out.append((s0, y - 0.36, FLOOR, s1, y - 0.24, FLOOR + 1.18))
    return out


def check():
    """Through the hatch and the lock with room to spare, and its doorway no wider than the wall's."""
    corner = max((x * x + (z - hs.FERRY_MIDDLE) ** 2) ** 0.5 for x, z in section() + [(1.67, 0.0)])
    assert corner < hs.HATCH_R - 1.5, corner
    assert 2 * DOOR_HALF <= hs.FERRY_GATE[0] and DOOR_TOP - FLOOR <= hs.FERRY_GATE[1]
    assert hs.FERRY_REST < hs.SHELL_R - hs.SHELL_T, "the rails stand on the lining"
    # The hull's flat belly, over a lining that curves: its edges come nearest.
    sag = hs.FERRY_REST - (hs.FERRY_REST ** 2 - W ** 2) ** 0.5
    assert BELLY - sag > 0.15, sag
    return corner


def write(out, forma, jobs):
    corner = check()
    fb.MATERIALS = craft.MATERIALS
    fb.MAT_INDEX = {name: i for i, (name, _, _) in enumerate(craft.MATERIALS)}
    fbr.LODS = 4
    parts = []
    for ti, name in enumerate(("body", "door")):
        t0 = time.time()
        e = fbr.build(ti, name, out, forma, jobs, Ferry, {}, "tools/ferry.py")
        parts.append(e)
        print(f"  {name:5s} {' / '.join(str(l['triangles']) for l in e['lods'])} triangles, {time.time() - t0:.1f} s")
    y0, y1 = CABIN_Y

    def rounded(boxes):
        return [[round(v, 4) for v in b] for b in boxes]
    index = dict(
        version=1, generator="tools/ferry.py",
        note="The ferry between the cylinders, modelled in Forma; craft-local x right, y forward, z up from its soles.",
        axes="glTF Y-up; craft-local (x, y, z) = (x, -z, y) of glTF",
        lod_bands=LOD_BANDS, materials=[dict(name=n, color=list(c)) for n, c, _ in craft.MATERIALS], accents=ACCENT,
        length=LENGTH, span=WIDTH, height=HEIGHT, middle=hs.FERRY_MIDDLE, floor=FLOOR, ceiling=CEILING,
        cabin=[-1.7, y0, FLOOR - 0.25, 1.7, FACE - 0.02, CEILING],
        aisle=[0.0, round((VESTIBULE + y1) / 2, 3), FLOOR],
        door=dict(hinge=[0.0, 0.0], open=0.0, slide=DOOR_SLIDE, time=DOOR_TIME, box=[round(v, 4) for v in door_box()]),
        hull=rounded(hull_boxes()), boxes=rounded(cabin_boxes()),
        seats=seats(), pouches=pouches(),
        lights=[], parts=parts)
    with open(os.path.join(out, "index.json"), "w") as fh:
        json.dump(index, fh, indent=1)
    print(f"  {corner:.2f} m from its middle to its farthest edge, in a hatch of {hs.HATCH_R:.0f}; {4 * len(ROWS)} seats")


if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description="tools/ferry.py")
    ap.add_argument("--out", default=os.path.join(here, "..", "assets", "models", "ferry"))
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4) * 3 // 8))
    ap.add_argument("--forma", default=shutil.which("forma") or "forma")
    a = ap.parse_args()
    path = os.path.normpath(a.out)
    os.makedirs(path, exist_ok=True)
    write(path, a.forma, max(1, min(a.jobs, (os.cpu_count() or 4) * 3 // 4)))
