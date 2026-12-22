# src/game — Game-Specific Logic, NPCs, Items

Scope: gameplay systems layered on top of the engine core — NPC behavior, dialogue,
inventory/items, interactables. See root `CLAUDE.md` → "Component Categories" (Game
State) for the relevant components. This file is for gameplay-specific decisions: NPC
AI architecture, dialogue tree format, save-game format once chosen.

## Decisions & Notes

- **Player** (`player.*`): one EnTT entity with `PlayerTag`, `PlayerControl`,
  `CylindricalPosition`, `Velocity`, `CapsuleCollider`, `CharacterState`,
  `GravityAffected` (components in `src/ecs/components/`). `update_player` is the
  movement + physics system for it: fixed 120 Hz steps from an accumulator capped at
  0.25 s. The camera is derived from it each frame (`player_eye`).
- **Trains, elevators and trams** (`trains.*`; `docs/decisions/0011-factories-and-trains.md`,
  `0012-stations-timetable-and-scaffolds.md`, `0013-north-end-cargo-scaffold.md`): `TrainSystem::state(train,
  time)` gives position, speed and doors as a pure function of time; `main.cpp` advances
  `clock`, and in a session slews it toward the server's (`advance`). `TrainService` holds the
  comfort limits and the dwell; speeds follow from them.
  - `Service` tells them apart: `Loop`, `Local`, `Express`, `Elevator`, `Tram`. The last two are `rigid`
    (`src/world/rigid.h`), `on_call`, and share the trains' indices, after them. The elevator is
    vertical but not axial: its car's s runs along map x, t along +y, so its doors face along the
    axis (+t toward the arm at the top, −t toward the concourse at the foot).
  - **On call.** An elevator's or tram's place is a function of time and its trips (`Call`: from,
    to, `t0` when its doors start to close, `free` when it may go again; at most 8 kept). Idle it
    stands open with `left` < 0, at stop 0 to begin with (the foot, the mast). `call(train, stop,
    now)` makes a trip (none if it stands open there or is on its way there; after the last one if
    it is busy), `apply` takes one that follows on from the last, `set_base` one that starts the
    story afresh (joining a session), `reset_calls` forgets them all.
  - **Buttons**: `buttons(time, out)` lists them (a gate's at each landing, those inside where the
    car is), `aimed` picks the one the eyes are on within reach, `press` turns it into a trip. In a
    session `main.cpp` sends the trip (`Client::send_call`) and applies only what the server relays,
    so everyone's cars agree; alone it applies it at once. The console's `Trains.call(i, stop)`
    does the same.
  - The timetable is laid out in `create`: one beat, the slowest local's run and stop, and every
    leg timed to one or two of them (`TrainRun::timed`). Change a limit and the rest follows.
  - A landing's gate (`at_gate`) is open while a car stands there with its doors open.
  - The player's `Passenger` is the train and the offset (`s`, `t`, `z`) from its middle. Aboard, `Velocity` is
    relative to the train, and `CylindricalPosition` is where that is at `clock`.
  - One gets aboard by standing in a stopped train or landing on a roof (`meet_trains`), and
    off by leaving its hull (`holds`). A moving train that reaches the player throws them aside; an
    elevator or tram can't, being behind its gate.
  - Pass `&trains` to `place_player` whenever the place may be inside one.
- **Noclip** (F, `--noclip`, `Player.noclip = true`) keeps the old free-fly camera;
  leaving it drops the player in at the camera. While walking, a console edit to the
  camera (`teleport`, `Camera.x = …`) is detected in `main.cpp` and moves the player.
- **Spawn** (`find_spawn`): rings outward from the map centre for a terrain hit below
  0.5 m — street or park, never a roof, platform or bridge deck.
- **Defaults:** walk 4 m/s, sprint 8 m/s (Shift), jump 5 m/s (~1.25 m), air control
  4 m/s² × weight, only while steering. Tuning lives in `physics::CharacterParams`.
