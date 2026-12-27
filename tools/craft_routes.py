"""
craft_routes.py  --  the passenger craft's routes between the north hub and the stations' pads, for the
manifest's hubs block (`flights`). export_chunks.py calls plan(); run alone it prints what it plans.

    python3 craft_routes.py [--world ../world]

A craft drops out of its bay through the trap door and falls free for a while, turning with the drum as
it falls; then its fans take it out and down, over the mountains at the end, along the strip's mall and
down onto its pad, nose to the concourse. Back, it climbs off the pad, turns north, crosses the mountains
again, climbs between two of the column's trusses to the axis 320 m in, and comes along the axis into the
hangar through the opening in its glass end, where it rolls to match the drum. The rest (the timetable,
the drop, its attitude and the docking under the harness beam) the engine works out from these
(src/game/craft.h).

The three north pads lie alike between the trusses (120 degrees apart, each 18 past one), so one route serves
them all: written for the first pad, in the north hub's frame (world/hub.h: x and y across the axis, z in
from the apex), turned about z for the others.

Two services besides go to the Heat Works' gallery at the south end (docs/decisions/0035): the craft of one bay
of the hangar fly to it direct, the length of the habitat beside the light column, and others climb to it from
the pads at the strips' south ends. Their routes are in the same frame, the north hub's: the south end's is that
frame turned half round about x, so its point (x, y, z) is (x, -y, L - z) here. The shuttles', one for the first
strip, are turned for the others; the direct flights', from a bay to a berth, are where they are. In a berth a
craft stands with its nose to the gallery's glass; it comes in and backs out straight along the axis.

Each route is a list of knots (t, p, v, a): time from its start, position, velocity and acceleration of the
craft's middle (hub_shapes.CRAFT_LUGS / 2 over its feet), in the hub's frame, which turns with the habitat;
between two knots the engine runs the quintic that meets both. At each knot between two others the velocity
and acceleration are those of the parabola through the three; the quintics meet in all three, so the
acceleration is continuous, and the first and last end at the given ones. Its times come from stretching each segment until what a rider feels stays tolerable:

  - weight: the specific force (what the fans give, per kg) never pulls a rider off the floor by more than
    LIFT; near the axis, where nothing weighs anything, they float a little as the craft speeds away or
    brakes, as they did in the drop;
  - tilt: where the specific force is more than a third of a g it is within TILT of the habitat's up, so
    the craft (whose up follows it) never stands on its side over the city;
  - at most PEAK g, and no more than ACCEL m/s^2 of acceleration.
"""

import argparse
import json
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cylinder  # noqa: E402
import hub_shapes as hs  # noqa: E402

G = 9.81
LIFT = 0.15 * G
TILT = math.radians(50.0)
PEAK = 1.35 * G
ACCEL = 6.0
DROP = 2.0              # s of free fall, from the release to the fans
LIFT_OFF = 0.15         # m the harness lifts a craft off its doors before they open
# Where the drop ends, past the pad's angle (the truss before it is 18 short), and the route's first turn after it. A
# drop sweeps 27 degrees the way the drum turns: in the first cylinder back toward that truss, in the second away from
# it, so there it begins as near the pad as it ends here.
PAD_AFTER, FIRST_TURN = [math.radians(a) for a in ((12.0, 8.0) if cylinder.WAY > 0 else (36.0, 30.0))]
QUEUE_Z = 320.0         # the axis, where a craft stops before coming in
GAP = math.radians(42.0)        # the middle of the truss gap a craft climbs to the axis by, past its pad
SAMPLE = 0.1
RIDE = 3.0              # m/s^2, the most a direct flight speeds up or brakes at: they sit, belted, all the way
CRUISE_R, CRUISE = 320.0, 136.0     # how far from the axis it flies, and how fast
LANES = (-10.0, 14.0)   # degrees round from its berth, where the way out and the way back pass the south end
TURNS, PLACES = 27, 18  # the hangar's cycle in the drum's turns, and its releases: which pad's a bay's are


