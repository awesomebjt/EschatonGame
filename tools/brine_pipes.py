"""
brine_pipes.py  --  the big pipes of the habitat's cooling that show: down the struts that hold the light
column, along each hub's shell and out over the dome, down behind the mountains (docs/CLIMATE.md).

    python3 brine_pipes.py [--world ../world] [--report]

writes world/pipes.bin and the manifest's hubs block, but for the craft's flights; export_chunks.py calls write() with the hubs.

At the north end the cold brine comes out of the column's cap: six pipes ride the outside of each strut
in two layers, spread into one row along the hub's shell, widen, turn out onto the dome and run down it
round to their strip, fanning out from the hub to the strip's width before they pass under the mountains.
At the south end are the Heat Works, the ring's exchangers (hub_shapes.WORKS_*, docs/decisions/0032). The
warm brine comes up the dome the same way into a ring main round their frame, and goes from it to every
stack of plates; the cold is gathered in another further in, and climbs the struts to the cap; and with it,
outermost, goes the pair of the lamp's own hot loop, through a ring each and past the stacks to the wall.

Everything is laid out for one strut, the first (hub_shapes.TRUSS_AT), in the hub's frame (world/hub.h);
the others are the same turned by a third, since the strips lie alike to the struts. Within that a place
is (rho, u, z): distance from the axis, metres round it from the strut's middle, and in from the apex.
"""

import argparse
import json
import math
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hub_shapes as hs  # noqa: E402
import paris_city as pc  # noqa: E402

R = hs.R

# Outside radii: the bore (docs/CLIMATE.md) and ~15 cm of insulation and jacket.
STRUT_R = 1.75                      # 3.2 m bore, 10 m/s
DOME_R = 2.45                       # 4.5 m, 5 m/s
HOT_R = 1.20                        # the lamp's loop, 2.1 m
STRUT_PITCH = 3.8
ROWS = (3.9, 7.7)                   # the two layers' middles, out from the truss's middle line: the
                                    # first clears the collar the truss stands on
HOT_ROW, HOT_U = 11.0, 1.5
DOME_PITCH = 5.6                    # in the row, on the shell and by the hub
SHELL_RHO = 57.0                    # the row's middles along the shell
SPREAD_Z = (133.0, 97.0)            # over this the two layers draw apart sideways ...
SETTLE_Z = (112.0, 76.0)            # ... then come down into one row, against the shell
WIDEN_Z = (70.0, 60.0)
FEED_R, HOT_LINE_R = 1.1, 1.2       # the south: from a ring main to a stack; the hot loop's lines to the wall
HOT_OUT_U = 21.0
ELBOW = 9.0                         # the bend from the shell onto the dome

SADDLE = 1.6                        # room under a pipe on the dome
SADDLE_EVERY = 30.0
FAN_FROM = 500.0                    # arc from the pole: a tight row up to here, then drawing apart
FAN_PITCH = 333.0                   # to six across a strip 2 km wide
TURN = (250.0, 4900.0)              # and between these the bundle turns round to its strip
END_ALT = 25.0                      # they stop at this height over the floor, inside the mountains

COLD, WARM, HOT, STEEL, CONCRETE = range(5)
KINDS = [
    dict(name="cold", color=[0.27, 0.42, 0.53]),       # painted by what they carry
    dict(name="warm", color=[0.62, 0.36, 0.20]),
    dict(name="hot", color=[0.52, 0.11, 0.08]),
    dict(name="steel", color=[0.36, 0.38, 0.41]),
    dict(name="concrete", color=[0.60, 0.59, 0.57]),
]

SLOPE = (hs.TRUSS_HEAD[0] - hs.TRUSS_FOOT[0]) / (hs.TRUSS_HEAD[1] - hs.TRUSS_FOOT[1])
LEAN = math.hypot(1.0, SLOPE)


def smooth(t):
    t = min(max(t, 0.0), 1.0)
    return t * t * (3.0 - 2.0 * t)


def ramp(z, span):
    return smooth((z - span[0]) / (span[1] - span[0]))


