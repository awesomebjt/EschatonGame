# 0027: Detailed people and electric cars

Date: 2026-12-25
Status: decided

## Decision

- **People** are modelled at ~10k triangles: faces, fingers, folds in the clothes, and things in their hands or on
  their backs. Eight stand, six sit and four drive, in eight outfits; the seed still picks the colours.
- **Cars** are one-box electric cars: a sedan, a hatchback and, for the van, a pod. A glass canopy, light bars the
  car's whole width, turbine wheels, and an interior one can see.
- **Four LODs**: ~10k, ~2k, ~0.5k and ~50 triangles. The first is only within 7–22 m.
- **Everyone is one of these figures**, in shops and lobbies too. The boxes that stood in for shopkeepers are gone;
  the shops' definitions say where people stand and `street_life.py` puts them there.
- **Someone in a lit room is marked so** (bit 7 of the kind), and lit by the room rather than the street.

## Why

- **Skins are swept in Python and checked by Forma.** Forma's `loft` rounds every section to 24 points, so it can't
  hold a crease, a panel line or a face. `tools/figure_kit.py` sweeps rings of points and has Forma load the result,
  which proves it watertight, and does the cuts there.
- **One body, bent into its poses.** A person is built standing and bent at the joints, so an outfit is made once.
- **Shade baked into the vertices** gives the folds and the space under a chin their depth. There are no textures.
- **Glass is a mesh apart**, because it is blended and must come after what is solid.
- **Codes in the vertex alpha, not materials**, keep it to a draw per model and LOD, as before.
- **It costs little.** Few figures are ever within 20 m. In a busy street all figures together take 0.1–0.2 ms of GPU.

## Alternatives

- **Blender, headless.** It runs here, and would be the tool for sculpting, cloth or baked textures. For swept skins
  and hard cuts it gains nothing over Forma, which the rest of the game's models use.
- **Skinned, animated people.** Nobody walks yet; it belongs with that work.
