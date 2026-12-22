# 0011: Factories and forest along the lateral lines, and trains on every line

Date: 2026-12-21
Status: decided. The number of trains, their timetable and speed round the cylinder, and the stations: see 0012.

## Decision

- **A straight belt from strip to strip along every lateral line**, 18 in all: 2 km of
  factories against each strip and unbroken forest between them, 2.4 km of it. The belt is
  1,378 m wide, two rows of sheds on either side of the rails. An avenue runs round it, which
  the old city's boulevards end at. 4,027 sheds stand on the default seed.
- **Nothing is built in the forest.** No street enters it; the river's quay streets, which run
  along both banks everywhere else, stop at its edge. The line crosses it in a cutting 24 m
  wide, kept clear for the trains. It is planted as thickly as the forests at the ends.
- **Twenty sheds**, 20 to 100 m wide, 100 to 300 m long and 8 to 15 m high, all lying along the
  axis, clad in corrugated steel in four colours, one to a shed. The halls are open: one can
  walk in at one end and out at the other.
- **78 trains of 101.5 m**: six on each track of the six lines round the cylinder, spinward on
  one track and against the spin on the other for ever, and one on each track of the three
  along the strips, turning back at the last stop. The same four cars, with a nose at each end.
- **They stop for 10 s at every crossing.** Between stops they speed up at 1.3 m/s², coast for
  at least 15 s and brake as gently, with the acceleration itself eased in at 0.8 m/s³.
- **Top speed 236 km/h along the axis and 160 km/h round the cylinder**, where a passenger's
  weight is the limit: between 0.6 and 1.5 of what it is on the floor (`TrainService` in
  `src/game/trains.h` has all of these).
- **A train's place is a pure function of time**, the server's in a session. Nothing about trains
  is sent. A player aboard reports where they are in the train instead (protocol version 2).
- **A rider is simulated in the train's frame** (`ecs::Passenger`). Standing still in a car at
  236 km/h is standing still, to the last bit.

## Why

- **The two limits.** 1.3 m/s² is a brisk metro's, about what standing passengers put up with
  while holding on. Over 4.4 km between stops it allows 65.6 m/s with 15 s of coasting. Round
  the cylinder the stops are 8.4 km apart and 1.3 m/s² would allow over 90 m/s, but there speed
  changes weight, (ωr ± v)²/r: at 90 m/s spinward everyone would weigh 2.1 times as much, and
  going the other way 0.3 times. 1.5 is a steep turn in an airliner, and is held for two and a
  half minutes at a time; anything more isn't a commuter train. 0.6 is the matching limit the
  other way, and gives nearly the same speed (44.8 and 44.1 m/s).
- **A rotating frame needs one more term for that.** On the flat map a train round the cylinder
  runs straight; the curve it really follows shows as v²/r in the radial direction. The player's
  own Coriolis term gave only 2ωv. `RotatingFrame::acceleration` has both now.
- **Rectangles** replaced the first version, wedges 3 km long that widened from one row of sheds
  at the strip to three: the request was for blocks as wide at one end as at the other, and
  shorter.
- **The forest is the generator's, not chance.** `place_trees.py` makes the largest green
  expanses into forest. These would have crowded the parks out of that list, and a quay or a
  superblock's streets could have cut one in two, so `factory_city.py` lays them out and the
  manifest lists them (`forests`).
- **Between the factories that face each other along a line**, not between neighbours along a
  strip. The other gaps are the old city: forest there too would have left 44,000 of its
  buildings, and wanted 14 million more trees.
- **Sheds stay along the axis**, so they never need bending round the cylinder: 100 m across it
  sags 0.3 m, 300 m would sag 2.8.
- **Pure function of time**: no state to store, sync or drift; tests can ask for any moment; and
  a player who joins sees the trains where everyone else does.

## Consequences

- The old city lost ground to the belts: the default seed has 461 roundabouts (it had 646), 18
  of the 26 domes, 167,000 of the old city's 232,000 buildings and 205 of 249 bridges.
- No lateral line passes through the old city any more, so nothing there has to keep out of its
  way, and no pillar stands in a roundabout.
- There are 4.52M trees instead of 2.4M. A view across one of the new forests takes about
  9 ms of GPU time (RX 7600, 720p), as one across the end forests did before; at street level the
  difference is 0.2 ms. `trees.bin` is 45 MB.
- **There are no stations.** The trains stop over the bare plots, 17 and 27 m up. A door's steps
  come down to the guideway's kerb, so one can board from the guideway, but the only ways up
  to it are noclip and the console (`Trains.board`).
- A moving train throws whoever it hits off the track. There is no damage yet.
- Trains keep their distance by the timetable alone; nothing looks ahead. `physics_check` runs
  two cycles of every train and checks they never come within 3 km of one another on a track.
- The server must be rebuilt along with the client: version 1 of the protocol is refused.
- Trains cast no shade, and have no sound.

## Alternatives considered

- **1 g ± 0.25** on the lines round the cylinder: 24 m/s (86 km/h), over six minutes from one strip to the next instead of under four.
- **Banking** can't help: the extra weight points straight down through the floor already.
- **Turning the trains round** at the ends of the strips: with a nose at each end there is no need.
- **Physics bodies for the trains**, carrying the player by friction: at 65 m/s the contact solver
  would have to hold a passenger to a floor that moves half a metre a step.
- **Forma models for the cars.** They are swept sections with openings, so `tools/trains.py`
  writes the meshes directly, with collision, doors and LODs from the same dimensions.
