# 0047: Conversations, and the opening

Date: 2026-12-26
Status: decided; how the flight is picked is replaced by `0050-the-arrival.md`: the player takes any craft and seat, and `plan_opening` is gone

## Decision

**Conversations are text**, one plain file to a scene in `assets/story/`, in the format of `docs/story/01-the-flight-down.md`. `game::Talk`
(`src/game/talk.*`) reads one and says what is on show; it draws nothing and has no clock of its own, so `physics_check world talk` walks
every way through a scene without a window. What the player has let slip or been told is in `game::Story`: marks and claims.

**The opening is an ordinary flight.** `game::plan_opening` picks a flight of the timetable that goes near noon and has, on the right of a middle row, a free window
seat beside a taken one. Its passenger is Thad Martin. Nothing is scripted but the choice, his looks and that he turns to the player: the
craft, the bay, the gate and the boards do what they always do. The trains' clock is set to 76 s before it leaves.

- The player walks aboard. If they aren't in the seat 27 s before, the picture fades and they are.
- They are strapped in (`ecs::Seated::strapped`) until the craft is down and its door open.
- The clock goes on while they think; what goes unsaid by the pad is skipped, but for the card, for which the clock stands still.
- Then the first work order: the nearest skyscraper lobby over 220 m from the pad, by its real address, marked on the tablet.

**His row.** The right side looks out on the habitat for most of the way down, the left on the end dome. The front row has no window ahead of it, only wall.

## Consequences

- The scene's times are the flight's. A change to `craft_routes.py` or the craft's seats may move it to another flight; the check says which it took
  and whether every way still fits.
- **Riders' eyes are 0.82 m over the cushion** in trains and craft, not 1.0: with somebody in the next seat, a metre looked down on them. Seats on
  the ground keep 1.0 m.
- `FigureRenderer` measured distance in the map's x, which near the axis is many times the real one, so people a seat away were drawn at their
  coarsest. It now narrows it by the height.
- In a session there is no story.
- What the format gained for the first work order, and the notebook that shows the claims: `0048-cellars-and-the-first-work-order.md`.
- The film's script drives it by the console: `Story.start`, `.state`, `.point`, `.pick`, `Player.use`, `Player.seat`, `Craft.place`.
