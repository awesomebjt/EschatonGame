"""
export_chunks.py  --  write the generated world as engine-ready binaries.

No Blender required: this imports paris_city directly and runs the generator in plain
CPython (needs numpy, and shapely >= 2.1 to cut the roads into the ground).

    python3 generate.py --cylinder NAME                    the whole pipeline: use this for a world
    python3 export_chunks.py --region 20080 13500 25100 18500 --out world/
    python3 export_chunks.py --all --tile 5020 4000 --out world/ [--jobs N]
    python3 export_chunks.py --all --ends --out world/
    python3 export_chunks.py --maglev --out world/

--all runs tiles in parallel worker processes (default: a quarter of the logical CPUs,
never more than half, at low priority, one BLAS thread each). The whole-map
network (river, hubs, boulevards) is computed once in the parent and shared, and only
the parent writes manifest.json and the building prototypes, after every tile has finished.

The cap is deliberate: sustained load on (nearly) every core has crashed and rebooted
the development machine (Oct 2 at full core, Dec 18 and 19 at 14 of 16 threads), taking
worker processes down with it. A --jobs above half the logical CPUs is clamped.

--ends exports only the tiles touching the two ends of the map, which hold the
mountains and the chunk rows beyond each end. It patches an existing export: the other
tiles' chunks, the prototypes and the rest of the manifest are left as they are, so use
it after a change that only touches the ends (it is a quarter of the tiles, and the
quickest ones).

--maglev rewrites only the maglev in an existing export (20 s): the lines, the stations, the
timetable's tracks, and the hubs block. None of them touches the ground, so nothing else has to
change with them, as long as the lines run where they did.

What it writes
--------------
world/manifest.json         map constants, material palette, building catalogue, chunk list
world/prototypes*.bin       the 60 building types, via prototypes.py (format v2, see
                            PROTOTYPES_INTEGRATION.md); rerun that alone for model changes
world/chunk_<i>_<j>.bin     one file per chunk: terrain mesh + building/monument instances
world/bridges.bin           every bridge's stone modules (paris_city.Bridge), whole map, rewritten
                            by every export; the models are forma_bridges.py's
world/maglev.bin            the maglev lines' modules (grid_city.plan_lines), likewise; the models
                            are forma_maglev.py's
world/stations.bin          the maglev's stations (station_shapes.plan), likewise;
                            forma_stations.py has the models
world/landmarks.bin         what stands on the roundabouts: statues and domed halls
                            (landmark_shapes.plan), likewise; forma_landmarks.py has the models
world/features.bin          the strips' stadiums, fairs and zoos (feature_shapes.plan), likewise;
                            forma_features.py has the models
world/hills.npz             the rolling hills on the large green expanses, via hills.py,
                            which raises them in the chunks just written (after --all and
                            --ends; --region doesn't: rerun hills.py, then place_trees.py)
world/props.bin, paths.npz  the footpaths through the green (laid into the chunks), the forests'
                            clearings and the parks' benches, via paths.py, after the hills
world/lamps.bin             the street lamps along the kerbs and by the benches, via street_lamps.py
world/street_signs.bin      the signs on the streets' corners, via street_signs.py
                            and before the trees (after --all and --ends; --region doesn't)
world/markings.bin          the lines, crossings and manhole covers on the roads, via road_markings.py,
                            likewise; rerun street_life.py after it
world/trees.bin             the park and forest trees, via place_trees.py, replanted after
                            --all and --ends, on the hills (the green changes with the
                            chunks; --no-trees skips it, and --region never replants)

After every export, resolve_overlaps.py removes the buildings that stand inside one
another where tiles (or a --region and the chunks around it) meet, and refills their
plots: tiles are generated separately and can choose differently near a shared border.

Everything is little-endian. Chunk geometry is stored relative to the chunk centre, so a
chunk's world transform is just a translation - which is what you want when you rebase the
origin around the player.

chunk_<i>_<j>.bin
    magic      char[4]  "CHNK"
    version    u32      1
    i, j       i32      chunk indices (i wraps modulo the column count)
    origin     f32[2]   chunk centre in map coordinates
    counts     u32[4]   vertices, indices, building instances, monument instances
    vertices   { f32 pos[3]; f32 nrm[3]; u8 rgba[4] }   28 bytes each; rgba is a colour, or
               on the river's banks (a = 253) their slab pattern, see WORLD_PIPELINE.md
    indices    u32
    buildings  { u16 type; u16 lod_hint; f32 x, y, z; f32 rot }   20 bytes each
    monuments  { u16 size; u16 pad;      f32 x, y, z }            16 bytes each

bridges.bin, maglev.bin, stations.bin, landmarks.bin, features.bin
    magic      char[4]  "BRDG"
    version    u32      1
    count      u32
    modules    { u16 module; u16 bridge; i16 i, j; f32 x, y, z, rot, stretch, slope }   32 bytes each

Building instances are placed with: translate(x, y, z) * rotateZ(rot). No scaling - every
type has fixed dimensions, which is why the catalogue instances cleanly.
"""

