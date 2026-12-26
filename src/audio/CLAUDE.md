# src/audio — Sound

The game's sounds (`assets/audio/`, built by `tools/sounds.py`; its README says what each file is) played
through **miniaudio** 0.11.26, fetched by CMake and compiled once in `miniaudio.c` with stb_vorbis for the
Ogg files.

- `mixer.*` — a thin layer over `ma_engine`: clips (decoded or streamed), voices as generation-checked
  handles, two buses (world, music), a listener, and placement in **render space** (the camera at the
  origin; `shaders/cylinder.sh`). Nothing outside it includes miniaudio.
- `soundscape.*` — what plays when, from an `audio::Scene` that `main.cpp` (`update_sound`) fills once a
  frame: footsteps, the beds, the trains' hums, the craft's fans, the one-shots of doors, ramps and trap
  doors, and the wind of a fall or a glide (by airspeed, louder in the wingsuit). `hurt(level)` plays a hurt's
  sound, unplaced, when `main.cpp` sees a new one (`ecs::Injury`).

The console has `Audio.volume`, `Audio.music`, `Audio.mute` and `Audio.status`. `--mute` opens no audio at
all; `--shot` mixes on an engine with no device and drops the mix, so screenshot runs exercise the sound
code unheard. `./build-release/physics_check world audio` (`tests/audio_check.cpp`) mixes without a device
and checks decoding, left/right, falloff, footstep pace and surface, and every craft door, trap door, gate
and train door cue over a craft's day and a train's stop, and the glide's wind and the four hurts.

## Decisions & Notes

- **miniaudio, not OpenAL Soft or FMOD.** A single C file under a public-domain/MIT-0 licence, so nothing to
  ship beside the game, nothing to license, and it builds with the same clang toolchain on Linux, Windows
  and the Steam Runtime. It has the backends (PipeWire/PulseAudio/ALSA, WASAPI, Core Audio), a Vorbis
  decoder, a resource manager that streams long files, sound groups, and a 3D spatializer, which is all
  this needs. OpenAL Soft is LGPL (a shared library to ship and keep replaceable) and decodes nothing, so a
  decoder and streaming would be ours to write. FMOD is proprietary, needs registration and a licence
  agreement for release, and its authoring tool is a second pipeline beside `tools/sounds.py`; worth
  reconsidering only if a sound designer joins and wants FMOD Studio.
- **Render space is mirrored for miniaudio.** Render space is left-handed in effect (bgfx's look-at: at yaw
  0 one looks along +z with +x on the right); miniaudio's spatializer is right-handed (its right is
  forward × up). `Mixer` negates x for the listener and every source, so screen right is the right ear.
  `audio_check` holds it to that at four yaws.
- **The listener is the view's axes** (`view_axes` in `main.cpp`, shared with `render_scene`), so aboard a
  craft the ears turn with the cabin as the view does.
- **Mechanisms are heard when they start to move,** not on events: doors, ramps and trap doors are pure
  functions of the clock (`TrainState::open`, `CraftPose::door`, `CraftSystem::bay`), so the soundscape
  compares each with the last frame's. Every player in a session hears them at the same moment with no
  network messages. A clock that jumps (the console, a fresh load, a resync) only notes where things are:
  `flowing` is false unless the clock moved forward by less than 0.5 s.
- **One-shots follow what made them** (`Tail`): render space moves with the camera, and the bays and ramps
  turn with the drum or fly with the craft, so each is re-placed every frame until it ends.
- **Falloff is inverse distance** (miniaudio's `ma_attenuation_model_inverse`, rolloff 1): full within
  `near`, −6 dB per doubling beyond it, cut at `far`. A voice beyond `far` is not started (hums and fans
  stop and restart as one comes and goes).
- **Long files stream** (the beds and the music: decoded, the music would be ~20 MB, the old 144 s track 55 MB); short ones are decoded
  once and copied per voice. Without a device (the checks, `--shot`) everything is decoded: miniaudio's job
  thread decodes a stream a page (1 s) ahead, which keeps up with a device but not with `read()` pulling
  seconds at once, and a stream that falls behind plays silence. An early `audio_check` mixed silence for
  every bed and the music that way without noticing.
- **The beds are chosen, not placed:** the city from the distance to the nearest skyscraper strip
  (`Manifest::strips`), birdsong from the trunks within 40 m (`CollisionWorld::trees_near`) and the daylight,
  the terminal in a lit drum or a craft docked in its bay. Inside a drum, craft or train the outside beds
  are dulled by fixed factors; there is no occlusion.
- **Footsteps** take their surface from the collision world: a hub, craft or train is metal; otherwise
  `raycast_down` gives the terrain's `TerrainSurface` (grass is grass; plain and bank are concrete; in the water its own;
  buildings are concrete). Stride grows with speed: about 2.2 steps a second walking, 3 sprinting.
- **Water**: the river's loop by the nearest water within 22 m (`CollisionWorld::water`), strokes by the distance swum, `splash` for what
  goes in (small a plop, large a splash). With the ears under, `Mixer::muffle` puts a low-pass (495 Hz) behind the world's bus and the
  murmur comes up. The bus goes round the filter otherwise, so it costs and changes nothing.
- **What is thrown is heard** where it lands or is caught (`Soundscape::knock`): the footsteps' clips for now, by what it is made of, louder the harder it hits.
