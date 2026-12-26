# 1. The Flight Down

The opening scene, and the format conversations are written in. **A design; none of it is built.** The story it opens: `../STORY.md`.

The player is strapped into a craft in the north hub, on the last leg from Earth. A man takes the next seat. In three minutes the player sees the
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
| −28 | The bay, the harness, the gate shutting | `held` |
| −2 | The drop: two seconds of free fall | nobody speaks |
| 0–15 | Out from under the drum, the whole habitat ahead | nobody speaks until 6 |
| 15–80 | Down past the end dome, the light column alongside | `there`, `trade` |
| 80–130 | Over the mountains, 1.4 km up, then the end forest | `cellars`, `hiring` |
| 130–165 | Down to 160 m, towers rising on both sides | `flat` |
| 187 | The pad at the strip's northmost station | `card` |

A node with a time doesn't start before it, so he falls silent for the view. The player can take as long as they like over an answer: whatever is still unsaid at the pad
is skipped, all but `card`, and there the clock stands still until they have finished.

Walked through every branch (about 2,000 ways), the talk is over 20–40 s before the pad, for a quick reader and a slow one, so there is quiet for the mountains and the
towers.

## What he gives away

The seated figures don't move, so every slip is in his words. None is pointed out. Taking one up is just another line to pick.

| Slip | How the player can know |
|---|---|
| He counts the two seconds of the drop, then says it is his first time up | They heard him |
| He says the steward told him | There is no steward: look round the cabin |
| He sells gauges, and doesn't know how one is calibrated | It is the player's own trade |
| He knows the player's trade before being told | They hadn't said |
| He calls the predecessor **dead**, when the player said "moved away" | Everybody hears this one, whatever they chose |

## The script

How to read it is under "The format".

```talk
scene flight_down
him = Thad Martin (The man in the next seat)

# held @-28
him held_1: Is that one free? Don't get up. I'll take the aisle, you have the window.
- Thanks. -> count
- You don't want to see it? -> window

# window
him window_1: I'll see it over your shoulder. You look as if you've been waiting for it.
-> count

# count
him count_1: Hold on to something. It's two seconds. You'll think it's more.
-> there

# there @6
him there_1: There she is.
him there_2: Ireland, by the sound of you. What gets a person to leave a whole planet?
- The pay. Nobody at home was offering half of it. +came_for_pay -> pay
- I wanted to see her. +came_to_see -> see
- There wasn't much left to stay for. +came_to_leave -> leave
- I'd rather not say. +guarded -> private

# pay
him pay_1: An honest answer. Most people start with the view.
-> trade

# see
him see_1: Then look at her, and never mind me.
-> trade

# leave
him leave_1: No. You won't be the only one in here who'd say that.
-> trade

# private
him private_1: Quite right. Ask me mine, then. It's only fair.
-> trade

# trade @24
him trade_1: I'm in instruments. Gauges, thermometers. I sell people the thing that tells them the other thing is broken. First time up.
claim He sells gauges and thermometers.
claim It is his first time on the Eschaton.
- First time? You counted the drop. +caught_drop -> steward
- What do you calibrate them against? -> calibrate
- Is there money in it? -> money

# steward
him steward_1: Did I? The steward told me. Two seconds, he said, and he was right.
claim The steward told him how long the drop lasts.
- There isn't a steward. +caught_steward -> no_steward
- He might have told me. -> cellars

# no_steward
him no_steward_1: No. There isn't, is there.
-> cellars

# calibrate
him calibrate_1: Oh, the factory sees to all that.
- An ice bath. You need a flask and some ice. +caught_gauge +told_trade -> ice
- I see. -> cellars

# ice
him ice_1: Then I'd better buy a flask.
-> cellars

# money
him money_1: There is when things are breaking.
-> cellars

# cellars @80
him cellars_1 [not told_trade]: And they'll have you down in the cellars, I suppose. With the pipes.
him cellars_2 [told_trade]: Ice baths. So you're cooling. They'll have you down in the cellars, then, with the pipes.
- I never said what I do. [not told_trade] +caught_trade -> boots
- Heat management. Nine weeks from the application to this seat. +told_hurry -> hiring
- Somebody has to be. -> hiring

# boots
him boots_1: It's the boots. Nobody wears those for pleasure.
claim He knew my trade from my boots.
-> hiring

# hiring
him hiring_1 [told_hurry]: Nine weeks! I waited longer for a tooth. Are they short of people?
him hiring_2 [not told_hurry]: I hear they're short of people for it.
- They told me the last one moved away. -> moved
- They never asked to see my certificates. +told_certificates -> certificates
- You ask a lot of questions. +guarded -> questions

# moved
him moved_1: Moved away. From here.
him moved_2: When you've met a few of them, ask one where they'd move to.
-> flat

# certificates
him certificates_1: Didn't they? Keep them where you can put your hand on them.
-> flat

# questions
him questions_1: It's a long way to come and not talk to anybody.
-> flat

# flat @130
him flat_1: Have they found you somewhere to live?
- I've got the last one's flat. -> dead
- It comes with the job. -> dead

# dead
him dead_1: I had an aunt who took on a dead man's flat. Kept finding his things for years.
- They said "moved away". Not dead. +caught_dead -> so_you_did
- What sort of things? -> things
- (Say nothing.) -> card

# so_you_did
him so_you_did_1: So they did.
-> card

# things
him things_1: Letters, mostly. She read every one. I would have, too.
-> card

# card @187
him card_1 [caught]: You listen. Hardly anybody does. Here. That's the number that gets answered.
him card_2 [not caught, not guarded]: Well, this is me. If you ever need a gauge, or a drink with somebody who isn't from here.
him card_3 [not caught, guarded]: I've talked your ear off. I'll leave my card on the seat, and you can leave it there too.
claim His card says Thad Martin, Instruments.
+met_him
end
```

