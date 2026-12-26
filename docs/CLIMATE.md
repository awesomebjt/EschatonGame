# Climate: How the Habitat Keeps Cool

Status: **a design; only the pipes on the struts and domes and the Heat Works are built** (`docs/decisions/0031-brine-pipes.md`, `0032-heat-works.md`). Speculative engineering, worked out so that what a player sees hangs together.
Figures are estimates to about one significant digit unless they come from the world itself (geometry, tower counts).

The weather to hold: an early spring day in northern France, 12 °C at the floor, 70% humidity, in the game's air of
1.5 atm (`src/world/air.h`).

## In short

- The light column gives light and no more heat than it must. All light still becomes heat where it lands, and since the
  "sky" is only more ground at the same temperature, **none of it leaves except through the radiators**.
- **The skyscrapers are the heat sinks.** Each draws air in at its crown, brings it down a shaft and lets it seep out
  through chilled walls in its lowest floors.
- One ring of brine joins them to radiators trailing from the south end. **The cold arrives from the north and the heat
  leaves to the south**, so the fresh air is made along the whole length and no end goes stale.

## The heat

| | |
|---|---|
| Lit surface: floor 803 km², caps 200 km² | 1,004 km² |
| Light absorbed, averaged over a 24 h day (visible light only, dimmer than the sun) | 45 W/m² → 45 GW |
| City, trains, people (a guess) | 12 GW |
| **For the towers to collect** | **57 GW** |
| Lamp waste at 75% efficiency, taken straight from the column | 15 GW |
| **For the radiators to shed** | **72 GW** |

The peak at noon is about three times the average, but the ring can run nearly steadily: the air alone (3.2 billion
tonnes) swings by under 1 °C between day and night. With no cooling at all it would warm by ~1.5 °C a day. The game's
20-minute day is brighter on average than a real one; the figures assume a real one.

## The ring

```
        SOUTH                                                              NORTH
  radiators ── Heat Works ══════ cold, inside the light column ═══════► north hub
      ▲   exchanger ▲                                                        │ three struts
      │             │ up the dome                              down the dome  │ (one a strip)
      └─ hot        │                                                        ▼
         pumps, pressure recovery                          pressure recovery, behind
         behind the mountains                              and under the mountains
                    ▲                                                        │
                    └═══ warm, under the strips ◄═══ towers ◄═══ cold ═══════┘
```

1. **Towers → south.** Warm brine, 10 °C, runs in tunnels under each strip to the south mountains.
2. **Behind the south mountains**, in the empty bowl under the cap: pumps, pressure recovery and storage.
3. **The Heat Works**, at the south apex. The ring's exchangers, on the axis, give the heat to the radiators' own loop. The brine leaves at 0 °C.
   (An exchanger only passes heat on: the cold comes from the radiators, so their loop needs a line in and a line out.)
4. **North inside the light column**, not round it: pipes outside would hide about a third of the lamp; inside they fill
   ~10% of its core. The lamp's 15 GW goes south in a **hot loop of its own**, at ~100 °C, where it needs least radiator.
5. **Down the three struts and out along the north dome.** The struts stand on the hub's fixed shell, which turns with the
   habitat, not on the spinning drum, so there are no rotating joints. The struts are at map x ≈ 0, 8,367 and 16,733; the
   strips' axes at 7,110, 15,477 and 23,843: each strut feeds the strip 18° (~1,260 m) from it.
   The south struts stand elsewhere: there the warm pipes come 42° round the dome.
6. **Under the north mountains**, through pressure recovery, and into the strips.

| The brine | |
|---|---|
| Flow | 1,420 m³/s, 474 a strip |
| In a strip | six 4.5 m pipes at 5 m/s: they must fit in a hull ~10 m thick, under a river 3 m deep |
| On a strut | six 3.2 m pipes at 10 m/s, in two layers outside the truss; in the south also the lamp's hot pair, 2.1 m |
| Pressure at the floor, from the axis | ~200 bar |
| Lifting it, if nothing were recovered | ~29 GW; with 95% recovered at each end, ~3 GW |

**Why north to south.** The supply runs south giving its cold away, and the return runs south beside it filling up. Every
tower's path round the ring is then the same length, so the flow shares itself out evenly without throttling (a
*reverse-return* circuit), and as the supply shrinks the return grows, so the same six pipes do for both all the way.