def line_rho(off, z):
    """A line `off` metres outside the truss's middle line, at z."""
    return hs.TRUSS_FOOT[0] + off * LEAN + SLOPE * (z - hs.TRUSS_FOOT[1])


def fillet(points, radii):
    """A polyline with its inner corners rounded, in steps of ~7 degrees."""
    pts = [np.array(p, dtype=float) for p in points]
    out = [pts[0]]
    for a, b, c, r in zip(pts, pts[1:], pts[2:], radii):
        d0, d1 = (a - b) / np.linalg.norm(a - b), (c - b) / np.linalg.norm(c - b)
        half = 0.5 * math.acos(float(np.clip(d0 @ d1, -1.0, 1.0)))
        t = r / math.tan(half)
        mid = b + (d0 + d1) / np.linalg.norm(d0 + d1) * (r / math.sin(half))
        e0, e1 = b + d0 * t - mid, b + d1 * t - mid
        turn = math.pi - 2.0 * half
        n = max(2, math.ceil(math.degrees(turn) / 7.0))
        for k in range(n + 1):
            w = k / n
            out.append(mid + (e0 * math.sin((1 - w) * turn) + e1 * math.sin(w * turn)) / math.sin(turn))
    out.append(pts[-1])
    return [tuple(p) for p in out]


def dome_at(s, height):
    """(rho, z) `height` over the dome at an arc s from its pole."""
    psi = s / R
    return (R - height) * math.sin(psi), R - (R - height) * math.cos(psi)


END_S = R * math.asin((R - END_ALT) / R)      # the arc from the pole to that height over the floor


def strut_pipe(x, off, r, in_z, bend):
    """From inside the column's cap down the strut to where it runs along the shell. in_z None: straight into
    the cap's face; else past its edge and in through its side there."""
    foot = (line_rho(off, 140.0), x, 140.0)
    if in_z is None:
        head = [(line_rho(off, 506.0), x, 506.0)]
        radii = [40.0]
    else:
        head = [(28.0, x, in_z), (line_rho(off, in_z), x, in_z)]
        radii = [bend, 40.0]
    return [p + (r,) for p in fillet(head + [foot, (foot[0], x, 134.0)], radii)]


def bundle_index():
    """The six on a strut, as (x, layer), in the order they lie in the row: the outer layer's outermost
    outermost."""
    p = STRUT_PITCH
    return [(-p, 1), (-p, 0), (0.0, 0), (0.0, 1), (p, 0), (p, 1)]


def row_u(k, pitch):
    return (k - 2.5) * pitch


def shell_run(k, x, layer, z1):
    """From the strut's foot down the shell to z1: apart, then down into the row."""
    out = []
    top = line_rho(ROWS[layer], 140.0)
    n = round((134.0 - z1) / 2.0)
    for i in range(1, n + 1):
        z = 134.0 + (z1 - 134.0) * i / n
        a, b = ramp(z, SPREAD_Z), ramp(z, SETTLE_Z)
        out.append((top + (SHELL_RHO - top) * b, x + (row_u(k, DOME_PITCH) - x) * a, z, STRUT_R))
    return out


def dome_run(k, turn):
    """Down the dome from the elbow at the shell's foot to under the mountains."""
    h = DOME_R + SADDLE
    s0 = SHELL_RHO + ELBOW + 1.0
    out = []
    s = s0
    while True:
        s = min(s, END_S)
        rho, z = dome_at(s, h)
        fan = max(0.0, (s - FAN_FROM) / (END_S - FAN_FROM))
        u = row_u(k, DOME_PITCH + (FAN_PITCH - DOME_PITCH) * fan ** 1.8)
        out.append((rho, u + turn * smooth((s - TURN[0]) / (TURN[1] - TURN[0])) * rho, z, DOME_R))
        if s >= END_S:
            return out
        s += 12.0 if s < 200.0 else 30.0 if s < 900.0 else 45.0


