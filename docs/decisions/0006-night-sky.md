# 0006: The night sky is the far side, darkened, with the monuments as stars

Date: 2026-12-20
Status: decided; [0028](0028-aircraft-lights-and-far-lamps.md) dims the lights past 9 km; [0010](0010-skyscraper-strips-and-maglev.md) made it 646 monuments (26 domes), and lit 403 skyscrapers

## Decision

At night the far side overhead goes nearly black, and every monument carries a light
on its top. Seen across the cylinder, the 800 lights read as a star field. The 32
domes are the brightest stars.

- **Darkness.** The night light mode (`src/render/light_modes.cpp`) has the column at
  a quarter of day's strength. It also adds two settings to `LightParams`:
  - `mist`, 3 × 10⁻⁴ per metre at the floor, every colour alike, on top of the clear
    air. With the clear air, about a tenth of the far side's light gets through 8 km.
  - `air`, which scales how brightly the haze glows, set to 0.1. The mist is therefore
    a dark veil, not a grey one.

  Near things barely change: the mist takes 3% at 100 m and 26% at 1 km. Day, dawn and
  dusk have no mist, so the clear-air haze of 0005 stands as it was.
- **Stars.** `MonumentLights` (`src/render/monument_lights.*`, `vs_beacon` /
  `fs_beacon`) paints a bright core and soft halo above each monument after the opaque
  world. They are additive, depth-tested and never written to depth. Each light keeps
  at least 1–2 pixels across, so a far one is a point, while a near one is a small
  glowing orb on top of its monument. The domes have a warm white light, saturated and
  haloed; the gold cylinders have gold ones. The lights twinkle slightly past 1.5 km.
  They dim only with the clear air, not the mist. `LightParams::beacons` sets their
  strength per mode: night 1, dusk 0.5, dawn 0.2, day 0.
- **Clouds still pass in front.** They are drawn in a view of their own after the
  world's. Moonlit clouds over the far side show as dim grey masses that hide the stars
  behind them.

## Why

- **The habitat has no sky.** "Stars overhead" can only be something on the far side.
  The monuments are the right choice: 800 points spread evenly over the whole floor, an
  irregular pattern with a few bright landmarks among them, like a real sky's bright
  stars.
- **Real moonlit air wouldn't hide the far side.** By physics the clear air leaves the
  far side in view at any light level. Darkness keeps the same ratio between the far
  side and the near city as daylight does. What hides faint distant detail at night
  is the eye: rod vision loses contrast and resolution. The mist and the dark air
  stand in for that in a display that can't model the eye's adaptation. They are a
  deliberate departure from 0005's physical haze, and only at night.
- **Painted points are cheap.** One instanced draw of ~800 quads, built on the CPU each
  frame (about 0.1 ms of CPU). Real lights would cost a lighting pass for no visible gain
  at 8 km, where each is a pixel.

## Alternatives considered

- **Only dim the column further.** The far side and the near city dim together. Dark
  enough for stars overhead, the near city would be black too.
- **A black dome or sky shell over the far side at night.** It would need a seam where
  real geometry ends, and would hide the curvature, the habitat's signature view, that
  the dim near city still shows.
- **Real point lights at the monuments.** They would light the plazas and dome faces.
  That is worth having up close (`TODO.md`), but it is not what makes the stars.
- **Window lights across the city.** These would make a far denser, uniform glow: a
  galaxy rather than stars. They are still wanted for the near city at night
  (`TODO.md`), but must stay dimmer and sparser than the monuments, or the stars are
  lost among them.
