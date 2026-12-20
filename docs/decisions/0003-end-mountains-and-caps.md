# 0003: End mountains and hemispherical end caps

Date: 2026-12-18 (range shape revised three times on 2026-12-19)
Status: decided

## Decision

Each end of the cylinder is closed by a **concave hemisphere of the cylinder's radius**
(3,994.8 m), centred on the axis in the end plane, making the hull a gas-tank shape
about 40 km pole to pole. A **slate-grey mountain range** runs around the circumference
at each end:

- **Foot of the range:** 500 m in from the end (half the old 1 km green border; the inner
  500 m stays parkland).
- **Shape:** a steep range standing in front of the cap. Its front climbs from
  foothills to cliffs and a crest line ~800 m out from the foot (wandering ±100 m around
  the ring), with ~850 m summits within about 1 km of the green strip. Its back falls
  away and passes under the cap ~1 km beyond the end.
- **Behind the range:** the rest of the cap's bowl, ~3 km to the pole, is empty and
  lined only by the cap.
- **Generator:** the mountains are generated terrain (`tools/paris_city.py`, MOUNTAINS
  section), exported in rows 0 and 63 plus 8 terrain-only chunk rows beyond each end
  (`map.end_rows`).
- **Engine:** the caps are built by the engine from the radius, not exported. The cap is
  rough whitish metal plating shaded by `fs_endcap`. The light column runs pole to pole.
- **Light colour:** `LightParams` / `u_lightColor` is a new light colour that every lit
  shader multiplies by, the haze included. Nothing animates it yet. The console's
  `Light.color` sets it.

## Why

- **Steep peaks close to the green strip, not a slope hugging the cap.** The first
  version climbed 3.5 km into the bowl to meet the cap at 2 km. It followed the cap's
  curve so closely that it read as the cap's lining rather than as mountains. The range
  now stands on its own in front of the cap.
- **Lower and deeper than the first steep version.** That one had ~2 km summits, a
  ~75° back and met the cap ~750 m beyond the end. It was lowered to a ~1 km median and
  its back lengthened from 500 m to 830 m, so the range reaches 250 m further into the
  bowl. It was then lowered again to an 850 m median, with the back at 855 m to keep that
  reach. Tuned on the default seed:
  - summits a median ~790 m from the foot, the furthest ~1,090 m;
  - median crest 850 m, passes ~0.7 km, peaks ~1.1 km;
  - front slopes a median ~43°, back ~45°. At this height the back can't stay much
    steeper than the front: the crest is ~300 m beyond the end and ~750 m has to drop
    away within ~700 m;
  - ~330 m of walkable foothills (under 45°) before the face, and ~50% of the range is
    under 45°. No straight line up the front stays walkable, but a winding route over
    the crest may exist.
- **Envelope times noise.** The envelope rises as (t / crest)^1.8 from the foot to the
  crest and then falls in a straight 500 m run. Ridged noise with a 1.6 km ridge spacing
  modulates it between 50% and 120%, cutting peaks, notches, spurs and gullies into
  both faces.
- **The empty bowl costs nothing.** The back passes under the cap, which is opaque and
  convex, so no skirt or back fill is needed: faces wholly behind the cap are dropped.
  The heightfield rows are 12.5 m (not 25 m) because the faces are steep. With the
  range under half as deep, it is still fewer triangles than the first version (~255k
  per end, against ~330k).
- **Noise on a cylinder, not in map x/y.** Sampling the noise at radius `R − envelope`
  has two effects:
  - It wraps exactly at 25,100 m.
  - Features stay about as wide around as they are long. A ridge 2 km up is drawn on a
    circle 50% shorter, so map-space noise would look squashed around the
    circumference.
- **Lattice columns on the engine's 23.9 m curvature strips.** The loader cuts terrain on
  those lines. A heightfield already on them is never re-cut, so there are no
  T-junctions and no extra triangles.
- **Smooth normals, unlike every other terrain face.** A 25 m faceted heightfield reads
  as low-poly. The exporter keeps per-vertex normals and colours for these faces only;
  the 28-byte vertex format already had room.
- **Caps are a hull constraint for collision, not triangles.**
  - The player can only reach the cap above the mountains, in free-fly or by falling into
    the bowl.
  - A sphere test is exact and costs nothing.
  - Cap triangles in the 32 m collision grid would put thousands of large faces in every
    cell they span.
- **The river ends in a gorge.** The water still stops at y = 0 / 32,000. The gorge
  floor stays at ground level under it and closes in a headwall 80 m past the end, so
  the water runs into the range rather than under it.
- **The cap's lighting.**
  - Every normal on a sphere points at its centre, which is on the column. So the cap is
    lit as the floor is (`column_light(n, n)`), not by the cylinder's local "up".
  - The column's reflection is a GGX lobe toward the nearest point of the column to the
    reflected ray, widened by the tube's angular size (the representative-point
    method). On rough plating it reads as a broad streak down the meridian under the
    viewer.
  - The diffuse, specular and environment terms are all scaled by the light colour, so
    the caps show colour changes most plainly.

## Alternatives considered

- **A range climbing into the bowl to meet the cap at ~2 km, 3.5 km beyond the end**
  (the first version, 2026-12-18). It hid everything behind it and kept slopes ~27°, but
  it hugged the cap's curve and didn't read as steep mountains.
- **Peaks inside the 500 m strip:** even steeper (~76° average to 2 km), and they would
  take the foothills the player can walk on.
- **Caps as exported terrain:** they are pure geometry of the radius. Exporting them
  would add ~600k triangles of no information, and the shader needs per-pixel
  latitude/longitude anyway.
- **A real texture for the cap:** the project prefers procedural shading. The plating
  (staggered rows of ~36 × 24 m plates, seams) and 3-D value noise on the sphere (grain,
  blotches, weathering) need no assets and fade before they alias.
