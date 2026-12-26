# 0046: Loading in the background

Date: 2026-12-26
Status: decided

## Decision

The world is loaded by a thread of its own (`g_loader`, `load_scene` in `main.cpp`), started with the window, behind the title and the menu. The
collision, the clouds and the street life are worked out beside it. PLAY shows a card with the percentage if it isn't done yet. Until then
nothing else may touch what it writes: the console, the keys and the mouse wait for `g_scene_loaded`. When it is done, the main thread
does the rest in `start_scene`: the soundscape's world, the player's place, joining a server.

`LoadClock` times the stages and prints them (`load: 4.10 s (files 1.11, …)`); `--bench` says how long the longest frame was meanwhile and in the
240 after.

## Why

It took about 4 s in Release and 16 s in Debug, during which the window didn't answer, and two frames of ~200 and ~160 ms after it. Travel
between cylinders will need it as well.

| | Before | Now |
|---|---|---|
| Load | 3.8 s, frozen | 3.8 s, most of it behind the title |
| The longest frame while it loads | 3.8 s | 58 ms |
| The longest just after | ~200 ms | 87 ms |

## bgfx and the lock

bgfx lets any thread create, update and destroy resources; everything else (views, submits, `frame`) stays with the main thread. But
`bgfx::frame()` waits for the screen **while it holds the lock** that creating a buffer needs. With vertical sync on, the main thread
is nearly always inside it, so the loader got in once a refresh and loading took 9.3 s. So while the world loads the main thread sleeps
30 ms after each `frame()`, by when the picture is up and the next `frame()` finds nothing to wait for. `--bench`, which has no sync, didn't
show it: time a load as it is played.

## Consequences

- The far map of the trees' shade is built in the load too (`TreeRenderer::finish`), not in the first frame.
- Leaving while it loads waits for it to finish, up to 4 s: there is nothing in it to stop half way.
- A world that can't be loaded ends a `--shot`, `--film` or `--bench` with an error; in the game it says so on the screen.