**Pressure** is the hardest part. Deep mines that send chilled water underground have the same problem, and the same answer:
machines that hand the pressure of the falling column to the rising one. The towers never see the 200 bar.

**It must not freeze.** Well-mixed air is ~20 °C colder on the axis than at the floor, about −8 °C, hence brine, not water.

## The radiators

~98 km² of two-sided panel at about 2 °C for the ring, and ~8 km² at ~100 °C for the lamp: **a flat blade as wide as the
cylinder and ~13 km long**, trailing from the south end. Fixed to the hull it turns with it, so
its outer edges pull at 1 g and it faces the other cylinder part of the time; standing still, edge-on, it would need a
joint that passes both loops across the spin. Several fins round the axis would
save length but no area, since they radiate into each other.

The Heat Works' window looks along the axis at the Moon (`docs/decisions/0034-the-window.md`), which one blade through the axis would
hide. So it must be two, with ~0.8 km between them: 13 km off, that is the Moon's 3.4°. It costs a tenth of the area, or ~1.4 km more length.

- Today: pumped loops and heat pipes, [~5 kg/m²](https://ntrs.nasa.gov/api/citations/19820007493/downloads/19820007493.pdf);
  carbon fibre is [projected at ~2.2](https://scholarworks.umass.edu/server/api/core/bitstreams/9f18d694-5b95-4a0e-bb3e-4224537f81d9/content).
  0.2–0.5 million tonnes.
- Near future: liquid droplet radiators, sheets of oil sprayed through space and caught again,
  [estimated at a sixth of a heat-pipe radiator's weight](https://ssi.org/wp-content/fbs/ssisp_v06n01_1986/73) at low
  temperatures. None has flown at any such scale. They would look best: a shimmering sheet behind the south cap.

## How a tower works

25,281 towers share the 57 GW: **2.3 MW each on average**, about the cooling plant of one large skyscraper.

```
      ╱╲   crown      intake behind the parapet: warm, used air from over the streets
     ┌──┐
     │▼ │  shaft      5 m square, in the core beside the lifts, 5 m/s
     │▼ │
     │▼ │  upper      offices and homes: they take fresh air from the shaft
     │▼ │  floors
   ┌─┴──┴─┐
   │◄─▼──►│  floors    air spreads round a gallery and seeps out through chilled fins
   │◄────►│  1–8       between the stone ones; condensate runs down inside
   ├──────┤
   │ shops│  ground    untouched: doors, shopfronts, lobby
   ╧══════╧
   mains, exchanger, cistern underneath
```

### 1. The crown breathes in

Fans behind the parapet draw in ~125 m³/s of the warm air over the roofs. This is the point of the shaft. Cold walls
alone would chill the street and leave a lid of warm, used air on top of it; taking air from above and giving it back
below keeps the two changing places. All the towers together pass the habitat's whole air through in **about six days**.

### 2. The shaft brings it down

About 5 × 5 m, 1–2% of a tower's floor, beside the lifts. The air warms by ~1 °C for every 100 m it comes down, simply from the
pressure, so it reaches the bottom at the street's own 12 °C. The offices and flats draw their fresh air from it.

### 3. The lowest floors chill it

Floors 1–8, from the top of the ground storey to about 40 m. Round their edge, inside the outer wall, runs a gallery that
the shaft feeds. The outer wall there is the exchanger: between the stone fins, where there is glass higher up, are
**metal panels of thin upright fins with brine in them**, ~12 cm deep. They fit in the 35 cm that the glass is set
back behind the piers (`RELIEF` in `tools/towers.py`).

The air passes out through them at a few centimetres a second, going from 12 °C to 4 °C as the brine goes from 0 °C to
10 °C. It has to be slow and the fins have to be many: bare walls could do the work only at far below freezing. If still air
turns out to carry the heat worse than assumed, the fins get deeper or small fans stir the gallery.

### 4. The street gets the cold

Chilled air is heavier, so it slides down the wall to the pavement as a soft curtain, then runs out along the streets:
**a breeze of ~0.3 m/s** from the strips into the old city, 3.2 km at most to the midpoint between two. It flows round the
circumference, where the Coriolis force only presses it up or down, not aside. Warmed and used, it rises over the old
city and drifts back to the crowns.

The strips are then the coldest place in the habitat, a brisk 6–8 °C in the street, and the middle of the old city the mildest.

### 5. The water runs down

Cooling the air that far wrings ~0.7 g of water from each kilogram: ~14 t a day from each tower, **4 m³/s from all**.
It drips down the fins to a gutter over the ground storey and a cistern below, for the towers' own use, the street trees,
fountains and the river. It is the habitat's rain, collected.

### 6. The cellar

The strip's mains pass under the streets. A branch 19 cm across feeds each tower's exchanger, which keeps the tower's
own loop, at building pressure, apart from the ring: a burst pipe floods a cellar, not a strip.

### Why the cooling is at the bottom

Chilling the air at the crown would make the whole shaft a falling cold column, and the towers would breathe with little
or no help. It costs more than it saves: brine pumped to the top of every tower, at up to 40 bar, to a place that is
already up to 4 °C colder, where the fins would ice. With the cold at the bottom its weight gives only ~8 Pa of the
~85 Pa needed, so **the towers need fans**: ~15 kW each, 0.4 GW in all, under 1% of the heat they move.

### By type

The load goes by the length of wall. Shaft sizes are for 5 m/s.

| Type | Placed | MW | Air, m³/s | Shaft, m² |
|---|---|---|---|---|
| Round92 (the commonest) | 4,770 | 1.6 | 87 | 17 |
| Loft60 (the lowest) | 1,957 | 1.9 | 105 | 21 |
| Slab104 | 1,313 | 2.9 | 157 | 31 |
| Tower224 | 845 | 2.5 | 140 | 28 |
| Slab240 | 547 | 3.3 | 183 | 37 |
| Spire400 (the tallest) | 87 | 3.8 | 210 | 42 |

The slabs' and round towers' podiums end at 16–24 m, so their upper panels stand back from the street and the cold air
crosses the podium's roof first: a terrace nobody lingers on, or a mossy, dripping garden.

### What else is on those floors

Behind the gallery is a deep, windowless inside: archives, cold stores, workshops, machine rooms, car parks. The wall between it and
the gallery is insulated.

### Through a day, and when it fails

- **Day and night** it runs nearly level; the air and the ground take up the difference.
- **Frost.** If humid air ices a side, that side's panels are switched to warm return brine for a few minutes in turn.
- **A tower stops:** its neighbours cover for it. **A strip's mains stop:** the other two hold the habitat, warmer
  round the dead strip. **The ring stops:** ~1.5 °C a day, so there are days to mend it, not minutes.
- **Fire:** the shaft reverses and becomes the smoke vent.

## The ends

The towers stop ~5 km short of each end. The pipes pass there anyway, over the dome and under the mountains, so branches
cool that air too: cold springs in the slate and a little snow under the north peaks.

## What a player would see

| | Where it would go |
|---|---|
| Louvres instead of glass on floors 1–8, streaked with damp, dripping gutters | `tools/towers.py`, `tower_strip` in `shaders/fs_building.sc` |
| Intakes behind the parapets, with turning fans | `tools/towers.py` |
| Mist at the towers' feet at dawn | new, near the camera only |
| A hum in the strips' streets, a cold hiss by the walls | `tools/sounds.py`, `src/audio/` |
| Pipes on the struts and fanning over both domes | **built**: `tools/brine_pipes.py`, `render::PipeRenderer` |
| Pumps and pressure machines in the bowls behind the mountains | a new module set |
| The exchangers at the south apex | **built**: `works` in `tools/forma_hub.py` |
| The radiator blade | outside the hull: only once there is a view of it |
| Snow on the north peaks, springs | the mountains' shade in `tools/paris_city.py` |

The next step that shows most for least work: the louvres (a change to one shader pattern, no new geometry).

## Open questions

- How evenly the old city keeps its temperature, 3 km from the nearest strip, is not worked out.
- Air rising and falling through kilometres in a spinning habitat is slow to organise itself. The towers mix the lowest few
  hundred metres; above that it is left to the day's own warm updraughts.
- How the two cylinders' blades are placed so they don't face each other.
- Whether the weather should be felt: breath, rain, colder strips in the sound and the light.

## Assumptions behind the numbers

Brine 3.9 kJ/kg K, 1,030 kg/m³. Air 1.86 kg/m³ at the floor. Panels: 30 m of height all round each tower, 8 W/m² K on ~19 m² of fin per
m² of wall. Radiators: emissivity 0.9 on both faces, facing empty space. Tower counts from
`world/manifest.json` on the default seed.
