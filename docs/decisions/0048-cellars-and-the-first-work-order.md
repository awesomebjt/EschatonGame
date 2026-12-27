# 0048: Cellars, and the first work order

Date: 2026-12-26
Status: decided

## Decision

**There is a cellar under every skyscraper**, 25,185, all to one plan (`tools/cellar_shapes.py`), not only under the story's. The first address is found at load
from the pads and lobbies, so another cylinder's is elsewhere; and `CLIMATE.md` has a plant room in each. They are a module set like the
lobbies (`cellars.bin`, the manifest's `cellars`), placed by `tools/cellars.py` under the lobby's first lift, the one with the red lamp. The floor is 6.6 m down, the hull
being about 10 m thick.

**The lift is a fade.** E at its doors, 2.4 s of dark and the sound of it, and one stands in the other end (`update_lift`). The car isn't simulated: nobody sees out of it.

**Below ground only the cellar is drawn.** `game::Cellars::in` says whether the camera is in one; `look_out` then returns an empty sight, as in a hub without a window. The
habitat's light is replaced by a dim one, and **the three ceiling lamps are the craft's landing lights**: every world shader already takes three spotlights
(`render::CraftSpot`), and no craft is in sight. So the palette's colours give no light of their own; one that does is not lit by a spotlight. The water's murk goes by height alone, so it is
turned off, a cellar being lower than the river.

**What can be looked at** is the manifest's `points`: a name, a place and how near a look must pass. Each is the node of the same name in the scene. With no width a
point is only a place: where the lift lets one out, and the lamps.

**Looking at things is a conversation with nobody** (`assets/story/first_cellar.talk`): the panel, the answers and the marks are the same. What the format gained: a speaker with no name, `waits`
(a line stays until E), starting at a node, and ids for what is written down.

**The notebook** (`game::Notebook`) is `Story::claims`, of three kinds: said, seen, thought. Pairs are a file of their own, because an entry may come from any scene.

**The supply's needle is a module of its own**, since it moves when the player sets it. It reads 4 only in the first work order's cellar and only until then; elsewhere 2 below.

## Consequences

- `physics_check world cellar` stands at both ends of the lift in every kind of lobby, looks for a place to see each thing from, plays the scene from every state it can
  get into (304), and holds the pairs' names against what can come to be written.
- To add something to look at: model it, a line in `points()`, a node of that name, its name in `k_point_names` (`main.cpp`).
- Only the first work order's cellar can be looked round. In the others the lift works and nothing answers.
- The console: `Story.order` skips the flight, `Cellar.go(right, ahead, turn)`, `Story.look(:gauge)`, `Story.compare(:frost, :order)`, `Hud.notebook = true`.