# --------------------------------------------------------------------------- #
# Small vector helpers
# --------------------------------------------------------------------------- #
def add(a, b): return [a[0] + b[0], a[1] + b[1], a[2] + b[2]]
def sub(a, b): return [a[0] - b[0], a[1] - b[1], a[2] - b[2]]
def mul(a, k): return [a[0] * k, a[1] * k, a[2] * k]
def dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def norm(a): return math.sqrt(dot(a, a))
def cross(a, b): return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
def cyl(rho, phi, z): return [rho * math.cos(phi), rho * math.sin(phi), z]


def quintic(k0, k1, t):
    """Position, velocity and acceleration at t between knots (t, p, v, a)."""
    h = k1[0] - k0[0]
    u = (t - k0[0]) / h
    u2, u3, u4, u5 = u * u, u ** 3, u ** 4, u ** 5
    b = [1 - 10 * u3 + 15 * u4 - 6 * u5, u - 6 * u3 + 8 * u4 - 3 * u5, 0.5 * u2 - 1.5 * u3 + 1.5 * u4 - 0.5 * u5,
         0.5 * u3 - u4 + 0.5 * u5, -4 * u3 + 7 * u4 - 3 * u5, 10 * u3 - 15 * u4 + 6 * u5]
    d = [-30 * u2 + 60 * u3 - 30 * u4, 1 - 18 * u2 + 32 * u3 - 15 * u4, u - 4.5 * u2 + 6 * u3 - 2.5 * u4,
         1.5 * u2 - 4 * u3 + 2.5 * u4, -12 * u2 + 28 * u3 - 15 * u4, 30 * u2 - 60 * u3 + 30 * u4]
    dd = [-60 * u + 180 * u2 - 120 * u3, -36 * u + 96 * u2 - 60 * u3, 1 - 9 * u + 18 * u2 - 10 * u3,
          3 * u - 12 * u2 + 10 * u3, -24 * u + 84 * u2 - 60 * u3, 60 * u - 180 * u2 + 120 * u3]
    terms = [k0[1], mul(k0[2], h), mul(k0[3], h * h), mul(k1[3], h * h), mul(k1[2], h), k1[1]]
    p = [sum(b[i] * terms[i][c] for i in range(6)) for c in range(3)]
    v = [sum(d[i] * terms[i][c] for i in range(6)) / h for c in range(3)]
    a = [sum(dd[i] * terms[i][c] for i in range(6)) / (h * h) for c in range(3)]
    return p, v, a


def quintic_many(k0, k1, t):
    """quintic() at an array of times: (n, 3) arrays of position, velocity and acceleration."""
    h = k1[0] - k0[0]
    u = ((t - k0[0]) / h)[:, None]
    u2, u3, u4, u5 = u * u, u ** 3, u ** 4, u ** 5
    b = [1 - 10 * u3 + 15 * u4 - 6 * u5, u - 6 * u3 + 8 * u4 - 3 * u5, 0.5 * u2 - 1.5 * u3 + 1.5 * u4 - 0.5 * u5,
         0.5 * u3 - u4 + 0.5 * u5, -4 * u3 + 7 * u4 - 3 * u5, 10 * u3 - 15 * u4 + 6 * u5]
    d = [-30 * u2 + 60 * u3 - 30 * u4, 1 - 18 * u2 + 32 * u3 - 15 * u4, u - 4.5 * u2 + 6 * u3 - 2.5 * u4,
         1.5 * u2 - 4 * u3 + 2.5 * u4, -12 * u2 + 28 * u3 - 15 * u4, 30 * u2 - 60 * u3 + 30 * u4]
    dd = [-60 * u + 180 * u2 - 120 * u3, -36 * u + 96 * u2 - 60 * u3, 1 - 9 * u + 18 * u2 - 10 * u3,
          3 * u - 12 * u2 + 10 * u3, -24 * u + 84 * u2 - 60 * u3, 60 * u - 180 * u2 + 120 * u3]
    terms = [np.array(k0[1]), np.array(k0[2]) * h, np.array(k0[3]) * h * h, np.array(k1[3]) * h * h,
             np.array(k1[2]) * h, np.array(k1[1])]
    p = sum(b[i] * terms[i] for i in range(6))
    v = sum(d[i] * terms[i] for i in range(6)) / h
    a = sum(dd[i] * terms[i] for i in range(6)) / (h * h)
    return p, v, a