`caught` is any of the `caught_` marks.

## What it leaves behind

- **The notebook** opens on the tablet with his claims, each with the place and the station's time. It doesn't say which are false.
- **His opinion.** Caught out, he takes the player for sharp, and brings them the contractor's case sooner and more openly. Otherwise he keeps up the gauges for
  longer. Nobody is shut out of the story.
- **Why the player left Earth**, for others to bring up.
- **His card.** The number is the way to him from then on.
- **What the player told him** of the hiring. He is working on a case, and he will use it.

## The format

Plain text, read by the game, one file to a scene, in `assets/story/`.

| | |
|---|---|
| `him = Name (as shown)` | Who speaks: the name, and what the screen calls them until the mark `met_him` |
| `# name @s` | A node, and the earliest second of the scene's timetable it may start |
| `him name: text` | Somebody's line, under its fixed name |
| `[mark, not mark]` | Only if those hold; on a line or an answer |
| `- text +mark -> node` | An answer the player may pick, the mark it leaves, and where it leads |
| `-> node` | Goes on by itself |
| `+mark` | Leaves a mark, on a line of its own |
| `claim text` | Goes into the notebook |
| `end` | The scene is over |

**For voices later**, a line's recording is found by its name, `assets/voices/flight_down/held_1.ogg`; without one it is only text. A list of the lines by speaker, with
what comes before each, is what an actor or a voice generator needs, and a tool can write it from the files. Two rules from the start:

- A line's name never changes. If its words do, its recording is out of date: keep a checksum of the words with each recording and have a check compare them.
- **Nobody says the player's first name**, or anything else the player typed, since it can't be recorded. "Byrne" they can say.

## To build it

1. **`game::Talk`**: reads a scene, says what is on show, takes an answer. No drawing and no clock of its own, so that a check without a window can walk every branch.
2. **On the screen**: his line and up to four answers low on the screen, in the menus' lettering (`render::CrtText`), clear of the window. **1–4** pick (they choose
   things to throw at other times), or up, down and E, or the gamepad.
3. **Two reserved seats** side by side in the craft. `game::seat_taken` fills seats by a hash and would put a stranger in one. He needs a look of his own that stays the same
   whether he sits or stands; today a figure's looks come from its seed.
4. **The start**: a new game begins in the seat, held until the pad. Riders are held today only on the way back to the hub.
5. **The notebook**: a second page on the tablet.
6. **Saving**: the clock, the place, the marks and the claims.
