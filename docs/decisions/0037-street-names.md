# 0037: Street Names and Signs

Date: 2026-12-25
Status: decided

## Decision

- **The strips have names**: Xanadu, Shakari and Trantor round the cylinder (they were A, B and C), on every board and in the manifest's
  `strips`.
- **Every kind of way has a word and a colour of its own**, so that a corner says exactly where it is:

  | Word | Which | Named | Blade |
  |---|---|---|---|
  | Avenue | along a skyscraper strip, end to end | after people | white on blue |
  | Street | across a strip | by number, 1st the northmost, counting up southward | white on green |
  | Boulevard | the old city's broad ways, and those round the factory belts | after people | white on dark red |
  | Road | the old city's smaller ways between those, and the river's quays | after people | black on pale gold |

- **`tools/street_names.toml` is the list**: 999 names in 23 themes, whose each is, the strips' avenues, and which theme goes to which
  district. Whoever names anything on a map draws on it. `street_names.py` refuses a list that breaks its rules.
- **A theme to a strip**, its nine avenues from the west edge to the east, the fifth being the mall under the maglev:
  - Xanadu, spaceflight and physics: Newton, Einstein, Fermi, Feynman, **O'Neill**, Goddard, Tsiolkovsky, Korolev, Musk
  - Shakari, invention and computing: Edison, Tesla, Jobs, Wozniak, **Turing**, Thompson, Ritchie, Kernighan, Gutenberg
  - Trantor, science fiction and philosophy: Plato, Aristotle, Verne, Clarke, **Asimov**, Banks, Vinge, Stephenson, Card
- An avenue keeps its name for all of its 22 km, across the river and past a park. 1st Street is the northmost of any strip, so a number is
  the same distance south in all three, and in a cylinder where one strip ends short its first street has a higher number. In the first: to 225th in Xanadu and Shakari, 229th in Trantor. The stations are at 3rd, 47th, 91st, 135th,
  179th and 223rd.
- **A theme to a district.** The old city falls into 21, what lies between two strips and two of the belts across the cylinder. From the
  south end to the north:
  - Xanadu to Shakari: engineers and architects, inventors, computing, classical physics, quantum physics, rocketeers and mission
    builders, aviators
  - Shakari to Trantor: naturalists, physicians, chemists, mathematicians to Gauss's day, those since Riemann, the modern philosophers,
    those of old
  - Trantor to Xanadu: science fiction's moderns, its classics, astronomers, cosmonauts, the shuttle's and stations' crews, Apollo and
    Skylab, the first astronauts
- **Boulevards** go straight on through the roundabouts, the straightest pair of ways first, turning at most 40° at each: 625 of them,
  each with a name that no other boulevard or avenue has, a theme's first names going to its longest. The 18 round the belts are
  industry's, each going right round the cylinder, or along one side of a strip.
- **Roads** (10,475 and the quays) use the names again and again, their district's theme's first, and its neighbours' (17% of them) when a long
  boulevard has used that up. **Two names meet at one place only**: no two roads on one way share a name, nor does a road share it with
  a way it meets. So a crossing's two names are enough to find it, and `physics_check world signs` checks that. The two roads that would have met
  the same quay twice, far apart, change name where they bend. The quays are explorers', a bank keeping its name from one strip to the next.
- **Signs** (`tools/street_signs.py`; 35,322): a post with two blades, each along the way it names, the broader way's on top. They stand 0.55 m behind
  both kerbs, wherever the terrain has pavement in the corner of two roads, so the river, the stations' plots and the features need no rules
  of their own: 12,708 in the strips, on two opposite corners of a crossing and up to four where a mall makes it wide; 22,616 in the old
  city, one where each road or boulevard ends on another way, and one between each two boulevards that leave a roundabout side by side.
  1,096 places there have no room for one. They keep off the diners' terraces, 0.8 m from the lamps, 2 m from each other, and have 2.8 m of
  pavement behind them to read them from. Nobody stands within 0.4 m of a post (`street_life.py`'s `off_signs`).
- **What a sign says** is, in the strips, worked out from where it stands and the manifest's `strips`; in the old city each blade is a module of its
  own, with its own heading, and its owner number counts in the manifest's `street_signs.names`.
- **`teleport(:Asimov, 45)`**, `teleport(:Armstrong, :Aldrin)` in the console stand the player at a corner, under its sign; `teleport "Asimov & 45th"`,
  `teleport "Glenn Road & Armstrong Boulevard"` and `teleport :Asimov_45` do too, in any case, without accents, and with a name cut short if
  it is still the only one. `:45th` can't be: a Ruby symbol doesn't start with a digit. Where a crossing has no corner (47th on a mall is a
  station) it goes to the nearest that has, and says so. `Streets` lists the avenues; `Streets.here` says where one is, anywhere.

## Why

- The 24 names asked for prominently fall into the strips' three themes almost by themselves; Newton, Einstein and Korolev fill up Xanadu.
- Eleven thousand roads can't each have a name of their own without most of them being nobody's, and needn't: what must be unique is the
  crossing.
- Districts rather than one mixture, so that a name says roughly where one is: among cosmonauts one is between Trantor and Xanadu, mid-map.
- The writing is drawn as the boards' is (0036), but as paint: lit by the column, the street lamps and headlights as the blade is, rather than
  by itself (`SignFace::painted`).
- The names keep their accents: the font's atlas has the few letters beyond ASCII that they need (`CrtText::k_letters`, `LETTERS` in
  `street_names.py`; a new one goes into both, and into `SignSystem::plain`, which takes the accents off for the console).
- The strips' signs were one module with both blades when everything was square; they still are, since that is a third of the instances.

## Cost

None that can be measured: 11.64 ms of GPU a frame with them and 11.67 without, at the roundabout of Armstrong and Aldrin Boulevards by night,
and 9.03 against 9.07 at Asimov Avenue and 45th Street. The posts are drawn within 260 m, the names written within 70.
