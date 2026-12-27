# 0050: The arrival: people to talk to, and any craft down

Date: 2026-12-27
Status: decided. Replaces what 0047 says of how the opening's flight is picked

## Decision

**The story starts aboard the ferry as it comes in from Earth** (the user's decision; at first it started in the lounge). The clock stands where the doors will open nearest to `k_story_clock`'s hour of a day
(`game::arrive_from_earth`), the player sits by a window in the second row, 26 km out (`0055-in-from-earth.md`). The doors open after 285 s, though the ferry is else closed to the story by then
(`CraftSystem::from_earth`), its board says FROM EARTH, ARRIVED, and when it has left it says LAKELAND, CLOSED.

**Ruth Adeyemi of the Corporation waits before the doorway** and speaks first, when the player is off the ferry and within 4.5 m (`update_welcome`; `docs/story/00-the-arrival.md`). Five passengers wait there who can be
talked to. Then the player takes **whichever craft they like, and whichever seat**, and Thad Martin sits down beside them.

**People in the hub** are laid out with the furniture (`people_north` in `tools/hub_interior.py`, `ends[].people` in `interior.json`): a name, a look of the crowd's by name and its seed,
where they stand or sit. `HubSystem::people` has them, `present` says which are there, and they are solid. E talks to the one looked at (`person_in_view`, 3 m); they turn to
face the player, all of a piece, since a figure has no joints. A person's scene is found by their name: the node `<name>`, and once the mark
`talked_<name>` is left, `<name>_again`. **To add one**: a line in `people_north`, their nodes in a file `load_hub_scenes` reads, and `physics_check world talk`.

**A node with answers and nothing said** leaves the last line up and offers the answers at once. So a person can be asked one thing after another, each answer
leaving a mark that takes it off the list.

**The flight is whichever the player sits down in** (`game::join_flight`, which replaces `plan_opening`):

- Until they have met him, nobody rides beside a free seat (`rider_in` with `pairs`), so there is always one for him. The few riders that takes away come back afterwards.
- He walks aboard, up the ramp and along the aisle, 13 s at most, if there is that long before the gate shuts, 24 s before the craft is out. Otherwise the picture goes dark for a moment and he is there.
- The player is strapped in from sitting down until the craft stands with its door open, on a pad or, on the direct flight, at the gallery.
- Whoever is aboard and not seated 27 s before it leaves is put in the nearest free seat, in the dark, as before.
- The job is in Trantor whatever the craft. Landing elsewhere, the task says that the trains go there.
- The shuttles from the south are not the first flight: the player can't get to them without one.

## Consequences

- **The clock is no longer set by the flight.** NEW STORY starts it at `k_story_clock`, by day, and the craft go when they go; the longest wait for one is 35 s between bays.
- The scene's times count from when that craft is out, as they did. The direct flight is longer (366 s), so there he is quiet for the last half of it.
- The flight is the player's choice, so it is saved (`SaveGame::flight`).
- `tests/talk_check.cpp` sits down in every free seat of all twenty craft at four moments, walks from the lounge to a seat, and goes through every answer of every person. It
  holds that nobody leaves Ruth without the order, the flat and an opinion.

## Alternatives considered

- **Setting the clock so that the next craft waits for the player.** Then the boards in the lounge would jump, and people are there to be talked to for as long as one likes.
- **Moving a rider out of the way** when the player sits beside one. They would vanish in plain sight.
- **Thad in the lounge**, following the player aboard. Better, and it needs people who can walk about a room.
