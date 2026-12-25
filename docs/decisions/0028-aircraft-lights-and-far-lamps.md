# 0028: Aircraft lights, and far lamps that dim

Date: 2026-12-25
Status: decided

## Decision

- **The passenger craft carry an airplane's lights**: red on the left wingtip and green on the right, each showing
  from dead ahead to 110° round its side; white in the tail over the 140° behind; red beacons on back and belly,
  flashing while the fans turn; white strobes, a double flash every 1.5 s, and a landing light ahead, both in flight only.
- **They burn by day too**, weaker, and dim slowly: a strobe has half its strength left at 24 km.
- **Street lamps past 5 km dim with the square of the distance**, and the monuments' lights and the towers' beacons
  past 9 km. Up to there both are as they were.

## Why

- **The sectors say which way a craft is going**, which is what the colours are for: red means one sees its left.
- **The lights' places come from the model's index**, so the lenses and the light can't come apart, and the flashes
  from the craft's clock, so everyone in a session sees the same one.
- **The far end was a bright ring of gold.** Each lamp kept at least 7% of its light and at least a pixel however far
  it was. At 16 km a pixel covers 20 m, and more along the floor seen at a grazing angle, so several lamps added up
  in every one. A real lamp's light falls with the square of the distance; as the lamps in a pixel grow by the same
  square, a field of them then looks no brighter from afar than from near by.
- **5 and 9 km** leave the streets nearby and overhead alone. The far side straight up is 8 km off, and the monuments
  there are the night's stars ([0006](0006-night-sky.md)).
- **Beyond, a share of the lamps shows for all.** One lamp's light there is less than a step of an 8-bit screen, and
  would round to nothing.

## Alternatives

- **More haze at night** would dim the far end too, but the aircraft and the stars with it.
- **Lamps that go out with distance** would leave a visible edge.