import argparse
import contextlib
import io
import json
import math
import multiprocessing as mp
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cylinder
import paris_city as pc
import bridge_shapes
import factory_city
import grid_city
import maglev_shapes
import hills
import paths
import cathedrals
import diner_shapes
import diners
import fronts
import ground_floors
import road_markings
import street_lamps
import street_signs
import place_trees
import resolve_overlaps
import prototypes
import craft_routes
import hub_shapes
import brine_pipes
import station_shapes
import landmark_shapes
import feature_shapes

pc.bpy = None                      # make sure the generator stays on the pure-Python path

VERSION = 1
PALETTE = {
    pc.MAT_GROUND: pc.COL_GROUND,
    pc.MAT_PARK: pc.COL_PARK,
    pc.MAT_ROAD: pc.COL_ROAD,
    pc.MAT_PLATFORM: pc.COL_PLATFORM,
    pc.MAT_WATER: pc.COL_WATER,
    pc.MAT_GOLD: pc.COL_GOLD,
    pc.MAT_MONUMENT: pc.COL_MONUMENT,
    pc.MAT_BUILDING: pc.COL_BUILDING,
    pc.MAT_CURB: pc.COL_CURB,
    pc.MAT_MOUNTAIN: pc.COL_MOUNTAIN,
    pc.MAT_BANK: pc.COL_BANK,
    pc.MAT_SHORE: pc.COL_SHORE,
}
BRIDGES_VERSION = 1
BANK_ALPHA = 253                   # vertex alpha marking the river's concrete, whose rgb is
                                   # pc.BANK_PLAIN's pattern, not a colour (hills use 254)
SHORE_ALPHA = 250                  # and the lakes' beaches (252 and 251 are paths.py's)


# --------------------------------------------------------------------------- #
def _rgba(mat, c=None):
    """A vertex's four bytes: its own colour `c`, or its material's."""
    if c is None:
        c = pc.BANK_PLAIN if mat == pc.MAT_BANK else PALETTE.get(mat, (1.0, 0.0, 1.0))
    alpha = {pc.MAT_BANK: BANK_ALPHA, pc.MAT_SHORE: SHORE_ALPHA}.get(mat, 255)
    return bytes(int(max(0.0, min(1.0, v)) * 255 + 0.5) for v in c) + bytes([alpha])


def _face_normal(verts, face):
    nx = ny = nz = 0.0                       # Newell: works for ngons and non-planar quads
    n = len(face)
    for k in range(n):
        ax, ay, az = verts[face[k]]
        bx, by, bz = verts[face[(k + 1) % n]]
        nx += (ay - by) * (az + bz)
        ny += (az - bz) * (ax + bx)
        nz += (ax - bx) * (ay + by)
    l = math.sqrt(nx * nx + ny * ny + nz * nz)
    return (0.0, 0.0, 1.0) if l < 1e-12 else (nx / l, ny / l, nz / l)


