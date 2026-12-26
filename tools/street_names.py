"""
street_names.py  --  which name every way of a map gets, from the list in street_names.toml.

Used by street_signs.py. Everything is computed from the generator's network (paris_city.generate_network), so
a map always gets the same names, and another map its own.

    avenues      a strip's nine, as the list gives them; its two end avenues are its first and last streets
    streets      numbered southward from the north end of the strip that reaches furthest north, so that a number is
                 level in all three and a station's is the same: a strip that ends short starts at a higher one
    boulevards   the generator's boulevards joined through the roundabouts into long ones wherever one goes
                 more or less straight on (STRAIGHT_ON). Each has a name of its own, from its district's theme, the
                 longest the theme's first. Those round the factory belts run round the cylinder, a name each
    roads        the old city's streets, each named from its district's theme, and from its neighbours' when a
                 long boulevard has used that up: no two that meet the same way have the same name. The quays,
                 a name to a bank for as long as the river lies between two strips
    districts    the old city between two strips and two belts: 3 x 7
"""

import collections
import math
import os
import sys
import tomllib
from multiprocessing import Pool

import numpy as np
import shapely

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import grid_city as gc  # noqa: E402
import paris_city as pc  # noqa: E402

LIST = os.path.join(os.path.dirname(os.path.abspath(__file__)), pc.setting("names.list", "street_names.toml"))
STRIPS = pc.setting("names.strips", [])         # the strips' own names, in place of the list's
SHUFFLE = pc.setting("names.shuffle", False)    # deal the themes to the districts by the seed, not as the list has them
LETTERS = "ØáâèéîöČčő"      # beyond ASCII, what the signs' font has (k_letters in src/render/crt_text.h)
AVENUES = [-gc.EDGE_U, *(-u for u in reversed(gc.AVENUES_U)), 0.0, *gc.AVENUES_U, gc.EDGE_U]
STRAIGHT_ON = 40.0          # degrees a boulevard may turn at a roundabout and still be the same one
LOOP = 120.0                # m between a road's two ends on one quay for it to change its name on the way,
CHORD = 250.0               # ... and for one that runs straight across a bend of the river
QUAY_REACH = 30.0           # m past a road's end at the river that its quay may be
AVENUE, STREET, BOULEVARD, ROAD = "avenue", "street", "boulevard", "road"


def load(path=LIST):
    """The list, checked."""
    n = tomllib.load(open(path, "rb"))
    people = [p for t in n["themes"].values() for p in t]
    avenues = [a for s in n["strips"] for a in s["avenues"]]
    wrong = [f"{p} is there twice" for p, k in collections.Counter(people).items() if k > 1]
    wrong += [f"{p} is on two avenues" for p, k in collections.Counter(avenues).items() if k > 1]
    wrong += [f"{p} is in no theme" for p in avenues + n["prominent"] if p not in people]
    wrong += [f"{p}: the signs' font has no {c}" for p in people for c in p if not c.isascii() and c not in LETTERS]
    wrong += [f"{s['name']} has {len(s['avenues'])} avenues, not {len(AVENUES)}" for s in n["strips"] if len(s["avenues"]) != len(AVENUES)]
    used = [t for row in n["districts"] for t in row] + [n["belts"], n["quays"]]
    wrong += [f"theme {t} is used {used.count(t)} times" for t in n["themes"] if used.count(t) != 1]
    wrong += [f"no theme {t}" for t in used if t not in n["themes"]]
    if STRIPS:
        wrong += [] if len(STRIPS) == len(n["strips"]) else [f"{pc.cylinder.PATH}: names.strips has {len(STRIPS)} names, not {len(n['strips'])}"]
        for s, name in zip(n["strips"], STRIPS):
            s["name"] = name
    if SHUFFLE:
        dealt = [t for row in n["districts"] for t in row]
        pc.sub_rng("districts").shuffle(dealt)
        n["districts"] = [[dealt.pop() for _ in row] for row in n["districts"]]
    if wrong:
        sys.exit("street_names.toml: " + "; ".join(wrong))
    return n


