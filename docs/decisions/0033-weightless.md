# 0033: Weightless Beside the Axis

Date: 2026-12-25
Status: decided

## Decision

- **Within 180 m of the axis one floats** (`ecs::Floating`, `physics::step_float`), at under a twentieth of a g, in the open
  habitat anywhere along it, the Heat Works' rooms included. Falling out past 200 m one comes upright again and
  walks, or flies, as before.
- **They are simulated in the hub's Cartesian frame** (`world/hub.h`), of whichever end is nearer. Map space is polar and
  fails there. The frame's pull is exact: ω²ρ outward and Coriolis; the air drags as it does a walker.
- **They face any way.** The mouse turns the body about its own axes; **with R held, moving it sideways rolls them in place**.
  `g_cam_yaw`, `g_cam_pitch` and `g_view_roll` follow the body, so what uses them (view, sound, throwing) needs no other case.
- **E (or Space) pushes off** the nearest surface within 0.85 m of the shoulders, or what they stand on: 2.5 m/s the way they
  look, as far as that leads away from it; facing it, straight back. At most 5 m/s by pushing.
- **What collides is a ball of 0.4 m about the eyes**; the rest of the body folds out of the way. The legs still reach the
  floor below: they take up a landing, and one stands on them, 1.65 m over the gallery's floor, at 1/80 g.
- **WASD paddles** at the air, 0.25 m/s² up to 0.8 m/s: not to be left hanging in the middle of the garden.
- **What is drawn is what is solid there** (`physics::AxisWorld`): the nearest models of the Heat Works, the north hub's shell, the
  column's trusses and cap, and the pipes as twelve-sided tubes, in a 4 m grid; the dome and the light column as a flat piece
  of each put where a body comes near. Thrown things within 180 m are stepped in the same frame against the same solids.

## Why

- **A ball, not the capsule.** A capsule turned by the mouse swings its feet through thin glass, and the way out of it may be
  the wrong side. With a ball about the eyes, turning in place moves nothing, whatever is near.
- **The drawn triangles.** 171k in the south and 84k in the north, gridded in 0.06 s; a step takes under 10 µs. A
  separate set of boxes for so many curved walls would be more to keep right, and would differ from what one sees. It showed
  two panes the modeller had put across the tunnel's mouth, unseen.
- **Coriolis is plain to feel.** Crossing the garden at 2.5 m/s one is carried 5 m aside; the passage opposite is
  not where one ends up. The paddle at full strength just balances it.

## Not in it

The turning drum and hangar, and craft in flight, aren't solid from outside. Others in a session see one who floats upright.
The mouse turns the body without anything to turn against, as astronauts nearly can.

`physics_check … float` has the checks: the straight line outside, rolling, standing, pushing, the passages, forty flights
that stay in the rooms, the dome, column and pipes, falling out, and balls against the glass and back into the hand.
