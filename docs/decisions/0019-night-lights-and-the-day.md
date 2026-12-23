# 0019: Street lamps, lit windows, red beacons, and a day on the clock

Date: 2026-12-23
Status: decided

## Decision

At night the city lights itself, and the light runs a day by itself.

- **Street lamps** (`tools/street_lamps.py`, `lamp_shapes.py`, `forma_lamps.py`): 378,909 cast-iron
  lamps 7.5 m tall with a swan-neck arm, every 34 m along every kerb of the old city and the
  skyscraper strips, and 7,490 slimmer park lamps by every second bench on the paved paths: 386,399 in
  all. They are a module set like the benches (`lamps.bin`, the manifest's `lamps` block with each
  type's glow point, reach and power) and collide as a base and a column. Their places are a grid on
  each kerb's line in map coordinates, so the pieces of one kerb cut by chunks keep the spacing, with a
  hashed phase so the two sides of a street stagger. They keep 4 m from corners and step aside from
  doors and carriage passages. None stand in the factory belts or the forests between them.
- **Their light** has three parts:
  - *Posts*, drawn by a `BridgeRenderer` within 450 m (`g_lamps.far`). For a far-limited set the
    module renderer now indexes the instances by chunk (`index_chunks`), so a frame visits only the
    chunks in reach, not all 386,000.
  - *Glows*, one point with a halo at every lantern on the cylinder (`render::LampLights`): a
    static instance buffer in one draw. The vertex shader does the wrap, the clear air and a least
    size in pixels, keeping only a share of a far lamp's light, so the far side's streets read as
    strings of faint points rather than a sheet of light.
  - *Pools*, the light on the ground, walls and trees. These live in the trees' shade maps, which
    every lit shader already samples. In the near window (2,048 m, 1 m a texel) each lamp is drawn
    into g (how bright, (1 − (d/r)²)²) and b (the lantern's height, over which nothing is lit), blended
    max. The window's crowns write only r and a. The far map (8 m a texel, now RGBA8) gets each pool's
    whole light averaged into b at load. `tree_shadow.sh`'s `lamp_light` adds it to the column's
    light, times `LightParams::lamps`.
- **Lit windows** (`window_glow` in `fs_building.sc`): a share of the windows lit from inside, 16–40%
  a building, most of them warm and a fifth office white, by a hash of the window's cell and the
  building's seed. The same cells and seed serve every LOD (glazing, parallax, flat), so a window
  doesn't change as the LOD does. Where a window is under a few pixels the glow fades to its average,
  which is what the far side shows. A tower's ground-floor shops are nearly all lit.
- **Red beacons**: the tallest two tower types' lights (403, `MonumentLights`) are small red points
  that rise and fall over 2.8 s, each tower at its own phase, never quite out. The monuments keep their
  warm lights.
- **Colour at night**: night drains colour from the image (`saturation` 0.5), but anything bright
  enough for the eye's cones keeps it (`haze_apply` brings the saturation back between luminance 0.1
  and 0.4). A lamplit street is amber, the moonlit roofs above it grey.
- **The day** (`render::light_cycle`, `LightControl::cycle`): a pure function of the trains' clock,
  the server's in a session, so every player sees the same sky. Noon at clock 0, then dusk, night,
  dawn and noon again, each preset fading into the next over 300 s (smoothstep) and the next fade
  starting as soon as it arrives: a 1,200 s day (`k_day_length` in `main.cpp`). The lamps' level is
  0 by day, 0.5 at dusk, 1 at night and 0.25 at dawn. Any mode or fade set from the console stops the
  cycle; `Light.cycle = 1200` starts it again.

## Why

- **The pools ride on the shade maps** because those are already sampled by every lit floor-standing
  shader (terrain, buildings, modules, trees) through one binder. New samplers in each shader would
  have meant new plumbing in every renderer for the same lookup. The window's g and b were free.
  Max blending rather than adding keeps two overlapping pools from burning out.
- **The cost** at night, measured with `ESCHATON_SHOT_FRAMES=60` (57 frames averaged): +0.25 ms of
  GPU over the city from 250 m (7.54 → 7.79 ms), +1.0 ms in a street (7.89 → 8.89). By day the glow
  draw is skipped, and the pools and windows are multiplied by 0. The far map grew from 25 to 50 MB of
  video memory.
- **Lamp spacing** of 34 m with a 16 m pool keeps the pools just touching along a street, with dark
  between the two sides of a wide boulevard: a lamplit street, not a floodlit one.

## Alternatives considered

- **Forward lights** (a loop over nearby lamps in the fragment shader, or clustered shading): exact
  falloff and normals, but it needs a light grid and a buffer per frame for hundreds of lamps in view.
  The maps give the same look on the ground, where nearly all the light lands.
- **Glows culled per chunk on the CPU**, as the monuments' are: 386,000 lamps a frame is several
  milliseconds; the static buffer costs nothing on the CPU.
- **Lamps along the works' roads and in the forests**: left dark; the request was the old city, the
  strips and the parks.
