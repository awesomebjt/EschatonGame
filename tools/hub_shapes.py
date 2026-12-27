"""
hub_shapes.py  --  the hubs at the apex of each end cap: where everything stands, how big it is,
and the numbers the engine reads from the manifest's `hubs` block.

forma_hub.py models what is named here; export_chunks.py writes block() into the manifest.

At the apex of each cap, on the axis, is a hatch 10 m across, the way in from space. Round it a hub
100 m across runs 180 m in along the axis. From the apex:

    the docking bay   80 m, inside a fixed shell turning with the habitat. Weightless: 50 m from the
                      axis the habitat's spin gives 1/80 g. Cargo containers come in through the
                      hatch and land just inside it; at the north end three long arms round the
                      hatch handle them and hold docking craft, and harnesses on the shell's wall
                      hold containers waiting. An avenue on the axis runs from the landing zone to
                      the steel wall; nothing else comes within AXIS_CLEAR of the axis. The
                      containers leave by a rail still to be designed, and never pass the wall.
    the drum          the rest, 100 m long, spinning on its own for half a g at its floor. Its near
                      end is the steel wall, 0.5 m thick, with a hatch like the outer one in its
                      middle. In it:
        the Control Can   70 m inside the shell: offices, a passenger lounge with benches, vending
                          machines and a cafe, and the control room against the steel wall, whose
                          portholes look into the bay
        the hangar        the last 30 m, behind a bulkhead with doorways, past the shell's end: it
                          turns in the open. Passengers wait at the gates, behind glass; beyond it,
                          before each doorway, a bay where a craft hangs in a harness from a beam
                          over a trap door in the floor. The craft drop out through the floor, and
                          come back in through the opening on the axis in the glass end, where the
                          beam takes them and lowers them to their bay.

The light column stops COLUMN_GAP short of each apex, in a dark cap held by three trusses from a
collar at the shell's end: from the hangar's glass the habitat's whole floor shows round it.

The south end has no traffic, so no hub: in its place, holding the column's trusses by a collar of the
same size, stand the Heat Works, where the ring's exchangers are (WORKS below, docs/decisions/0032).

Hub-local axes, in true metres: z along the axis from the apex into the habitat, x and y across it,
right-handed. world/hub.h turns them into map and render space; the drum turns about z.
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import paris_city as pc  # noqa: E402

R = pc.CYL_RADIUS
G = 9.81

COLUMN_R = 30.0                     # the light column
COLUMN_GAP = 500.0                  # it ends this far short of each apex

HATCH_R = 5.0                       # 10 m across, at the apex and in the steel wall
HUB_L = 180.0                       # the hub's length, in from the apex to the hangar's glass end
SHELL_R = 50.0                      # the fixed shell: 100 m across
SHELL_T = 1.0                       # its thickness

BAY_L = 80.0                        # the apex to the steel wall
WALL_T = 0.5                        # the steel wall

DRUM_R = SHELL_R - SHELL_T - 0.5    # the drum's outside, clear of the shell
FLOOR_R = DRUM_R - 0.5              # its floor: 48 m from the axis
GRAVITY = 0.5                       # at the floor, in g
SPIN = math.sqrt(GRAVITY * G / FLOOR_R)     # rad/s, spinward like the habitat: 3.05 rpm
DRUM_Z = (BAY_L, HUB_L)             # the steel wall's bay side to the hangar's glass

HANGAR_L = 30.0
BULKHEAD_Z = HUB_L - HANGAR_L       # between the Control Can and the hangar
SHELL_L = BULKHEAD_Z                # the shell ends where the hangar begins: the craft drop out of its floor
OPENING_R = 12.0                    # the craft's way out, in the middle of the glass
AXIS_CLEAR = 12.0                   # nothing but the avenue nearer the axis than this

CONTAINER_R, CONTAINER_L = 4.0, 17.0        # a payload container, of the size a Starship carries
LANDING_Z = (6.0, 30.0)             # where one lands, just inside the hatch

# --------------------------------------------------------------------------- #
# The parts, as forma_hub.py models them and the hubs' collision will have them
# --------------------------------------------------------------------------- #
HULL_IN = SHELL_R - 0.4             # the hull plate's inside; the bay's lining is inside that
APEX_T = 0.6                        # the apex wall, in from the apex
HATCH_RIM = (HATCH_R, HATCH_R + 1.0, 0.4)   # the painted rim round a hatch: inner, outer radius, proud
RIB_PITCH = 20.0                    # hoops round the hull's outside
BEARING_Z = (SHELL_L - 0.5, SHELL_L + 0.3)  # the ring closing the gap between shell and drum at the shell's end
COLLAR = (SHELL_R - 0.05, 60.0, SHELL_L - 2.0, BEARING_Z[1])   # (r0, r1, z0, z1): a flange round the shell's
                                                               # end that the trusses stand on

STEEL_Z = (BAY_L, BAY_L + WALL_T)   # the steel wall, the drum's near end
PORTHOLES = 9                       # a row in the steel wall, along the control room
PORTHOLE_R = 0.6
PORTHOLE_AT = FLOOR_R - 1.6         # their middles from the axis: at eye height over the floor
PORTHOLE_ARC = 40.0                 # degrees the row spans, centred on the drum's +x

BULKHEAD_T = 0.3
BULKHEAD_SOLID = FLOOR_R - 8.0      # the bulkhead is steel from the floor up to here (two storeys),
                                    # glass from here in to the avenue's port
DOORS = 6                           # doorways in its foot, evenly round, one on the drum's +x
DOOR_W, DOOR_H = 3.2, 3.0
END_Z = HUB_L - 0.1                 # the hangar's glass, round the opening
GLASS_T = 0.05
MULLIONS = 24                       # radial bars in each glass disc

RAIL = 1.2                          # the avenue's beam on the axis, square
RAIL_Z = (34.0, STEEL_Z[0] - 0.1)   # from where the ferry has turned off the axis

# The ferry to the other cylinder (tools/ferry.py, src/game/craft.h; docs/decisions/0052-the-ferry.md). It comes in by
# the hatch at the apex, out of a lock, along the axis, moves out to two rails that run round the bay's lining,
# settles on them and is brought up to the drum's speed, and then puts its nose to a doorway in the steel wall: its
# floor is level with the drum's there, and whoever is in it weighs what they do in the lounge behind the wall.
LOCK_R, LOCK_L = 5.3, 26.0          # the lock beyond the hatch: a tube on the axis, shut at its far end
HATCH_LEAF = (0.02, 0.34)           # the hatch's two half discs, which slide apart into the apex wall: z
HATCH_SLIDE = HATCH_R + 0.15
FERRY = (14.0, 4.0, 4.0)            # length, width, height over its shoes' soles
FERRY_FLOOR = 0.75                  # its floor over them
FERRY_MIDDLE = 2.05                 # what of its height runs along the axis
FERRY_REST = FLOOR_R + FERRY_FLOOR  # its soles from the axis, on the rails: its floor as far out as the drum's
FERRY_SECTOR = 1                    # the doorway is on this sector's middle line: the reception lounge
FERRY_Z = (22.0, BAY_L - 1.2 - FERRY[0] / 2, BAY_L - 0.05 - FERRY[0] / 2)     # its middle: where it leaves the axis, on
                                    # the rails before it has the drum's speed, and against the wall
FERRY_LOCK = -15.0                  # and waiting in the lock
FERRY_RAILS = (-4.6, 4.2)           # the rails, along the ferry from its middle before it moves up to the wall
FERRY_RAIL = (0.5, 1.4)             # a rail's width either side of that, short of the way it moves up on
FERRY_GATE = (1.7, 2.3, 0.05)       # the doorway in the steel wall: wide, high, and half its leaves' thickness
FERRY_PORTS = (2.6, 4.4, 6.2)       # portholes either side of it, m round the floor

# The drum's glass ceiling, over the whole floor, Control Can and hangar: nobody climbs or jumps
# toward the axis (in half a g a jump goes 2.5 m). It meets the bulkhead's steel, so the glass above
# that is above it, and one sees through both to the habitat.
CEILING = FLOOR_R - BULKHEAD_SOLID  # 8 m over the floor
CEILING_R = BULKHEAD_SOLID
CEILING_RIBS = 48                   # steel round it, one every 6.3 m of the floor
CEILING_HOOP = 5.0                  # and hoops along it, this far apart

# The light column's end: a cap of dark metal over its last metres, held by three trusses, each
# with its conduits, from the shell's fixed ring at the inner end (the drum turns inside it).
CAP_R = COLUMN_R + 2.0
CAP_Z = (COLUMN_GAP - 0.4, COLUMN_GAP + 20.0)   # its face, toward the hub; where the light begins
TRUSSES = 3
TRUSS_AT = 90.0                     # degrees round the hub to the first; the others 120° on
TRUSS_FOOT = (COLLAR[1] - 2.0, COLLAR[3] + 0.4)     # (radius, z) of its middle line: on the collar, ~5 m
TRUSS_HEAD = (CAP_R - 5.0, CAP_Z[0] - 0.4)          # clear of the hangar turning under it; on the cap's face
TRUSS_SIDE = 3.0                    # a triangular truss, this wide a face
TRUSS_BAY = 4.0
CHORD_R, BRACE_R = 0.22, 0.10
CONDUITS = (-2.9, 2.9)              # a conduit either side of each truss, this far off its line
CONDUIT_R = 0.55
CLAMP_EVERY = 5                     # bays between the clamps that hold the conduits to the truss

# The hangar's bays, one before each doorway, for the passenger craft: a fuselage the size of a
# bus and four flat wings, two forward and two aft, a large rotor in each. CRAFT is the envelope
# the bays are built for (length, tip to tip, height on its gear); it fits the stations' 19 m pads.
# Released, a craft leaves the floor at the drum's speed, 13 m/s spinward of the habitat's air, and
# falls behind its door as it drops (Coriolis): about 2.5 m by the time it is through. The door is
# as wide either side, since the drum turns opposite ways in the two hubs' frames, which share it.
# Clear of the floor it sweeps 25-40 degrees round before it is past the trusses, so it is let go
# only when none is within 45 degrees ahead: never more than a 3 s wait.
CRAFT = (15.0, 11.0, 5.0)
GALLERY_BAY = 4                     # the bay whose craft fly to the Heat Works, not to a pad: by the second lounge
CRAFT_LUGS = 4.5                    # the top of the lugs on a craft's back, over its feet: the harness's
                                    # clamps take it by them (tools/craft.py builds to this)
CLAMP_AT = (0.6, 4.0)               # the lugs, across the craft and along it from its middle
GATE_Z = BULKHEAD_Z + 6.0           # the gates' glass wall, floor to ceiling: passengers wait behind it
BAY_MID = 168.0                     # the middle of a craft in its bay, in from the apex
TRAPDOOR_Z = (BAY_MID - 9.0, BAY_MID + 9.0)
TRAPDOOR_HALF = CRAFT[1] / 2 + 4.0  # round the floor either side of the bay's middle line
# A trap door is two leaves meeting on the bay's middle line, which slide apart round the floor inside
# its thickness, their face 3 cm under the floor's: into it, as a pocket door goes into a wall.
LEAF_R = (FLOOR_R + 0.03, DRUM_R - 0.05)
LEAF_SLIDE = TRAPDOOR_HALF + 0.2    # how far each slides round to open
REST_R = LEAF_R[0]                  # a craft's feet, standing on its trap door
GATE_W = 2.4                        # the gate's doorway in the glass, closed but while its craft boards
GATE_H = 2.6
GATE_LEAF = 0.03                    # half the thickness of the two glass leaves that slide apart in it
BEAM_R = (38.0, 39.0)               # the harness beam over a bay, holding a craft on its doors: radial extent
BEAM_HALF = 0.4                     # half its width round
BEAM_Z = (BULKHEAD_Z + BULKHEAD_T / 2 + 0.45, END_Z - GLASS_T / 2 - 0.45)
RAIL_R = {"bulk": (14.0, BULKHEAD_SOLID - 0.3), "end": (OPENING_R + 1.0, FLOOR_R - 0.6)}   # its rails
CLAMP = 0.9                         # a clamp's reach below the spreader
HARNESS_R = REST_R - CRAFT_LUGS - CLAMP - 0.2   # the spreader's middle: its clamps on the lugs of a craft at rest
# The beam, its harness with it, rides the rails between these offsets from where it holds a craft at
# rest: in to take one from the axis, out to put it down.
BEAM_TRAVEL = (RAIL_R["bulk"][0] + 0.4 - BEAM_R[0], RAIL_R["bulk"][1] - 0.35 - BEAM_R[1])

# The Heat Works, at the south apex (docs/decisions/0032-heat-works.md): the exchangers that pass the
# cooling's heat to the radiators outside, in an open frame the hub's size, fixed to the habitat. There is
# no way out: only pipes pass the wall at the apex. Beyond the machinery, toward the city, room is kept for
# visitors: a glass ring round the axis, a glass garden within it on the axis itself, and a tunnel from there
# through the machinery to a window onto space. Empty so far.
WORKS_FRAME = (48.2, 50.0)          # the longerons, along z; the hoops reach a little further in
WORKS_BANKS = 12                    # stacks of exchanger plates, evenly round from +x; a longeron between two
BANK_R, BANK_Z, BANK_HALF = (17.0, 44.0), (14.0, 90.0), 10.6     # each a wedge, this many degrees each side
WORKS_HOOPS = (4.0, 28.0, 54.0, 80.0, 92.0)
GALLERY = (39.0, 47.5, 104.0, 126.0)    # the ring's inside: ceiling and floor from the axis, and along it
GARDEN = (114.0, 20.0)              # the garden's middle on the axis, and its radius
TUNNEL_R = 4.0
WINDOW_R = 6.0                      # it looks at the Moon (tools/sky.py); what is outside is drawn on the disc at
WINDOW_Z = 0.15                     # this z, just before the dark one that closes the hole
SPOKES = (30.0, 150.0, 270.0)       # passages from the garden to the ring, between the trusses
# Berths for the passenger craft at the gallery's city side (docs/decisions/0035): a doorway in its end glass
# with a hood round it, that a craft puts its nose to, its feet outward as everything's are here. Degrees round
# from +x, clear of the trusses' feet: the shuttles', each in line with its strip's pad, and the direct flights'.
BERTH_AT = (12.0, 132.0, 252.0, 304.0)
BERTH_R = 46.2                      # a craft's feet in one, from the axis: inside the frame and the collar
BERTH_Z = 136.0                     # its middle, in from the apex
BERTH_HALF, BERTH_TOP = 1.35, 42.9  # half the doorway's width; how near the axis it reaches from the floor
BERTH_SIGN = (41.2, 42.2, 1.6, 125.86, 0.06)    # the board over it, inside: from and to the axis, half its width,
                                    # its face's z, and how thick it is behind that (src/game/signs.h)
BERTH_HOOD = 128.25                 # the hood's mouth, 20 cm short of the nose
WARM_HEADER = (52.6, 40.0, 2.6)     # the ring mains round the frame that the pipes meet (brine_pipes.py):
COLD_HEADER = (52.0, 65.0, 2.1)     # from the axis, along it, radius
HOT_HEADERS = ((51.6, 76.0, 1.35), (51.6, 84.0, 1.35))      # from the lamp, and back to it

ENDS = [
    # name, which end of the map, the outer hatch's colour, whether it has the cargo gear
    dict(name="north", inward=-1, hatch=[0.90, 0.90, 0.88], cargo=True),
    dict(name="south", inward=1, hatch=[0.06, 0.06, 0.07], cargo=False, works=True),
]


def apex_y(end):
    """Map y of an end's apex: R beyond its end of the cylinder."""
    return pc.MAP_H + R if end["inward"] < 0 else -R


