# 0013: One scaffold end, for cargo, and cars that come when called

Date: 2026-12-21
Status: superseded by 0015 (the scaffold, its elevators and trams are gone; hubs at the apexes
instead). It had replaced what 0012 says about the scaffolds' number, the lifts, the shuttles and
the hatch.

## Decision

- **Only the north end has scaffolds.** North is +y, y = 32,000 (`station_shapes.NORTH`, the
  strips' last stations): three masts, one to a strip. The south end's stations keep a plain
  concourse. On the minimap north is at the top.
- **The hatch is 8 m across**, its middle 4.3 m over the deck: enough for a cargo capsule of the
  size that would fit inside a Starship (taken as 7.6 m across and 12 m long), lying on a 0.5 m
  cradle.
- **One freight elevator a mast, 13 m square**, centred in it, with doors 8 m wide and 8.3 m high
  on two opposite sides: toward the concourse at the foot, toward the arm at the top. It is 0.25
  m/s² and 72 km/h as the lifts were, so 4 min 45 s up.
- **One tram an arm: a glazed cab and a 15 m flatbed** with three cradles shaped to the capsule,
  24.6 m in all, 216 km/h. The arm's cage is 13.6 m wide and 9.8 m high so that a capsule on the
  flatbed passes through it; walkways either side, behind screens at the docks.
- **A crane over the head of the mast** (rails, a bridge and a trolley, parked clear of the car)
  is where a capsule will pass from the elevator to the flatbed. It is modelled, not working.
- **Neither car moves until it is called.** A button by each landing's gate calls it there, one
  inside sends it to the other end. Pressing is **E**, looking at the button within 2.5 m
  (`TrainSystem::aimed`). A call while the car is busy is kept until it is free; one to where it
  already stands open, or is already going, does nothing.
- **A car's story is the trips it was called for** (`game::Call`: from, to, when its doors start
  to close, when it is free again). Its place is a pure function of time and the last trip, as a
  train's is of time alone. In a session the client sends a trip without applying it; the server
  takes it only if it follows on from the last (from where that went, no sooner than it was free),
  keeps the last two and relays it to everyone, the sender too, on the reliable channel; a
  newcomer gets them after the welcome. Protocol version 4.
- **F3** shows the lines of numbers along the top of the screen, the yellow one a passenger sees
  included; they are hidden by default. **TAB** lowers the gaze 12° and raises a tablet in the
  left hand, blank until it shows the map (0014).

## Why

- **One end** gives the habitat a front door, and the other end the mountains alone. The axial
  maglev's express already runs end to end, so nothing is far from it.
- **On call** is what a freight elevator is, and what lets a player see a car come to them. A
  timetable of four-minute rides would mean waiting up to eight.
- **A trip, not a state, on the wire.** Sending the car's state would need the server to simulate
  it. A trip is a few bytes, every client derives the same motion from it, and two players
  pressing at once can't both win: the second trip doesn't follow on from the first, so the server
  drops it, and the button still offers the call to whoever lost.
- **0.25 m/s² still.** At the top a passenger weighs a thirtieth of a g; an elevator that drops
  away faster leaves them floating.

## Alternatives considered

- **Keep both ends, or the four lifts.** Asked against: the ends were to differ, and a car big
  enough for a capsule fills the mast.
- **A car that is summoned and goes back home after a while.** Unasked for, and it would move by
  itself between calls, which is what this replaces.
- **Physics for the capsule now.** There is no capsule yet; the cradles, the crane and the hatch
  are where it will go.
