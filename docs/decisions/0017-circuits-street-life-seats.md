# 0017: Local circuits with transfer tables; street life; seats; sparser forests, more clearings

Date: 2026-12-23
Status: decided

## Decision

- **The locals run round a circuit.** A strip's two local tracks are one loop: up the track at +x
  (keeping right), down the one at −x. Past either end station a **transfer table** carries a train
  from one to the other: a 104 m deck on a fixed frame of five cross girders, 88.5–192.5 m out from
  the station, sliding 16.4 m. A circuit has as many trains as stops (twelve), a hop (129 s) apart
  and in step, so 36 locals run where 6 did, and every crossing has one each way every hop. The
  express still runs end to end between them. 75 trains in all.
  - **A turn takes exactly a hop**, so the circuit stays in step: from the end station, its dwell, onto
    the deck (12 m/s), a pause of 4 s while it locks, across (1.5 m/s, 0.25 m/s², 0.25 m/s³), a
    pause, back off into the station's other side (the line is extended 88 m past the end stations
    with two-track spans for it), and the rest of the hop there with its doors open, before the
    next leg's dwell. `TrainSystem::add_circuit` refuses a circuit whose turn doesn't fit a hop, or
    whose table isn't back in time for the next train, and the strip falls back to two shuttles.
  - **Connections**: a local stops at a crossing 45 s after the round trains and the next 84 s
    before the round trains after (a hop less 45 s). The 45 s walk stays the shortest.
  - **The tables are a function of the clock too** (`table_x`): they follow the latest train to start
    the turn. The engine moves the deck modules (`table_deck` in the stations' modules) each frame;
    the frame is static and collides, the deck doesn't.
  - **The concourse at the strips' ends was raised** to 4.75 m over the running surface (its
    underside at 4.35; the trains' roofs are at 3.05, the platform roofs at 3.8), so the trains to
    the tables run under it. Stairs of 24 risers go up from the islands and the outer platforms in
    the last bay, whose roofs went; the landing pad went up with it, and the craft's routes with the
    pad.
- **Street life**, placed offline by `tools/street_life.py`, low-poly figures from `tools/figures.py`:
  people on the pavements (one per 13 m of curb, a third in pairs), platforms, concourses and a
  quarter of the benches; parked cars in bays at the curbs of straight streets (55%, 8% with a
  driver); traffic on lanes that are closed loops along the boulevards, avenues and works roads,
  keeping right and going counter-clockwise round the roundabouts; flocks of pigeons wheeling
  within 200 m of the ground. Moving cars and pigeons are pure functions of the clock, like the
  trains, so a session agrees on them for free. Cars collide with the player as boxes and a moving
  one throws them aside; people and pigeons don't collide.
- **Riders**: a share of the seats in trains (35%) and craft (40%) have someone in them, a pure
  function of the seat (`seat_taken`).
- **Seats answer E.** One sits with the eye 1 m over the cushion, held to the vehicle, free to look
  round; E stands up. On a craft's flight back to the hub a rider is seated and held whatever they
  do, and freed when it docks.
- **The forests are a fifth thinner again**: one tree per 39 m² (2.88M forest trees), and the
  **clearings 20–30 m across, as many as fit 500 m apart** (477), 4 m clear of trunks.

## Why

- **A circuit, not shuttles**: more trains on the same track and no reversing in a platform. A
  shuttling local must sit out the other's run on its track; trains that follow one another round a
  loop can be a hop apart.
- **A transfer table, not a loop of track.** A balloon loop round the end of a strip needs a radius
  the trains can take at speed, and the strip ends in an avenue 215 m past the end station. A
  table fits in 104 m of the mall beyond the station plot and needs no new curve in the guideway,
  which is all straight modules.
- **Raised concourse**: the trains to the tables have to pass the end of the station, where the
  concourse stood at platform level.
- **Seated and held on the flight back**: the docking rolls the craft to match the drum and swings it
  under its harness; a rider standing through it was thrown through the cabin wall (the step's
  carrier forces are too large for the controller there). Seated, the rider moves with the craft
  and no physics runs on them.
- **Street life offline, in flat files**: it is millions of records, and placement wants the
  generator's geometry (curbs, lanes, bridges, benches, roofs), which the engine doesn't have.

## Alternatives considered

- **Turning loops at the ends**: too big for the space (above). **Crossovers with reversing in the
  station**: still a stop of half a minute and a driver at each end, and a reversing train blocks
  its platform for longer than a hop allows at twelve trains.
- **Cars that follow one another and stop at crossings**: wanted later (TODO.md); a pure function
  of time was the simple thing that keeps a session in agreement.
