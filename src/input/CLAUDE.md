# src/input — SDL3 Input Polling & Action Mapping

Scope: raw SDL3 input polling, the abstract `Action` enum mapping layer, remappable
bindings config. See root `CLAUDE.md` → "Input Abstraction" for the intent. This file
is for implementation notes: SDL3 event quirks, gamepad deadzone/curve tuning,
binding-file schema decisions.

## Decisions & Notes

- **Mouselook needs `SDL_SetWindowRelativeMouseMode`, not `SDL_SetWindowMouseGrab`.**
  A grab only confines the pointer; once it pins against the window edge (immediately
  on Wayland) `xrel` stops and yaw stalls. Relative mode hides the cursor and delivers
  unbounded deltas.
- **An action has a list of bindings**, by name (`input.h`): SDL's scancode names, `Mouse 1`, `Pad a`, `Pad +leftx`. `Input::event`
  gives the actions an event does, `held` how far one is held now, `look` the right stick (18% dead, then squared). The menu and the
  console take their own keys, whatever is bound.
- **Scripted runs** (`--shot`, `--film`, `--bench`) neither read nor write `settings.json`, so that a picture doesn't depend on
  whose machine takes it.
