# Bridge stonework

The Art Deco limestone of the bridges: five modules, each at the buildings' four LODs. A
bridge is a row of them (`paris_city.plan_bridges`, exported to `world/bridges.bin`); its
roadway is terrain.

Generated. Don't edit by hand; change `tools/forma_bridges.py` (looks) or
`tools/bridge_shapes.py` (dimensions, shared with the collision) and rerun:

```bash
cd tools && python3 forma_bridges.py                 # all modules, under a second
cd tools && python3 forma_bridges.py --types span,pier
```

Needs the `forma` CLI on PATH and numpy. After changing `bridge_shapes.py`, the manifest's
collision boxes need rewriting too: any `export_chunks.py` run does it.

| Module | What it is | Triangles, LOD0 / 1 / 2 / 3 |
|---|---|---|
| `span` | an arch between two piers: parapets, footways, spandrels, ribs | 4,092 / 1,148 / 244 / 124 |
| `pier` | four pillars across the bridge; the outer two end in stepped pylons | 884 / 372 / 132 / 72 |
| `abutment` | the land end of the arches, with larger pylons and a sunburst | 1,084 / 348 / 84 / 60 |
| `wall` | the solid approach: retaining walls and parapets | 1,672 / 336 / 96 / 72 |
| `pylon` | the pair where the parapets start | 376 / 120 / 72 / 24 |

LOD bands are 120, 400 and 1,200 m. `index.json` lists the files, the bands and the stone's
colour. Conventions are in `docs/WORLD_PIPELINE.md` → "Bridges".
