# 2. The First Work Order

What the player finds at the first address, and how looking at things works. The story it belongs to: `../STORY.md`. The scene before it: `01-the-flight-down.md`.
How it is built: `../decisions/0048-cellars-and-the-first-work-order.md`.

The order, which the player has from Ruth Adeyemi (`00-the-arrival.md`): *the supply reads 4 degrees and should read 2 below. Regulator faulty. A new one has been left by the exchanger. Fit it, and sign the card.* All of it but
the first figure is wrong, and everything needed to find that out is in the room. Nobody says so.

## What is in the cellar

| Look at | What it tells |
|---|---|
| the supply thermometer | It says 4. A tag is wired to it: never set, fitted on day 203 |
| the supply pipe | White with frost, so it is well below 4 |
| the thermometer, in melting ice | It says 6 where it should say 0, so 4 means 2 below |
| the regulator | It works |
| the box | The new regulator, its maker's plate filed off |
| the service card | R.O. until day 188. D.K., a contractor, changed the thermometer on day 203 |
| the log book | D.K. again, noon and midnight from day 160 to 241, 4 degrees every time, before the thermometer was changed as after |
| the locker | R.O.'s coat, boots and tools. The office says they moved away |
| the exchanger, the screen, the cistern | Nothing is wrong. The supply's figure on the screen is copied from the log |

## What the player does about it

- **Fit the new regulator**, as told. Something the size of a matchbox clicks inside it, and the thermometer still says 4.
- **Set the thermometer** in the ice. It goes down to 2 below, and the needle on the pipe with it.
- Both, in either order. Then the card can only be signed for the regulator.

The work order is done when the card is signed, one way or the other, in Byrne's own name. Neither is called right. The marks are `fitted`, `set_gauge`, and
`signed_part` or `signed_gauge`, for what comes later: **a player who did as they were told has fitted the saboteurs' part, and signed for it.**

## Afterwards

Signing the card ends the day's work, and Byrne has the key to **the last technician's flat**, which is now theirs, from Ruth Adeyemi. Its address is in the notebook and marked on the tablet. The other way to go is **Thad
Martin**: his number and his diner are in the notebook, from his card. Neither is made to matter more than the other.

Both are found in the world, not written down (`game::find_story_places`): the flat is on a very high floor, so it is in the nearest of the tallest towers that has a diner of the old city's in walking distance: in the first cylinder a
spire of 364 m at Verne Avenue & 1st Street, 390 m from the cellar, with the diner 300 m along the same street, at Asimov Avenue & 1st Street. That he eats so near a flat he never asked about is something the player can notice (`diner + flat` in the pairs).

**Nothing is behind either yet.** The tower's lobby can be entered but the flat can't, and he isn't at the diner; the player is told so.

## The notebook

J opens it on the tablet. In it are what people said, by whom; what Byrne saw; and what Byrne makes of the two. The player marks one entry, then another. If they have to do
with each other, Byrne writes down the question that raises. It never says who is lying. What people in the hub said is there from the start. Which go together is in `assets/story/notebook.pairs`:

    frost + order: Frost at 4 degrees? The pipe is cold enough. … +solved_gauge

The names are the ids of claims and finds; either may be marked first, and a pair may leave marks. The flight's claims are in it too: his gauges against the tag, his slip about
"the last one" against the locker.

M shows on the map where an entry tells of: the work order's address, the flat, the diner.

## Left open, for the user

- **What is in the flat**: its clues are still to be talked about.
- What Thad Martin says when he is rung up or met.
- Who **R.O.** and **D.K.** are. They are only initials, so that names can still be picked.
- **Days are counted, not dated**, since the station's calendar isn't decided. The player arrives on day 260 (a guess that fits the nine weeks and the log).
- What the box in the regulator does.
- What the office says on being sent the signed card.
