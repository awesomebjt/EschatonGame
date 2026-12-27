"""
cellar_shapes.py  --  the plant room under a skyscraper, where the ring's brine cools the tower's own water
(docs/CLIMATE.md, "The cellar"; docs/decisions/0048-cellars-and-the-first-work-order.md).

Shared by cellars.py (which puts one under every tower), forma_cellars.py (the model) and the game, which reads the
collision, the room and the points from the manifest. One plan does for every tower: a room in front of the lift that
goes down to it, the first in the lobby's row, whose lamp is red.

Cellar-local: x along the lift's wall, 0 in the middle of its doors, y into the wall from its face, z up from the
lobby's floor. The room lies toward -y, under the lobby, and `D` is its floor.
"""

import ground_shapes as gs

D = -6.6                                        # the cellar's floor
H = 4.0                                         # to its ceiling: 2.6 m of ground over it, less the slab
X0, X1, Y0 = -7.5, 6.5, -11.0
LIFT_W, LIFT_D, LIFT_H = 0.80, 1.75, 2.35       # half its width, its depth, its height: the car one comes down in
DOOR_W = 0.68                                   # half the doorway's width

PLATES = (-4.6, -7.4, -1.4, -6.0, 0.25, 2.35)   # the exchanger: x0, y0, x1, y1, and its plates' z over the floor
PIPE_Y = -6.35                                  # the four pipes, off the exchanger's ends
SUPPLY_Z, RETURN_Z = 1.25, 1.95
PIPE_R = 0.11
GAUGE_X = -5.45                                 # the supply's thermometer
GAUGE = (GAUGE_X, PIPE_Y + 0.12, SUPPLY_Z + 0.33)
DEGREE = 13.5                                   # how far a needle turns for a degree: 0 is up, 10 below and 10 over at the ends
VALVE_X = -6.35                                 # the regulator, on the supply
CRATE = (-6.95, -5.35, -6.25, -4.85, 0.42)      # the new one, in its box
CARD = (-3.0, -5.93, 1.42)
DESK = (2.0, -0.72, 4.9, -0.12, 0.76)
LOG = (2.75, -0.42, 0.79)
TUBE = (4.1, -0.42, 1.06)
LOCKERS = (-2.75, -0.62, -1.45, -0.12, 1.95)    # two; R.O.'s is the nearer to the lift
BENCH = (-7.5, -3.9, -6.85, -1.7, 0.90)
PUMPS = [(1.5, -8.6), (1.5, -6.6)]
LAMPS = [(-3.6, -3.9), (2.7, -2.7), (1.0, -8.0)]        # three: that many spotlights the shaders take (render::CraftSpot)
TANK = (4.55, -8.7, 1.45, 2.9)                  # the cistern: x, y, radius, height
ROOM = (X0, Y0, D, X1, LIFT_D, D + H)


def lift(name):
    """The middle of the first lift's doors in a lobby or hall, module-local."""
    x0, x1, y, n = gs.lifts(name)
    return x0 + (x1 - x0) * 0.5 / n, y


def _on_floor(x0, y0, x1, y1, z1, z0=0.0):
    return (x0, y0, D + z0, x1, y1, D + z1)


def collision():
    T = 0.25
    b = [(X0 - T, Y0 - T, D - T, X1 + T, LIFT_D + T, D), (X0 - T, Y0 - T, D + H, X1 + T, LIFT_D + T, D + H + T),     # floor, ceiling
         (X0 - T, Y0 - T, D, X0, T, D + H), (X1, Y0 - T, D, X1 + T, T, D + H), (X0, Y0 - T, D, X1, Y0, D + H)]
    b += [(X0, 0.0, D, -DOOR_W, T, D + H), (DOOR_W, 0.0, D, X1, T, D + H), (-DOOR_W, 0.0, D + LIFT_H, DOOR_W, T, D + H)]
    b += [(-LIFT_W - T, T, D, -LIFT_W, LIFT_D + T, D + H), (LIFT_W, T, D, LIFT_W + T, LIFT_D + T, D + H),
          (-LIFT_W, LIFT_D, D, LIFT_W, LIFT_D + T, D + H), (-LIFT_W, T, D + LIFT_H, LIFT_W, LIFT_D, D + H)]
    x0, y0, x1, y1, _, z1 = PLATES
    b.append(_on_floor(x0 - 0.12, y0, x1 + 0.12, y1, z1 + 0.15))
    b.append(_on_floor(X0, PIPE_Y - 0.15, x0, PIPE_Y + 0.15, RETURN_Z + 0.15, SUPPLY_Z - 0.15))
    b.append(_on_floor(x1, PIPE_Y - 0.15, 0.95, PIPE_Y + 0.15, RETURN_Z + 0.15, SUPPLY_Z - 0.15))
    b.append(_on_floor(*CRATE))
    b.append(_on_floor(*DESK))
    b.append(_on_floor(*LOCKERS))
    b.append(_on_floor(*BENCH))
    b += [_on_floor(x - 0.75, y - 0.45, x + 0.75, y + 0.45, 1.05) for x, y in PUMPS]
    x, y, r, h = TANK
    b.append(_on_floor(x - r * 0.92, y - r * 0.92, x + r * 0.92, y + r * 0.92, h))
    return {"cellar": b, "needle": []}


# What one can look at closely, by name: x, y, z, and how far off its middle a look still means it. With 0 for that, only
# places: `lobby` before the lift's doors upstairs and `car` in it below, where one is put, and the lamps.
def points():
    x0, y0, x1, y1, _, _ = PLATES
    return dict(
        lobby=(0.0, -1.0, 0.02, 0.0), car=(0.0, 0.95, D, 0.0),
        **{f"lamp_{k + 1}": (x, y, D + H - 0.2, 0.0) for k, (x, y) in enumerate(LAMPS)},
        gauge=(*GAUGE[:2], D + GAUGE[2], 0.20), pipe=(-4.95, PIPE_Y + 0.1, D + SUPPLY_Z, 0.22), valve=(VALVE_X, PIPE_Y + 0.15, D + SUPPLY_Z + 0.1, 0.30),
        crate=((CRATE[0] + CRATE[2]) / 2, (CRATE[1] + CRATE[3]) / 2, D + 0.35, 0.42), card=(CARD[0], CARD[1], D + CARD[2], 0.24),
        exchanger=(-2.1, y1, D + 1.3, 0.55), log=(LOG[0], LOG[1], D + LOG[2], 0.27), tube=(TUBE[0], TUBE[1], D + TUBE[2], 0.27),
        locker=(LOCKERS[2] - 0.33, LOCKERS[1], D + 1.3, 0.42), cistern=(TANK[0], TANK[1] + TANK[2], D + 1.4, 0.8))
