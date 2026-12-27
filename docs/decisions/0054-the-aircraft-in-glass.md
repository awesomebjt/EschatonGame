# 0054: The aircraft are bubbles of glass

Date: 2026-12-27
Status: decided

## Decision

The passenger craft are built for the view, as the user asked: **from about shin height up the cabin is one long bubble of glass**, and the twelve ducted fans in thin wings are now **four large rotors, one in each of four thicker
wings low down at the body**. **Nobody flies them**: there is no cockpit, and the front row looks out ahead.

- The envelope is the same (15 × 11 × 5 m, `hub_shapes.CRAFT`), and the door is still the nose's ramp, so the bays, harnesses, pads, routes and timetable didn't change.
- Model, collision (25 boxes outside, 58 inside) and seats: `tools/craft.py`. 11.7k, 8.8k, 4.4k and 1.6k triangles by LOD. The glass is drawn blended, its back faces culled.
- `physics_check world craft` holds the clearances with the new shape.