def triangulate(acc, origin=(0.0, 0.0), default_mat=pc.MAT_BUILDING):
    """MeshAcc -> flat-shaded vertex/index buffers. Vertices are duplicated per face so
    each triangle keeps a hard normal, which is what this blockout geometry wants."""
    ox, oy = origin
    vtx, idx = bytearray(), bytearray()
    count = 0
    mats = acc.mats if acc.mats else [default_mat] * len(acc.faces)
    for face, mat in zip(acc.faces, mats):
        nrm = _face_normal(acc.verts, face)
        colour = _rgba(mat)
        base = count
        for vi in face:
            x, y, z = acc.verts[vi]
            vc = acc.vcolors.get(vi)
            vtx += (struct.pack("<6f", x - ox, y - oy, z, *acc.vnormals.get(vi, nrm))
                    + (colour if vc is None else _rgba(mat, vc)))
            count += 1
        for k in range(1, len(face) - 1):    # fan: every face here is convex
            idx += struct.pack("<3I", base, base + k, base + k + 1)
    return bytes(vtx), bytes(idx), count, len(idx) // 4


# --------------------------------------------------------------------------- #
def instance_of(T, poly):
    """Recover (type, x, y, rot) from a placed footprint: the generator lays every building
    out as origin + t*x + n*y, so the front edge gives the rotation directly."""
    ax, ay = poly[0]
    bx, by = poly[1]
    rot = math.atan2(by - ay, bx - ax)
    return (ax + bx) / 2.0, (ay + by) / 2.0, rot


def export_region(region, out_dir, network=None):
    """Write one region's chunk files and return their manifest entries. Touches no
    shared file, so regions can be exported concurrently."""
    r = pc.generate(region=region, network=network)
    reg = r["region"]
    os.makedirs(out_dir, exist_ok=True)
    terrain, _, _, monuments, _ = pc.build_chunk_meshes(r, include_buildings=False)

    by_chunk = {k: ([], []) for k in terrain}

    def chunk_of(x, y):
        return int(math.floor(x / pc.CHUNK_X)), int(math.floor(y / pc.CHUNK_Y))

    types = {id(T): i for i, T in enumerate(pc.ALL_TYPES)}
    for T, poly in r["buildings"]:
        cx = sum(p[0] for p in poly) / 4
        cy = sum(p[1] for p in poly) / 4
        k = chunk_of(cx, cy)
        if k in by_chunk:
            by_chunk[k][0].append((types[id(T)],) + instance_of(T, poly))
    for p, size in monuments:
        k = chunk_of(*p)
        if k in by_chunk:
            by_chunk[k][1].append((size, p[0], p[1]))

    chunk_list, total = [], 0
    for (i, j), acc in sorted(terrain.items()):
        centre = ((i + 0.5) * pc.CHUNK_X, (j + 0.5) * pc.CHUNK_Y)
        vtx, idx, nv, ni = triangulate(acc, centre, pc.MAT_GROUND)
        binst, minst = by_chunk[(i, j)]
        path = os.path.join(out_dir, f"chunk_{i:03d}_{j:03d}.bin")
        with open(path, "wb") as f:
            f.write(b"CHNK" + struct.pack("<I2i2f4I", VERSION, i, j, *centre,
                                          nv, ni, len(binst), len(minst)))
            f.write(vtx)
            f.write(idx)
            for ti, x, y, rot in binst:
                f.write(struct.pack("<2H4f", ti, 0, x - centre[0], y - centre[1], 0.0, rot))
            for size, x, y in minst:
                f.write(struct.pack("<2H3f", size, 0, x - centre[0], y - centre[1], 0.0))
        total += os.path.getsize(path)
        chunk_list.append(dict(i=i, j=j, file=os.path.basename(path),
                               centre=[centre[0], centre[1]],
                               vertices=nv, triangles=ni // 3,
                               buildings=len(binst), monuments=len(minst)))

    print(f"  {len(chunk_list)} chunks, {total / 1e6:.1f} MB, "
          f"{sum(c['buildings'] for c in chunk_list)} building instances")
    return chunk_list


