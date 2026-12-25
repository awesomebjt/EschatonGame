# 0025: Thrown and floating things

Date: 2026-12-25
Status: decided

## Decision

- **Everything thrown is a ball** (`physics::BallShape`): radius, mass, drag, bounce, friction, rolling and spin.
  Six kinds: a stone, a ball, a bouncy ball, a beach ball, crumpled paper and a helium balloon.
- **The forces:** centrifugal and Coriolis in the frame it is in; drag against the air, which turns with the
  habitat and thins toward the axis (`world::Air`); lift from spin (Magnus); buoyancy, with the added mass of the
  air it pushes aside.
- **Every distance gets the same forces**, only longer steps: 120, 30 and 10 Hz. Nothing freezes far off.
- **Frames as the player's:** in a train, a drum or a cabin it moves in that frame, and passes from one to another
  through an open door.
- **Limits:** 128 at once, the oldest going first; each lasts 15 minutes; one that lies still leaves the physics.

## Why

- **Balls** turn without changing their drag or their collision, so one swept sphere does for everything.
- **The kinds** each show something else: the stone the frame's curve almost without air, the ball its spin, the
  paper and beach ball drag, the balloon buoyancy (it rises to the light column and stays by it).
- **No freezing far off:** a fall from the axis takes four minutes and half a lap, and is worth seeing land.
- **Swept, not stepped:** a hard throw goes 0.6 m in a step and a train 1.2 m; walls are 12 cm thick.

## What the checks hold it to (`physics_check world thrown`)

- A heavy body's 10 s flight is a straight line to someone outside, to 1.2 mm at 120 Hz and 13 mm at 10 Hz.
- Dropped 100 m it lands 15.4 m anti-spinward; thrown up at 30 m/s, 18.0 m spinward.
- Each kind falls at its own terminal speed: the stone 49 m/s, the ball 27, paper 3.3; the balloon rises at 1.6.
- 240 throws at 80 m/s through the city go through no wall.
- In a braking train a stone goes forward and a balloon back.
- 128 bouncing about a street cost 0.34 ms a frame, and 0.01 once they lie still.

Catching them, and sharing them in a session: 0026.

## Alternatives considered

- **A physics library.** None has a rotating frame, and all would need the whole cylinder's collision again.
- **Integrating in the frame that doesn't turn**, where flight is a straight line. Drag, collision and rest are all
  simplest in the habitat's, where the air and the floor stand still.
