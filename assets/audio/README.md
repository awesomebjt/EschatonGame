# Sounds

Built by `tools/sounds.py`, which downloads each source (pinned by its SHA-256) and processes it. Two builds
come out identical, byte for byte. The music is the exception: it was supplied by hand, and the script leaves
it alone (see "Music" below). The game plays them through miniaudio (`src/audio/`; when and how loud:
`soundscape.cpp`).

Format: Ogg Vorbis (q5), 48 kHz. Footsteps, vehicles, mechanisms and the body's sounds are **mono**, so the engine can place
them in the world. Ambience and music are **stereo** and play unplaced.

Levels are set so the files start out balanced against each other:

| Group | Level |
|---|---|
| Ambience beds | −20 LUFS (the terminal −22) |
| Vehicles | −20 LUFS |
| Doors | −20 LUFS |
| Ramp | −24 LUFS (gentle) |
| Trap doors | −18 LUFS (louder; their peaks stop them short of −16) |
| Hurts | −22 / −19 / −18 / −19 LUFS by level (asked −22 / −19 / −16 / −14; the peaks stop the worse two short) |
| Glide wind | −20 LUFS |
| Talk | the room −22, the street −24 LUFS |
| Boards | −22 LUFS, the tick −6 dBFS peak |
| Bell | −18.6 LUFS (its peak stops it) |
| Water | steps and strokes −22 to −27, plops −24, splashes −22, the loops −22 LUFS |
| Music | −13 LUFS (as supplied, not levelled) |
| Footsteps | −3 dBFS peak |

Every `_loop` file repeats without a seam.

## Files

