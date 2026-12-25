# 0026: Playing catch

Date: 2026-12-25
Status: decided

## Decision

- **Facing it is catching it.** A thrown thing that meets the player's capsule while they look within 75° of it, up
  and down not counting, is in their hand, and the next throw is that one. What lands on the head is caught whichever
  way they look. So is what lies about, when walked into. With a hand full or a back turned it bounces off them.
- **Every game flies every thing for itself**, from the same state at the same moment of the shared clock. Touching
  one (a throw, a catch, a knock) is a reliable event; whoever touched it last also corrects the others four times a
  second while it moves, and when it comes to rest.
- **The catcher's game decides whether they caught it**, from what they see. **The server decides who was first**:
  each touch counts up the thing's `rev`, and one made on an old `rev` by anyone but its owner is dropped.
- **The server keeps the last word on each**, for those who join later. When a player leaves, what they hold goes with
  them and what they threw passes to somebody else to correct.
- Protocol version 8: servers and games from before refuse one another.

## Why

- **Up and down don't count** since a throw at the knees meets someone who looks the thrower in the eye.
- **The server holds no world** (it is 0.4 MB and has no map), so it can't fly a ball or see a catch.
- **Not a stream of positions.** Drawn 100 ms late as the players are, a hard throw would be 3 m behind, on trains
  which run by the clock it would hang behind the car, and 128 things at 30 Hz are far more traffic.
- **The thrower hears of the catch late**, by the way there and back. So when one meets another player here, it is
  seen to stop at them for up to 0.4 s, until their game says what became of it, rather than fly through them and back.
- **What is seen eases** onto what is over 80 ms whenever an event or a correction moves it.

## What the checks hold it to (`physics_check world catch`, `net_check`)

Over loopback, and with up to 80 ms added each way: six throws of six caught and thrown back; two who reach for one
at once never both have it; it comes to rest in the same place in both games; tossed in a train at 500 km/h it is at
the same place in the car. At 40 m/s, 27 of 27 are caught when faced and 0 of 39 from behind.

## Alternatives considered

- **A button to catch.** Asked for without one, and a slow link would make its timing a lottery.
- **The thrower's game deciding.** It sees the catcher where they were 100 ms and more ago.
