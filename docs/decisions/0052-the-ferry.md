# 0052: The ferry in the docking bay

Date: 2026-12-27
Status: decided

## Decision

**A shuttle between the two cylinders docks in the north hub's bay, the Exit** (`docs/STORY.md`). In the user's words: it places itself on rails inside the zero-g run and accelerates to match the passenger lobby;
then the door opens and one walks out at half a g.

- **The way in**: from outside through a lock on the axis (`hub_shapes.LOCK_*`) and the hub's 10 m hatch, whose two leaves slide aside, into the bay. Along the axis, then out to the rails that run round the bay's wall at the
  drum's floor's radius, near the steel wall. On them it goes round faster and faster until it keeps up with the drum, slides up to the steel wall, 5 cm off, and is at a doorway in it. Both doors open, on to
  the reception lounge. Its floor is level with the drum's and it weighs the same there.
- **It is a craft of the craft's system** (`game::CraftSystem::ferry`, `CraftService::Ferry`), a pure function of the clock like the rest: a day of 419 s, 18 turns of the drum against the hub, so it always meets the
  doorway. Arrive 115 s, Lounge 110, Depart 115 (the same backwards), Away 79. Riders sit, stand, board and leave as in the others (`ecs::InCraft`), and are held in their seats while it moves.
- **What one feels**: nothing at the axis, then the floor grows heavier as it gathers way: at most 0.49 g, 0.07 g across.
- **It is also the landing craft of those who come from Earth** (the user's: it may be). A new story starts aboard one (`0050-the-arrival.md`), and sees both cylinders from outside on the way (`0055-in-from-earth.md`). The lock's far end is a second pair of leaves, which only that ride opens.
- **Whoever is aboard is let off** when it is in, also while it is closed (`CraftSystem::lets_off`), and while it is closed it takes nobody to the other cylinder: who stays aboard goes out and comes back.
- **The board over the doorway** says where it goes and when, with a countdown (`Kind::Ferry`).
- **Shut in the story until the player has their first tool**, the heat camera (thermal scanner) in their apartment: the user's decision. The mark `has_heat_camera` opens it (`game::ferry_open`), and nothing else does; without a
  story under way (EXPLORE) it is open, and so is the way back from the other cylinder. Shut, the doors stay closed and the board says CLOSED; the ferry itself keeps coming and going. The console's
  `Story.mark(:has_heat_camera)` opens it. `Tools.heat_camera = true` doesn't: that switch is for trying the tool, apart from the story.

## How

`tools/ferry.py` makes the model (36 seats, sliding doors, a red band), `tools/forma_hub.py` the lock, the rails, the hatch's and the doorway's leaves and the portholes one watches it come in by; every dimension
is in `tools/hub_shapes.py`, and goes into the manifest's `hubs.ferry`. A world without that block has no ferry. The end cap's mesh has a hole at the pole, or it would cover the hatch.
`physics_check world ferry` holds its motion, what is felt, its clearances against the drawn bay, its doors and a ride.

## Consequences

- The bay itself still can't be walked or floated in: only the ferry goes there. The containers' harnesses and arms (`0015-hubs-at-the-apexes.md`, phase 6) have to keep clear of the rails and of the ferry's way.
- For the escape at the end it will have to leave off its timetable, which nothing here does yet.
