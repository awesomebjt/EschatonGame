"""
flight.py  --  plans the flight from the south mountains to the north hub, night to day: writes flight.rb.

    python3 flight.py [--out flight.rb]        (needs only numpy; the world is the default seed's)

The camera, in five parts joined smoothly:
    coast     over the south peaks at night, drifting anti-spinward at 20 m/s, looking up the cylinder
    cruise    60 s north and round anti-spinward, dawn coming in the first 30 s and day in the next
    street    along two boulevards of the old city and past the statue between them, 8 m up
    climb     off the street and up through the middle of the air to the north hub
    hub       before the turning drum, as one craft leaves and two come in

To film it, from build-release/:
    ./eschaton --noclip --pos 1500 100 950 --script ../tools/films/flight.rb \\
               --film film/flight.mkv --film-size 1920x1080 --film-secs 158
"""

import argparse
import math
import os

import numpy as np

R, H = 25100.0 / (2 * math.pi), 32000.0
APEX = H + R                                       # the hub's z is APEX - y
COAST, CRUISE, STREET, CLIMB, HUB = 8.0, 60.0, 29.0, 25.0, 36.0
T1 = COAST + CRUISE
T2 = T1 + STREET
T3 = T2 + CLIMB
END = T3 + HUB
LEAVES = T3 + 18.0                                 # when the craft drops out of its bay
DT = 0.05

# Three roundabouts of the old city, and the boulevards between them.
W = 25100.0
A, B, C = np.array([10129.5, 24662.1]), np.array([9843.0, 25313.9]), np.array([9130.0, 25587.8])
SPEED = 40.0


def ease(t, a, b):
    u = np.clip((t - a) / (b - a), 0, 1)
    return u * u * u * (u * (6 * u - 15) + 10)


def cart(x, y, alt):
    th, r = np.asarray(x) / R, R - np.asarray(alt)
    return np.stack([r * np.sin(th), r * np.cos(th), np.asarray(y, float) * np.ones_like(th)], -1)


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def soften(a, seconds):
    """A Gaussian over time; the ends are carried on straight."""
    s = seconds / DT
    n = int(4 * s)
    w = np.exp(-0.5 * (np.arange(-n, n + 1) / s) ** 2)
    w /= w.sum()
    out = []
    for c in a.T:
        head = 2 * c[0] - c[n:0:-1]
        tail = 2 * c[-1] - c[-2:-n - 2:-1]
        out.append(np.convolve(np.concatenate([head, c, tail]), w, "valid"))
    return np.stack(out, 1)


def street():
    """The way along the boulevards, by metres from its start."""
    u, v = unit(B - A), unit(C - B)
    right = lambda d: np.array([d[1], -d[0]])  # noqa: E731
    keys = [A + u * 150 + right(u) * 4, B - u * 105 + right(u) * 3, B - u * 45 - right(u) * 9, B + unit(v - u) * 27, B + v * 45 + right(v) * 5,
            B + v * 105 + right(v) * 4, B + v * 700 + right(v) * 3]
    line = np.vstack([np.linspace(p, q, 200, endpoint=False) for p, q in zip(keys, keys[1:])])
    s = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(line, axis=0).T))])
    return s, line, u