def foot_elbow(u, z_from):
    """From (SHELL_RHO, z_from) down the shell and round onto the dome."""
    z_dome = dome_at(SHELL_RHO, DOME_R + SADDLE)[1]
    s1 = SHELL_RHO + ELBOW + 1.0
    rho1, z1 = dome_at(s1, DOME_R + SADDLE)
    return [p + (DOME_R,) for p in fillet([(SHELL_RHO, u, z_from), (SHELL_RHO, u, z_dome), (rho1, u, z1)], [ELBOW])][:-1]


def into_main(rho, u, z_from, main, r, bend):
    """Along the frame from z_from, then in to a ring main's middle, with a collar round the hole."""
    m_rho, m_z, m_r = main
    path = [p + (r,) for p in fillet([(rho, u, z_from), (rho, u, m_z), (m_rho + 0.6 * m_r, u, m_z)], [bend])]
    return path + [(m_rho + 0.55 * m_r, u, m_z, r)]


def ring_main(main):
    """A third of a ring main: from halfway to the strut before to halfway to the next."""
    rho, z, r = main
    return [(rho, rho * math.radians(d), z, r) for d in range(-60, 61, 3)]


def works_pipes():
    """The Heat Works' own, a third of them: the ring mains, a feeder from the warm one to every stack of
    plates and one back to the cold, and the hot loop's lines past the stacks to the wall at the apex."""
    out = [(WARM, ring_main(hs.WARM_HEADER)), (COLD, ring_main(hs.COLD_HEADER))]
    out += [(HOT, ring_main(m)) for m in hs.HOT_HEADERS]
    each = 360.0 / hs.WORKS_BANKS
    per = hs.WORKS_BANKS // hs.TRUSSES
    first = math.ceil((-60.0 + hs.TRUSS_AT) / each + 1e-6)
    r1 = hs.BANK_R[1] + 0.8
    for k in range(first, first + per):
        a = math.radians(each * k - hs.TRUSS_AT)
        for kind, (rho, z, _) in ((WARM, hs.WARM_HEADER), (COLD, hs.COLD_HEADER)):
            steps = [r1 + (rho - r1) * i / 4 for i in range(5)]
            path = [(q, q * a, z, FEED_R) for q in steps]
            out.append((kind, path[::-1] if kind == WARM else path))
    for back, ((rho, z, _), deg) in enumerate(zip(hs.HOT_HEADERS, (-45.0 + 2.8, 45.0 - 2.8))):
        a = math.radians(deg)
        line = 42.0
        path = [(q * 1.0, q * a, zz) for q, _, zz in fillet([(rho, 0.0, z), (line, 0.0, z), (line, 0.0, 0.5)], [3.0])]
        path = [q + (HOT_LINE_R,) for q in path]
        out.append((HOT, path[::-1] if back else path))
    return out


def pipes(north, turn):
    """[(kind, [(rho, u, z, r), ...])], each the way it flows. One of the hot pair goes each way."""
    out = []
    for k, (x, layer) in enumerate(bundle_index()):
        path = strut_pipe(x, ROWS[layer], STRUT_R, None if layer == 0 else 512.1, 4.5)
        u = row_u(k, DOME_PITCH)
        if north:
            path += shell_run(k, x, layer, 72.0)
            path += [(SHELL_RHO, u, WIDEN_Z[0], STRUT_R), (SHELL_RHO, u, WIDEN_Z[1], DOME_R)]
            path += foot_elbow(u, 40.0) + dome_run(k, turn)
            out.append((COLD, path))
        else:
            path += shell_run(k, x, layer, 74.0)
            path += into_main(SHELL_RHO, u, 73.0, hs.COLD_HEADER, STRUT_R, 3.0)
            out.append((COLD, path[::-1]))
            path = into_main(SHELL_RHO, u, 30.0, hs.WARM_HEADER, DOME_R, 2.8)
            out.append((WARM, (path[::-1] + foot_elbow(u, 28.0) + dome_run(k, turn))[::-1]))
    if not north:
        out += works_pipes()
        for side in (-1.0, 1.0):
            path = strut_pipe(side * HOT_U, HOT_ROW, HOT_R, 516.5, 3.0)
            rho = path[-1][0]
            for i in range(1, 26):
                z = 134.0 - 2.0 * i
                path.append((rho, side * (HOT_U + (HOT_OUT_U - HOT_U) * ramp(z, (133.0, 86.0))), z, HOT_R))
            u = path[-1][1]
            main = hs.HOT_HEADERS[0 if side < 0 else 1]
            path = [q for q in path if q[2] > main[1] + 6.0]
            path += into_main(rho, path[-1][1], path[-1][2] - 0.5, main, HOT_R, 4.0)
            out.append((HOT, path if side < 0 else path[::-1]))
    return out


