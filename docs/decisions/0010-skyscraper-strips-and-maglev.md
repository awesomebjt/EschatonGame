# 0010: Three strips of skyscrapers, and the maglev lines that join them

Date: 2026-12-21
Status: decided. The lines' heights and tracks, and the stations: see 0012.

## Decision

- **Three strips, a third of the circumference apart.** Each is 2 km wide and 22.4 km long
  (one is 22.8), from about 4.8 km from one end of the cylinder to 4.8 km from the other. They
  are laid out like Manhattan: avenues along the strip, streets across it every 100 m, blocks
  between. The old city stops at an avenue round each strip, which its boulevards run into.
- **Stations every 4.4 km**, six to a strip: a plot of 224 × 178 m of bare lawn in the middle
  of the strip, with streets round it. The manifest lists them (`maglev.stations`).
- **Two sets of straight lines.** One runs down the middle of each strip, 27 m up, over a mall.
  One runs round the cylinder through each row of stations, 17 m up, in a corridor kept clear
  through the old city (since 0011, through factories and forest instead). They cross over the
  stations' plots.
- **Twenty towers, 60 to 400 m**, all square or rectangular, stepped back in tiers with a box,
  pyramid or spire on top. The shortest is twice the old city's typical 30 m. About 26,000
  stand on the default seed.
- **The skyline is a wave.** It crests at each station and dips midway, lower toward the
  strip's edges, with noise of a few blocks' size and some of each building's own.
- **The two tallest types carry the monuments' light** at night: 403 of them, mostly around
  the stations, so each station is a cluster of stars seen from across the cylinder.
- **No two bridges may share ground.** Of any two boulevards where one's stonework would stand
  in the other's road, one goes (four on the default seed).

## Why

- **22 km from exact 4.4 km steps.** Five steps between six stations is 22 km. The towers go a
  couple of blocks past the first and last, so those stations aren't at the city's edge. "Four
  kilometres from the ends" is measured from the forest strip, where the city starts.
- **Where the strips are** (axes at x = 7,110, 15,477 and 23,843) was searched for every 10 m
  round the cylinder. There the river misses every station's plot, and the avenues cross it at
  25° or more, one crossing at a time.
- **The strips are fitted into the finished network** rather than being laid first. Everything
  outside them, the river and most of the old city's plan with it, stays as it was; hubs in or
  too near a strip go, and their boulevards are cut off at the edge avenue. The old rule that
  hubs come in fifties went too: 646 are left, and their sizes are the nearest to 31 : 17 : 2.
- **Two heights** let the lines cross without a junction. The lower one clears every bridge and
  all but the domes; the upper one clears a train on the lower.
- **The shader draws the storeys.** Modelled windows on 100 storeys would be 100k triangles a
  tower. One quad between two piers, with the pattern drawn in `fs_building`, is the same at
  60 m as at 400, so towers need no Forma models, and a world with them has fewer triangles
  than before (they replaced more old buildings than they are).

## Consequences

- Changing the strips, the lines or the skyline needs a full export (about 8 minutes).
- Five of the 6,353 pillars stand in a roadway, all at roundabouts that a line crosses off
  centre, where no span reaches from kerb to kerb.
- The 32 domes are 26 now, and the 800 monuments 646.
- A plot reserved for a station has the pillars of both lines on it, 33 m apart. A station
  can take the place of those modules; `clear` in the manifest keeps hills and trees away.

## Alternatives considered

- **The strips first, the old city around them.** Cleaner in principle, but it reshuffles every
  hub, boulevard and park of the default seed for no visible gain.
- **Lines on the boulevards**, which bend at every roundabout. They were asked for straight.
- **Forma models for the towers.** Possible later for the lowest storeys, where the eye is; the
  prototype's piers, portals and spires hold up at street level.
- **One light on every tower.** 26,000 would drown the monuments (0006).