def plan():
    t = np.arange(-1.0, END + 1.0 + DT / 2, DT)
    s, line, u0 = street()
    start = line[0]

    # The cruise: how fast, from the coast to the street, such that it arrives.
    y0 = -850.0                                 # behind the crest, which stands before it
    push = ease(t, COAST - 1.5, COAST + 14) * (1 - ease(t, T1 - 15, T1))
    late = SPEED * u0[1] * ease(t, T1 - 15, T1)
    here = (t <= T1)
    peak = (start[1] - y0 - (late * here).sum() * DT) / ((push * here).sum() * DT)
    y = y0 + np.cumsum((push * peak + late) * here) * DT
    y += (start[1] - y[here][-1]) * ease(t, COAST, T1)
    # Round as it goes north, more and more, till it is in line with the first boulevard.
    q = np.clip((y - y0) / (start[1] - y0), 0, 1)
    span, s0, s1 = start[1] - y0, -0.62, u0[0] / u0[1]
    swing = -0.10                              # rounder in the middle: 0.6 of a lap in all
    lean = s0 * (q ** 3 - 2 * q ** 2 + q) + s1 * (q ** 3 - q ** 2)
    mean = 0.5 * (s0 + s1) + swing
    x = start[0] + span * (mean * (3 * q ** 2 - 2 * q ** 3 - 1) + lean)
    # 20 m/s where the camera is, which is more on the floor below it.
    drift = 20.0 * R / (R - 1062.0)
    x += np.where(t < COAST + 14, drift * (COAST + 14 - t), 0) * (1 - ease(t, COAST, COAST + 14))
    alt = np.interp(t, [-1, 8, 12.5, 25, 45, 57, 62, 65.5, 68, 88, 92, T2], [868, 905, 960, 935, 740, 380, 165, 62, 8.5, 7.5, 24, 105])

    # The street, at one speed.
    go = np.clip(t - T1, 0, None) * SPEED
    along = np.stack([np.interp(go, s, line[:, k]) for k in (0, 1)], 1)
    x, y = np.where(here, x, along[:, 0]), np.where(here, y, along[:, 1])
    alt = soften(alt[:, None], 0.8)[:, 0]
    eye = soften(cart(x, y, alt), 0.45)

    # The hub: from one place to another before it, in its frame (x, y across, z in from the apex).
    hub = np.array([[74, -168, 400], [52, -128, 318], [46, -100, 268]], float)
    w = (t - T3) / HUB
    a, b, c = hub[0], 2 * hub[1] - 0.5 * (hub[0] + hub[2]), hub[2]
    w_ = np.clip(w, 0, 1.03)[:, None]
    at = (1 - w_) ** 2 * a + 2 * w_ * (1 - w_) * b + w_ ** 2 * c
    at = np.stack([at[:, 0], at[:, 1], APEX - at[:, 2]], 1)
    # The climb: a quintic between the two, meeting both in place and speed.
    k0, k1 = int(round((T2 + 1.0) / DT)), int(round((T3 + 1.0) / DT))
    p0, v0 = eye[k0], (eye[k0 + 1] - eye[k0 - 1]) / (2 * DT) * CLIMB
    p1, v1 = at[k1], (at[k1 + 3] - at[k1 + 1]) / (2 * DT) * CLIMB
    z = np.clip((t - T2) / CLIMB, 0, 1)[:, None]
    climb = (p0 * (1 - 10 * z ** 3 + 15 * z ** 4 - 6 * z ** 5) + v0 * (z - 6 * z ** 3 + 8 * z ** 4 - 3 * z ** 5)
             + v1 * (-4 * z ** 3 + 7 * z ** 4 - 3 * z ** 5) + p1 * (10 * z ** 3 - 15 * z ** 4 + 6 * z ** 5))
    eye = np.where((t < T2)[:, None], eye, np.where((t < T3)[:, None], climb, at))
    eye = soften(eye, 0.25)

    # Which way it looks: yaw and pitch where it is, up being toward the axis.
    th = np.unwrap(np.arctan2(eye[:, 0], eye[:, 1]) % (2 * math.pi))
    r = np.hypot(eye[:, 0], eye[:, 1])
    east = np.stack([np.cos(th), -np.sin(th), 0 * th], 1)
    up = np.stack([-np.sin(th), -np.cos(th), 0 * th], 1)
    ahead = eye[np.minimum(np.arange(len(t)) + int(1.2 / DT), len(t) - 1)] - eye

    def angles(d):
        d = unit(d)
        return np.degrees(np.stack([np.arctan2((d * east).sum(1), d[:, 2]), np.arcsin(np.clip((d * up).sum(1), -1, 1))], 1))
    way = angles(ahead)
    far = np.stack([0.55 * way[:, 0] * ease(t, COAST + 2, COAST + 16), np.interp(t, [0, 8, 24, 50], [-5.0, -5.0, -9, -11])], 1)
    turn = ease(t, T1 - 9, T1 - 1)[:, None]
    look = far * (1 - turn) + (way + [0, 0.0]) * turn
    # Down the street, a glance at the fronts on either side.
    side = 24 * ease(t, T1 + 3, T1 + 6) * (1 - ease(t, T1 + 8, T1 + 11)) - 26 * ease(t, T1 + 18, T1 + 21) * (1 - ease(t, T1 + 23, T1 + 26))
    look[:, 0] += side
    look[:, 1] += 5 * ease(t, T1, T1 + 3) * (1 - ease(t, T2 - 5, T2))
    # The hub: its open end, then the bay as the craft falls out, a little way after it, and back to the one coming in.
    keys = np.array([[T2, 0, 0, 175], [LEAVES - 6, 0, -4, 180], [LEAVES - 1, -4, -26, 172], [LEAVES + 2, -12, -34, 174], [LEAVES + 6, -20, -36, 186],
                     [LEAVES + 11, -10, -26, 190], [END - 2, 0, -8, 178], [END + 1, 0, -8, 178]], float)
    mark = np.stack([np.interp(t, keys[:, 0], keys[:, k]) for k in (1, 2, 3)], 1)
    mark[:, 2] = APEX - mark[:, 2]
    mark = soften(mark, 0.9)
    aim = angles(mark - eye)
    turn = ease(t, T2 - 2, T2 + 9)[:, None]
    look = look * (1 - turn) + aim * turn
    look = soften(look, 0.5)
    fov = soften(np.interp(t, [0, 8, 30, 62, 70, T2, T2 + 12, T3, LEAVES, END], [60, 60, 64, 66, 70, 68, 58, 48, 50, 54])[:, None], 1.0)[:, 0]
    return t, th * R, eye[:, 2], R - r, look, fov


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[1])
    ap.add_argument("--out", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "flight.rb"))
    a = ap.parse_args()
    t, x, y, alt, look, fov = plan()
    speed = np.linalg.norm(np.diff(cart(x, y, alt), axis=0), axis=1) / DT
    for s in range(0, int(END) + 1, 4):
        k = int(round((s + 1.0) / DT))
        print(f"{s:4d} s  x {x[k]:8.1f}  y {y[k]:8.1f}  alt {alt[k]:7.1f}  yaw {look[k, 0]:6.1f}  pitch {look[k, 1]:6.1f}  fov {fov[k]:4.0f}  {speed[k]:6.1f} m/s")
    step = int(round(0.5 / DT))
    with open(a.out, "w") as f:
        f.write(f"""# From the south mountains at night to the north hub by day, {END:.0f} s. Written by flight.py, which says how to film it.
KEYS = [      # s, x, y, altitude, yaw, pitch, lens
""")
        for k in range(0, len(t), step):
            f.write(f"  [{t[k]:.1f}, {x[k]:.2f}, {y[k]:.2f}, {alt[k]:.2f}, {look[k, 0]:.3f}, {look[k, 1]:.3f}, {fov[k]:.2f}],\n")
        f.write(f"""]
$sky = 0
Film.path do |t|
  if t <= -0.9999
    Light.mode = :night
    # Craft 1 drops out of its bay {LEAVES:.0f} s in.
    Trains.clock = Craft.time(1, :drop) + Craft.cycle - {LEAVES + 1:.1f}
    $sky = 0
  end
  if $sky == 0 && t >= {COAST:.1f}
    Light.dawn(30)
    $sky = 1
  elsif $sky == 1 && t >= {COAST + 30:.1f}
    Light.day(30)
    $sky = 2
  end
  x, y, alt, yaw, pitch, fov = *Film.curve(KEYS, t)
  Camera.alt = alt       # before y: under the cap, a low camera is held back from the end
  Camera.y = y
  Camera.x = x
  Camera.yaw = yaw
  Camera.pitch = pitch
  Camera.fov = fov
end
""")


if __name__ == "__main__":
    main()