def write_modules(path, names, rows):
    """bridges.bin and its like: rows of (module name, owner's number, x, y, z, heading, stretch,
    slope) in map metres, written relative to the chunk each stands in. A point at module-local
    (x, y, z) goes to translate(x, y, z) * rotateZ(rot) of (x * stretch, y, z + slope * x * stretch)."""
    out = bytearray()
    columns = int(round(pc.MAP_W / pc.CHUNK_X))
    for name, number, x, y, z, heading, stretch, slope in rows:
        x %= pc.MAP_W
        i, j = int(x // pc.CHUNK_X) % columns, int(y // pc.CHUNK_Y)
        out += struct.pack("<2H2h6f", names.index(name), number, i, j,
                           x - (i + 0.5) * pc.CHUNK_X, y - (j + 0.5) * pc.CHUNK_Y, z, heading, stretch, slope)
    with open(path + ".tmp", "wb") as f:
        f.write(b"BRDG" + struct.pack("<2I", BRIDGES_VERSION, len(rows)) + out)
    os.replace(path + ".tmp", path)


def module_types(names, boxes, shade=None, screens=None):
    """The manifest's list of modules, with their collision: boxes [x0, y0, z0, x1, y1, z1] in
    module-local metres, and `triangles`, nine numbers each, for what isn't square. `shade`: what
    of each keeps the light off the ground, [x0, y0, x1, y1, underside at x0, at x1]. `screens`:
    the boards on it that the game writes on, [x, y, z, width, height, degrees it faces from +x].
    Where one can sit on it comes from module_seats.py."""
    import module_seats
    out = []
    for k in names:
        b, tris = boxes[k] if isinstance(boxes[k], tuple) else (boxes[k], [])
        t = dict(name=k, collision=[[round(v, 3) for v in q] for q in b])
        if tris:
            t["triangles"] = [[round(c, 3) for p in q for c in p] for q in tris]
        if shade and k in shade:
            t["shade"] = [[round(v, 3) for v in q] for q in shade[k]]
        if screens and k in screens:
            t["screens"] = [[round(v, 3) for v in q] for q in screens[k]]
        if seats := module_seats.of(k):
            t["seats"] = [[round(v, 3) for v in q] for q in seats]
        out.append(t)
    return out


def write_bridges(out_dir, bridges):
    """bridges.bin: every module of every bridge. Returns the manifest's bridges block."""
    rows = []
    for number, (_, br) in enumerate(sorted(bridges.items())):
        heading = math.atan2(br.t[1], br.t[0])
        rows += [(kind, number, *br.at(s), z, heading + (math.pi if turned else 0.0), stretch, slope)
                 for kind, s, z, stretch, slope, turned in br.modules]
    write_modules(os.path.join(out_dir, "bridges.bin"), pc.BRIDGE_MODULES, rows)
    return dict(file="bridges.bin", bridges=len(bridges), modules=len(rows),
                deck_height=pc.BRIDGE_HEIGHT, width=pc.MAJOR_WIDTH,
                types=module_types(pc.BRIDGE_MODULES, bridge_shapes.collision()))


def write_maglev(out_dir, network):
    """maglev.bin: every module of every maglev line. Returns the manifest's maglev block, with
    the plots reserved for the stations, and the ground that stays clear of trees and hills."""
    rows = [(kind, number, *line.at(s), line.z, math.atan2(line.t[1], line.t[0]) + (math.pi if turned else 0.0),
             stretch, 0.0)
            for number, line in enumerate(network["lines"]) for kind, s, stretch, turned in line.modules]
    write_modules(os.path.join(out_dir, "maglev.bin"), grid_city.LINE_MODULES, rows)
    return dict(file="maglev.bin", modules=len(rows), width=2 * maglev_shapes.DECK,
                lines=[dict(name=l.name, kind=l.kind, z=l.z,
                            start=[round(v, 2) for v in l.at(l.start)], end=[round(v, 2) for v in l.at(l.end)],
                            # off its middle: toward +y on the lateral lines, +x on the others
                            tracks=[dict(offset=o, service=k) for o, k in l.tracks])
                       for l in network["lines"]],
                stations=grid_city.station_block(network["zones"]),
                pads=station_shapes.pads(network["zones"]),
                tables=station_shapes.tables(network["zones"]),
                clear=[[round(v, 2) for v in r] for r in grid_city.clear_ground(network["zones"])],
                types=module_types(grid_city.LINE_MODULES, maglev_shapes.collision(), maglev_shapes.shade()))


def write_stations(out_dir, network):
    """stations.bin. Returns the manifest's block for it."""
    rows = station_shapes.plan(network["zones"])
    names = station_shapes.STATION
    write_modules(os.path.join(out_dir, "stations.bin"), names, rows)
    print(f"  {len(rows)} modules of 18 stations")
    return dict(file="stations.bin", modules=len(rows),
                types=module_types(names, station_shapes.collision(), station_shapes.shade(), station_shapes.screens()))


def write_landmarks(out_dir, network):
    """landmarks.bin: a statue or a domed hall on every roundabout. Returns the manifest's block."""
    rows = landmark_shapes.plan(network["hubs"], network["sizes"], pc.PLATFORM_HEIGHT, pc.SEED)
    names = landmark_shapes.LANDMARKS
    write_modules(os.path.join(out_dir, "landmarks.bin"), names, rows)
    return dict(file="landmarks.bin", modules=len(rows), types=module_types(names, landmark_shapes.collision()))


def write_features(out_dir, network):
    """features.bin: the stadiums, fairs and zoos in the strips (feature_shapes.plan). Returns the
    manifest's block, which also lists every site (the park's included, which has no modules)."""
    rows = feature_shapes.plan(network["zones"])
    names = feature_shapes.FEATURES
    write_modules(os.path.join(out_dir, "features.bin"), names, rows)
    types = module_types(names, feature_shapes.collision())
    spin = feature_shapes.spin()
    for t in types:
        if t["name"] in spin:
            t["spin"] = spin[t["name"]]
    sites = [f.as_dict() for z in network["zones"] for f in z.features]
    return dict(file="features.bin", modules=len(rows), sites=sites, types=types)


def write_pipes(out_dir, network):
    """The cooling's pipes at the hubs (brine_pipes.py), which head for the strips."""
    return brine_pipes.write(out_dir, [z.xc for z in network["zones"]])[0]


def write_maglev_only(out_dir):
    """The maglev alone, into an existing export."""
    path = os.path.join(out_dir, "manifest.json")
    with open(path) as f:
        manifest = json.load(f)
    network = pc.generate_network()
    block = write_maglev(out_dir, network)
    old = manifest["maglev"]
    if block["clear"] != old["clear"]:
        sys.exit("the lines have moved: the ground under them needs a full export (--all)")
    manifest["maglev"] = block
    manifest = dict(cylinder=cylinder.block(), **{k: v for k, v in manifest.items() if k != "cylinder"})
    manifest["map"]["spin"] = cylinder.WAY      # what the craft's routes below are planned for
    manifest["stations"] = write_stations(out_dir, network)
    manifest["landmarks"] = write_landmarks(out_dir, network)
    manifest["features"] = write_features(out_dir, network)
    manifest.pop("scaffold", None)
    manifest["hubs"] = hub_shapes.block()
    manifest["hubs"]["flights"] = craft_routes.plan(manifest["hubs"], block["pads"], hub_shapes.R, pc.MAP_H)
    manifest["hubs"]["pipes"] = write_pipes(out_dir, network)
    with open(path + ".tmp", "w") as f:
        json.dump(manifest, f, indent=1)
    os.replace(path + ".tmp", path)


def write_manifest(out_dir, chunk_list, network):
    bridge_block = write_bridges(out_dir, network["bridges"])
    maglev_block = write_maglev(out_dir, network)
    station_block = write_stations(out_dir, network)
    landmark_block = write_landmarks(out_dir, network)
    feature_block = write_features(out_dir, network)
    manifest_path = os.path.join(out_dir, "manifest.json")
    manifest = {}
    if os.path.exists(manifest_path):
        manifest = json.load(open(manifest_path))
    manifest.pop("scaffold", None)          # the masts and arms, gone since the hubs
    manifest = dict(cylinder=cylinder.block(), **{k: v for k, v in manifest.items() if k != "cylinder"})    # first: cylinder.of_world
    manifest.update(dict(
        version=VERSION,
        map=dict(width=pc.MAP_W, height=pc.MAP_H, wrap_x=True, spin=cylinder.WAY,     # its floor runs toward +x, or -x
                 chunk_x=pc.CHUNK_X, chunk_y=pc.CHUNK_Y,
                 columns=int(round(pc.MAP_W / pc.CHUNK_X)),
                 rows=int(round(pc.MAP_H / pc.CHUNK_Y)),
                 green_border=pc.GREEN_BORDER,
                 # parkland share of superblocks mid-map, rising from green_end_ramp
                 # out from each end to all of them at the green border
                 green_share=pc.GREEN_ZONE_SHARE, green_end_ramp=pc.GREEN_END_RAMP,
                 cylinder_radius=pc.MAP_W / (2 * math.pi),
                 # chunk rows beyond each end (j < 0 and j >= rows): the mountains
                 # in the end caps' bowls; no buildings
                 end_rows=pc.END_ROWS),
        # foot (in from the end), crest line (out from the foot), back (crest to floor)
        mountains=dict(depth=pc.MOUNTAIN_DEPTH, crest=pc.MOUNTAIN_CREST,
                       back=pc.MOUNTAIN_BACK, height=pc.MOUNTAIN_HEIGHT),
        end_caps=dict(shape="hemisphere", radius=pc.CYL_RADIUS),
        materials={str(m): list(c) for m, c in PALETTE.items()},
        building_types=[dict(name=T.name, front=T.F, back=T.B, depth=T.D, height=T.H,
                             courtyard=T.courtyard, tower=T in pc.TOWER_TYPES,
                             light=T in pc.TOWER_TYPES[-pc.TOWERS_LIT:],     # on its top, at night
                             factory=T in pc.FACTORY_TYPES,
                             footprint=[[x - T.F / 2.0, y] for x, y in T.local],
                             **(dict(made_from=diner_shapes.HOST) if T in pc.DINER_TYPES else {}))
                        for T in pc.ALL_TYPES],
        # footprint above is the plot; the walls stand this far inside its sides and back
        building_inset=pc.BUILDING_INSET,
        facades=[dict(f, color=list(f["color"]), trim=list(f["trim"])) for f in pc.FACADES],
        courtyard=dict(wall=pc.COURTYARD_WALL, passage_w=pc.PASSAGE_WIDTH,
                       passage_h=pc.PASSAGE_HEIGHT, threshold=pc.COURTYARD_THRESHOLD),
        monuments=dict(platform_height=pc.PLATFORM_HEIGHT,
                       S=dict(radius=pc.MONUMENT_S[0], height=pc.MONUMENT_S[1]),
                       M=dict(radius=pc.MONUMENT_M[0], height=pc.MONUMENT_M[1]),
                       L=dict(radius=pc.MONUMENT_L[0], drum_height=pc.MONUMENT_L[1],
                              dome_radius=pc.MONUMENT_L[0])),
        river=dict(drop=pc.RIVER_DROP, bank_run=pc.RIVER_BANK_RUN, coping=pc.RIVER_COPING,
                   water_z=pc.Z_WATER, laps=pc.RIVER_LAPS),
        lakes=[lake.as_dict() for lake in network["river"].lakes],
        bridges=bridge_block,
        maglev=maglev_block,
        stations=station_block,
        landmarks=landmark_block,
        features=feature_block,
        hubs=dict(hub_shapes.block(), flights=craft_routes.plan(hub_shapes.block(), maglev_block["pads"],
                                                                hub_shapes.R, pc.MAP_H),
                  pipes=write_pipes(out_dir, network)),
        # the skyscraper strips: outer edge to outer edge of their edge avenues
        strips=[dict(x=z.xc, rect=list(z.rect), stations=grid_city.STATIONS, station_pitch=grid_city.STATION_PITCH,
                     street_pitch=grid_city.STREET_PITCH) for z in network["zones"]],
        # the factory districts either side of the strips, along the lateral lines
        works=factory_city.works_block(network["zones"]),
        # ... and the ground between two strips' factories, all forest (place_trees.py)
        forests=factory_city.forests_block(network["zones"]),
        roundabouts=[dict(name=n, road_radius=rr, platform_radius=pr, share=sh)
                     for n, rr, pr, sh in pc.ROUNDABOUT_TYPES],
        vertex_stride=28,
    ))
    # Freshly exported chunks replace their old entries (counts change when the
    # generator does); chunks outside this export keep theirs. Sorted, because tiles
    # finish in any order and the manifest should diff cleanly between runs.
    chunks = {(c["i"], c["j"]): c for c in manifest.get("chunks", [])}
    chunks.update({(c["i"], c["j"]): c for c in chunk_list})
    manifest["chunks"] = [chunks[k] for k in sorted(chunks)]
    # Write-then-rename so an interrupted export never leaves a truncated manifest.
    tmp = manifest_path + ".tmp"
    with open(tmp, "w") as f:
        json.dump(manifest, f, indent=1)
    os.replace(tmp, manifest_path)


def export_and_index(region, out_dir, network=None):
    network = network or pc.generate_network()
    chunk_list = export_region(region, out_dir, network)
    prototypes.build_all(out_dir)
    write_manifest(out_dir, chunk_list, network)


# Worker state: the shared network arrives once per process through the pool
# initializer instead of being pickled with every task.
_worker_network = None


def _init_worker(network):
    global _worker_network
    _worker_network = network
    # Stay out of the way of the desktop while a long export runs.
    with contextlib.suppress(OSError):
        os.nice(10)


def _export_tile(job):
    """Pool task. The generator narrates every pass; keep that out of the shared
    terminal and hand it back only if the tile fails."""
    key, region, out_dir = job
    log = io.StringIO()
    t0 = time.time()
    try:
        with contextlib.redirect_stdout(log):
            chunk_list = export_region(region, out_dir, _worker_network)
    except Exception as e:
        return key, None, time.time() - t0, f"{log.getvalue()}{type(e).__name__}: {e}"
    return key, chunk_list, time.time() - t0, None


def default_jobs():
    return max(1, (os.cpu_count() or 4) // 4)


def max_jobs():
    return max(1, (os.cpu_count() or 2) // 2)


TILE = (5020.0, 4000.0)


def export_tiles(out_dir, jobs, network, tile=TILE, ends_only=False):
    """Every chunk, the prototypes and the manifest. The first of generate.py's steps."""
    tw, th = tile
    cols, rows = int(round(pc.MAP_W / tw)), int(round(pc.MAP_H / th))
    if jobs > max_jobs():
        print(f"--jobs {jobs} clamped to {max_jobs()} (half the logical CPUs): sustained "
              f"load on nearly every core has crashed this machine", file=sys.stderr)
        jobs = max_jobs()
    if ends_only and not os.path.exists(os.path.join(out_dir, "manifest.json")):
        # The manifest merge would otherwise list only the end chunks, and the engine
        # would load a world with nothing in the middle.
        print(f"--ends patches an existing export, but {out_dir} has no manifest.json; "
              f"run a full --all first", file=sys.stderr)
        return False
    os.makedirs(out_dir, exist_ok=True)
    t0 = time.time()
    tile_rows = sorted({0, rows - 1}) if ends_only else range(rows)
    tasks = [((rr, cc), (cc * tw, rr * th, (cc + 1) * tw, (rr + 1) * th), out_dir)
             for rr in tile_rows for cc in range(cols)]
    jobs = min(jobs, len(tasks))
    print(f"{len(tasks)} tiles on {jobs} processes")
    chunk_list, failed = [], []
    # Spawned workers inherit this before importing numpy; without it every worker
    # starts its own BLAS pool sized to the whole machine and oversubscribes it.
    for var in ("OMP_NUM_THREADS", "OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS"):
        os.environ.setdefault(var, "1")
    with mp.get_context("spawn").Pool(jobs, initializer=_init_worker,
                                      initargs=(network,)) as pool:
        for done, (key, chunks, secs, err) in enumerate(
                pool.imap_unordered(_export_tile, tasks), 1):
            if err is not None:
                failed.append(key)
                print(f"[{done}/{len(tasks)}] tile {key[0]},{key[1]} FAILED after {secs:.0f} s\n"
                      f"{err}", file=sys.stderr)
                continue
            chunk_list += chunks
            print(f"[{done}/{len(tasks)}] tile {key[0]},{key[1]}: {len(chunks)} chunks, "
                  f"{sum(c['buildings'] for c in chunks)} buildings, {secs:.0f} s")

    if failed:
        # Chunk files from the good tiles are on disk, but the manifest is left alone
        # so it never claims a partial world is complete.
        print(f"{len(failed)} tile(s) failed: {sorted(failed)}; manifest not written",
              file=sys.stderr)
        return False
    if not ends_only:                    # the prototypes don't depend on the ends
        prototypes.build_all(out_dir)
        # A new world, whatever was here: nothing of the old one's manifest, nor the buildings its cathedrals
        # stood in the place of, which cathedrals.py would put back.
        for old in ("manifest.json", "cathedrals.json"):
            with contextlib.suppress(FileNotFoundError):
                os.remove(os.path.join(out_dir, old))
    write_manifest(out_dir, chunk_list, network)
    print(f"{len(chunk_list)} chunks, {time.time() - t0:.0f} s")
    return True


def export_all(tile, out_dir, jobs, ends_only=False, trees=True):
    """The chunks, and then every step that follows them (generate.py)."""
    import generate
    network = pc.generate_network()
    if not export_tiles(out_dir, jobs, network, tile, ends_only):
        return False
    generate.run(out_dir, jobs, [n for n in generate.NAMES if n != "chunks" and (trees or n != "trees")], network)
    return True


# --------------------------------------------------------------------------- #
if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--region", nargs=4, type=float)
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--tile", nargs=2, type=float, default=list(TILE))
    ap.add_argument("--out", default=cylinder.world_dir())
    ap.add_argument("--jobs", type=int, default=default_jobs(),
                    help="worker processes for --all (default: a quarter of the logical "
                         "CPUs; more than half is clamped)")
    ap.add_argument("--ends", action="store_true",
                    help="with --all: only the tiles touching the map ends (the mountains), "
                         "patched into the existing export in --out")
    ap.add_argument("--no-trees", action="store_true",
                    help="with --all: don't replant the trees afterwards (place_trees.py)")
    ap.add_argument("--maglev", action="store_true",
                    help="only the maglev's lines and stations, into the existing export in --out")
    a = ap.parse_args()
    if a.maglev:
        write_maglev_only(a.out)
        sys.exit(0)
    if a.ends and not a.all:
        ap.error("--ends goes with --all")
    if a.all:
        sys.exit(0 if export_all(a.tile, a.out, max(1, a.jobs), a.ends, not a.no_trees) else 1)
    else:
        export_and_index(tuple(a.region) if a.region else "river", a.out)
        resolve_overlaps.resolve(a.out)   # where the region meets the chunks around it
        if os.path.exists(os.path.join(a.out, "hills.npz")):
            print("note: the region's chunks are flat; rerun hills.py, paths.py, then place_trees.py, "
                  "once the export is complete", file=sys.stderr)
        elif os.path.exists(os.path.join(a.out, "trees.bin")):
            print("note: trees.bin was planted on the old chunks; rerun place_trees.py "
                  "once the export is complete", file=sys.stderr)
