# 1. The Flight Down

The second scene, and the format conversations are written in. The story it belongs to: `../STORY.md`. The scene before it: `00-the-arrival.md`.

The player boards a craft in the north hub, on the last leg from Earth: any craft, and any seat. A man in a suit walks aboard after them and sits down in the next one. In three minutes the player sees the
whole habitat for the first time, says why they came, and is questioned by somebody good at it.

What it has to do:

- **Show the Eschaton.** Nothing he says competes with the first ten seconds of the view.
- **Teach conversation**, and that people's words can be checked.
- **Let the player say who they are**, in a line or two.
- **Plant** the hurried hiring, the certificates and the predecessor.
- **Make him worth calling.** He is good company, and he is lying.

## The flight sets the pace

The times are the timetable's (`tools/craft_routes.py`), in seconds from when the fans take the craft out.

| s | Out of the window | Scene |
|---|---|---|
| before | The gate, the board counting down | the player walks aboard and sits down |
| from his sitting down, 24 or more before | The bay, the harness, the gate shutting | `held`, `anywhere` |
| −11 | The bay | `count` |
| −2 | The drop: two seconds of free fall | nobody speaks |
| 0–15 | Out from under the drum, the whole habitat ahead | nobody speaks until 6 |
| 15–80 | Down past the end dome, the light column alongside | `there`, `trade` |
| 80–130 | Over the mountains, 1.4 km up, then the end forest | `cellars`, `hiring` |
| 130–165 | Down to 160 m, towers rising on both sides | `flat` |
| 187 | The pad at the strip's northmost station (the direct flight goes on to the gallery, 366) | `card` |

A node with a time doesn't start before it, so he falls silent for the view. The player can take as long as they like over an answer: whatever is still unsaid at the pad
is skipped, all but `card`, and there the clock stands still until they have finished.

Walked through every branch (about 2,000 ways), the talk is over 20–40 s before the pad, for a quick reader and a slow one, so there is quiet for the mountains and the
towers.

## What he gives away

The seated figures don't move, so every slip is in his words. None is pointed out. Taking one up is just another line to pick.

| Slip | How the player can know |
|---|---|
| He sits down beside the player in a craft half empty | Look round the cabin |
| He counts the two seconds of the drop, then says it is his first time up | They heard him |
| He says the steward told him | There is no steward: look round the cabin |
| He sells gauges, and doesn't know how one is calibrated | It is the player's own trade |
| He knows the player's trade before being told | They hadn't said |
| He calls the predecessor **dead**, when the player said "moved away" | Everybody hears this one, whatever they chose |

## The script

It is in `assets/story/flight_down.talk`, which the game reads. How to read it is under "The format".

`caught` is any of the `caught_` marks.

## What it leaves behind

- **The notebook** opens on the tablet with his claims, each with the place and the station's time. It doesn't say which are false.
- **His opinion.** Caught out, he takes the player for sharp, and brings them the contractor's case sooner and more openly. Otherwise he keeps up the gauges for
  longer. Nobody is shut out of the story.
- **Why the player left Earth**, for others to bring up.
- **His card.** The way to him from then on: a number (Trantor 138), and a diner where he has breakfast, in pencil on the back. It is a short walk from the player's flat, which he was never told. Nobody
  can be rung up yet, and he isn't at the diner.
- **What the player told him** of the hiring, and whether they have already asked in the hub if people move away (`told_asked`). He is working on a case, and he will use it.

## The format

Plain text, read by the game, one file to a scene, in `assets/story/`.

| | |
|---|---|
| `him = Name (as shown)` | Who speaks: the name, and what the screen calls them until the mark `met_him` |
| `# name @s` | A node, and the earliest second of the scene's timetable it may start |
| `# name @s always` | It cuts in at that time, whatever has been left unsaid, but not over a line being read |
| `him name: text` | Somebody's line, under its fixed name |
| `[mark, not mark]` | Only if those hold; on a line or an answer |
| a node with answers and no line | The last line stays up, and the answers are there at once: for asking one thing after another |
| `- text +mark -> node` | An answer the player may pick, the mark it leaves, and where it leads |
| `-> node` | Goes on by itself |
| `+mark` | Leaves a mark, on a line of its own |
| `him =` | A speaker without a name: what the player sees or reads, told by nobody |
| `waits` | Before the first node: a line stays up until the player has read it, for scenes that nobody talks in |
| `claim (id) him: text` | Goes into the notebook as that speaker's; without the tag, as the last one's to speak. The id is for the notebook's pairs, and may be left out |
| `found (id) text` | Likewise, as something the player saw for themselves |
| `{flat}` | In a line, a claim or a find: an address found in the world (`Story::words`; there are `job`, `flat` and `diner`) |
| `end` | The scene is over |

**For voices later**, a line's recording is found by its name, `assets/voices/flight_down/held_1.ogg`; without one it is only text. A list of the lines by speaker, with
what comes before each, is what an actor or a voice generator needs, and a tool can write it from the files. Two rules from the start:

- A line's name never changes. If its words do, its recording is out of date: keep a checksum of the words with each recording and have a check compare them.
- **Nobody says the player's first name**, or anything else the player typed, since it can't be recorded. "Byrne" they can say.

## What is built, and what isn't

NEW STORY in the menu plays it, after the arrival, up to the first work order. How: `../decisions/0047-conversations-and-the-opening.md`.

- [x] The conversation, its panel, the marks and the claims
- [x] The start: the walk aboard, any seat of any craft, he beside it, held until the pad (`../decisions/0050-the-arrival.md`)
- [x] The work order: an address, marked on the tablet. What is there: `02-the-first-work-order.md`.
- [x] **The notebook**: a second page on the tablet (J), where one entry can be set against another. `02-the-first-work-order.md`.
- [x] **Saving**, but not in the middle of the conversation: `../decisions/0049-saved-games.md`.
- [ ] A model of his own. He is one of the crowd's figures in a black suit, picked by its seed. He walks aboard and sits down, and doesn't move after that.
