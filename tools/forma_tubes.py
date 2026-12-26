"""The monitors: monochrome tubes in deep cases (docs/decisions/0044-tubes-and-flaps.md), for the hub's furniture
(forma_hub.py) and the module sets (forma_kit.Kit.tube). Green for whatever only shows, amber for whoever works at it."""
import math

from forma_buildings import f

GREEN, AMBER = (0.20, 1.00, 0.36), (1.00, 0.60, 0.08)      # the phosphors; the shader dims and whitens them (phosphor.sh)
CASE, REAR = 0.045, 0.72        # the case round the glass, and the part behind it as a share of that


def _box(x0, x1, y0, y1, z0, z1):
    return f"box({f(x1 - x0)}, {f(y1 - y0)}, {f(z1 - z0)}, at=({f((x0 + x1) / 2)}, {f((y0 + y1) / 2)}, {f((z0 + z1) / 2)}))"


def parts(w, h, deep, lod=0, at=(0.0, 0.0, 0.0)):
    """[(name, expression, slot)], its glass w by h facing -y with its middle at `at`, the case `deep` behind it; slots
    case, dark, glass."""
    x, y, z = at
    a, b, c = w / 2, h / 2, CASE
    front = _box(x - a - c, x + a + c, y - 0.03, y + 0.09, z - b - c, z + b + c)
    ra, rb = (a + c) * REAR, (b + c) * REAR
    rear = _box(x - ra, x + ra, y + 0.08, y + deep, z - rb - 0.02, z + rb - 0.02)
    if lod >= 2:
        return [("case", _box(x - a - c, x + a + c, y + 0.005, y + deep, z - b - c, z + b + c), "case"),
                ("glass", _box(x - a, x + a, y, y + 0.02, z - b, z + b), "glass")]
    out = [("case", f"{front} | cut({_box(x - a, x + a, y - 0.10, y + 0.02, z - b, z + b)})", "case"), ("rear", rear, "case")]
    # The glass: its corners round, on a dark mask.
    r, n = 0.16 * h, 4 if lod == 0 else 2
    pts = [(sx * (a - 0.008 - r) + r * math.cos(t), sz * (b - 0.008 - r) + r * math.sin(t))
           for sx, sz, t0 in ((1, 1, 0), (-1, 1, 1), (-1, -1, 2), (1, -1, 3)) for t in [(t0 + k / n) * math.pi / 2 for k in range(n + 1)]]
    out.append(("mask", _box(x - a - 0.004, x + a + 0.004, y + 0.012, y + 0.03, z - b - 0.004, z + b + 0.004), "dark"))
    out.append(("glass", "extrude2d([" + ", ".join(f"({f(p)}, {f(q)})" for p, q in pts) + f"], 0, 0.02) | rot(90, 0, 0) | move({f(x)}, {f(y + 0.02)}, {f(z)})", "glass"))
    if lod == 0:                    # its two knobs
        for k in (0, 1):
            out.append((f"knob{k}", f"cyl(0.011, 0.02, segs=8, axis=y, at=({f(x + a - 0.03 - 0.045 * k)}, {f(y - 0.035)}, {f(z - b - 0.022)}))", "dark"))
    return out