# --------------------------------------------------------------------------- #
# To the hub's frame
# --------------------------------------------------------------------------- #
PHI0 = math.radians(hs.TRUSS_AT)


def place(rho, u, z):
    a = PHI0 + u / rho
    return np.array([rho * math.cos(a), rho * math.sin(a), z])


def stations(path):
    """(x, y, z, r, metres along) of a pipe's middle, without repeats."""
    out = []
    run = 0.0
    for rho, u, z, r in path:
        p = place(rho, u, z)
        if out:
            d = float(np.linalg.norm(p - out[-1][:3]))
            if d < 0.05:
                continue
            run += d
        out.append(np.array([*p, r, run]))
    return np.array(out)


def top_at_start(st):
    """The side of a pipe that is its top, at its first station: outward on the strut and the shell, toward the
    dome's middle on the dome, carried along the bends between without twisting from where it is known."""
    p = st[:, :3]
    t = np.gradient(p, axis=0)
    t /= np.linalg.norm(t, axis=1, keepdims=True)
    rho = np.hypot(p[:, 0], p[:, 1])
    # A station of a straight stretch along the axis, on the strut or by the shell; or a ring main's; or, of a
    # feeder, straight in or out, any side will do.
    k = next((i for i in range(len(p)) if abs(t[i, 2]) > 0.98 and rho[i] < 80.0), 0)
    up = np.array([p[k, 0], p[k, 1], 0.0]) / rho[k]
    if abs(up @ t[k]) > 0.9:
        up = np.array([0.0, 0.0, 1.0])
    for i in range(k, -1, -1):
        up = up - t[i] * (up @ t[i])
        up /= np.linalg.norm(up)
    return up


def box(kind, c, along, across, up):
    return (kind, np.concatenate([c, along, across, up]))


