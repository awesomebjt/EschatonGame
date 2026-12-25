# 0030: The Cars' Headlights, and People Who Walk

Date: 2026-12-25
Status: decided

## Decision

- **The headlights are one map of light, not lights.** Every moving car near the camera draws a quad, 32 m long, shaped
  as a pair of dipped beams, into a 2,048² texture of the 1,600 m round the camera (`render::HeadLights`). Every lit
  shader reads it once, as it does the street lamps' (`head_light` in `tree_shadow.sh`), so the road, its markings, the
  walls, the trees, the people and the other cars all catch it, however many cars there are.
- **The map carries the road's height** in its alpha (the greatest of the beams there). Light stops ~1.9 m over it, as a
  dipped beam does, and a bridge's beams don't fall on the quay.
- **It is drawn after the world and read in the next frame**, with the centre it was drawn round, so nothing slides.
- **Those who walk are pure functions of the clock**, as the cars are: `tools/walkers.py` lays closed ways along the
  pavements, and `StreetLife::walkers_near` says where on one each is. A session shows everyone the same people.
- **The gait is in the vertex shader.** A walking model is one mesh, its limbs marked in the vertices' alpha, and
  `vs_figure` swings them by the phase of the stride, which is the way gone over 1.39 m: the feet keep to the ground.
- **Standing people keep to the 0.55–1.2 m behind the kerb**, and leave the rest of the 3 m to the walkers.

- **Far lights are as large a share of the picture at any resolution** (`vs_beacon`, `vs_lamp_glow`): their least size
  is in pixels of a 720-line picture, the window's own, where they were tuned. In a 1080p film they had less than half
  the light, and the far side of the city went dark.

## Why

- **Hundreds of cars are in view on a boulevard.** A loop over even the nearest lights in every fragment, as for the
  three landing lights, would cost more than all the rest of the lighting. The map costs 0.07 ms of GPU (2.91 against
  2.84 ms, a busy boulevard), and walkers too little to measure.
- **Pavements broken by tables** (diners, restaurants) are walked up and down in pieces rather than round: a way that
  went through a terrace would send people through the chairs. 97% of the pavement is free.

## Checked

`physics_check world life`: of 37,208 walkers met at 300 places and times, 17 had something in their way, and none jumped
between moments 0.1 s apart (the fastest 1.55 m/s).

## Alternatives

- **Clustered or deferred lights**: right for a game with many kinds of light; here, a rebuild of the renderer for one.
- **A glowing quad laid on the road** (a decal): cheaper still, but it lights nobody who steps into it, nor a wall.
- **Skeletons**: bones for each of hundreds of people a frame, for one gait.
