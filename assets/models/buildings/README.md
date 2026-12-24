# LOD0 building models

Detailed exteriors for the 20 building types of the old city and the variant `Court65Diner` (shopfronts at one
corner; `docs/decisions/0021-corner-diners.md`), drawn within 120 m of the player
(the LOD0 band in `world/prototypes.json`). Past that, the game steps down to the
prototype LOD1 from `world/prototypes.bin`, then LOD2/3.

Generated. Don't edit by hand; change `tools/forma_buildings.py` and rerun:

```bash
cd tools && python3 forma_buildings.py            # all types, ~25 s
cd tools && python3 forma_buildings.py --types Court80,Wedge
```

Needs the `forma` CLI on PATH and numpy. Rerun after any change to `BUILDING_TYPES`
in `paris_city.py` or to the facade constants in `prototypes.py`: the engine refuses
a model whose name or height no longer matches the manifest, and draws the greybox.

## Layout

```
index.json              what the engine reads: type -> glb, material palette, stats
NN_<name>/lod0.glb      the model; NN is the building type index
NN_<name>/units.forma   its Forma-Pipe source, unit by unit, with placement counts
```

## What a model is

Built from the same `prototypes.BuildingPlan` as the greybox LODs, the glazing, the
interior rooms and the collision shell, so footprint, height, window bays, doors,
courtyard pillars and the passage are identical. The outer wall face is
`prototypes.built_footprint` (1.25 m inside the plot at the sides and back), nothing rises above the type's height, and projections (balconies,
cornice) stay within 0.75 m of the wall.

- Wall slabs with the arched openings cut through, rusticated ground floor
- Plinth, string courses, quoins, bracketed main cornice
- Moulded window surrounds with sills; keystones, hoods and pediments by floor
- Stone balcony with an iron railing on the 2nd floor, and the top floor of 5+ storey types
- Window casements (the glass is the prototype glazing part, 8 cm behind the face)
- Door and carriage-arch surrounds; doorways stay open for the player
- Courtyard types: an arcade of basket arches on every floor, parapets above the ground floor

Each piece is evaluated with `forma eval --strict` (watertight, manifold) and placed
by the generator; see the docstring of `tools/forma_buildings.py` for why.

## glb conventions

glTF Y-up: building-local (x along the street, y into the block, z up, origin at the
middle of the street edge) is `(x, -z, y)` of glTF. One primitive per material, named
`facade`, `trim`, `roof`, `iron`, `frame`; POSITION, NORMAL and TEXCOORD_0 (metres,
phased per wall like the prototypes). No tangents; the loader derives them.