def route_knots(ts, ps, v0, a0, vn, an):
    """Knots (t, p, v, a) through ps at ts: at each knot between two others, the velocity and the
    acceleration of the parabola through the three; at the ends, those given. The quintics between them
    meet in all three, so the acceleration is continuous; and each knot's depend only on its neighbours,
    so that stretching a segment calms that stretch of the route and no other."""
    n = len(ts) - 1
    knots = [[ts[0], list(ps[0]), list(v0), list(a0)]]
    for i in range(1, n):
        h0, h1 = ts[i] - ts[i - 1], ts[i + 1] - ts[i]
        d0 = mul(sub(ps[i], ps[i - 1]), 1.0 / h0)
        d1 = mul(sub(ps[i + 1], ps[i]), 1.0 / h1)
        v = mul(add(mul(d0, h1), mul(d1, h0)), 1.0 / (h0 + h1))
        a = mul(sub(d1, d0), 2.0 / (h0 + h1))
        knots.append([ts[i], list(ps[i]), v, a])
    knots.append([ts[n], list(ps[n]), list(vn), list(an)])
    return knots


def sample(knots, t):
    for i in range(len(knots) - 1):
        if t <= knots[i + 1][0] or i == len(knots) - 2:
            return quintic(knots[i], knots[i + 1], t)