def supports(north, made):
    """The frames on the strut, the posts on the shell and the saddles on the dome: (kind, twelve floats: the
    middle and three half axes)."""
    out = []
    # Frames round the bundle, held off the truss's flat face, at every CLAMP_EVERY-th of its bays, where its
    # own clamps are. (rows are measured square to the truss)
    foot = place(hs.TRUSS_FOOT[0], 0.0, hs.TRUSS_FOOT[1])
    along = place(hs.TRUSS_HEAD[0], 0.0, hs.TRUSS_HEAD[1]) - foot
    length = float(np.linalg.norm(along))
    along /= length
    across = np.array([-math.sin(PHI0), math.cos(PHI0), 0.0])
    out_ = np.cross(across, along)          # out from the truss's flat face
    bays = max(2, round(length / hs.TRUSS_BAY / 2) * 2)

    def bar(at, x, off, half_x, half_off, kind=STEEL, half_along=0.22):
        out.append(box(kind, foot + along * at + across * x + out_ * off, along * half_along, across * half_x, out_ * half_off))

    wide = STRUT_PITCH + STRUT_R + 0.15
    low, mid, top = ROWS[0] - STRUT_R - 0.15, 0.5 * (ROWS[0] + ROWS[1]), ROWS[1] + STRUT_R + 0.15
    for node in range(hs.CLAMP_EVERY // 2, bays, hs.CLAMP_EVERY):
        at = node * length / bays
        for off, half in ((low, 0.18), (mid, 0.14), (top, 0.14)):
            bar(at, 0.0, off, wide + 0.15, half)
        for side in (-1.0, 1.0):
            bar(at, side * wide, 0.5 * (low + top), 0.15, 0.5 * (top - low))
            bar(at, side * hs.TRUSS_SIDE / 2, 0.5 * (low + 0.8), 0.15, 0.5 * (low - 0.8))
            if not north:
                bar(at, side * (HOT_U + HOT_R + 0.12), 0.5 * (top + HOT_ROW + HOT_R), 0.12, 0.5 * (HOT_ROW + HOT_R - top))
        if not north:
            bar(at, 0.0, HOT_ROW + HOT_R + 0.12, HOT_U + HOT_R + 0.24, 0.12)
    # Posts from the shell's hull, under each pipe that runs along it with nothing between.
    ez = np.array([0.0, 0.0, 1.0])
    for kind, st in made:
        if np.hypot(st[:, 0], st[:, 1]).max() < 56.0:
            continue                    # the Heat Works' own, which their frame holds
        if kind == HOT:
            posts = (92.0,)
        elif north:
            posts = (92.0, 70.0, 50.0, 28.0)
        else:
            posts = (92.0, 80.0) if kind == COLD else (28.0,)
        near = st[(np.hypot(st[:, 0], st[:, 1]) < 80.0) & (st[:, 2] > 14.0) & (st[:, 2] < 134.0)]
        for z in posts:
            o = np.argsort(near[:, 2])
            x, y, r = (np.interp(z, near[o, 2], near[o, c]) for c in (0, 1, 3))
            rho = math.hypot(x, y)
            er = np.array([x / rho, y / rho, 0.0])
            r0, r1 = hs.SHELL_R - 0.1, rho - r * 0.8
            out.append(box(STEEL, er * 0.5 * (r0 + r1) + ez * z, ez * 0.35, np.array([-er[1], er[0], 0.0]) * (0.55 * r), er * 0.5 * (r1 - r0)))
    # Saddles on the dome, at every SADDLE_EVERY metres along a pipe, where the jacket has its flanges.
    pole = np.array([0.0, 0.0, R])
    for kind, st in made:
        dome = np.abs(np.linalg.norm(st[:, :3] - pole, axis=1) - (R - DOME_R - SADDLE)) < 0.05
        if kind == HOT or not dome.any() or (north is False and kind == COLD):
            continue
        run = st[:, 4]
        first, last = run[dome][1], run[dome][-2]
        for d in np.arange(math.ceil(first / SADDLE_EVERY) * SADDLE_EVERY, last, SADDLE_EVERY):
            p = np.array([np.interp(d, run, st[:, c]) for c in range(3)])
            q = np.array([np.interp(d + 1.0, run, st[:, c]) for c in range(3)]) - \
                np.array([np.interp(d - 1.0, run, st[:, c]) for c in range(3)])
            up = (pole - p) / np.linalg.norm(pole - p)
            q -= up * (q @ up)
            q /= np.linalg.norm(q)
            lo, hi = -(DOME_R + SADDLE) - 0.3, -0.62 * DOME_R
            out.append(box(CONCRETE, p + up * 0.5 * (lo + hi), q * 0.45, np.cross(up, q) * (DOME_R + 0.35), up * 0.5 * (hi - lo)))
    return out


def turn_to_strip(end, strip_x):
    """How far round from the first strut its strip is, in the hub's frame: the nearest one."""
    best = None
    for x in strip_x:
        theta = x / R
        s = end["inward"]
        phi = math.atan2(-s * math.cos(theta), math.sin(theta))
        for k in range(hs.TRUSSES):
            d = math.remainder(phi - PHI0 - 2.0 * math.pi * k / hs.TRUSSES, 2.0 * math.pi)
            if best is None or abs(d) < abs(best):
                best = d
    return best


def plan(strip_x):
    out = []
    for end in hs.ENDS:
        north = end["inward"] < 0
        turn = turn_to_strip(end, strip_x)
        made = [(kind, stations(path)) for kind, path in pipes(north, turn)]
        out.append(dict(name=end["name"], turn=turn, pipes=made, supports=supports(north, made)))
    return out


def write(out_dir, strip_x):
    """pipes.bin (docs/WORLD_PIPELINE.md), and the manifest's hubs.pipes block."""
    ends = plan(strip_x)
    with open(os.path.join(out_dir, "pipes.bin"), "wb") as f:
        f.write(struct.pack("<4sII", b"PIPE", 1, len(ends)))
        for e in ends:
            f.write(struct.pack("<II", len(e["pipes"]), len(e["supports"])))
            for kind, st in e["pipes"]:
                f.write(struct.pack("<II3f", kind, len(st), *top_at_start(st)))
                f.write(st.astype("<f4").tobytes())
            for kind, v in e["supports"]:
                f.write(struct.pack("<I", kind))
                f.write(v.astype("<f4").tobytes())
    return dict(file="pipes.bin", bundles=hs.TRUSSES, saddle_every=SADDLE_EVERY, kinds=KINDS), ends


def report(ends):
    """How near the pipes of a bundle come to one another, jacket to jacket, and to the hub."""
    for e in ends:
        dense = []
        for kind, st in e["pipes"]:
            n = int(st[-1, 4] / 0.5)
            d = np.linspace(0.0, st[-1, 4], n)
            dense.append((kind, np.stack([np.interp(d, st[:, 4], st[:, c]) for c in range(4)], axis=1)))
        worst = (1e9, None)
        for i in range(len(dense)):
            for j in range(i + 1, len(dense)):
                # The Heat Works' mains and what joins them carry the same: they are meant to touch.
                own = [np.hypot(d[:, 0], d[:, 1]).max() < 56.0 for d in (dense[i][1], dense[j][1])]
                if any(own) and dense[i][0] == dense[j][0]:
                    continue
                a, b = dense[i][1], dense[j][1]
                # Only by the hub: further out they draw apart.
                a, b = a[np.linalg.norm(a[:, :3], axis=1) < 700.0], b[np.linalg.norm(b[:, :3], axis=1) < 700.0]
                for k in range(0, len(a), 2):
                    g = np.linalg.norm(b[:, :3] - a[k, :3], axis=1) - b[:, 3] - a[k, 3]
                    m = float(g.min())
                    if m < worst[0]:
                        worst = (m, f"{KINDS[dense[i][0]]['name']} {i} and {KINDS[dense[j][0]]['name']} {j} at "
                                    f"z {a[k, 2]:.0f}, {math.hypot(a[k, 0], a[k, 1]):.0f} m out")
        collar = 1e9
        for _, d in dense:
            c = d[(d[:, 2] > hs.COLLAR[2] - 1.0) & (d[:, 2] < hs.COLLAR[3] + 1.0)]
            if len(c):
                collar = min(collar, float((np.hypot(c[:, 0], c[:, 1]) - c[:, 3]).min()) - hs.COLLAR[1])
        total = sum(float(st[-1, 4]) for _, st in e["pipes"]) * hs.TRUSSES
        print(f"{e['name']}: {len(e['pipes'])} pipes a strut, {total / 1000:.0f} km in all, "
              f"{sum(len(st) for _, st in e['pipes'])} stations and {len(e['supports'])} supports a bundle, turning "
              f"{math.degrees(e['turn']):.1f} degrees to the strip; closest {worst[0]:.2f} m ({worst[1]}), "
              f"{collar:.2f} m outside the collar")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--world", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "world"))
    ap.add_argument("--report", action="store_true", help="only say what would be laid")
    a = ap.parse_args()
    path = os.path.join(a.world, "manifest.json")
    with open(path) as f:
        manifest = json.load(f)
    strip_x = [s["x"] for s in manifest["strips"]]
    if a.report:
        report(plan(strip_x))
        return
    manifest["hubs"].update(hs.block())         # what they are laid by; the craft's flights stay
    manifest["hubs"]["pipes"], ends = write(a.world, strip_x)
    with open(path + ".tmp", "w") as f:
        json.dump(manifest, f, indent=1)
    os.replace(path + ".tmp", path)
    report(ends)


if __name__ == "__main__":
    main()
