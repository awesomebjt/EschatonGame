# 0053: Crossing to the other cylinder

Date: 2026-12-27
Status: decided

## Decision

**The second cylinder is Lakeland, and the ferry (`0052-the-ferry.md`) goes there and back**, behind a screen that says one is unloaded and the other loaded. Only one is ever in memory.

- **A pair is a setting**: `cylinder.twin` in `tools/cylinders/<name>.toml`, both ways. The manifest's `cylinder.twin` has the other's name, title and seed.
- **Lakeland spins the other way** (`spin = -1`, the manifest's `map.spin`), so that the two together have no angular momentum. Everything that knows of the spin takes its sign from there: the Coriolis force, the drums, the
  wind and clouds, the craft's drop and routes, the stars in the window, the ferry. Map space keeps its axes: spinward is −x in Lakeland.
- **The crossing** (`Crossing` in `main.cpp`): once the ferry with the player in it is out in the lock with the hatch shut, the picture goes dark, the player is written down as a saved game is (`game_now`), the world is
  let go of, the other loaded by the same loader as at the start, and the player put into the same seat of the other's ferry (`arrive_across`), 7 s before it comes in. The clock goes on from where it was, to
  the next time that ferry is there. About five seconds in all.
- **The card** has the name of the cylinder, UNLOADING or LOADING with how far, and a row of marks that empties and fills.
- **The other world is looked for beside this one** (`find_world`): `world/` and `worlds/<name>/`, by the name and seed in its manifest. If it isn't installed, or in a session with others, the ferry goes out and comes back in
  with its riders. If it can't be loaded, the one left is loaded again.
- **The story stays at home** (`g_home`, the cylinder that the game began in). In the other nobody of the story is met and none of its addresses is there; the marks, the notebook, the task and the words of the
  addresses come along.
- **A saved game knows both** (`SaveGame::cylinder`, `home`), and one of the other cylinder is gone back to through the same card, from the menu or from the title.

## Consequences

- **What a world leaves behind has to be forgotten in `step_crossing`.** A new renderer or system that keeps anything of the world goes into its list, or the next world inherits it. They are made anew where they stand, since the
  console holds pointers to them.
- **Freed memory is handed back at once** (`malloc_trim`): glibc kept 1.2–2 GB of the world let go of, and each crossing added some 300 MB to the peak. With it the game is at 0.8 GB between the two and at
  2.5–3.0 at the peak, however often one crosses, and the same GPU objects are left each time (measured over six).
- What was thrown is gone after a crossing.
- Lakeland isn't in the repository (~950 MB, `worlds/` is ignored): `python3 generate.py --cylinder lakeland` makes it. A package has to have it as `worlds/lakeland/` beside `world/` (`docs/BUILDING.md`).
- What there is to do in Lakeland, and whether its clock's day should differ, is open.

## Alternatives considered

- **Loading the other while the ferry goes round**, without a card. Both would have to fit in memory for a moment (2.8 GB each at the peak, against 4), and the user asked for a screen.