# --------------------------------------------------------------------------- #
# The plan
# --------------------------------------------------------------------------- #
class Planner:
    def __init__(self, hubs, pads, radius, map_h):
        self.R, self.map_h = radius, map_h
        north = next(e for e in hubs["ends"] if e["inward"] < 0)
        self.s, self.apex = north["inward"], north["apex_y"]
        # Which way the habitat and its drum turn: with it the drop's sweep turns round, and the Coriolis force.
        self.way = cylinder.WAY
        self.omega = self.way * math.sqrt(G / radius)
        self.spin = self.way * hubs["drum"]["spin"]
        self.hangar = hubs["hangar"]
        self.trusses = hubs["trusses"]
        self.middle = hubs["hangar"]["lugs"] / 2
        self.w = [0.0, 0.0, self.s * self.omega]
        pad = pads[0]
        self.pads = pads
        self.length = map_h + 2.0 * radius                      # apex to apex
        self.works = hubs["works"]["berths"]
        self.bay = hs.GALLERY_BAY
        p = self.from_map(pad["x"], pad["y"], pad["alt"])
        self.pad_phi = math.atan2(p[1], p[0])
        self.pad_y = pad["y"]
        up = [-p[0] / math.hypot(p[0], p[1]), -p[1] / math.hypot(p[0], p[1]), 0.0]
        self.pad_mid = add(p, mul(up, self.middle))
        self.pad_up = up

    def from_map(self, x, y, alt):
        th, r = x / self.R, self.R - alt
        return [r * math.sin(th), -self.s * r * math.cos(th), self.s * (y - self.apex)]

    def z_of(self, y):
        return self.s * (y - self.apex)

    def rho_of(self, alt):
        return self.R - alt

    def sf(self, p, v, a):
        """The specific force on a body with this motion in the hub's frame (which turns at w)."""
        return add(add(a, mul(cross(self.w, v), 2.0)), cross(self.w, cross(self.w, p)))

    # -- the drop ------------------------------------------------------------------------------
    def drop(self, t):
        """The craft's middle t s after its release, falling free, released at hub angle 0 (turn it)."""
        rho0 = self.hangar["rest"] - LIFT_OFF - self.middle
        p0 = [rho0, 0.0, self.hangar["middle"]]
        u = cross([0.0, 0.0, self.s * self.spin], p0)          # its velocity, seen from outside
        q = add(p0, mul(u, t))
        ang = -self.s * self.omega * t                         # the habitat has turned on meanwhile
        c, sn = math.cos(ang), math.sin(ang)
        return [c * q[0] - sn * q[1], sn * q[0] + c * q[1], q[2]]

    def release_angle(self):
        """The hub angle of the bay at release (the craft's middle on its radius), from the pad's."""
        end = self.drop(DROP)
        swept = math.atan2(end[1], end[0])
        return PAD_AFTER - swept

    def drop_end(self):
        phi = self.pad_phi + self.release_angle()
        c, sn = math.cos(phi), math.sin(phi)
        turn = lambda q: [c * q[0] - sn * q[1], sn * q[0] + c * q[1], q[2]]
        d = 1e-4
        p, pm, pp = turn(self.drop(DROP)), turn(self.drop(DROP - d)), turn(self.drop(DROP + d))
        return p, mul(sub(pp, pm), 0.5 / d), mul(add(sub(pp, mul(p, 2.0)), pm), 1.0 / (d * d))

    # -- routes --------------------------------------------------------------------------------
    def out_route(self):
        pF, vF, aF = self.drop_end()
        phi, mid = self.pad_phi, self.pad_mid
        pts = [pF,
               cyl(140.0, phi + FIRST_TURN, 300.0),
               cyl(self.rho_of(2600.0), phi, 1500.0),
               cyl(self.rho_of(1450.0), phi, self.z_of(32600.0)),
               cyl(self.rho_of(1350.0), phi, self.z_of(31000.0)),
               cyl(self.rho_of(160.0), phi, self.z_of(self.pad_y + 750.0)),
               add(add(mid, mul(self.pad_up, 30.0)), [0.0, 0.0, self.s * 12.0]),
               mid]
        speeds = [40, 90, 115, 120, 105, 45, 5]
        return self.fit(pts, speeds, vF, aF, [0, 0, 0], [0, 0, 0])

    def back_route(self):
        phi, mid, gap = self.pad_phi, self.pad_mid, self.pad_phi + GAP
        pts = [mid,
               add(mid, mul(self.pad_up, 35.0)),
               cyl(self.rho_of(180.0), phi, self.z_of(self.pad_y + 800.0)),
               cyl(self.rho_of(1350.0), phi + math.radians(8.0), self.z_of(31000.0)),
               cyl(self.rho_of(1450.0), phi + math.radians(20.0), self.z_of(32600.0)),
               cyl(self.rho_of(2600.0), gap, 1500.0),
               cyl(450.0, gap, QUEUE_Z),
               cyl(120.0, gap, QUEUE_Z),
               [0.0, 0.0, QUEUE_Z]]
        speeds = [5, 45, 105, 120, 115, 90, 30, 8]
        return self.fit(pts, speeds, [0, 0, 0], [0, 0, 0], [0, 0, 0], [0, 0, 0])

    def axis_route(self):
        pts = [[0.0, 0.0, QUEUE_Z], [0.0, 0.0, self.hangar["middle"]]]
        return self.fit(pts, [5.0], [0, 0, 0], [0, 0, 0], [0, 0, 0], [0, 0, 0])

    # -- to the gallery --------------------------------------------------------------------------
    def south(self, rho, phi, z):
        """A point by its distance in from the south apex."""
        return cyl(rho, phi, self.length - z)

    def berth(self, k):
        """The middle of a craft in berth k, and its angle here."""
        phi = -math.radians(self.works["at"][k])
        return self.works["rest"] - self.middle, phi

    def off_berth(self, k, run):
        """The straight way out of berth k: its middle there, and at each of `run` metres back from it."""
        rho, phi = self.berth(k)
        return [self.south(rho, phi, self.works["middle"] + d) for d in (0.0,) + run]

    def south_pad(self):
        """The first strip's pad at its south end: a craft's middle on it, its up, its angle and map y."""
        pad = next(p for p in self.pads if p.get("end", 1) < 0)
        p = self.from_map(pad["x"], pad["y"], pad["alt"])
        r = math.hypot(p[0], p[1])
        up = [-p[0] / r, -p[1] / r, 0.0]
        return add(p, mul(up, self.middle)), up, math.atan2(p[1], p[0]), pad["y"]

    def shuttle_down(self):
        mid, up, phi, y = self.south_pad()
        d = math.radians
        pts = self.off_berth(0, (28.0, 52.0)) + [
            self.south(105.0, phi - d(3.0), 300.0),
            self.south(420.0, phi - d(8.0), 620.0),
            self.south(self.rho_of(2600.0), phi - d(8.0), 1500.0),
            cyl(self.rho_of(1450.0), phi - d(5.0), self.z_of(-600.0)),
            cyl(self.rho_of(1350.0), phi - d(3.0), self.z_of(1000.0)),
            cyl(self.rho_of(160.0), phi, self.z_of(y - 750.0)),
            add(add(mid, mul(up, 30.0)), [0.0, 0.0, 12.0]),
            mid]
        speeds = [2.2, 5.0, 14.0, 45.0, 90.0, 115.0, 120.0, 105.0, 45.0, 5.0]
        return self.fit(pts, speeds, *[[0, 0, 0]] * 4)

    def shuttle_up(self):
        mid, up, phi, y = self.south_pad()
        d = math.radians
        pts = [mid, add(mid, mul(up, 35.0)),
               cyl(self.rho_of(180.0), phi, self.z_of(y - 800.0)),
               cyl(self.rho_of(1350.0), phi + d(4.0), self.z_of(1000.0)),
               cyl(self.rho_of(1450.0), phi + d(8.0), self.z_of(-600.0)),
               self.south(self.rho_of(2600.0), phi + d(8.0), 1500.0),
               self.south(420.0, phi + d(8.0), 620.0),
               self.south(105.0, phi + d(3.0), 300.0)] + self.off_berth(0, (28.0, 52.0))[::-1]
        speeds = [5.0, 45.0, 105.0, 120.0, 115.0, 90.0, 40.0, 14.0, 5.0, 2.2]
        return self.fit(pts, speeds, *[[0, 0, 0]] * 4)

    def bay_pad(self):
        """The north pad that the gallery's bay would serve, whose moment of release it keeps: the engine's
        spread of the releases over the cycle (CraftSystem::create), pad by pad."""
        phis = [math.atan2(p[1], p[0]) for p in (self.from_map(q["x"], q["y"], q["alt"]) for q in self.pads
                                                  if q.get("end", 1) > 0)]
        for i in range(PLACES):
            turned = self.way * 2.0 * math.pi * TURNS * i / PLACES         # the drum, since the first place's release
            b = self.s * (phis[i % len(phis)] - phis[0] - self.s * turned) / (2.0 * math.pi) * self.hangar["bays"]
            if round(b) % self.hangar["bays"] == self.bay:
                return i % len(phis), phis[i % len(phis)]
        sys.exit("craft_routes: no release falls to the gallery's bay")

    def lane(self, n0, s0):
        """The long middle of a direct flight, from angle n0 near the north end to s0 near the south."""
        L = self.length
        at = [1700.0, 3900.0] + [3900.0 + (L - 7800.0) * i / 8 for i in range(1, 8)] + [L - 3900.0, L - 1700.0]
        return [cyl(CRUISE_R, n0 + (s0 - n0) * (z - at[0]) / (at[-1] - at[0]), z) for z in at]

    def nearest(self, k, phi):
        """Berth k's angle, whole turns off so that it is the nearest to phi."""
        at = self.berth(k)[1]
        return at - 2.0 * math.pi * round((at - phi) / (2.0 * math.pi))

    def direct_out(self):
        q, phi = self.bay_pad()
        turn = lambda v: [math.cos(phi - self.pad_phi) * v[0] - math.sin(phi - self.pad_phi) * v[1],
                          math.sin(phi - self.pad_phi) * v[0] + math.cos(phi - self.pad_phi) * v[1], v[2]]
        pF, vF, aF = (turn(v) for v in self.drop_end())
        k, d = len(self.works["at"]) - 1, math.radians
        n0 = phi + d(8.0)
        end = self.nearest(k, phi) + d(LANES[0])
        pts = [pF, cyl(140.0, phi + FIRST_TURN, 300.0), cyl(270.0, n0, 800.0)] + self.lane(n0, end) + [
            self.south(250.0, end, 1000.0), self.south(140.0, end + d(5.0), 540.0),
            self.south(75.0, end - d(LANES[0]), 300.0)] + self.off_berth(k, (28.0, 52.0))[::-1]
        speeds = [35.0, 75.0, 112.0, 125.0] + [CRUISE] * 8 + [125.0, 75.0, 50.0, 30.0, 14.0, 6.0, 2.4]
        return self.fit(pts, speeds, vF, aF, [0, 0, 0], [0, 0, 0], RIDE, 7.0, True)

    def direct_back(self):
        q, phi = self.bay_pad()
        k, d = len(self.works["at"]) - 1, math.radians
        gap, at = phi + GAP, self.nearest(k, phi)
        start = at + d(LANES[1])
        pts = self.off_berth(k, (28.0, 52.0)) + [
            self.south(75.0, at + d(2.0), 300.0), self.south(140.0, start - d(5.0), 540.0),
            self.south(250.0, start, 1000.0)] + self.lane(gap, start)[::-1] + [
            cyl(270.0, gap, 1000.0), cyl(170.0, gap, 560.0), [0.0, 0.0, QUEUE_Z]]
        speeds = [2.4, 6.0, 14.0, 30.0, 50.0, 75.0, 125.0] + [CRUISE] * 8 + [125.0, 95.0, 62.0, 16.0]
        return self.fit(pts, speeds, *[[0, 0, 0]] * 4, RIDE, None, True)

    def violation(self, knots, i, accel=ACCEL, first=None):
        """How far segment i goes past the limits, as a ratio over 1 (or 1)."""
        t0, t1 = knots[i][0], knots[i + 1][0]
        n = max(4, int((t1 - t0) / SAMPLE))
        p, v, a = quintic_many(knots[i], knots[i + 1], np.linspace(t0, t1, n + 1)[1:-1])
        w = np.array(self.w)
        f = a + 2.0 * np.cross(w, v) + np.cross(w, np.cross(w, p))
        rho = np.maximum(np.hypot(p[:, 0], p[:, 1]), 1e-9)
        up = np.stack([-p[:, 0] / rho, -p[:, 1] / rho, np.zeros_like(rho)], axis=1)
        mag = np.linalg.norm(f, axis=1)
        fu = np.einsum("ij,ij->i", f, up)
        worst = max(1.0, np.max(np.linalg.norm(a, axis=1)) / (first if first and i == 0 else accel), np.max(mag) / PEAK)
        far = rho > 1.0
        lift = np.where(far & (fu < -LIFT), 1.0 + (-fu - LIFT) / G * 4.0, 1.0)
        tilt = np.arccos(np.clip(fu / np.maximum(mag, 1e-9), -1.0, 1.0))
        lean = np.where(far & (mag > G / 3.0) & (tilt > TILT), 1.0 + (tilt - TILT), 1.0)
        return float(max(worst, lift.max(), lean.max()))

    def fit(self, pts, speeds, v0, a0, vn, an, accel=ACCEL, first=None, tight=False):
        """Knots through pts, no faster than `speeds` and within the limits; `first`: the first segment's own
        limit of acceleration (out of the drop, which it must turn from)."""
        h = [norm(sub(pts[i + 1], pts[i])) / speeds[i] for i in range(len(pts) - 1)]
        least = list(h)
        for it in range(400):
            ts = [0.0]
            for x in h:
                ts.append(ts[-1] + x)
            knots = route_knots(ts, pts, v0, a0, vn, an)
            bad = [self.violation(knots, i, accel, first) for i in range(len(h))]
            if max(bad) <= 1.0:
                break
            # Stretch the worst segments, and a little their neighbours, which share their knots.
            for i, b in enumerate(bad):
                if b > 1.0:
                    h[i] *= min(1.25, 1.0 + 0.5 * (b - 1.0) + 0.02)
        else:
            sys.exit(f"craft_routes: a route can't be made to keep within the limits: {bad}")
        return self.tighten(h, least, pts, (v0, a0, vn, an), accel, first) if tight else knots

    def tighten(self, h, least, pts, ends, accel, first):
        """The stretching overshoots, each segment calming its neighbours too: takes back what it can, segment
        by segment, no faster on average than it was asked to be."""
        def knots_of(h):
            ts = [0.0]
            for x in h:
                ts.append(ts[-1] + x)
            return route_knots(ts, pts, *ends)
        for step in (0.9, 0.95, 0.98, 0.99):
            for _ in range(12):
                gained = False
                for i in range(len(h)):
                    was = h[i]
                    h[i] = max(least[i], was * step)
                    knots = knots_of(h)
                    if h[i] < was and max(self.violation(knots, j, accel, first)
                                          for j in range(max(0, i - 2), min(len(h), i + 3))) <= 1.0:
                        gained = True
                    else:
                        h[i] = was
                if not gained:
                    break
        return knots_of(h)

    def truss_clearance(self, knots, span):
        """The least room between the craft (a sphere of `span`) and a truss, along a route."""
        tr = self.trusses
        best = 1e9
        t, t1 = knots[0][0], knots[-1][0]
        while t <= t1:
            p, _, _ = sample(knots, t)
            q = p if p[2] < 0.5 * self.length else [p[0], -p[1], self.length - p[2]]     # each end has the same trusses
            for k in range(tr["count"]):
                ang = math.radians(tr["at"] + 360.0 * k / tr["count"])
                f0, f1 = cyl(tr["foot"][0], ang, tr["foot"][1]), cyl(tr["head"][0], ang, tr["head"][1])
                d = sub(f1, f0)
                w = max(0.0, min(1.0, dot(sub(q, f0), d) / dot(d, d)))
                best = min(best, norm(sub(q, add(f0, mul(d, w)))) - tr["reach"] - span)
            t += 0.05
        return best


