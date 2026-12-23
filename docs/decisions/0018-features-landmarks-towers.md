# 0018: Strip features, statues and domed halls, glass towers, narrower factory belts

Date: 2026-12-23
Status: decided

## Decision

**Factory belts are one block deep each side of the line.** `factory_city.ROWS` is 1: a row of
sheds either side of the lateral maglev line, so a belt is ~0.7 km wide over its avenues (was
1.38 km), and the forests between the factories are as narrow. The old city takes the ground given
back (547 hubs on the default seed, from 461).

**The forests are thinned by another tenth**: one tree per 43 m² (`FOREST_SPACING` 6.59 m).

**Features in the strips** (`grid_city.plan_features`, `tools/feature_shapes.py`). Where the strips'
towers are lowest, six stretches are given over to something else, chosen by the seed:

- every kind once, and two more drawn by `pc.sub_rng("features")`;
- at most one between any two stations, on one side of the axis, centred on the skyline's trough
  midway between them;
- judged by the mean `skyline()` over a park's footprint, the lowest first. A site the river comes
  near is passed over.

Each site takes columns 1 and 2 from the mall (column 0 and 3 stay towers). Its blocks are not
filled, and the streets across it are left out. All but the stadium also lose the avenue between
the two columns.

| Kind | Rows of blocks | What it is |
|---|---|---|
| stadium | 3 | a 230 × 180 m football stadium in column 1; an asphalt car park in column 2 across the kept avenue, which `street_life.py` fills (rows, two cars in three) |
| park | 20 (2 km) | a "Central Park": all green, so `hills.py` raises it and `paths.py` gives it paved paths and benches; `place_trees.py` plants it on its own (`grove`): 9 m spacing, thinned by 260 m noise from close wood to open meadow |
| fair | 4 | an amusement park on paving: a Ferris wheel, a roller coaster, a drop tower, carousels, a swing ride and teacups in a 3 × 3 grid, booths round the small rides and along the midways, two low halls, a gate at each end |
| zoo | 6 | 12 lawn enclosures (3 × 4) behind railings on paved walks, holding elephants, giraffes, zebras, ponds, rocks or an animal house; kiosks and gates |

The models (`tools/forma_features.py`, `assets/models/features/`, 25 modules) are rough on
purpose. They are a module set like the benches (`features.bin`, the manifest's `features`
block, which also lists the sites).

- Colour comes from a 16-entry palette in `index.json`: materials `p0`–`p15`.
- `vs_bridge` maps `p<k>` to `u_palette[k]`, drawn as paint.
- The rides turn as a pure function of the clock (`move_rides` in `main.cpp`). A type's `spin` in
  the manifest says how:
  - carousels, swings and teacups turn about z, through the instance's heading;
  - the wheel turns about its x axis, through `u_spin` in `vs_bridge`;
  - the wheel's cars go round its axle and hang level.

Zoo, fair and stadium sites are in `place_trees.clear_mask`, so no hills, paths or trees reach
them; the zoo's enclosures are bare lawn.

**Statues and domed halls** (`tools/landmark_shapes.py`, `tools/forma_landmarks.py`,
`assets/models/landmarks/`). The gold cylinders and off-white domes are no longer baked into the
terrain. The platforms stay, and a module stands on each one (`landmarks.bin`, the manifest's
`landmarks` block).

- **S and M:** a bronze statue on an Art Deco pedestal, chosen and turned by a hash of the
  roundabout's position and the seed:
  - Goddard with a slim finned rocket;
  - Edison raising a bulb;
  - Einstein holding a model atom;
  - a 1960s astronaut holding his helmet;
  - an engineer in a stand-up-collared jacket holding a graphics card.

  The figure is 3.3 m tall on S, 6.5 m on M; the top is 5.3 / 10.1 m over the platform.
- **L:** a domed hall with the old dome's colour and footprint (65 m), 105 m to its gilt finial:
  - a 24-bay drum with stepped buttresses, pinnacles and lancet windows;
  - four pointed portals;
  - a pointed ribbed dome and a lantern.

The manifest's `monuments` heights follow, so the night lights sit on the statues' heads and the
halls' finials.

**Towers restyled** (`tools/towers.py`, `fs_building`'s `tower_strip`). They are now postmodern
glass with Gothic and Deco embellishment rather than 1930s New York:

- **Fins:** 0.6 m, 0.35 m proud of the glass (were 1.2 m piers, 0.5 m).
- **Curtain wall:** tinted reflective glass, one tint per tower from its seed (sea green, grey,
  bronze or deep blue). The spandrels are the same glass, opaque and darker. The frames are silver
  or bronze.
- **Lancets:** every twelfth pair of storeys is a double storey of equilateral lancets on centre
  mullions, fading to the plain grid far off.
- **Pinnacles and finials:** a Gothic pinnacle stands at each corner of every setback, and a finial
  on every fourth fin over the parapet (LOD0).
- **Crowns, all glass:**
  - `box`: a hipped glass lantern;
  - `pyramid`: a steep glass spire on a stone drum;
  - `spire`: an octagonal glass lantern and cone under a needle held by four flying ribs.
- **Finishes:** towers draw from their own four facades (`use="tower"`: limestone, white stone,
  silver, bronze). `world::Facade::use` replaces `factory`, and `k_max_facades` is 12.
- **Massing:** eleven of the twenty types were the 1930s setback profile under the new skin, so a
  later pass reshaped them:
  - Five became slabs (`Slab72`, `Slab104`, `Slab136`, `Slab180`, `Slab240`). Each is a podium
    the plot's width, then a thin slab 17–21 m deep. One kind is crowned by a glass roof sloping up
    to the back (`wedge`). The other has a pitched glass roof between stone gables, with a
    pinnacle on each (`gable`).
  - Six became round (`Round92` … `Round332`): glass drums on a square stone base, stepping in once
    or twice. One kind is crowned by a glass dome and a stone lantern (`dome`). The other has a
    glass cone ringed by pointed fins (`coronet`).
  - Nine keep their setbacks.
  - A drum's facets are each a bay wide, with half a fin at either end, so the fins fall on the
    corners. Its uvs run on round the drum (`_ArcFrame`), so the shader's grid doesn't jump at a
    facet.
  - Far LODs use fewer facets: 8 at LOD3.

## Why

- **Sites at the troughs.** The skyline is lowest midway between stations, so a feature there
  costs the fewest towers and reads as a gap in the wave. Taking whole rows of blocks keeps every
  street and avenue meeting square, with nothing re-planned.
- **The palette.** The fair wants a dozen bright colours, which the five fixed module materials
  can't give. A per-set palette costs one uniform array and no format change.
- **Rides as module instances.** Moving them like the transfer tables' decks keeps them in the
  same draws.
- **Reshaping types, not adding them.** The reshaped types keep the old footprints and heights,
  so the strips' layout, the instance tables and the factories' indices (40–59) don't move. Only
  the prototypes and seven names in the manifest changed. The three massings alternate up the
  height scale, and `fill_block` picks among the three types nearest the height wanted, so
  neighbours mix.
- **Statues as modules, not baked terrain.** Baking meant one solid shape per size. Modules give
  any number of figures at four LODs, and they collide.

## Alternatives considered

- **Features as superblocks of the old city.** They would compete with the green share, and the
  old city has no wide straight frontage for a 2 km park.
- **Turning the wheel by a per-instance matrix.** It needs a second instance layout. `u_spin` (one
  axis per draw type) covers the wheel, and the cars move as ordinary instances.
