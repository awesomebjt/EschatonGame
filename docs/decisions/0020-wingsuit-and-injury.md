# 0020: The wingsuit, and how hard a collision hurts

Date: 2026-12-23
Status: decided

## Decision

**A wingsuit, on Q.** It goes on only in the air of the habitat: not standing, not in a train, a drum or a
craft. Touching the ground takes it off; Q in the air takes it off too. While it is on:

- **W and S move a stick** that sets the angle of attack. S pulls back: through the most lift at 70% of its
  travel (0.46 rad, about 0.7 s held), then into the stall (0.75 rad). W pushes it to a dive (0.03 rad). The
  stick travels a full stroke a second, and four a second back the other way. Let go, it eases back to trim
  (0.115 rad) with a time constant of 0.35 s, so the glide is stable hands-off.
- **A and D bank the body,** up to 50° at 1.2 rad/s, and it rolls back to level (0.4 s) when let go. The
  turn comes from the lift's sideways part, never from yaw. A steeper bank turns tighter and holds up less.
- **The mouse looks round freely.** The view turns with the flight's heading and rolls with the bank. Once
  the mouse has been still for 0.7 s, it eases back to look along the flight, pitched 80% of the way to its
  path.

**The flight model** (`physics::suit_acceleration`, `SuitParams`):

- **Lift and drag:** lift is ½ρ C_L A |u|², at right angles to the flow u past the body and the span, tilted
  by the bank. Drag runs along the flow. Both replace a falling body's drag.
- **Coefficients:**
  - Up to the stall, C_L = 2.6 α and C_D = 0.08 + 0.5 C_L².
  - Past the stall (0.5 rad, blended over 4°), C_L falls to 0.3 sin 2α and C_D rises to 1.2 sin²α.
- **Mass and area:** 85 kg and 1.6 m².
- **Density:** ρ is `world::Air`'s, 1.84 kg/m³ at the floor.
- **The air is still in the rotating frame,** so `RotatingFrame::acceleration` comes on top, as it does for
  any fall.
- **Heading:** the body lies along the flight, and its heading is the flight's whenever that has 5 m/s across
  the floor. Falling straight down, the heading is kept: it was the camera's yaw when the suit went on, and
  the lift pulls the flyer out along it.

What it flies:

| | Result |
|---|---|
| The suit's own lift/drag at trim | 2.40 |
| Hands-off glide at 1 g in the floor's air | 41.8 m/s: 38.6 forward, 16.1 down |
| Flare (0.6 s of S from a glide) | sink 13 → 3.5 m/s for about a second |
| S held 3 s | stalls at 43°: airspeed 22 m/s, then dropping steeper than 1 : 1 |
| From a straight fall at 42 m/s | pulls out over about 15 s, a phugoid that damps in two or three swings |

**The rotating frame is felt, and it is large.**

- **Direction:** at 38 m/s anti-spinward a flyer weighs 35% less (Coriolis and the circle's curvature), and
  spinward 42% more. Over 15 s from the same launch, anti-spinward lost 103 m and spinward 449 m.
- **Drift:** sinking itself pushes the flight anti-spinward (a_x = 2ω v_z, about 1.6 m/s² at 16 m/s down). A
  hands-off glide along the axis therefore curls round toward anti-spinward (−38° in 22 s) and comes out
  better than the suit's own glide: 3.2 : 1 in `physics_check`.

**Hurts.** `CharacterBody::impact` is the change of velocity across a step's collisions. That is a landing's
fall speed, or the part of a speed that went straight into a wall; a skid along the ground costs nothing.
`game::hurt_of` grades it by Earth's fall-injury figures:

| Level | From | A fall on Earth of | What it would be |
|---|---|---|---|
| minor | 8 m/s | 3.3 m | bruises, a turned ankle |
| medium | 12 m/s | 7 m, two storeys | a broken bone |
| serious | 17 m/s | 15 m, four or five storeys | about half of those who fall this far die |
| fatal | 24 m/s | 29 m | few survive |

There is no health system yet. A hurt is an event (`ecs::Injury`: level, speed, count). Within 0.5 s of one,
only a worse one counts, so a single collision that takes several steps to stop the body is one hurt.

`main.cpp` shows it in two ways:

- **A red pulse** (`render::ScreenTint` in view 4, `vs_tint`/`fs_tint`), shaped by `game::hurt_pulse`:
  - peak alpha at the screen's edges 0.22 / 0.38 / 0.55 / 0.8, the centre keeping 45% of it;
  - decay times 0.25 / 0.45 / 0.8 / 1.6 s;
  - a second throb for serious, a third for fatal;
  - after a fatal hurt, a veil that lingers over about 5 s.
- **A sound** (`assets/audio/body/hurt_*.ogg`), an impact under a voice that grows worse by level. "Fatal"
  is only that for now: the player gets up and walks on.

**The air is heard.** `body/glide_wind_loop.ogg` rises from 8 m/s of airspeed to full at 45 m/s, and pitches
up with speed. It is louder in the suit.

## Added on 2026-12-26

- **Health.** A hurt takes some (`game/injury.h`), and it comes back with time. Under 25 one can't sprint. At none one blacks out and wakes in the north hub with 60. A car's hit counts as
  85% of its speed from the front and 30% along its side, a train's 100% and 20%.
- **A parachute.** Space in the suit opens it (`physics::Canopy`), over 2.2 s and at 3.8 g: 8.5 m/s forward, 3.4 down, steered with A and D. It lands unhurt; others in a session see it.
- **Wind aloft** (`world::Air::wind`): 5 m/s spinward from 1 km up, as the clouds go, none under 150 m or near the axis. It moves the suit, a fall and thrown things.

## Why

- **The angle of attack, not the body's pitch.** A real flyer flies by feel for the flow, not by an
  attitude. Holding α makes the glide stable by itself, with no pitch dynamics to tune or fight. The stall
  still comes where it should, from holding S past the most lift.
- **Low-aspect-ratio numbers.** A wingsuit's best glide is 2–3. The parasite drag is high (a body) and the
  induced drag is moderate, which leaves room to flare and some to zoom from a dive. A lower parasite drag
  with higher induced drag gave the same best glide but no flare.
- **Impact as the velocity a collision removes,** not the speed at contact. Running along a wall, or
  landing in a shallow glide and skidding, isn't an injury; the normal part is. Walking and sprinting into
  walls never hurt: 8 m/s is the sprint, and `physics_check` sprints into the city for 96 s without one.
- **Earth's injury thresholds,** because the gravity on the floor is Earth's. They make a wingsuit landing
  fatal at glide speed, as it is on Earth. Real flyers land under a parachute. Here a flare at the last
  moment brings the sink to 3–5 m/s and lands safely, which is the skill the suit asks for.

## Alternatives considered

- **An arcade glide** (a fixed sink rate, speed from W). Easier, but it would hide the frame's effects, which
  are the habitat's most distinctive physics.
- **Steering by yaw.** Wingsuits don't turn by yawing; a turn from the banked lift costs height, which is the
  trade the side conversation's design asked for.
