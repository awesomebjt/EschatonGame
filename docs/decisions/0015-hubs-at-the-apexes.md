# 0015: Hubs at the apexes, and craft that fly down

Date: 2026-12-22
Status: decided; being built in phases (below). Supersedes 0013, and what 0012 says about the
scaffolds. The flying craft are still to come.

(The south hub is gone: the Heat Works stand there, 0032.)

## Decision

- **No scaffolds.** The masts, their freight elevators, the arms over the mountains and their trams
  are gone, and with them the on-call machinery (`game::Call`, the buttons, the landings' gates,
  the network's Call message; protocol 5). At each of the three north end stations the concourse's
  wide end is a **landing pad** instead, 19 m across (`station_shapes.PAD_AT`, `PAD_R`), for a
  craft about the size of a small bus.
- **The light column stops 500 m short of each apex** (`hub_shapes.COLUMN_GAP`, in the manifest's
  `hubs.column`). It used to run until it met the cap. Its end is a **dark metal cap** 32 m across
  and 20 m deep (`CAP_R`, `CAP_Z`), held from the hub's fixed shell by **three trusses** 120° apart
  (`TRUSSES`, `TRUSS_AT`): triangular, 3 m a side, 4 m bays, each with two thick conduits along it,
  from a shoe on a collar round the shell's end (`COLLAR`, 60 m out, 150 m in) to a plate on the
  cap's face, 350 m. They don't turn with the drum, and pass ~5 m clear of the hangar turning under
  them.
- **A hatch at each apex, 10 m across**, on the axis: north the old pale grey (0.90, 0.90, 0.88),
  south nearly black.
- **Round each hatch a hub**: a cylinder 100 m across running 180 m into the world from the cap
  (`tools/hub_shapes.py` has every dimension). Its first 150 m is a fixed shell turning with the
  habitat, so from the floor it doesn't visibly spin; its last 30 m, the hangar, turns with the drum
  in the open, once every 23 s against everything round it. From the cap inward:
  - **The docking bay**, the first 80 m, weightless in practice (about 1/80 g at its wall). At the
    north end, containers the size of a Starship's payload (8 m across, 17 m long) in harnesses on
    its wall near the hatch, three long articulated arms round the hatch to place them and hold
    docking craft, room for a craft to land just inside the hatch (z 6–30 m), and an avenue on the
    axis from there to the steel wall. Nothing else within 12 m of the axis. The containers leave by
    a rail still to be designed, which never comes into the drum.
  - **A steel wall** 80 m in, 0.5 m thick, with a hatch like the outer one in its middle.
  - **The Control Can**, the drum beyond it: 100 m long, floor radius 48 m, spinning inside the
    shell at 0.32 rad/s (3.05 rpm) for 0.5 g on its floor (`hub_shapes.SPIN`). The steel wall is its
    near end, so the wall's portholes turn with the control room behind them. Offices, a lounge with
    benches, vending machines and a café, and close to the steel wall a control room with banks of
    consoles and portholes into the bay. Rooms at most two storeys. A **ceiling** 8 m over the
    floor (`CEILING`, at radius 40 m) closes it off from the axis: glass on 48 steel ribs, so the
    column and the far end still show through, and a jump or a climb can't take anyone near the
    axis, where the spin weighs nothing.
  - **The hangar**, the drum's last 30 m behind a bulkhead with six doorways, past the shell's end,
    so its floor is the hub's outside. Through each doorway, the **gates**: a 6 m strip under the
    ceiling, with benches, a gate desk, departures boards and vending machines, closed off by a
    glass wall with a gate in it before each doorway (shut until there are craft). Beyond the glass,
    a **bay** before each doorway, where a craft hangs from a **harness beam** over a **trap door**
    in the floor, 19 m round by 18 m along (`TRAPDOOR_*`): the craft drop out through the floor. A
    craft comes back in along the axis through the 24 m opening in the glass end, matching the
    drum's roll (15.5°/s against the habitat), and flies out under its bay's beam, which rides rails
    on the bulkhead and the glass end and lowers it onto its doors. The bays have no ceiling: the
    craft come down through where it would be. **The player starts** in the north hub's reception
    lounge (sector 1, 14 m from the bulkhead, facing a doorway to the gates), with a reception desk
    and a departures board.
  - The south hub is built the same, unlit and empty: its only light is what comes through its
    glass end.
- **Its own frame.** A hub is drawn, collided with and walked in a Cartesian frame centred on the
  apex (`world/hub.h`): z along the axis inward, metres throughout. Map space can't be used there:
  it is polar, and 25 m from the axis a metre round is 160 on the map. The drum adds one rotation, a
  function of the clock (the server's in a session), so its spin needs no messages.
- **The craft** (as first planned; they have since become bubbles of glass with four large rotors, `0054-the-aircraft-in-glass.md`): passengers only, flying themselves between the hangar and the three north
  stations' pads. A fuselage the size of a bus and four flat wings, two forward and two aft, studded
  with ducted fans: within 15 m long, 11 m tip to tip and 5 m tall on its gear (`hub_shapes.CRAFT`),
  so it fits the stations' 19 m pads and the 24 m opening. Cargo doesn't fly: a cargo
  configuration carrying a container (8 × 17 m) would have needed pads ~30 m across and the
  hangar's bays and opening built round it, and hovering a full one at 1 g on fans is a heavy-lift
  problem (~100 t: ~250 m² of fan, ~50 MW).
- **A drop through the floor** (the numbers behind the bays). Released, a craft leaves with the
  drum's speed: 13 m/s spinward of the habitat's air, rolling 15.5°/s, weighing 1/80 g. Its belly
  clears the drum in 0.45 s, the top of a 5 m craft in ~1.7 s, falling ~2.5 m behind the door's
  trailing edge on the way (Coriolis); the door is 4 m wider than the craft either side, because the
  drum turns opposite ways in the two hubs' frames, which share its model. By the time it is past
  the trusses' radius it has swept 25–40° round, so it is let go only when no truss is within 45°
  ahead: never more than a 3 s wait. An open door makes the drum a centrifugal fan: the hangar's
  air at the floor is 164 Pa over the outside air there, ~15 m/s out of the door and in through the
  opening, so the doors open only as the harness lets go and shut within seconds. The open hangar's
  skin moves through the air at 13 m/s: 3.4 kN, 44 kW, nothing, if the doors slide flush under the
  floor rather than swing out.

## Phases

1. Remove the scaffold, the elevators, the trams and the calls; end the column; pads at the north
   stations. **Done.**
2. The shells, drum, steel wall and glass end, drawn in the hub frame (`tools/forma_hub.py`,
   `render::HubRenderer`), the drum turning by the clock; reachable by noclip (`Hub.go` in the
   console). **Done.** Collision moved to phase 3: in the hub frame it is of use only to physics
   in that frame, and map space, where the collision world is, can't hold a hub.
3. Walking in the drums: the player simulated and collided on the drum's own floor (below), at
   0.5 g; the handover is placing them there, from the habitat's coordinates or the start; the drum
   coordinates in the network state (protocol 6); the start in the north reception. The ceiling,
   and the column's cap and trusses. **Done**, with the Control Can's furniture brought forward
   from phase 4: rooms of partitions, desks, benches, vending machines, the café, the control room,
   and a marked pad for each craft in the hangar (trap doors since phase 4) (`tools/hub_interior.py`). The bay isn't walked in:
   it is weightless, and the steel wall's hatch stays shut.
4. The open hangar: the shell ending at the bulkhead, the collar and trusses moved onto it, the
   trap doors (closed), the gates and their glass wall, the beams and harnesses (parked). **Done.**
5. The craft and their flights, on a timetable like the trains' (a pure function of the clock,
   along paths that obey the drop, Coriolis and the trusses; riders simulated in the craft's frame,
   as passengers are in a train's), the trap doors, beams and gates moving with them. **Done**
   (below); the craft's state in the network is protocol 7.
6. The bay: containers, harnesses and arms in the north one; walking (or floating) there, in the hub
   frame, and through the steel wall's hatch.

## Why

- **A hub, not a 9 km arm.** The arm put the way in 3.9 km up and 9 km from the floor, reached by a
  4 min 45 s elevator ride and a tram. A hub on the axis is where a spacecraft would actually dock
  (no spin to match at the hatch), and craft flying down to the floor make the journey something
  to see rather than to wait through.
- **100 m across, not 50.** At 50 m the drum's floor radius would be 23 m; 0.5 g there needs 4.4
  rpm and a person's head and feet feel noticeably different weights. At 48 m it is 3.05 rpm, near
  the comfortable limit, and still well clear of the column's 30 m radius.
- **0.5 g** keeps the Control Can walkable and the spin slow. Walking at 4 m/s one weighs 0.79 g
  with the spin and 0.27 g against it: strange enough to notice, not enough to stop anyone.
- **The column 500 m short.** At 200 m a 30 m tube would fill the hub's window; at 500 m it is a
  bright disc a little above the opening and the far end of the habitat stays in view.
- **The hangar is part of the drum**, behind a bulkhead, not a separate space: it shares the drum's
  spin and frame, so the player walks from the lounge to a craft without a handover or a load.
- **Out through the floor, in through the opening.** Leaving by the opening, a craft would have to
  climb from the floor to the axis inside a spinning drum, through the ceiling, and match roll on
  the way out. Dropped through a trap door it needs to do nothing inside the drum: the drum's own
  speed throws it clear, and it is out in two seconds, a sight from the floor below. Coming in, the
  axis is the one place in the drum that weighs nothing, so that is where a craft is taken.
- **Passengers behind glass.** The bays have no ceiling, so walkers are kept to the gates by a glass
  wall taller than any jump, rather than by a ceiling; it also keeps them off doors that open onto
  the sky and out of the wind when they do.
- **Performance.** Beyond a few hundred metres a hub is its shell and window only; interiors are
  drawn when close (under 30 draws inside), props instanced, rooms merged into one mesh a hub,
  glass in the blended pass without render targets, monitors an emissive pattern, interiors lit by
  their own panels without shadows, arms as rigid segments with joint angles.

## How the drums are walked (phase 3)

- **A drum's floor is a map of its own** (`world::DrumMap`): x metres round the floor in the spin
  direction, wrapping at 2π·48 = 301.6 m, y along the axis (as the habitat's map y, from the apex),
  alt up from the floor. Its axes are the habitat map's local axes (x spinward, y along, up toward
  the axis), so the player controller, the camera's yaw and pitch and the network all carry over:
  `step_character` takes a `StaticWorld` and `MapBounds` (`of_drum`: its wrap, no hull), and
  `physics::RotatingFrame{spin, 48}` gives the 0.5 g and its Coriolis. `ecs::InHub` holds the place;
  `CylindricalPosition` is worked out from it at the clock, so the camera and everything else that
  looks at the habitat's map need nothing new.
- **Collision is boxes** (`physics::DrumCollision`): the floor, ceiling, steel wall, bulkhead and
  glass, and every prop's few boxes (`hub_interior.PROPS`), in a 4 m grid that wraps. A desk or a
  table is one solid block: nobody fits under one. 49k triangles; 8 µs a step in a release build.
- **Furniture is baked**, once at load, into one mesh a hub in the drum's frame
  (`world::bake_hub_interior`), drawn at LOD0 only: 1,936 props in the north drum, one draw. The
  layout (`tools/hub_interior.py`, `interior.json`) is data, shared with the collision.
- **Why not the hub frame?** It would need its own controller (gravity in the drum is radial, and
  turns with it), and a handover every time the player came near the steel wall. The drum's map
  is flat like the habitat's, so the controller and everything round it are reused unchanged. The
  hub frame is still what the renderer and the bay's later physics use.

## How the craft fly (phase 5)

- **One timetable, pure in the clock.** `game::CraftSystem` (`src/game/craft.*`) gives each craft's
  pose and phase, and its bay's leaves, harness and gate, as functions of the clock (the server's in
  a session), as the trains' are: of the craft, the network carries only which one a player rides.
  A craft's day: the drop (2 s), out to its pad (187 s), on the pad (60 s), back up to the axis
  (212 s), in along it (30 s), docking (70 s), and the rest in its bay (90 s). It lasts 651 s, 28 of
  the drum's turns on the habitat: a bay comes round to the angle its craft must fall from once a
  turn, so a whole number of turns brings it there at the same moment of every cycle (the least that
  leaves 75 s in the bay). The six releases are spread through the cycle as evenly as that allows;
  craft k flies to pad k mod 3.
- **Later still: bay 4 flies to the Heat Works' gallery**, and shuttles do from pads at the south end (0035).
- **Later: three craft to a bay.** Six craft left the bays empty three quarters of the time, so there
  are now eighteen, three taking turns in each bay. The limits that set the numbers:
  - A craft is away from its bay for its flight and its stay on the pad, and in the bay for the rest
    of the cycle. So k craft fit one bay only if the cycle is at most k/(k − 1) of the time away.
  - Four to a bay would put eight on each pad. Coming in, a craft then meets the last one taking off,
    because the route off a pad is nearly the route onto it backwards: two craft 56 s apart pass
    20 m apart, and their boxes need 21.
  - With three to a bay, the stay on a pad is 40 s (it was 60), and the cycle is 27 turns (628 s).
    Each pad then takes a craft every 105 s, with 65 s between one taking off and the next landing.
  - Releases are spread exactly evenly, 35 s apart. Bays and pads lie on a grid of angles, so each
    place in the spread takes the bay that comes round to its pad's route at that moment
    (`CraftSystem::bay_of`). A bay's three craft are then a whole number of turns apart.
  - The hangar takes its craft in single file along the axis, so consecutive arrivals dock in
    neighbouring bays 35 s apart. A craft coming in moves aside away from the last one's bay
    (`m_aside`, worked out at load). The other way round, the two pass 20.7 m apart.
  - A 30-turn cycle would space them further, but its even spread falls on only three of the bays.
  - Each bay shows the doings of one craft at a time (`in_bay`): the one just gone until its doors are
    shut and its harness up, then the one coming in.
- **Routes planned offline, the rest at load.** `tools/craft_routes.py` plans three routes for the
  first pad, in the hub's frame (which turns with the habitat): out from the drop's end, back from
  the pad to the axis 320 m in by the gap between two trusses, and along the axis into the hangar.
  They are knots (time, position, velocity, acceleration) joined by quintics, so acceleration is
  continuous, each segment stretched until a rider feels at most 1.35 g, is pulled off the floor by
  no more than 0.15 g away from the axis, and, pressed by more than a third of a g, stands within 50°
  of the habitat's up. The three pads lie alike between the trusses, so the routes turn about the
  axis for the others. The engine adds the drop (free fall from the release, straight on as seen from
  outside, ending 12° past the pad's angle, clear of the truss 18° before it), the docking (in the
  drum's frame: 8 m aside, out under the beam, back under it, clamped, lowered onto its doors) and
  the attitude.
- **Attitude.** Its up follows the specific force plus a little of the habitat's up (0.5 m/s²): held
  within 55° of the habitat's up where that force is over a third of a g, free where it is under a
  fifth, near the axis; its nose along its way. A critically damped follower, capped at 0.45 rad/s
  and 0.4 rad/s² and leading the course by 1 s, runs once at load and is sampled every 0.1 s; within
  150 m of the axis it blends onto the drum's attitude, which it meets exactly at the docking. Riders
  weigh 0.46–0.51 g in the bay and at most 1.34 g in flight; in the seconds after the drop, as the
  craft turns onto its course weighing little, they are pushed across by up to 0.21 g.
- **Riders** are simulated in the cabin's own axes (`ecs::InCraft`), with the same controller, in an
  inert frame whose forces come from the craft's motion (`physics::Carrier`: the specific force at
  the rider, the craft's angular velocity and its rate, so their Coriolis and centrifugal terms).
  One boards by walking in: the drum or the habitat hands a walker over once inside a craft's hull,
  and the cabin hands them back on leaving it, to the drum's map in a bay, the habitat's on a pad, or
  falling free in flight. The network sends the craft and the cabin coordinates.
- **Clearances**, as `physics_check world craft` measures them: 6.2 m inside the ring; 12.8 m from
  the trusses; 35 m over the ground and buildings away from the pads; craft middles at least 40 m
  apart; 1.5 m inside the trap door's edges on the way out.

## Alternatives considered

- **Keep the scaffold and add the hub at its end.** Two ways in, both long; the arm and its trams
  were the slow part.
- **A separate instance (level) for the reception zone.** Not needed: the hangar is part of the
  drum's frame, and a load between the lounge and the craft would break the walk.
- **Simulating the hub in map space.** Its polar distortion near the axis is what made the
  scaffold's collision and rendering need a special rigid path everywhere (`world/rigid.h`, now
  gone); one Cartesian frame for the whole hub is simpler.
