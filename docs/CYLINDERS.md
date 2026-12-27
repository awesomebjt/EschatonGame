# The Other Cylinders

The worlds besides the first: their seeds, their names and what each is like. **Lakeland is the second of the pair** (the user's decision): it turns the other way, and the ferry goes there
(`docs/decisions/0053-crossing-to-the-other-cylinder.md`). The other two aren't decided on; they were made to try how far the generator's settings go
(`docs/decisions/0041-many-cylinders.md`). Their data isn't in the repository. Everything needed to make one again is in its settings file, and
it comes out the same each time as long as the generator does.

| Name | Seed | Settings | Status |
|---|---|---|---|
| First Cylinder (no name yet) | 7 | `tools/cylinders/first.toml` | The game's world, in `world/` |
| **Lakeland** | 11 | `tools/cylinders/lakeland.toml` | The second cylinder, in `worlds/lakeland/` |
| **Foundry** (tentative) | 23 | `tools/cylinders/foundry.toml` | A trial |
| **Highland** (tentative) | 42 | `tools/cylinders/highland.toml` | A trial |

## What they are like

**Lakeland**, seed 11: water everywhere, long parks and a low city. A river of 3 laps, 40–180 m wide, and 16 lakes 250–850 m in radius. 16% of
the blocks mid-map are green, and the green begins 7 km from each end. Hills to 28 m, short factories (1.3 km), a skyline three quarters
as high. It turns the other way (`spin = -1`): spinward is −x, so what falls drifts +x and it is running that way that makes one lighter. Its strips have names of their own, Avalon, Ys and Lyonesse, and the old city's themes are dealt to other districts.

**Foundry**, seed 23: twice the factories and tall jagged towers on flat ground. A wide, straight river of 4 laps the other way round, 140–380 m,
and 3 small lakes. Factories 2.8 km long and two rows deep, 4% green, hills to 8 m, a skyline 15% higher and more rugged, two stadiums, a fair and
a park. The strips' names are the first cylinder's.

**Highland**, seed 42: high hills and forests, with a thin winding river of 7 laps, 30–120 m, and 12 tarns 130–380 m in radius. 32% green, from 9 km
out at each end, 20 parks grown as forest, hills to 42 m, short factories (1 km), fewer cathedrals. The strips' names are the first cylinder's.

## Making one

```bash
cd tools
python3 preview.py --cylinder lakeland             # its plan as a picture, a minute
python3 generate.py --cylinder lakeland --jobs 7   # the whole of it, ~15 min and ~900 MB, into worlds/lakeland/
../build-release/eschaton --world ../worlds/lakeland
```

A new one is a new file in `tools/cylinders/`. Changing a seed or a setting makes another world: write the old one down here first if it was liked.
`generate.py --settings` lists what can be set.
