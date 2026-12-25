# 0023: Photographed detail on the roads and pavements

Date: 2026-12-24
Status: decided

## Decision

- **Three textures, 1024 × 1024, BC1 with mips, 0.7 MB each** (`assets/textures/ground/`): asphalt for every
  road, hexagonal concrete paving for the old city's pavements, and staggered concrete slabs for the skyscraper
  strips' and the factory belts'. `tools/surface_textures.py` builds them from CC0 photographs on Poly Haven,
  pinned by checksum; `shaders/paving.sh` lays them.
- **They hold differences, not colours.** Each texel is how much that spot differs from the photograph's average,
  0.5 for no difference, and it multiplies the ground's own colour. Slow stains are flattened out of the source
  first, since a stain that repeats every two metres gives the repeat away.
- **They fade out with distance**, before their joints or grain near the size of a pixel, and are then not
  sampled at all.
- **The surface is chosen at load** (`tag_surfaces`): roads and pavements by their palette colour, slabs inside
  the manifest's `strips` and `works` rectangles, hexagons elsewhere. The chunk files don't change.
- **Asphalt twice**, at 4 m and, turned a quarter, at 31 m, for worn patches that also hide the small one's
  repeat. Its grain is drawn at 0.6 strength: at full strength it read as gravel beside the plain cars and walls.

## Why

- **Detail over the world's colours.** The far side overhead is made of the same ground, so any shift in a
  street's average colour would show across the whole cylinder. It also keeps the photographs from looking out of
  place in a world of flat colours.
- **Hexagons in the old city.** Its streets run at every angle, and the texture is laid along the map's axes.
  Slabs would meet most kerbs askew; hexagons look right at any angle. In the strips and works the streets follow
  the axes, so slabs line up with them.
- **BC1.** Half of BC7's memory. texturec also took over 50 s a texture for BC7, against 1.3 s.

Cost at 1280 × 720 on an RX 7600 (Release), GPU time, two runs each of the old and new builds in alternating
order: +0.06 ms on a boulevard, +0.06 on a strip's pavement, +0.04 over the strip from 430 m, −0.04 at a
corner at night, in frames of 2.1–3.3 ms. Repeats of one build differed by up to 0.26 ms, so all that can be said
is that it is around 0.05 ms. No more draws, 2.1 MB of video memory. Not measured on slower cards.

## Alternatives considered

- **Slabs turned to each street's direction.** The chunks don't say which way a street runs. It needs an angle
  per vertex from the exporter, and a mitre at every corner.
- **Normal and roughness maps.** The light comes from straight overhead, so relief on level ground barely shades.
  Worth another look for walls.
- **Poliigon** (paid): its files can't go in a public repository.

## Adding another

Add the source and its checksums to `TEXTURES` and `SHA256` in `tools/surface_textures.py`, a tile size to
`k_paving` and a file to `k_paving_files` in `world_renderer.cpp`, a `TerrainSurface` in `world/formats.h` that
`tag_surfaces` sets, and a branch in `paving.sh`.
