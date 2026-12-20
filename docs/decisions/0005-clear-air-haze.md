# 0005: Clear air, not a fog wall

Date: 2026-12-20
Status: decided

## Decision

The habitat's air is clear. The haze is drawn physically: each colour has its own
extinction, and nothing is hidden. The 4–7 km fog wall that hid the far side is gone.

- **Composition.** Earth's gases at **1.5 atm** at the floor, with oxygen at its usual
  21 kPa (so ~14% of the mix) and the rest nitrogen. Humidity is held around 50% and
  coarse particles are filtered out. A little fine aerosol remains, such as forest
  terpene haze. Nitrogen at ~1.3 atm is far below the ~3 atm where narcosis begins.
- **Optics.**
  - Molecules: Rayleigh extinction of sea-level air at 680 / 550 / 440 nm
    (5.8 / 13.6 / 33.1 × 10⁻⁶ per metre), scaled by the pressure.
  - Aerosol: 1 × 10⁻⁵ per metre, alike for every colour.
  - Visibility: ~130 km.
  - Density: falls toward the axis with the centrifugal pressure gradient,
    exp(−(R/2H)(1 − r²/R²)) with H = 8.4 km, so the air at the axis is 21% thinner.
- **What it looks like.**
  - Looking up at the far side through 8 km of air loses a third of the blue and an
    eighth of the red: a faint sky-blue cast.
  - The end mountains, 16 km away from mid-map, turn blue.
  - Dark distant ground reads blue, and bright distant ground a little warm.
- **Implementation.** `FogParams` (`src/render/world_renderer.h`) and `shaders/fog.sh`;
  details in `src/render/CLAUDE.md`. All of it is live-tunable from the console:
  `Fog.pressure`, `Fog.aerosol`, `Fog.color`, plus `Fog.visibility` to read the result.
- **Culling.** Nothing culls by distance any more. Trees cull to the frustum and rely on
  their far thinning. All ~5k cloud puffs are drawn.
- **Night** adds a dark mist on top, deliberately unphysical, so the monuments' lights
  read as stars: `0006-night-sky.md`.

## Why

- **The wall saved nothing.** The renderer already draws the whole cylinder every frame:
  all terrain, and every building at LOD3 beyond a near ring. The fog was painted over
  geometry that had been drawn anyway, so the draw counts were identical with it on and
  off. Only trees and clouds were culled at 7 km, and lifting that cost about +0.5M tree
  triangles in the worst view tried, against 3–6M for a nearby forest.
- **It wasn't realistic.** To hide everything by 7 km, the air needs ~25–50 times the
  scattering of clean air: about 10 km visibility, a humid and mildly polluted day. That
  haze is particle-dominated, so it is white, which is why it read as white. Clean air
  can't hide the far side. A gas thick enough to would wash out white at that range
  anyway, and fine particles thick enough would be a very unhealthy smog
  (>100 µg/m³).
- **It hid the habitat.** The signature view of an O'Neill cylinder, the city arcing
  overhead, was lost. So were the 32 domes, which are meant to be the long-range
  landmarks.
- **Blue needs clean air.** A blue haze comes from the air molecules themselves.
  Particles near the size of a light wavelength or larger turn it white. The pressure
  sets how strong the blue is: at 1 atm it is fainter, while a cheaper half-pressure
  habitat would look half as blue. The extra hull load is small for this cylinder. A
  10 m steel hull spinning at 198 m/s carries ~300 MPa from its own weight, against
  ~40 MPa per atmosphere.

## What it exposed

Without the wall, distant detail has to hold up by itself:

- **End caps.** The plating's 30–80 m weathering noise sparkled once it shrank to a few
  pixels. Each octave now fades to its mean while it is still several pixels across.
- **Clouds.** The far side's clouds, seen from above, looked like hard white balls. Their
  rims soften and their shading flattens between 2 and 7 km.
- **Still open** (`TODO.md`):
  - Shimmer in motion on the far side's 1-pixel streets.
  - The OpenGL backend's distant z-fighting.
  - The cost of the whole view on GTX 1060-class hardware.

## Alternatives considered

- **Keep the fog wall and tint it blue.** It would still hide the habitat for no saving,
  and still be physically wrong: a haze that thick is white.
- **A heavier, more scattering gas.** SF₆ scatters ~7× per molecule. At 10–15% it would
  nearly double the blue, but it decomposes to HF and toxic sulfur fluorides in fires
  and electrical arcs. Xenon and krypton act as anaesthetics before they help, and CO₂
  becomes toxic first. Raising the pressure gets the same effect more safely.
- **The backdrop shell as the far side.** It isn't needed while the whole-cylinder draw
  fits the budget. It remains the plan if it stops fitting, with a band of real geometry
  over its transition, because the clear air can't hide the seam.