def round_knots(knots):
    return [[round(k[0], 4)] + [round(x, 4) for x in k[1]] + [round(x, 5) for x in k[2]] + [round(x, 6) for x in k[3]]
            for k in knots]


def plan(hubs, pads, radius, map_h):
    """The manifest's hubs.flights block."""
    p = Planner(hubs, pads, radius, map_h)
    out, back, axis = p.out_route(), p.back_route(), p.axis_route()
    return dict(
        note="tools/craft_routes.py: the craft's routes in the north hub's frame, for the first pad; turn them "
             "about z for the others. Knots: t, position, velocity, acceleration of the craft's middle.",
        pad_phi=round(p.pad_phi, 9), drop=DROP, lift=LIFT_OFF, release=round(p.release_angle(), 9),
        queue=QUEUE_Z, out=round_knots(out), back=round_knots(back), axis=round_knots(axis),
        gallery=dict(bay=p.bay, pad=p.bay_pad()[0],
                     direct=dict(out=round_knots(p.direct_out()), back=round_knots(p.direct_back())),
                     shuttle=dict(out=round_knots(p.shuttle_down()), back=round_knots(p.shuttle_up()))))


def describe(hubs, pads, radius, map_h):
    p = Planner(hubs, pads, radius, map_h)
    span = math.hypot(hs.CRAFT[0] / 2, hs.CRAFT[1] / 2)
    for name, knots in (("out", p.out_route()), ("back", p.back_route()), ("axis", p.axis_route()),
                        ("direct, out", p.direct_out()), ("direct, back", p.direct_back()),
                        ("shuttle, down", p.shuttle_down()), ("shuttle, up", p.shuttle_up())):
        worst = dict(v=0.0, a=0.0, f=0.0, up=0.0, tilt=0.0)
        t = 0.0
        while t <= knots[-1][0]:
            q, v, a = sample(knots, t)
            f = p.sf(q, v, a)
            rho = math.hypot(q[0], q[1])
            worst["v"], worst["a"], worst["f"] = max(worst["v"], norm(v)), max(worst["a"], norm(a)), max(worst["f"], norm(f))
            if rho > 1.0:
                fu = dot(f, [-q[0] / rho, -q[1] / rho, 0.0])
                worst["up"] = min(worst["up"], fu)
                if norm(f) > G / 3:
                    worst["tilt"] = max(worst["tilt"], math.degrees(math.acos(max(-1, min(1, fu / norm(f))))))
            t += 0.1
        segs = " ".join(f"{knots[i + 1][0] - knots[i][0]:.0f}" for i in range(len(knots) - 1))
        print(f"{name:13s} {knots[-1][0]:6.1f} s ({segs}): up to {worst['v']:.0f} m/s, {worst['a']:.1f} m/s2, "
              f"{worst['f'] / G:.2f} g, lifting {-worst['up'] / G:.2f} g, tilting {worst['tilt']:.0f} deg; "
              f"{p.truss_clearance(knots, span) if name != 'axis' else 0:.1f} m clear of the trusses")
    print(f"release {math.degrees(p.release_angle()):.1f} deg past the pad; the pad at {math.degrees(p.pad_phi):.2f}")


if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description="tools/craft_routes.py")
    ap.add_argument("--world", default=cylinder.world_dir())
    a = ap.parse_args()
    m = json.load(open(os.path.join(a.world, "manifest.json")))
    describe(hs.block(), m["maglev"]["pads"], hs.R, m["map"]["height"])
