# 0055: In from Earth: the ride before the doors open

Date: 2026-12-27
Status: decided

## Decision

What the user asked for: on the ride to the station a guide at the front of the craft talks, both cylinders are seen from outside through a porthole, getting closer, and the player can take a food or drink pouch
from the pocket in front of them with the action button and toss it with the throw button, in no weight. The rest is worked out here.

**A new story starts 285 s before the doors open**, 26.5 km out. The ferry coasts for 95 s, in which nothing weighs anything; brakes for 65 s, at most 0.6 g, along the cabin toward its nose and then into its floor; and
stands 10 s in the lock, whose outer door shuts before the hatch opens. Then the visit goes on as `0052-the-ferry.md` has it (`game::k_coast`, `k_brake`, `k_approach`, `k_visit_lead`).

- **The path is laid out in a frame that doesn't turn** (`CraftSystem::approach_at`), centred on the north apex, with z along the axis: a function of the clock like the rest. `approach` gives its place and attitude in the hub's
  frame, `inertial` how far that frame has turned. It coasts with its right-hand windows to the pair, turns its nose to the axis, and rolls to keep up with the lock as it goes in.
- **It is drawn somewhere else than it is.** Until 35 s before the lock (`far_out`) `pose` leaves the ferry standing in the lock, at its true attitude. Map coordinates have no meaning 17 km beside the axis, and floats no millimetres; this
  way the cabin, riders, pouches and collision need nothing new. `render::Outside` alone uses the true place of the eye. Meanwhile the hub, the pipes, the signs and the other craft aren't drawn. `carrier`, what
  is felt aboard, goes by the true motion throughout.
- **What one sees** (`render::Outside`, `fs_outside`, `fs_dome`): both hulls, 40 km long, plated, with keels by which one sees them turn against each other, and a painted ring round each lock's end, orange for home and blue for
  Lakeland; the radiators of `docs/CLIMATE.md` beyond the south ends; sunlight from one side and nothing to soften it. All round, the whole sky: the Heat Works' half (`0034-the-window.md`), and the other, about the Earth, which
  `tools/sky.py` bakes at the same brightness (`milkyway_back.dds`, `stars_back.bin`). The Moon is where the window has it, the Earth is behind, a crescent, and the Sun 120° from the Moon.
- **The ferry has portholes**, 0.72 m across, each a little ahead of a seat row, and a pocket on every seat back with a drink and something to eat (`CraftShape::pouches`).
- **The pouches are thrown things** (`ThrownKind::drink`, `food`) that no number key picks. E takes one from the pocket or out of the air; a click lets go of it before one's eyes, and holding the button throws it. They fly
  in the cabin's frame, so they hang there while it coasts, and go on toward the nose when it brakes. Pockets are full again for the next ride.
- **The guide** (`assets/story/guide.talk`, `update_guide`) speaks by the ride's clock, waits for nobody, and leaves the player's hands free. Coming back to a saved game one hears the next thing. Their box is smaller, and the prompts stand over it.

## Invented here

Everything the guide says, and their looks. That the two cylinders lie 12 km apart, axis to axis, and are held together by a band round each at either end with lattice beams between: turning against each other
they cancel each other's spin, which is what lets both keep an end to the Moon, but only if they are joined. The painted rings. The speeds: a real ferry would come in far more slowly.

## Consequences

- The ride in is over four and a half minutes, against two. It can't be skipped.
- The lock's far end is a second pair of the hatch's leaves (`outer_door`), drawn by the engine; the shell's model is open there.
- Only the ride from Earth shows the outside. Crossing to Lakeland still happens behind a card in the lock (`0053-crossing-to-the-other-cylinder.md`); `Outside` has what a real crossing would need.
- `physics_check world ferry` holds the path, what is felt, the doors and a pouch let go of; `world talk` that each thing the guide says comes in its time.
