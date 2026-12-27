# 0049: Saved games

Date: 2026-12-26
Status: decided

## Decision

**As many saves as the player wants, each with a name of theirs**, from the menu: SAVE asks for the name and suggests the in-game date, LOAD lists them. LOAD is also in the first
menu, before the world is there. Names may be anything and may repeat. A suggested date that is taken gets a number: "Day 260 (2)". Nothing is overwritten: a save is a new one, until it is deleted.

**The in-game date is the story's day**, `Story::day`, "Day 260". The story counts days of its own (`STORY.md`), and the player arrives on the station's 260th: after day 241, on which D.K.'s log
stops, and nine weeks after the last technician's card does. Nothing moves the day on yet; sleeping in the flat will.

**What is saved** (`game::SaveGame`): the clock, and what doesn't follow from it. The trains, craft, traffic, boats, walkers and light are functions of the clock, so one number brings them
back, the train the player sits in included. The rest is the player's components as the ECS has them, the way they look, the marks and claims, the task by its name, how far the opening has got, and the
tablet's map. Thrown things aren't kept.

**A file each**, JSON, 2 to 10 KB, in `saves/` beside `settings.json` in the player's own folder. JSON and not a binary snapshot, because it is small, mostly text, and what an older save lacks can
keep its default. Writing and reading go through one list of fields (`fields` in `save.cpp`), so neither can forget one. The file is named by the moment, never by what was typed. It is written beside its place and
renamed into it, so a crash leaves no half a save. `eschaton_save` is the version: raise it only when an older game can't make sense of a newer file.

**A save fits one world**: it has the cylinder's name and seed. One of the other cylinder is gone back to by unloading this and loading that (`0053-crossing-to-the-other-cylinder.md`), and refused only if that isn't installed. A seat, train, craft or drum that isn't there is refused too, with nothing changed.

**Not at any moment**: not in a conversation, in the lift, out cold, or in a session, whose clock is the server's. The menu says which it is.

**What would be lost is said first**: loading over, or quitting, a story that has gone on since it was saved takes a second press. So does deleting.

## Consequences

- **Whatever the story or the player comes to have must be added to `SaveGame`**, or it is gone after a load. If it follows from the clock, or can be found in the world again, it needn't be: the
  addresses are saved only as words, for when the player is in the other cylinder (`game::find_story_places`). The first flight is (`SaveGame::flight`), since it is the player's choice (`0050-the-arrival.md`).
- **A task is a name** (`task_text` in `main.cpp`), so that its words and keys can change under old saves. What is in the notebook is kept in the words it was written in.
- If a rebuilt world of the same seed moves a building onto somebody, the save doesn't know.
- `physics_check world save` saves a player in twelve ways of being (on foot, falling, in a cellar, a train, a craft, the drum, afloat, under a parachute, and so on), loads that into another game, and runs both on: they
  must stay together.
- The console: `Save.write("name")`, `Save.load("name")`, `Save.list`.

## Alternatives considered

- **Saves that also keep a conversation's place.** The scene would have to be the same one still, line for line. The flight is three minutes.
- **Saving by itself** at the start of each task. Easy now, and worth having, but it wasn't asked for.
