# 0044: Tubes and Flaps

Date: 2026-12-26
Status: decided

## Decision

Much of the habitat's electronics had to come up from the Moon, whose industry makes nothing finer than a cathode ray tube. So there is no
flat screen anywhere in the world, and what need not be electronic isn't.

- **Every monitor is a monochrome tube**, deep in its case, its glass dark green or brown where the beam isn't: **green** for one that only
  shows something (the control room's bank of nine, the gates' desks, the radio shops' sets, a car's dash), **amber** for one that somebody
  works at (the hub's and the old city's office desks, the control room's consoles, reception desks everywhere).
- **The boards at the stations, the hub and the gallery are clockwork**: letters and words on split cards that fall over a hinge, times on
  number wheels that roll behind a window. What is always the same (titles, headings, a pad's number) is enamelled on. Nothing on them
  shines; a lamp under the hood over the face lights it, and by day the day.
- **Tills** ring up on cards behind a window. **Cars** have two dials and a small tube. **People read paperbacks**, not telephones.
- The **player's tablet** is as it was, an exception.

## The boards

What a board says is still worked out from the timetables when it is looked at (0036), and so is how it moves: nothing is kept.

- **Wheels** (`SignWheel`) are a function of the seconds left. In the last 0.25 s of each second the wheel of units turns to the next figure,
  and the others with it when it passes 0.
- **Cards** (`SignCard`): `SignSystem::rows` compares what the board says with what it said `k_settle` (2.4 s) ago, and if that differs finds
  when it changed by halving the interval. From then a printed card (a line, a status) falls once, in 0.3 s; a letter's drum turns through
  the alphabet, 24 cards a second and always the same way, each letter starting a little after the one before; the wheels spin to where
  they will have to be 0.8 s on.
- So a board is right when the console sets the clock, and is seen to change at the same moment by everyone in a session.
- `render::SignRenderer` draws a falling leaf squashed toward its hinge, over the halves of the new and old cards behind it, and a
  wheel's figures cut at its window's edges and darkened there. It is flat, all of it: from the pavement one can't tell.
- The light is worked out on the CPU, into the colours: warm and strongest at the top. A street sign's paint is lit in the shader as before.

## The tubes

`tools/forma_tubes.py` has the case and glass, for the hub's furniture and the module sets, and `shaders/phosphor.sh` what is on it: rows of
characters 5 dots by 7, a trace, bars or a sweep, with the beam's lines and the band that crawls up as the picture is redrawn, all of
which fade to their average before they are smaller than a pixel. In the hub they are two materials (`screen`, `amber`); in a module set the
palette's last two colours, `p16` and `p17`, whose own light of 2 says that they are tubes (`forma_kit.TUBES`). Which monitor shows what goes by
its place. Give a new one with `Kit.tube(...)` or `Props.tube(...)`.

## Not in it

The text on the tubes can't be read. (The boards clatter and tick since: `src/audio/CLAUDE.md`.)
