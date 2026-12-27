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
  - A strip's locals are one track, a **circuit** (`add_circuit`): its stops up one local track and
    back down the other, each end's turn a leg of its own (`Leg::turn`, a `Turn`: onto the transfer
    table, across, off it into the other side of the station). A turn takes a hop, so the circuit stays
    in step; the train then stands in the station with its doors open (`Leg::held`) until its next
    leg's dwell is out. Stops carry the track's middle (`Stop::across`), and a track its spread
    (`across_lo`, `across_hi`) for `near`. On the table `TrainState::v_across`/`a_across` are its
    motion across, which `carrier_of` passes to a passenger. `table_x(k, t)` is where table k's deck is,
    following the latest train to start its turn; a table is snapped to its tracks' exact x when bound.
    Without tables in the manifest, or if a turn doesn't fit a hop, the strip gets two shuttles as
    before. Rationale: `docs/decisions/0017-circuits-street-life-seats.md`.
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
  sends drum coordinates with the hub's index (`PlayerState::hub`). `ways_out` lists the openings one sees out of the drum by,
  which is what the habitat is drawn through (`docs/decisions/0045-seen-from-indoors.md`).
- **Craft** (`craft.*`, `game::CraftSystem`; `docs/decisions/0015-hubs-at-the-apexes.md` → "How the
  craft fly", and `0035-flights-to-the-gallery.md`): 26 in three services (`CraftService`: `Pads`, `Direct`, `Shuttle`) and the ferry, each with
  its day, a list of phases and their lengths (`day`, `leg(craft, phase)`, `cycle(craft)`); three to a bay, five to the direct
  flights' (`bay_of`, −1 for a shuttle; `in_bay` says whose doings a bay shows), each a
  pure function of `clock` (the trains', copied by `main.cpp` each frame and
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
  - At the gallery (`CraftPhase::Berth`, `berth_of`) nobody walks: with the door open, a rider out of a seat is made to float
    (`ecs::Floating`) in the south end's frame, and `BesideAxis` is what is solid there, the hub's models with the craft and the
    doorways' leaves (`gather_axis`). Give it, not `HubSystem::axis_solids`, to whatever moves beside the axis. When the door
    shuts, `in_berth(…, shut)` finds who and what is still inside, and they are aboard again. `craft_holds_riders` is
    true for these craft whenever the door is shut.
  - Boarding is walking in: after each step on the drum or the map, `board_drum`/`board_map` take a
    walker inside a craft's hull aboard; aboard, leaving its hull (`holds`) hands them back to the
    drum in a bay (`cabin_to_drum`), the habitat on a pad (`cabin_to_map`), or the habitat falling
    free in flight. `gather_drum`/`gather_map` add the craft's hulls and the bays' leaves and gates
    to what a walker collides with. The look is carried across each handover (`look_in_cabin`,
    `look_from_cabin`, `carry_look` in `main.cpp`).
- **The ferry** (`CraftSystem::ferry`, −1 without one; `docs/decisions/0052-the-ferry.md`) is the last of the craft, with a shape of its own: ask `shape(craft)`, never one shape for all. `lounge_shut` keeps its doors
  shut (the story, until the player has the heat camera: `ferry_open` in `toolbox.h`), but not on the visit a new story comes in by (`from_earth`, `arrive_from_earth`) nor on one the player rides in on (`lets_off`); all of it in `set_ferry_doors`. On the way in from Earth (`approaching`, `approach`; `docs/decisions/0055-in-from-earth.md`) `pose` leaves it standing in the lock while it is `far_out`: **ask `approach` for where it truly is**. `main.cpp`'s `update_crossing` takes whoever is in it to the other cylinder (`0053-crossing-to-the-other-cylinder.md`): **what keeps anything of the world must
  be made anew in `step_crossing`**, and what of the story needs its own cylinder asks `at_home()`. `physics_check world ferry`.
- **Signs** (`signs.*`, `game::SignSystem`; `docs/decisions/0036-signs-and-countdowns.md`): created last, from the stations'
  modules and the hub's props that have `screens`, and the berths. `lines(sign, t)` is what a board says, `gather` lays out those near
  the camera. The timetables' side of it: `TrainSystem::halts`/`call`, `CraftSystem::at_bay`/`at_pad`/`at_berth`.
  A new board is a module or prop with a `screens` entry and a `Kind`; `physics_check world signs` holds what they say
  against where the trains and craft then are.
  - They are clockwork (`docs/decisions/0044-tubes-and-flaps.md`): `compose` lays a board out as `SignCard`s and `SignWheel`s, and how far each has turned is
    a function of the clock too, from `rows`, which finds when a row last changed. A place is only on a letter's drum if it is in `k_deck`.
  - **Street signs** (`SignSystem::corners`; `docs/decisions/0037-street-names.md`) are apart from the boards, sorted by y, since there are
    35,322: `gather` looks only at the blades within 70 m. A strip's say the nearest avenue and street, the old city's their number in the
    file. `turned` is for the ears: which boards near by changed between two frames. `find_corner` reads "Asimov & 45th" or "Armstrong & Aldrin" (the console's `teleport`), `address` writes it; `plain` takes accents off.
    `map_names` has where the tablet's map writes them, on the streets' middles.
- **Seats** (`seats.*`): `seat_taken` says which seats have a rider (a hash of the vehicle and seat;
  35% in trains, 40% in craft) for the renderer and for sitting; `nearest_free_seat` finds the one a
  player looks at. `sit` puts the player in `ecs::Seated` with the eye 0.82 m over the cushion (1 m on the ground's seats): while
  seated `update_player` runs no physics on them, keeps them at the seat in the vehicle's frame and
  leaves the look free; `stand` lets them go in front of it. A rider on a craft in the phases Back,
  Axis or Dock (until docked) is seated and `held` (`craft_holds_riders`): E does nothing until it
  docks. `main.cpp` offers the seat or the standing up as `g_target`.
- **Conversations** (`talk.*`) and **the opening** (`opening.*`): `docs/decisions/0047-conversations-and-the-opening.md`, `0050-the-arrival.md`. `game::Talk` is pure: no drawing, no clock.
  `join_flight` is the player's first flight, in whichever craft and seat, with Thad Martin beside them; `his_walk` is his way aboard. **People in the hub** are `HubSystem::people`
  (from `tools/hub_interior.py`), each talking from the node of their name.
  `main.cpp` has the rest (`start_story`, `talk_to`, `update_hub_people`, `update_boarding`, `update_story`, `draw_talk`). `physics_check world talk` walks every way
  through; run it after changing a `.talk` file, the craft's routes or their seats.
- **The guide** (`update_guide`, `g_guide`, `assets/story/guide.talk`) is a second `Talk` that runs by the ride's clock and takes no keys. The ferry's **pouches** (`find_pouch`) are `ThrownKind`s past `k_thrown_to_hand`, which no key picks.
- **Tools** (`toolbox.h`, `game::Toolbox`; `docs/decisions/0051-tools-from-friends.md`): given by a mark in a conversation (`+has_wingsuit`), and switched by the console over that. Ask `has`, not the mark. It also says what can be in hand (`can_hold`, `next`): the tools one holds, then the things to throw.
- **Cellars** (`cellars.*`, `game::Cellars`; `docs/decisions/0048-cellars-and-the-first-work-order.md`): which one a place is in, whose lift is looked at, what of it is looked
  at (the manifest's `points`), and where its lift puts one. `main.cpp` has the ride (`update_lift`), the lamps (`cellar_lamps`) and the first work order (`give_first_order`, `follow_first_order`, `look_at`).
- **The notebook** (`notebook.*`, `game::Notebook`): `Story::claims`, and what two of them make one ask (`assets/story/notebook.pairs`). Write into it through
  `Story::note`, which keeps each once. `physics_check world cellar` checks both, and every way through `first_cellar.talk`.
- **Saved games** (`save.*`, `game::SaveGame`, `game::Saves`; `docs/decisions/0049-saved-games.md`): a new component of the player's, or anything the story remembers that doesn't follow from the clock, goes
  into `SaveGame`, `fields` (or `body_fields`) and, if it is the player's, `save_body` and `restore_body`. `main.cpp` has `save_game`, `load_game` and the screens. `physics_check world save`.
- **The story's addresses** (`story_places.*`): found in the world at load, before the renderers take its modules.
- **Street life** (`street_life.*`, `game::StreetLife`): loads `people.bin`, `traffic.bin`,
  `walks.bin` and the manifest's `pigeons`; `still_near`, `cars_near`, `walkers_near` and `pigeons_near` give what is near a point at a
  time (cars, walkers and pigeons are pure functions of it; a walker's stride, 1.39 m, is
  as far as `vs_figure`'s legs swing, so change both or feet slide), and `gather`/`meet` the cars' and standing people's collision for
  `update_player`: boxes solid to the ground, and a moving car throwing the player aside. Car sizes
  come from the figures' `index.json` (`set_sizes`). The boats under way (`boats.bin`,
  `boats_near`, `boat`) are lanes too, read by the same `read_lanes`. `tests/life_check.cpp` (`physics_check world
  life`) checks they stand where they should and the collision.
- **Spawn**: in the north hub's reception (`HubSystem::spawn`, from `interior.json`), facing a
  doorway to the gates. Without `interior.json`, or with `--pos`, `find_spawn` rings outward from
  the map centre for a terrain hit below 0.5 m — street or park, never a roof, platform or bridge
  deck. `Hub.go(:north)` in the console goes back to the start; `Hub.stand(:north, x, depth)`
  anywhere on a drum's floor.
- **Defaults:** walk 4 m/s, sprint 8 m/s (Shift), jump 5 m/s (~1.25 m), air control
  4 m/s² × weight, only while steering. Tuning lives in `physics::CharacterParams`.
- **Thrown things** (`thrown.*`): entities with `Thrown`, `CylindricalPosition`, `Velocity`, `AngularVelocity`,
  `Orientation` and `PhysicsLOD`, and the player's `Passenger`, `InHub` or `InCraft` when they are in one's frame.
  `update_thrown` runs after the player, with the systems' clocks at the end of the frame. A thing still for half a
  second leaves the physics until something could touch it. To add a kind: a `ThrownKind`, a row in `k_specs`
  and, if it should look different, a pattern in `fs_ball.sc`; the keys and the console follow `count`.
- **Catching, and thrown things in a session** (`thrown.*`, `thrown_link.*`, `docs/decisions/0026-playing-catch.md`):
  a held thing is an entity with a `holder` and no physics. `Thrown::news` is what `ThrownLink::sync`, after
  `update_thrown`, has to tell the session; whatever changes one at a stroke calls `moves_at_a_stroke` first, so it
  is seen to ease over. Only an event may create a thing here: a late correction of one just deleted would bring it
  back. `physics_check world catch` plays it out between two games and a server, on a slow link too.
- **In the water**: `ecs::Swimming` (how wet, swimming, breath), `PlayerInput::rise` (Space and C or Down), `PlayerView::splash` the speed they went in at,
  for the one update. Others in a session lie along the way they swim, worked out from the water where they are (`update_net`), not sent.
  `physics_check world water`.
- **Out of the water** (`physics::Haul`, kept in `ecs::Swimming`): swimming at an edge up to 1.1 m over the water pulls one up on to it, whatever it is. `physics_check world river`.
- **Health** (`injury.h`, `ecs::Injury`): what hurts, what it costs, and the blackout; `docs/decisions/0020-wingsuit-and-injury.md`.
- **Seats on the ground** (`ground_seats.*`, `game::GroundSeats`): benches, diners, restaurants, lobbies, halls, clearings' logs and the cathedrals' pews, from the
  manifest's `seats` (`tools/module_seats.py`); one with somebody in it (`street_life`) isn't offered.
- **The map** (`map_view.h`): where on it one looks, the place marked and the landmarks named; `main.cpp` fills the tablet's `TabletMap` from it.
