"""
generate.py  --  a whole cylinder, from its settings to a world the game loads.

    python3 generate.py --cylinder NAME              everything, into worlds/NAME/ (world/ for the first)
    python3 generate.py --cylinder NAME --from paths     from that step on, into the world there is
    python3 generate.py --cylinder NAME --only trees     that step alone (several: --only seats map)
    python3 generate.py --steps                      the steps, in order
    python3 generate.py --cylinder NAME --settings   every setting there is and its value for this cylinder

cylinders/NAME.toml says what the cylinder is like (cylinder.py); preview.py draws its plan first, in a minute. The
same settings always give the same world. STEPS is the one place that says what is done and in what order: whatever
is added to the world belongs in it, or the next cylinder won't have it.

The models (assets/models, forma_*.py, trains.py, figures.py, craft.py) and textures belong to no cylinder: they are
made once and shared by all.
"""

import argparse
import json
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cylinder  # noqa: E402  (before anything that takes settings)
import export_chunks as ec  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))


def _chunks(world, jobs, net):
    if not ec.export_tiles(world, jobs, net()):
        sys.exit("the chunks failed; nothing after them was done")


def _water(world, jobs, net):
    import water
    water.apply(world, net())


def _overlaps(world, jobs, net):
    ec.resolve_overlaps.resolve(world)


def _cathedrals(world, jobs, net):
    ec.cathedrals.apply(world, jobs=jobs)


def _diners(world, jobs, net):
    ec.diners.apply(world, jobs=jobs)


def _towers(world, jobs, net):
    ec.ground_floors.apply(world)


def _cellars(world, jobs, net):
    import cellars
    cellars.apply(world)


def _fronts(world, jobs, net):
    ec.fronts.apply(world, jobs=jobs)


def _hills(world, jobs, net):
    ec.hills.apply(world, jobs=jobs)


def _paths(world, jobs, net):
    ec.paths.apply(world)


def _riverwalk(world, jobs, net):
    import riverwalk
    riverwalk.apply(world, net())


def _boats(world, jobs, net):
    import boats
    boats.apply(world, net())


def _lamps(world, jobs, net):
    ec.street_lamps.apply(world, jobs=jobs)


def _signs(world, jobs, net):
    ec.street_signs.apply(world, jobs=jobs, network=net())


def _markings(world, jobs, net):
    ec.road_markings.apply(world, jobs=jobs)


def _trees(world, jobs, net):
    ec.place_trees.place(world)


def _life(world, jobs, net):
    import street_life
    street_life.run(world, jobs)


def _seats(world, jobs, net):
    import module_seats
    module_seats.apply(world)


def _map(world, jobs, net):
    for build in ("build-release", "build"):
        bake = os.path.join(HERE, "..", build, "minimap_bake")
        if os.path.exists(bake):
            subprocess.run([bake, world, "--jobs", str(jobs)], check=True)
            return
    print("the tablet's map isn't baked: build it (cmake --build build-release --target minimap_bake), then --only map",
          file=sys.stderr)


# (name, what it does, why it stands where it does)
STEPS = [
    ("chunks", _chunks, "river, lakes, city, strips, belts, mountains; bridges, maglev, stations, hubs and the cooling's pipes"),
    ("water", _water, "the bed under the river and the lakes, and how the river runs"),
    ("overlaps", _overlaps, "buildings two tiles both placed at their seam"),
    ("cathedrals", _cathedrals, "clear the blocks they take, so before all that fills buildings"),
    ("diners", _diners, "the Court65s on major corners"),
    ("towers", _towers, "the skyscrapers' shops, restaurants and lobbies"),
    ("cellars", _cellars, "under the skyscrapers, down the lobbies' first lifts"),
    ("fronts", _fronts, "the old city's shops, offices and halls"),
    ("hills", _hills, "in the green, whose extent needs the whole map"),
    ("paths", _paths, "on the hills: footpaths, clearings, benches"),
    ("riverwalk", _riverwalk, "the walks along the river through the strips, and the marinas beside them; lamps, trees and people come to them after"),
    ("boats", _boats, "under way on the river, clear of the bridges and the marinas' docks"),
    ("lamps", _lamps, "along the kerbs, and by the benches"),
    ("signs", _signs, "the streets' names, and signs on the corners"),
    ("markings", _markings, "the paint on the roads"),
    ("trees", _trees, "on the hills, and off the paths"),
    ("life", _life, "people, cars and pigeons, clear of all of the above"),
    ("seats", _seats, "where one can sit on the modules"),
    ("map", _map, "the tablet's, of all of it"),
]
NAMES = [s[0] for s in STEPS]


def run(world, jobs, steps=NAMES, network=None):
    held = [network]

    def net():
        if held[0] is None:
            held[0] = ec.pc.generate_network()
        return held[0]
    jobs = min(max(1, jobs), ec.max_jobs())
    times = []
    for name, step, _ in STEPS:
        if name in steps:
            t0 = time.time()
            print(f"== {name}", flush=True)
            step(world, jobs, net)
            times.append((name, time.time() - t0))
    print(f"{cylinder.NAME}: " + ", ".join(f"{n} {t:.0f} s" for n, t in times)
          + f"; {sum(t for _, t in times) / 60:.1f} min in all")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", default=cylinder.world_dir(), help="the world's directory (default: the cylinder's own)")
    ap.add_argument("--from", dest="first", choices=NAMES, help="this step and all after it")
    ap.add_argument("--only", nargs="+", choices=NAMES, help="these steps alone")
    ap.add_argument("--jobs", type=int, default=ec.default_jobs(), help="worker processes; more than half the logical CPUs is clamped")
    ap.add_argument("--steps", action="store_true", help="list the steps")
    ap.add_argument("--settings", action="store_true", help="list the settings")
    a = ap.parse_args()
    cylinder.check()
    if a.steps:
        print("\n".join(f"{n:<11} {why}" for n, _, why in STEPS))
    elif a.settings:
        print("\n".join(f"{k} = {json.dumps(v)}" for k, v in cylinder.settings().items()))
    else:
        steps = a.only or NAMES[NAMES.index(a.first) if a.first else 0:]
        world = os.path.abspath(a.out)
        if "chunks" not in steps and not os.path.exists(os.path.join(world, "manifest.json")):
            sys.exit(f"{world} has no world yet: run without --from or --only first")
        run(world, a.jobs, steps)


if __name__ == "__main__":
    main()