| File | For | Length | Notes |
|---|---|---|---|
| `footsteps/concrete_1..5` | Footfalls on streets, paving, bridges, platforms | 0.1 s | Pick one at random each step and vary pitch ±5%. At 4 m/s about 2 steps a second, at 8 m/s about 3 |
| `footsteps/grass_1..5` | Footfalls in parks and forest | 0.6–0.8 s | |
| `footsteps/metal_1..4` | Footfalls in the hubs, trains and craft | 0.6 s | |
| `ambience/city_loop` | The skyscraper strips | 62.5 s | Steady low city rumble, little above 1 kHz |
| `ambience/forest_loop` | Among the trees | 42.7 s | Birdsong over a quiet woodland bed |
| `ambience/terminal_loop` | The Control Can's lounges and gates | 53.0 s | **Built, not recorded**: air handling plus people walking across a hard hall, heard mostly through its reverberation, and the odd sliding door, with a coffeehouse's murmur through the same hall |
| `ambience/terminal_chime` | Announcements, now and then | 4.5 s | Three rising vibraphone-like notes in a hall. Synthesised, so ours outright |
| `ambience/voices_room_loop` | Among people indoors: restaurants, diners, halls | 45 s | A busy restaurant laid over itself, so there is a murmur and nobody's words |
| `ambience/voices_street_loop` | Among people on a pavement or platform, and in a train | 50 s | A quiet coffeehouse, four stretches of it panned apart |
| `bells/cathedral_bell` | The cathedrals, at noon, dusk and dawn | 11 s | One stroke. Synthesised from a bell's partials (hum, prime, tierce, quint, nominal and seven above), so ours outright. The game pitches it 0.75–1.26× by the cathedral's design |
| `mechanisms/flaps_1..3` | A line changing on a travel board | 1.8–1.9 s | Thirteen drums of cards, each turning at 24 cards a second until its letter comes up |
| `mechanisms/wheel_tick` | A board's number wheels, every second | 0.1 s | |
| `vehicles/craft_fans_loop` | A craft's ducted fans while it moves | 18.0 s | Blade tones at 480 and 1,680 Hz over a rush of air. The game fades it with thrust and pitches it 0.85–1.3× with thrust and speed |
| `vehicles/train_hum_loop` | A train while it moves | 30.0 s | A steady 86 Hz hum. The game fades it in with speed and pitches it 0.8–1.3× from 0 to 500 km/h |
| `mechanisms/door_slide_1..4` | The trains' sliding doors | 0.9 s | A swoosh and a latch, one per door, opening or closing |
| `mechanisms/ramp_hydraulic` | A craft's nose ramp moving, either way | 2.95 s | Matches the 3 s door time: hiss, then a release at the end |
| `mechanisms/trapdoor_hydraulic` | The bays' trap doors opening or closing | 8.0 s | Matches `k_leaves_time`: a heavy start, a pump whining while the leaves travel, a release and a clunk |
| `mechanisms/lift_ride` | The lift between a lobby and its cellar | 3.6 s | Its doors, a motor, a stop, and its doors again at 2.4 s, as the picture comes back (`update_lift`) |
| `ambience/cellar_loop` | In a cellar | 22 s loop | Two pumps' hum and the duct |
| `body/hurt_minor` | A minor hurt (`game::Hurt`, a hit at 8–12 m/s) | 0.7 s | A body falling and a grunt; unplaced |
| `body/hurt_medium` | A medium hurt (12–17 m/s) | 0.8 s | A heavy hit under the fall, a pained cry |
| `body/hurt_serious` | A serious hurt (17–24 m/s) | 0.9 s | A heavy hit with a crack (a crate's break, pitched down 30%), a scream of pain |
| `body/hurt_fatal` | A fatal hurt (24 m/s and over) | 1.2 s | A heavy hit, a body falling, a crack pitched down 40%, a death cry |
| `body/glide_wind_loop` | The air rushing past at speed, loudest in the wingsuit | 11 s | Four 3 s gusts end to end; raised from 8 m/s and pitched up with speed |
| `water/step_1..4` | Footfalls wading | 0.5–0.6 s | A step under a splash of the hand |
| `water/stroke_1..4` | A swimmer's strokes, one every 1.6 m | 0.5–1.3 s | Recorded splashes, lowered 15% and faded in; quieter and lower again under water |
| `water/splash_1..3` | Something large going in: a player, a beach ball | 1.4–1.7 s | A dive's thump under recorded splashes |
| `water/plop_1..3` | Something small going in | 0.2–0.6 s | |
| `water/river_loop` | Within 22 m of the water | 32 s | Three recorded loops of different lengths laid round a circle |
| `water/under_loop` | With the ears under | 21 s | A low murmur and bubbles. The game puts everything else through a 495 Hz low-pass |
| `music/beat_one_loop` | Background music | 57.3 s | Eric Matyas's "Mystical Ocean Puzzle Game", as supplied (44.1 kHz stereo). Not checked for a seamless loop |

## Gaps

- **The birdsong repeats.** It comes round about every 3.5 s inside its 43 s loop. Scattering a few single
  chirps over it at random would hide that.

## Sources

All but the music (below) are CC0 1.0. No credit is required for them, but it is given here. Most come from the
[Free SFX Library](https://github.com/Robj1925/free-sfx-library) (its `LICENSE-NOTES.md` holds each pack's
own notice); the paths below are within it.

| Used in | Source | Author / pack |
|---|---|---|
| `footsteps/concrete_*`, `grass_*`; the terminal's footsteps | `sounds/lavender-cc0-sounds/kenney_impactsounds/Audio/footstep_{concrete,grass}_00{0..4}.ogg` | Kenney (kenney.nl), Impact Sounds |
| `footsteps/metal_*` | `sounds/plinkfx/footstep/step-metal-{1..4}.ogg` | Maximilian Feix (plinkfx) |
| `ambience/city_loop` | `sounds/redeclipse-ambience/city_15.ogg` | garsipal (Red Eclipse) |
| `ambience/forest_loop` | [Forest Ambience](https://opengameart.org/content/forest-ambience), OpenGameArt | TinyWorlds |
| `ambience/terminal_loop` | `sounds/lavender-cc0-sounds/bb - Fans and Drones (Jul 2021)/Air Vent.wav`, plus the Kenney concrete steps, plinkfx doors and the coffeehouse below | bb (Fans and Drones) |
| `ambience/voices_street_loop` | [0105coffeehouse.wav](https://freesound.org/s/46310/), Freesound (its full-length preview; the original needs an account) | moxobna |
| `ambience/voices_room_loop` | [Overcrowded busy restaurant.wav](https://freesound.org/s/424974/), Freesound (likewise) | dersinnsspace |
| `mechanisms/flaps_*`, `wheel_tick` | `sounds/plinkfx/card/card-flip-{1..4}.ogg` (lowered) | Maximilian Feix (plinkfx) |
| `vehicles/craft_fans_loop` | `…/bb - Fans and Drones (Jul 2021)/Small Fan.wav` (an octave up), `Large Fan.wav` (1.25× up) | bb |
| `vehicles/train_hum_loop` | `…/bb - Fans and Drones (Jul 2021)/Dehumidifier.wav` | bb |
| `mechanisms/door_slide_*` | `sounds/plinkfx/scifi/door-slide-{1..4}.ogg` | Maximilian Feix (plinkfx) |
| `mechanisms/ramp_hydraulic` | `sounds/lavender-cc0-sounds/MMRetroArcadeSoundsPack1_0_5/Misc/ogg/Hydraulic3.ogg` (0.9× pitch, stretched) | The Motion Monkey |
| `mechanisms/trapdoor_hydraulic` | `…/warfork-cc0/sounds/movers/door_start2.ogg` and `door_stop.ogg`; `…/MMRetroArcadeSoundsPack1_0_5/Misc/ogg/Hydraulic2.ogg` and `Hiss1.ogg`; `…/30-cc0-sfx-loops/pump_01.ogg` (an octave down) | Team Forbidden (Warfork); The Motion Monkey; 30 CC0 SFX Loops |
| `mechanisms/lift_ride` | `door-slide-2.ogg`, `door-slide-3.ogg`, `pump_01.ogg` (a third of its speed) and `door_stop.ogg`, as above | as above |
| `ambience/cellar_loop` | `Dehumidifier.wav`, `Air Vent.wav` and `pump_01.ogg` (slowed), as above | as above |
| `body/hurt_*` | `…/warfork-cc0/sounds/players/male/pain25.ogg`, `pain50.ogg`, `pain100.ogg`, `death.ogg`; `sounds/plinkfx/hit/body-fall-{1,4}.ogg` and `hit-heavy-{1,2,3}.ogg`; `sounds/plinkfx/world/crate-break-1.ogg` (lowered) | Team Forbidden (Warfork); Maximilian Feix (plinkfx) |
| `body/glide_wind_loop` | `sounds/plinkfx/nature/wind-loop-{1..4}.ogg` | Maximilian Feix (plinkfx) |
| `water/*` | `sounds/lavender-cc0-sounds/40-cc0-water-splash-slime-sfx/` (`splash_*`, `loop_water_*`, `loop_bubbles_02`); `sounds/plinkfx/nature/dive-splash-{1..3}.ogg`, `sounds/plinkfx/footstep/step-water-{1..4}.ogg`; `…/warfork-cc0/sounds/world/underwater.ogg` | rubberduck (40 CC0 water / splash / slime SFX); Maximilian Feix (plinkfx); Team Forbidden (Warfork) |

## Music

`music/beat_one_loop.ogg` is ["Mystical Ocean Puzzle Game"](https://soundimage.org/wp-content/uploads/2025/10/Mystical-Ocean-Puzzle-Game_v001.ogg)
by Eric Matyas, from soundimage.org, supplied unmodified. It is **not CC0**: it is under the Soundimage
International Public License (modelled on CC BY 4.0), which allows commercial use **on condition of credit
in the game itself**, on its credits screen; a store page or description is not enough. With only
Soundimage music in the game, the credit is:

> Music by Eric Matyas
> www.soundimage.org

If other artists' music is added, each Soundimage track must be credited by title instead, e.g.
"Mystical Ocean Puzzle Game" by Eric Matyas, www.soundimage.org. The credit can be waived only by buying a
non-attribution licence from him. It is on the menu's CREDITS (`k_credits` in `src/main.cpp`).

It replaced fvi's "BeatOne" (CC0, from the Free SFX Library's Warfork pack), which `tools/sounds.py` used to
build here; the script no longer touches `music/`.

Music shortlisted before, CC0 and in the library, all major-key or steady:

- `soundkit/music-beds/now-thats-automation.mp3` (108 bpm, very even)
- `soundkit/music-beds/power-of-the-beat.mp3`
- `warfork-cc0/music/fvi-Arpent.ogg` (118 bpm)
