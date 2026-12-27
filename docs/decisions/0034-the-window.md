# 0034: The Moon and Stars out of the Heat Works' Window

Date: 2026-12-25
Status: decided

## Decision

- **The station keeps to the Earth-Moon L1 point**, its axis along the line between them: the south end faces the Moon's near side
  for ever, the north end the Earth.
- **The Moon is dead ahead of the window and its true size**: 58,000 km off, 3.43° across, 6.6 times as wide as from the ground.
  From the garden's edge it just fills the window's middle ring; at the glass it is a small bright ball among the stars.
- **The sky wheels round it once in 126.8 s**, since the window turns with the habitat, on the clock all players share.
- **It is real data** (`tools/sky.py`, `assets/textures/sky/`): the Moon from LRO's camera and altimeter, lit with its own relief and
  shadows; the Milky Way from NASA's Deep Star Maps; 36,843 stars to magnitude 8.8 from the Hipparcos catalogue.
- **One moment, held**: the Moon before the middle of the Milky Way, in Sagittarius, waxing gibbous. In truth it would go round the
  sky and through its phases in a month. `MOON_AT` and `ELONGATION` in `sky.py` choose another.
- **Nothing stands outside** (`render::SkyWindow`). The window's disc is drawn with what each ray through it meets infinitely
  far off, and each star as a point where its ray crosses the disc. So the hole in the wall cuts it all, with no
  stencil and no far geometry, and it is right from anywhere in the tunnel.

## Why

- **Points, not a star map.** A picture sharp enough to look like stars at this lens would be over 16,000 px round; the
  points are a pixel wide at any, and 0.3 MB.
- **More stars than eyes see.** To the naked eye's magnitude 6.5 the window holds half a dozen from the garden.
- **Kinder than the truth.** Eyes set for a sunlit Moon would see no stars at all, and only grey in the Milky Way.
- The pane mirrors little there: as the other glass does it, reflecting the lit air, it greyed the dark.

## Not in it

The radiators (`docs/CLIMATE.md`), the Earth (nothing looks north), the Sun, sunlight falling in. The other cylinder. All but the last are to be seen on the way in from Earth, with the sky's other half
(`0055-in-from-earth.md`).

Credits: NASA's Scientific Visualization Studio (CGI Moon Kit; Deep Star Maps 2020), public domain. ESA 1997, the Hipparcos
Catalogue.
