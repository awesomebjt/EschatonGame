# 0051: The tools come from friends

Date: 2026-12-27
Status: decided

## Decision

**The wingsuit, the heat camera, the telescope and the directional antenna are locked until the player has talked to whoever is responsible for each, and been given it** (`docs/STORY.md`).

- **A tool is a mark of the story's**: `has_wingsuit`, `has_heat_camera`, `has_telescope`, `has_antenna` (`game::k_tool_specs`, `src/game/toolbox.h`). Whoever gives it leaves the mark in their conversation, a line `+has_wingsuit`; nothing else
  is needed. Saved games keep marks already.
- When the talk is over the player is told that it is theirs, and for the wingsuit the key. Q without one says "You have no wingsuit".
- **Switches over that, for testing**: the console's (Shift+`) `Tools.wingsuit = true` (and `.heat_camera`, `.telescope`, `.antenna`), `Tools.all = true`; `Tools.story` leaves them to the story again. They leave no mark and aren't saved,
  last until the game is closed, and work alike in the story and out of it. A page in the menu for it was tried and taken out: the console is where such things are.
- **In hand**: the heat camera, the telescope and the antenna are held, one at a time, picked with the number keys or the wheel (`game::k_handheld`, `Toolbox::next`). They are 1 to 3, and the things to throw, which had 1 to 6, are 4 to 9; a key
  means the same whatever one has yet. The wheel goes round what one has, and past what one hasn't; with the tablet up it still zooms the map. The wingsuit is worn, not held, so it keeps Q.
- **With no story under way everything is there**: in EXPLORE, and in a session, there is nobody to be given anything by.
- `Player.suit` and `Player.fly` in the console go by neither: films and tests use them.

## Consequences

- **Whatever uses a tool asks `g_toolbox.has(g_story, tool)`**, not the mark.
- **The heat camera is the first, and is in the player's apartment** (decided since). Picking it up there has to leave `has_heat_camera`, which also opens the ferry (`0052-the-ferry.md`).
- **Nobody gives anything yet**: the people responsible aren't written. In a new story the wingsuit is out of reach until then, but for the console.
- Only the wingsuit is there to be used. The other three can be given and switched, and do nothing: `built` in `k_tool_specs` says so, and the name on the screen with it. Set it when one is.
- A story saved before this has no wingsuit.
- `physics_check world talk` has the check.