def block():
    """The manifest's `hubs` block."""
    return dict(
        column=dict(radius=COLUMN_R, gap=COLUMN_GAP),
        hatch_radius=HATCH_R,
        shell=dict(radius=SHELL_R, length=SHELL_L, thickness=SHELL_T),
        bay=BAY_L, wall=WALL_T,
        drum=dict(radius=DRUM_R, floor=FLOOR_R, spin=round(SPIN, 6), z=list(DRUM_Z), bulkhead=BULKHEAD_Z,
                  bulkhead_glass=BULKHEAD_SOLID, door=[DOOR_W, DOOR_H]),       # what one sees out by
        opening=OPENING_R, axis_clear=AXIS_CLEAR,
        container=dict(radius=CONTAINER_R, length=CONTAINER_L),
        trusses=dict(count=TRUSSES, at=TRUSS_AT, foot=list(TRUSS_FOOT), head=list(TRUSS_HEAD),
                     reach=round(CONDUITS[1] + CONDUIT_R, 4)),
        cap=dict(radius=CAP_R, z=list(CAP_Z)),
        works=dict(gallery=list(GALLERY), garden=list(GARDEN), window=[WINDOW_R, WINDOW_Z],
                   berths=dict(at=list(BERTH_AT), rest=BERTH_R, middle=BERTH_Z, half=BERTH_HALF, top=BERTH_TOP,
                               hood=BERTH_HOOD, leaf=GATE_LEAF, sign=list(BERTH_SIGN[:4]))),
        ferry=dict(middle=FERRY_MIDDLE, rest=round(FERRY_REST, 4), sector=FERRY_SECTOR, sectors=DOORS, z=list(FERRY_Z), lock=FERRY_LOCK,
                   hatch_slide=HATCH_SLIDE, gate=[FERRY_GATE[0], FERRY_GATE[1], STEEL_Z[0], STEEL_Z[1], FERRY_GATE[2]]),
        hangar=dict(bays=DOORS, middle=BAY_MID, trapdoor=dict(z=list(TRAPDOOR_Z), half=TRAPDOOR_HALF,
                                                             leaf=list(LEAF_R), slide=LEAF_SLIDE),
                    gate=dict(z=GATE_Z, width=GATE_W, height=GATE_H, leaf=GATE_LEAF),
                    end=END_Z - GLASS_T / 2, beam=list(BEAM_R), travel=[round(v, 4) for v in BEAM_TRAVEL],
                    harness=round(HARNESS_R, 4), craft=list(CRAFT), lugs=CRAFT_LUGS, rest=REST_R),
        ends=[dict(e, apex_y=round(apex_y(e), 4)) for e in ENDS])


