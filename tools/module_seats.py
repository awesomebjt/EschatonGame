"""
module_seats.py  --  where a player can sit on what stands about: the benches, and the chairs, booths, stools and sofas of
the diners, restaurants and halls.

    python3 module_seats.py --world ../world     # writes them into an existing manifest, in a second

export_chunks.module_types asks for them for each module by name, so every tool that writes a block of modules puts
them in. They are the seats that street_life.py puts its guests on; the game finds out which are taken from those
(game::GroundSeats).
"""
import argparse
import json
import os

import cylinder


def of(name):
    """[(x, y, z of the cushion, the way one faces in degrees from x)], module-local; [] for what has none."""
    import diner_shapes
    import front_shapes
    import ground_shapes
    import prop_shapes
    if name == "bench":
        return [(x, prop_shapes.SEAT_DEPTH / 2, prop_shapes.SEAT_Z, -90.0) for x in (-0.45, 0.45)]
    if name == "log":
        return [(x, prop_shapes.LOG_R, prop_shapes.LOG_Z, -90.0) for x in (-0.9, 0.0, 0.9)]
    if name in ("diner_room", "diner_terrace"):
        return diner_shapes.seats()[name]
    if name in ground_shapes.ROOMS:
        return ground_shapes.eatery_seats(name)
    if name in ground_shapes.HALLS:
        return ground_shapes.hall_people(ground_shapes.HALLS[name])[0]
    import forma_cathedrals
    if name in forma_cathedrals.NAMES:
        return forma_cathedrals.plan(name).pews
    import riverwalk_shapes
    if name in riverwalk_shapes.RIVERWALK:
        import forma_riverwalk
        return forma_riverwalk.piece(name).seats
    if name in riverwalk_shapes.MARINA:
        import forma_marina
        return forma_marina.piece(name).seats
    return front_shapes.seats(name)


def apply(world):
    path = os.path.join(world, "manifest.json")
    with open(path) as fh:
        manifest = json.load(fh)
    n = 0
    for block in ("props", "diners", "eateries", "lobbies", "fronts", "cathedrals", "riverwalk", "marina"):
        for t in manifest.get(block, {}).get("types", []):
            t.pop("seats", None)
            if s := of(t["name"]):
                t["seats"] = [[round(v, 3) for v in q] for q in s]
                n += len(s)
    with open(path + ".tmp", "w") as fh:
        json.dump(manifest, fh, indent=1)
    os.replace(path + ".tmp", path)
    print(f"seats: {n} on the modules that have them")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--world", default=cylinder.world_dir())
    apply(ap.parse_args().world)


if __name__ == "__main__":
    main()
