# 0042: Water one can swim in

Date: 2026-12-26
Status: decided

## Decision

The river and the lakes have a bed, a current and a surface one goes through. One wades, swims, dives and climbs out; what is thrown floats,
sinks or skips; whatever moves in the water leaves a wake. It should look between a "boomer shooter" and a modern big-budget game, so the means are
Half-Life 2's: a few cheap things that each say "water", and nothing simulated that nobody would miss.

**The bed and the current** are laid offline (`tools/water.py`, `world/water.bin`, format in `docs/WORLD_PIPELINE.md`): depth and flow every 4 m,
from the same sections as the banks. The river is 4.5 m deep in the middle and runs at 0.6 m/s where it is 180 m wide, faster where it is
narrower; lakes go to 5 m and stand still. The bridges' and the maglev's feet reach down to it.

**Bodies.** One swims from 1.2 m of water, the way one looks, at 2 m/s (3.2 with Shift), Space up and C down; at rest one floats with the eyes
20–30 cm over the surface and goes with the current. Falling in is felt as 0.4 of the speed, so a dive off a bridge is free and one from a tower isn't. A
breath is 45 s; without one, 9 health a second. Balls float by their density, drag a thousand times as hard, and a stone thrown flat skips.
The controller puts whoever is let go with their feet through the bed onto it.

**The look**, from far to near:

| | |
|---|---|
| Past 430 m | What it was: opaque, ripples, a plan view of the far side reflected (`water.sh`). No bed, no second pass |
| Within 430 m | A mesh per chunk from the grid: the bed in the world's pass, the surface blended over it, tinted by depth, foam along the edge |
| Reflections | The banks, bridges, buildings and trees near by drawn upside down at half size and the coarsest LODs, blurred by the mips where the water is rough; the plan view where that has nothing |
| Ripples | Two copies of one texture sliding down the current and taking turns, so they never stretch (Valve's flow maps) |
| Under | Another fog and light, a view that sways, light threads on the bed, and the world above through Snell's window |

**Wakes** (`render::Wake`) are a wave equation on the CPU, 256 × 256 cells of 20 cm round the camera at 60 Hz. Bodies push the surface
down where they are; the V, the rings, the echoes off the banks come of themselves. Foam is a second value per cell that spreads and dies in 3 s,
drawn as froth by the shader. The current makes the same at the 7,900 piers. It is all for show: nothing floats on the waves.

**Sound**: steps, strokes, splashes and the river from CC0 recordings, and a low-pass on everything else with the ears under.

## Why

- **Two drawings of the water**, not one, because the far side of the habitat is always in view: 30 km² of it must stay as cheap as ground.
- **The mirror is bent, not planar.** The surface curves up, so points are turned over about its level in map space (`cyl_seen`) before they
  are bent; a planar mirror would miss the banks by metres a few hundred metres off.
- **Waves on the CPU** cost about 0.13 ms a frame, need no compute shaders (the least hardware we aim at) and only run while something stirs.
- **Others' swimming isn't sent**: each game knows the water, so it works out from where they are that they swim, and lays them flat.

Cost at the river, day or night: 0.4–0.6 ms of GPU and 0.1–0.3 ms of CPU a frame more than the opaque water (3.3 and 3.1 ms in all;
`--bench`, "river"; the console's `Water.near = false` and `Water.mirrors = false` compare).

**The mirror is only drawn when water shows.** Each chunk's surface carries an occlusion query; when none has shown for 20 frames, behind
buildings or trees, the banks aren't drawn for it, and they fade in over 8 when it does again, since the answer comes a few frames late. That had cost
0.6 ms in the forest and the city with no water to be seen. Over 60 m up there are no waves either (`k_stir_height`).

## Alternatives considered

- **Reflections in screen space**: no second drawing, but they lose the banks as soon as one looks down, which is when one sees them.
- **Waves that move the surface**: they need a fine mesh, and floating things and the swimmer's eye to follow them. The river is sheltered;
  shading does it.
- **Refraction** by copying the frame, as Half-Life 2 does: we draw straight to the multisampled screen and would have to stop. The bed's own shader wavers instead.

## Known gaps

In `TODO.md`: nobody but players goes in, the reflections have no people, cars or signs, and the current doesn't bend round a pier.