if __name__ == "__main__":
    rpm = SPIN * 60 / (2 * math.pi)
    rel = SPIN - math.sqrt(G / R)
    v = 4.0
    with_, against = ((SPIN * FLOOR_R + s * v) ** 2 / FLOOR_R / G for s in (1, -1))
    print(f"drum: floor {FLOOR_R:.1f} m out, {SPIN:.4f} rad/s ({rpm:.2f} rpm), gains a turn on the habitat every "
          f"{2 * math.pi / rel:.1f} s; walking at {v:.0f} m/s one weighs {with_:.2f} g with the spin, {against:.2f} g against")
    for e in ENDS:
        print(f"{e['name']}: apex at y = {apex_y(e):.1f}; the column ends {COLUMN_GAP - HUB_L:.0f} m beyond the hangar's glass")
    rho = TRUSS_FOOT[0] + (TRUSS_HEAD[0] - TRUSS_FOOT[0]) * (HUB_L - TRUSS_FOOT[1]) / (TRUSS_HEAD[1] - TRUSS_FOOT[1])
    print(f"trusses {rho - DRUM_R:.1f} m clear of the hangar's skin at its end, less their {TRUSS_SIDE / math.sqrt(3):.1f} m; "
          f"trap doors {2 * TRAPDOOR_HALF:.0f} x {TRAPDOOR_Z[1] - TRAPDOOR_Z[0]:.0f} m for a craft {CRAFT[0]:.0f} x {CRAFT[1]:.0f} m")
