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
- **Trains** (`trains.*`; `docs/decisions/0011-factories-and-trains.md`,
  `0012-stations-timetable-and-scaffolds.md`): `TrainSystem::state(train,
  time)` gives position, speed and doors as a pure function of time; `main.cpp` advances
  `clock`, and in a session slews it toward the server's (`advance`). `TrainService` holds the
  comfort limits and the dwell; speeds follow from them.
  - `Service` tells them apart: `Loop`, `Local`, `Express`. (The north end's elevators and trams,
    which came when called, went with the scaffold: `docs/decisions/0015-hubs-at-the-apexes.md`.)
  - The timetable is laid out in `create`: one beat, the slowest local's run and stop, and every
    leg timed to one or two of them (`TrainRun::timed`). Change a limit and the rest follows.
  - The player's `Passenger` is the train and the offset (`s`, `t`, `z`) from its middle. Aboard, `Velocity` is
    relative to the train, and `CylindricalPosition` is where that is at `clock`.
  - One gets aboard by standing in a stopped train or landing on a roof (`meet_trains`), and
    off by leaving its hull (`holds`). A moving train that reaches the player throws them aside.
  - Pass `&trains` to `place_player` whenever the place may be inside one.
- **Noclip** (F, `--noclip`, `Player.noclip = true`) keeps the old free-fly camera;
  leaving it drops the player in at the camera. It flies up to 100 m short of the axis while the
  light column runs overhead and nearly to it beyond the column's ends, into the hubs
  (`world::flight_ceiling`). Leaving noclip inside a drum's walkable space puts the player on its
  floor; anywhere else in a hub (the bay, over the drum's ceiling) they fall out through it. While
  walking, a console edit to the camera (`teleport`, `Camera.x = …`) is detected in `main.cpp` and
  moves the player.
- **Hubs** (`hubs.*`, `game::HubSystem`): per hub, its frame, the drum's map (`world::DrumMap`), the
  drum's `RotatingFrame`, its collision and the start. `find` says whether a place in the habitat's
  coordinates is in a drum's walkable space (between the steel wall and the glass, under the
  ceiling); `place_player` asks it whenever it is given `&hubs`, so a teleport or leaving noclip
  there lands on the drum's floor (`place_in_hub`). In a drum `ecs::InHub` holds the place on the
  drum's map and is the player's real state; `Velocity` is relative to the drum, and
  `CylindricalPosition` is where that is at `clock` (the trains' clock), so the camera, the hubs'
  renderer and anything else that reads the habitat's coordinates need nothing new. The network
  sends drum coordinates with the hub's index (`PlayerState::hub`).
- **Craft** (`craft.*`, `game::CraftSystem`; `docs/decisions/0015-hubs-at-the-apexes.md` → "How the
  craft fly"): six, each a pure function of `clock` (the trains', copied by `main.cpp` each frame and
  by the console's `Trains.clock` setter). `pose(craft, t)` is its place and axes in the north hub's
  frame, its phase, door and whether it stands in its bay or on its pad; `bay(k, t)` the bay's
  leaves, harness and gate; `carrier` what a rider at a cabin point feels. The flight's attitude is
  worked out once in `create` (`follow`, sampled every 0.1 s): change the routes or the follower's
  constants and rerun `physics_check world craft`, which checks smoothness, what riders feel and
  every clearance.
  - The player's `ecs::InCraft` is the craft and the cabin coordinates (craft-local metres: x right,
    y forward, z up from its feet, laid out as map space is). Aboard, `Velocity` is relative to the
    cabin and the step is in its frame (`CabinWorld`, an inert `RotatingFrame` with the craft's own
    forces from `carrier`); `CylindricalPosition` is where that is at `clock` (`rider_to_map`).
  - Boarding is walking in: after each step on the drum or the map, `board_drum`/`board_map` take a
    walker inside a craft's hull aboard; aboard, leaving its hull (`holds`) hands them back to the
    drum in a bay (`cabin_to_drum`), the habitat on a pad (`cabin_to_map`), or the habitat falling
    free in flight. `gather_drum`/`gather_map` add the craft's hulls and the bays' leaves and gates
    to what a walker collides with. The look is carried across each handover (`look_in_cabin`,
    `look_from_cabin`, `carry_look` in `main.cpp`).
- **Spawn**: in the north hub's reception (`HubSystem::spawn`, from `interior.json`), facing a
  doorway to the gates. Without `interior.json`, or with `--pos`, `find_spawn` rings outward from
  the map centre for a terrain hit below 0.5 m — street or park, never a roof, platform or bridge
  deck. `Hub.go(:north)` in the console goes back to the start; `Hub.stand(:north, x, depth)`
  anywhere on a drum's floor.
- **Defaults:** walk 4 m/s, sprint 8 m/s (Shift), jump 5 m/s (~1.25 m), air control
  4 m/s² × weight, only while steering. Tuning lives in `physics::CharacterParams`.
