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
- **Trains** (`trains.*`; `docs/decisions/0011-factories-and-trains.md`): `TrainSystem::state(train,
  time)` gives position, speed and doors as a pure function of time; `main.cpp` advances
  `clock`, and in a session slews it toward the server's (`advance`). `TrainService` holds the
  comfort limits and the dwell; speeds follow from them.
  - The player's `Passenger` is the train and the offset from its middle. Aboard, `Velocity` is
    relative to the train, and `CylindricalPosition` is where that is at `clock`.
  - One gets aboard by standing in a stopped train or landing on a roof (`meet_trains`), and
    off by leaving its hull (`holds`). A moving train that reaches the player throws them aside.
  - Pass `&trains` to `place_player` whenever the place may be inside one.
- **Noclip** (F, `--noclip`, `Player.noclip = true`) keeps the old free-fly camera;
  leaving it drops the player in at the camera. While walking, a console edit to the
  camera (`teleport`, `Camera.x = …`) is detected in `main.cpp` and moves the player.
- **Spawn** (`find_spawn`): rings outward from the map centre for a terrain hit below
  0.5 m — street or park, never a roof, platform or bridge deck.
- **Defaults:** walk 4 m/s, sprint 8 m/s (Shift), jump 5 m/s (~1.25 m), air control
  4 m/s² only while steering. Tuning lives in `physics::CharacterParams`.
