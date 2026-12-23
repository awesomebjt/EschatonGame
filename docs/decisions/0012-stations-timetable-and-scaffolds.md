# 0012: Stations one can change trains at, a timetable in step, and a way up to the end caps

Date: 2026-12-21
Status: decided. Replaces what 0010 and 0011 say about the lines' heights and tracks, the number
of trains and their speed round the cylinder. What it says about the scaffolds, the lifts, the
shuttles and the hatch is superseded by 0013, and that in turn by 0015: there are no scaffolds now.

## Decision

- **A station on each of the 18 plots**, a cross. The line round the cylinder passes 17 m up with
  a platform outside each track; the strip's line crosses 5 m above it, with a platform outside
  each of its local tracks. In every corner one straight ramp, 1 in 13, joins the two platforms
  that meet there. Off one train, along the platform, up or down the ramp, onto the other: no
  steps. Stairs go down to the street from the lower platforms' ends.
- **Platforms are level with the trains' floors**, 8 cm from their sides, so the steps that slid
  out under the doors are gone.
- **Three tracks along each strip.** The middle one is the express's, from end to end without a
  stop. On either side a local goes back and forth, stopping at every crossing.
- **Every track round the cylinder has as many trains as stops** (three), evenly spaced, which
  leave, run and stop together. There are 45 trains in all, where there were 78. (Since 0017 the locals run round a circuit, 75 in all.)
- **One timetable.** A round train stops at each station every 258 s. Each local stops at a
  station 45 s after the round trains there, or 45 s before them: one of the two tracks for those
  going up the ramp, the other for those coming down.
- **At the six end stations a scaffold goes up from the concourse to 100 m below the light
  column** (3,864.8 m), with four lifts. From its top a second one, level and at right angles to
  the first, runs 8.9 km over the mountains to the end cap, with a walkway and two shuttle cars.
  It ends at a hatch 5 m across against the metal.
- **Lift cars and shuttles are trains** to the engine (`game::Service`): a place that is a pure
  function of time, riders simulated in their frame, sent as an offset within it. That offset has
  a height now, so the protocol is version 3.

## Why

- **In step means at the slowest one's pace.** Everything has one beat, H = 129 s: a local's run
  between two stops and the stop itself. The round trains stop every second beat, and take the
  time that leaves them, so they do 138 km/h instead of the 160 their passengers would put up
  with.
- **45 s** is a walk of 38 s from the middle of one train to a door of the other, measured by
  `physics_check`, and a little over. The trains wait 10 s, so there are 11 s to spare.
- **139 m/s (500 km/h) for the express.** Nothing about the passengers limits it: motion along
  the axis changes no one's weight. It is what a maglev does in air as thick as this. 22 km take
  267 s, where the locals need 646.
- **The strips' lines came down from 27 m to 22.** Five metres is what the ramps can climb at
  1 in 13 in the length of a platform, and leaves 0.45 m over a train's roof under the girders.
- **The lifts are slow on purpose.** Rising at 20 m/s pushes sideways with 0.2 g (2ωv), and at the
  top a passenger weighs a thirtieth of what they do below. A lift that started down at more than
  a third of a m/s² would leave them on the ceiling. It takes four and a half minutes.
- **A shuttle, because the arm is 8.9 km.** On foot that is 37 minutes. One can still walk.
- **The scaffolds are rigid**, unlike the lines. Beside the axis a metre round the cylinder is
  thirty on the map, so vertices laid on the cylinder one by one would be fanned out. A
  scaffold's modules, its cars and its collision boxes are placed in the straight frame of the
  plane they stand in (`src/world/rigid.h`), and the collision gathers in local metres there.
- **The arm is a cage.** A jump at the top lasts half a minute, and beyond the bars is a
  fall of 3.8 km.

## Consequences

- `export_chunks.py --maglev` writes the lines, stations and scaffolds of an existing world in
  17 s; nothing in the chunks changes.
- **The server and every game must be updated together**: protocols 1 and 2 are refused.
- A module of the scaffold is less than a pixel wide from a few km off, and broke into dashes.
  Beyond 700 m each is drawn as a blended ribbon as wide as it is and as solid as its steel
  (`vs_lattice`/`fs_lattice`; `lattice` in the models' `index.json`), which is steady.
- About half a millisecond of GPU time (RX 7600, 720p); 4.4 to 6.5 ms where it was measured.
- A round train calls at a station every 258 s on each track. With twice the trains, and faster,
  it was every two minutes.
- `physics_check` changes trains in every corner of a crossing on foot, both up and down, and goes
  from the concourse to the hatch and back at both ends. It runs in parts now (`world`, `trains`,
  `near`, `far`), which can go side by side.
- The hatch doesn't open: there is nothing behind it yet.
- Beside the light column it is no brighter than on the ground; the lighting takes the column for
  a line, without the falloff near it.

## Alternatives considered

- **Both locals after the round trains**: everyone going up would have a choice, and everyone
  coming down would wait three and a half minutes.
- **Escalators or lifts between the platforms**: the request was for a ramp.
- **An express that runs through on a local's track**: it would be behind one within two stations.
- **A faster lift with a floor that turns**, so that the sideways push points down: not at 4 m of
  car, and it would have to turn back for the doors.
