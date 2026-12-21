# 0009: The river's channel, and stone bridges

Date: 2026-12-21
Status: decided

## Decision

- **The water lies 3 m down, and the banks rise outside its width.** From the water's edge a
  concrete slope climbs 1 in 2 over 6 m to the ground, then a flat 0.8 m coping. The channel
  is cut out of the ground, parks, roads and mountain foot like the roads are
  ([0002](0002-roads-cut-into-the-ground.md)): a real hole, not a layer.
  - Islands get the same slopes. Where one is too narrow to reach full height it ends in a
    concrete prow, and under a bridge its lawn is concrete, so no trees grow there.
- **Slabs are part of the mesh's data.** Each 20 m section of bank carries 0 to 1 along its
  length in the vertex colour, and `bank.sh` draws joints, streaks and the wet line from that
  and the altitude.
- **Bridges are five instanced stone modules**: span, pier, abutment, approach wall and pylon,
  modelled in Forma at four LODs with the buildings' bands. One Art Deco vocabulary: stepped
  tops, fluted shafts, slits stepping up to the middle of each parapet panel, organ-pipe ribs,
  sunbursts on the abutments. All limestone, a little paler than the beige walls.
  - Only the roadway is terrain. The models, the collision boxes and the layout share their
    dimensions (`tools/bridge_shapes.py`).
- **Decks shade what is under them**, through the trees' shade window.

## Why

- **Banks outside the water.** The river keeps its width and the city doesn't move: nothing is
  built within 12 m of the water, and the banks use 6.8 m of that. Taking the banks out of the
  river would have narrowed its 50 m stretches by a quarter.
- **27 degrees.** The player climbs up to 45, so nobody gets stuck by the water.
- **Modules, not a model per bridge.** There are 202 bridges, 54 to 560 m long, at any angle to
  the river. Modules stretch to fill the length between pillars (spans by 8% at most) and
  shear to the ramp, so five models make all of them, and LOD works per module: on a long bridge the
  near end has pierced parapets while the far end is a silhouette.
- **An exact plan.** The deck used to follow the distance to the river sample by sample. A
  parapet needs straight runs, so each bridge is now worked out from its exact bank crossings,
  and bends only at module joints.
- **Steeper ramps where a roundabout is close.** 84 of the 404 approaches have less than 80 m.
  They climb at up to 12%, instead of ending in a step at the roundabout.

## Consequences

- Any change to the channel or the bridge layout needs a full export (~20 minutes), then the
  hills and trees, which `export_chunks.py --all` reruns.
- 37 boulevards near the river that never cross it used to rise and fall beside it. They are
  flat roads now.

## Alternatives considered

- **Vertical quay walls**, as in Paris. Asked for as a slope; walls would also trap the player
  at the water until there is swimming and stairs.
- **Deriving the slab joints in the shader** from position and normal. The direction along the
  bank changes at every section, so the joints would jump there.
- **Baking the stonework into the chunks**, like the monuments: ~15M triangles at LOD0, drawn
  at full detail to the far side.
