# 0035: Flights to the Gallery

Date: 2026-12-25
Status: decided

## Decision

- **The Heat Works' gallery is a tourist destination, and two services go there**, on the craft's timetable (`game::CraftSystem`):
  - **Direct from the hub**, beside the light column: 6 min 6 s there, 6 min 10 s back, up to 144 m/s, one every 3½ minutes.
    Bay 4 of the hangar, by the second lounge, is theirs, with five craft taking turns in it.
  - **A shuttle from each south end station**, over the mountains and up the dome: 3 min 23 s up, 3 min 15 s down, one every 5¼
    minutes from each. Six craft, two to a pad. The south stations' concourses have pads as the north ones do.
- **No cable car**, which 0032 kept a dock for. The dock is gone.
- **Four berths in the gallery's city-side glass** (`hub_shapes.BERTH_*`), one for each shuttle and the last for the direct flights. A craft
  backs away and comes in level, its nose to a doorway under a hood, its feet out: up in the cabin is up in the gallery. The
  doorway's leaves open once the ramp is down, and shut before it goes up.
- **Riders sit, belted in, all the way**, whenever the door is shut. The direct craft lean at most 20° and push 0.33 g across the seats.
- **At the gallery one floats** (0033). Once the door is open, whoever gets up from a seat is afloat in the hub's frame, and the craft and
  the doorways are solid like the rest of the works (`game::BesideAxis`). E sits down again; whoever is still in the cabin when the
  door shuts finds a seat and goes along, and so do thrown things.
- **Their stripe is violet**; the pads' craft keep their strips' colours.

## Why

- **Direct is the quicker.** An express does the strip in 4½ minutes, but with the flight down to its station (3) and the shuttle up
  from the other (3½) that is 11, and two changes to wait for. Direct is 6, and the cylinder turning round the column all the way is
  the reason to go.
- **One bay given over, not a seventh.** The hangar has six, and their releases are spaced so that no two craft meet. Five craft, each
  away five of the bay's turns, leave and dock in the very moments its three did, so nothing else had to move. The price: the third north
  pad has a craft every 3½ minutes instead of 1¾.
- **Shuttles share the hub's cycle** of 628 s, so the whole pattern repeats in it and one cycle proves the craft keep apart.
- **The same routes for all** (`tools/craft_routes.py`): the strips lie 120° apart, and so do the shuttles' berths, so one route turned
  about the axis serves all three.
- **Floating, not a cabin with its own weight.** At 1/80 g a walker takes seconds to come down from a step. Two solids in one
  frame need no handover at the door.

## How it flies

A craft's day is a list of phases (`CraftSystem::day`), one list a service; `Berth` is the new one. Everything is in the north hub's frame, whose
half turn about x is the south's. Within 40 m of its berth a craft holds the attitude it stands in, so backing out moves it straight.

The least room, by `physics_check world craft`: 12 m from the trusses, 9 m from the pipes, 0.25 m between a standing craft and its hood,
26 m between any two craft's middles (they need 19).

## Found on the way

- Someone who had sat down of their own accord was not held on a craft's flight back, and could stand up in the docking. Held now.
- A craft's window panes ran right across the cabin, and the front one across the open door. They are panes now.

## Not in it

Nobody but the player is in the gallery, and it has no furniture. No sign says where a craft is bound but its stripe.