def ordinal(n):
    return f"{n}{'th' if n % 100 in (11, 12, 13) else {1: 'st', 2: 'nd', 3: 'rd'}.get(n % 10, 'th')}"


class Way:
    """One name's ground: `lines`, polylines in map metres (x may pass the seam), and half its roadway."""

    def __init__(self, kind, name, half, lines=()):
        self.kind, self.name, self.half, self.lines = kind, name, half, list(lines)


Meet = collections.namedtuple("Meet", "way other at along away")    # way ends on other at `at`; `along` other's
#                                                                     direction there, `away` way's, from it


def _spot(p):
    """A place to the half metre, whichever side of the seam it is given from."""
    return round((p[0] % pc.MAP_W) * 2) % round(pc.MAP_W * 2), round(p[1] * 2)


def _tile(args):
    net, box = args
    plan = pc.plan_streets(net, box)
    return plan["streets"][:plan["quays"]]


class Names:
    def __init__(self, net, jobs=4, path=LIST):
        self.net, self.list = net, load(path)
        self.zones = net["zones"]
        self.taken = {a for s in self.list["strips"] for a in s["avenues"]}
        if len(self.zones) > len(self.list["strips"]) or gc.STATIONS + 1 > len(self.list["districts"][0]):
            sys.exit("street_names.toml: fewer strips or districts than the map has")
        self.ways, self.roundabouts = [], []        # [(middle, radius, [(way, direction away)])]
        self._majors()
        self._roads(jobs)

    def district(self, p):
        """(row, column) of the list's districts."""
        z0 = self.zones[0].xc
        row = sum((p[0] - z0) % pc.MAP_W > (z.xc - z0) % pc.MAP_W for z in self.zones[1:])
        return row, sum(p[1] > y for _, y in self.zones[0].stations())

    def _add(self, *args):
        self.ways.append(Way(*args))
        return len(self.ways) - 1

    def _themes_from(self, d):
        """Every district's theme, nearest first: the row's own, then the others'."""
        rows = self.list["districts"]
        order = sorted((r, c) for r in range(len(rows)) for c in range(len(rows[r])))
        order.sort(key=lambda q: (q[0] != d[0], abs(q[1] - d[1])))
        return [rows[r][c] for r, c in order]

    # -- the broad ways ------------------------------------------------------------------------
    def _majors(self):
        roads, half = self.net["roads"], pc.MAJOR_WIDTH / 2
        near = lambda p, q: (p[0] + pc.wrapdx(q[0] - p[0]), q[1])       # noqa: E731
        # Round the strips and the belts.
        belt, cross, named = {}, {}, {}
        lists = [n for n in self.list["themes"][self.list["belts"]] if n not in self.taken]
        for r in roads:
            if r.kind not in ("edge", "works"):
                continue
            b = near(r.a, r.b)
            x, y = (r.a[0] + b[0]) / 2, (r.a[1] + b[1]) / 2
            along_x = abs(b[0] - r.a[0]) > abs(b[1] - r.a[1])
            zi = min(range(len(self.zones)), key=lambda k: abs(pc.wrapdx(x - self.zones[k].xc)))
            z, u = self.zones[zi], pc.wrapdx(x - self.zones[zi].xc)
            if not along_x and abs(abs(u) - gc.EDGE_U) < 1.0:
                key = (AVENUE, self.list["strips"][zi]["avenues"][0 if u < 0 else -1])
            elif along_x and abs(u) < gc.EDGE_U and min(abs(y - z.y0), abs(y - z.y1)) < 1.0:
                key = (STREET, ordinal(1 + max(q.last for q in self.zones) - (z.last if abs(y - z.y1) < 1.0 else z.first)))
            elif along_x:
                key = (BOULEVARD, belt.setdefault(round(y), None) or round(y))
            else:
                key = (BOULEVARD, cross.setdefault((zi, u > 0), None) or (zi, u > 0))
            named.setdefault(key, []).append([r.a, b])
        sides = sorted(belt) + sorted(cross)
        if len(sides) > len(lists):
            sys.exit(f"street_names.toml: {self.list['belts']} needs {len(sides)} names")
        for (kind, who), lines in named.items():
            self._add(kind, lists[sides.index(who)] if kind == BOULEVARD else who, half, lines)
        self.taken |= set(lists[:len(sides)])

        # The old city's, joined through the roundabouts: at each the straightest pairs first.
        hubs = self.net["hubs"]
        key = _spot
        hub_at = {key(h): i for i, h in enumerate(hubs)}
        mine = [k for k, r in enumerate(roads) if r.kind == "boulevard"]
        at = collections.defaultdict(list)
        for k in mine:
            for p, q in ((roads[k].a, roads[k].b), (roads[k].b, roads[k].a)):
                if key(p) in hub_at:
                    at[hub_at[key(p)]].append((k, math.atan2(q[1] - p[1], pc.wrapdx(q[0] - p[0]))))
        chain = {k: k for k in mine}

        def root(k):
            while chain[k] != k:
                k = chain[k]
            return k

        for h, ends in sorted(at.items()):
            pairs = sorted((abs(math.remainder(ends[i][1] - ends[j][1] - math.pi, 2 * math.pi)), i, j)
                           for i in range(len(ends)) for j in range(i))
            done = set()
            for bend, i, j in pairs:
                if bend <= math.radians(STRAIGHT_ON) and not done & {i, j}:
                    done |= {i, j}
                    chain[root(ends[i][0])] = root(ends[j][0])
        chains = collections.defaultdict(list)
        for k in mine:
            chains[root(k)].append([roads[k].a, near(roads[k].a, roads[k].b)])
        by_district = collections.defaultdict(list)
        for root_k, lines in chains.items():
            where = collections.Counter(self.district(((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)) for a, b in lines)
            long = sum(math.dist(a, b) for a, b in lines)
            by_district[min(where, key=lambda d: (-where[d], d))].append((-long, root_k))
        way_of = {}
        for d, rows in sorted(by_district.items()):
            theme = self.list["districts"][d[0]][d[1]]
            names = [n for n in self.list["themes"][theme] if n not in self.taken]
            if len(names) < len(rows):
                sys.exit(f"street_names.toml: {theme} has {len(names)} names to spare; its district has {len(rows)} boulevards")
            for (_, root_k), name in zip(sorted(rows), names):
                way_of[root_k] = self._add(BOULEVARD, name, half, chains[root_k])
                self.taken.add(name)
        self.longest = max(self.ways, key=lambda w: sum(math.dist(*q) for q in w.lines) if w.name not in lists else 0)
        for h, ends in sorted(at.items()):
            self.roundabouts.append((hubs[h], pc.hub_radius(self.net["sizes"], h), [(way_of[root(k)], a) for k, a in ends]))
        self.boulevards = [(way_of[root(k)], *near2) for k in mine
                           for near2 in [(roads[k].a, near(roads[k].a, roads[k].b))]]
        self.hub_at = hub_at

    # -- the roads -----------------------------------------------------------------------------
    def _roads(self, jobs):
        n = 12
        slim = {k: self.net[k] for k in ("river", "zones", "hubs", "sizes", "roads")}
        step = pc.MAP_W / n
        with Pool(jobs) as pool:
            parts = pool.map(_tile, [(slim, (k * step, 0.0, (k + 1) * step, pc.MAP_H)) for k in range(n)], chunksize=1)
        lines = {}
        for part in parts:                      # a superblock on a border is in both
            for s in part:
                a, b = ((round(p[0] % pc.MAP_W) % round(pc.MAP_W), round(p[1])) for p in (s[0], s[-1]))
                lines.setdefault((a, b), s)
        half = pc.MINOR_WIDTH / 2
        first = len(self.ways)
        for k in sorted(lines):
            self._add(ROAD, None, half, [lines[k]])
        roads = range(first, len(self.ways))
        self._quays(half)

        # What each road's ends are on.
        segs, owner = [], []
        for w, way in enumerate(self.ways):
            for line in way.lines:
                for a, b in zip(line, line[1:]):
                    for sh in (-pc.MAP_W, 0.0, pc.MAP_W):
                        if -200 < max(a[0], b[0]) + sh and min(a[0], b[0]) + sh < pc.MAP_W + 200:
                            segs.append(((a[0] + sh, a[1]), (b[0] + sh, b[1])))
                            owner.append(w)
        tree = shapely.STRtree(shapely.linestrings(np.array(segs)))
        self.meets = []
        ends = [(w, line[0], line[1]) for w in roads for line in self.ways[w].lines]
        ends += [(w, line[-1], line[-2]) for w in roads for line in self.ways[w].lines]
        # The boulevards that end on an avenue rather than at a roundabout.
        ends += [(w, p, q) for w, a, b in self.boulevards for p, q in ((a, b), (b, a)) if _spot(p) not in self.hub_at]
        for w, p, q in ends:
            sh = -math.floor(p[0] / pc.MAP_W) * pc.MAP_W
            p, q = (p[0] + sh, p[1]), (q[0] + sh, q[1])
            away = pc.unit(pc.sub(q, p))
            best = None
            for s in tree.query(shapely.Point(p), "dwithin", QUAY_REACH):
                o = owner[s]
                if o == w:
                    continue
                a, b = segs[s]
                quay = o >= self.first_quay
                along = pc.unit(pc.sub(b, a))
                off = pc.cross(along, pc.sub(p, a))         # from the other's middle
                if quay:
                    # A road stops short of the river, near the middle of its quay or past it.
                    sin = pc.cross(along, away)
                    if abs(sin) < 0.25:
                        continue
                    t = -off / sin
                    at = pc.add(p, pc.mul(away, t))
                    if abs(t) > QUAY_REACH or not -1.0 <= pc.dot(pc.sub(at, a), along) <= math.dist(a, b) + 1.0:
                        continue
                    score = 5.0 + abs(t)
                else:
                    if abs(off) > 2.0 or not -2.0 <= pc.dot(pc.sub(p, a), along) <= math.dist(a, b) + 2.0:
                        continue
                    at, score = p, abs(off)
                if abs(pc.cross(along, away)) > 0.25 and (best is None or score < best[0]):
                    best = (score, Meet(w, o, at, along, away))
            if best:
                self.meets.append(best[1])
        self._name_roads([*roads, *self._split_loops(roads)])

    def _split_loops(self, roads):
        """A road that leaves the river and comes back to it further along would meet one quay twice: it is two
        roads, that meet where it bends. The new ones."""
        ends, new = collections.defaultdict(list), []
        for k, m in enumerate(self.meets):
            if m.way in roads:
                ends[m.way, m.other].append(k)
        for (w, _), ks in sorted(ends.items()):
            line = self.ways[w].lines[0]
            if len(ks) < 2:
                continue
            p, q = self.meets[ks[0]].at, self.meets[ks[-1]].at
            straight = len(line) < 3
            if math.hypot(pc.wrapdx(p[0] - q[0]), p[1] - q[1]) < (CHORD if straight else LOOP):
                continue
            if straight:
                line = [line[0], ((line[0][0] + line[1][0]) / 2, (line[0][1] + line[1][1]) / 2), line[1]]
            mid = max(range(1, len(line) - 1), key=lambda i: min(i, len(line) - 1 - i))
            self.ways[w].lines = [line[:mid + 1]]
            other = self._add(ROAD, None, self.ways[w].half, [line[mid:]])
            new.append(other)
            for k, m in enumerate(self.meets):          # whatever met its far part meets the new one
                far = lambda at: min(math.hypot(pc.wrapdx(at[0] - e[0]), at[1] - e[1]) for e in line[mid + 1:])     # noqa: E731
                near = lambda at: min(math.hypot(pc.wrapdx(at[0] - e[0]), at[1] - e[1]) for e in line[:mid])        # noqa: E731
                if m.way == w and far(m.at) < near(m.at):
                    self.meets[k] = m._replace(way=other)
                elif m.other == w and far(m.at) < near(m.at):
                    self.meets[k] = m._replace(other=other)
            if not straight:                            # in line there is no corner between the two
                self.meets.append(Meet(other, w, line[mid], pc.unit(pc.sub(line[mid], line[mid - 1])),
                                       pc.unit(pc.sub(line[mid + 1], line[mid]))))
        return new

    def _quays(self, half):
        """The quays, by which bank of the river they are on and between which strips."""
        river, whole = self.net["river"], (0.0, 0.0, pc.MAP_W, pc.MAP_H)
        import factory_city
        self.first_quay = len(self.ways)
        rx, ry = np.asarray(river.x, float), np.asarray(river.y, float)
        dx = pc.MAP_W * np.round(np.diff(rx) / pc.MAP_W)
        ux = np.concatenate([[rx[0]], rx[0] + np.cumsum(np.diff(rx) - dx)])       # unrolled
        leg = np.floor((ux - self.zones[0].xc) / (pc.MAP_W / len(self.zones))).astype(int)
        names = list(self.list["themes"][self.list["quays"]])
        self.taken |= set(names)
        runs = {}
        for run in factory_city.outside_forests(self.zones, pc.build_quais(river, whole), whole):
            pts = np.array(run)
            for k in range(0, len(pts) - 1, 1):
                m = (pts[k] + pts[k + 1]) / 2
                if not 0 <= m[0] < pc.MAP_W:
                    continue
                d = np.hypot(rx % pc.MAP_W - m[0] - pc.MAP_W * np.round((rx % pc.MAP_W - m[0]) / pc.MAP_W), ry - m[1])
                i = min(int(d.argmin()), len(rx) - 2)
                t = (ux[i + 1] - ux[i], ry[i + 1] - ry[i])
                side = pc.cross(t, (pc.wrapdx(m[0] - rx[i]), m[1] - ry[i])) > 0
                runs.setdefault((int(leg[i]), side), []).append([tuple(pts[k]), tuple(pts[k + 1])])
        # A river of many laps has more of them than there are names: a bank's then lasts for two strips, or more.
        legs = sorted({n for n, _ in runs})
        lasts = math.ceil(2 * len(legs) / len(names))
        if lasts > 1:
            joined = {}
            for (n, side), lines in sorted(runs.items()):
                joined.setdefault((legs.index(n) // lasts, side), []).extend(lines)
            runs = joined
        for (_, lines), name in zip(sorted(runs.items()), names):
            self._add(ROAD, name, half, lines)

    def _name_roads(self, roads):
        """Greedily, so that the roads that meet one way all differ, from it and from one another, and two roads'
        names meet once only."""
        on, onto = collections.defaultdict(set), collections.defaultdict(set)
        for m in self.meets:
            on[m.way].add(m.other)
            onto[m.other].add(m.way)
        used = [{w.name} if w.name else set() for w in self.ways]       # the names seen along each way
        for m in self.meets:
            if self.ways[m.way].name:
                used[m.other].add(self.ways[m.way].name)
                used[m.way].add(self.ways[m.other].name)
        pairs, count = set(), collections.Counter()
        themes = self.list["themes"]
        unfit = {a for s in self.list["strips"] for a in s["avenues"]} | set(themes[self.list["quays"]])
        far = {}
        self.strayed = 0
        for w in sorted(roads, key=lambda w: (-max((len(onto[o]) for o in on[w]), default=0), w)):
            d = self.district(self.ways[w].lines[0][0])
            if d not in far:
                far[d] = [[n for n in themes[t] if n not in unfit] for t in self._themes_from(d)]
            no = set(used[w]).union(*(used[o] for o in on[w]), *(used[o] for o in onto[w]))
            others = [self.ways[o].name for o in on[w] | onto[w] if self.ways[o].kind == ROAD and self.ways[o].name]
            for k, names in enumerate(far[d]):
                fit = [n for n in names if n not in no and not any(frozenset((n, o)) in pairs for o in others)]
                if fit:
                    break
            else:
                sys.exit("street_names.toml: too few names for the roads along one way")
            name = min(fit, key=lambda n: (count[d, n], names.index(n)))
            self.strayed += k > 0
            count[d, name] += 1
            self.ways[w].name = name
            for o in on[w] | onto[w]:
                used[o].add(name)
            used[w].add(name)
            pairs |= {frozenset((name, o)) for o in others}


def of_world(network=None, jobs=4):
    return Names(network or pc.generate_network(), jobs)
