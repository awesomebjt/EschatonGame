# 0029: Recording Films

Date: 2026-12-25
Status: decided

## Decision

- **`--film out.mkv` records a video of the game itself**, not of the screen: the clock moves by a fixed step a
  picture however long it takes to draw, and every picture goes to `ffmpeg` (`core::Film`), losslessly.
- **A frame is the mean of `--film-blur` pictures** (4) drawn at moments spread through it, taken in linear light:
  motion blur, for the camera, the fans and the cars alike.
- **The sound is the game's own mix**, pulled a picture's worth at a time and joined on at the end.
- **The camera is a script's** (`--script file.rb`, the console's Ruby): `Film.path { |t| ... }` is called before
  each picture and sets the camera, its lens (`Camera.fov`) and, at the start, the clock. The world is a function of
  the clock, so the same script gives the same trains, craft and lights.
- **The aircraft's landing light falls on things** (`CraftLights::spots`, `craft_light` in `tree_shadow.sh`): the
  nearest three to the camera, in every lit shader. **Their fans turn** at 4.5 turns a second (`vs_craft`).

## Why

- **Capturing the screen** drops frames and ties the picture's quality to the speed of the machine.
- **Lossless, then encoded apart**: the final encoding can be redone, and a machine without a hardware encoder keeps up.
- **The fans' speed is a film's limit, not a fan's**: six blades look the same every sixth of a turn, so faster than
  5 turns a second they would seem to turn backwards at 60 frames a second.
- **A pad's deck shades what is under it by a plane and a radius.** The landing light has no shadow map; without this
  it lit the lawn and the pillars beneath the pad.

## Alternatives

- **bgfx's capture** (`BGFX_RESET_CAPTURE`) hands over every frame too, but the lead-in as well, and it is one more
  reset mode to keep working; a screenshot a frame needs nothing new.
- **Shadow maps for the landing lights**: right, and not worth it for three lamps yet (`TODO.md`).
