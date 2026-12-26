# 0031: The Cooling's Pipes on the Struts and the Domes

Date: 2026-12-25
Status: decided

## Decision

- **The parts of the cooling ring (`docs/CLIMATE.md`) that would show are drawn, at both ends.** North: six cold pipes
  down each strut from the column's cap, along the hub's shell, and out over the dome to their strip, fanning from a row
  33 m wide at the hub to six 333 m apart where they pass under the mountains. South: six warm ones up the dome into the Heat
  Works (0032), the cold ones out of them and up the struts, and the lamp's own hot pair outside those.
- **`tools/brine_pipes.py` lays out one strut's bundle an end**, as middle lines with radii, in the hub's frame
  (`world/pipes.bin`). The engine turns it by thirds: the strips lie alike to the struts, 18° round from them in the north
  and 42° in the south.
- **On a strut they ride outside the truss in two layers of three**, clear of the collar and of the hangar that turns
  under the truss. The craft pass them with 8.9 m to spare (`physics_check world craft`).
- **They are painted by what they carry**: blue cold, orange warm, red hot, with white arrows the way it flows.
- **`render::PipeRenderer` sweeps the tubes at load, and the vertex shader gives them their width**: the true radius, or
  0.6 of a pixel where that is more, faded by as much.

## Why

- **A 4.9 m pipe is a quarter of a pixel from mid-habitat.** Drawn as geometry it breaks into crawling dots. Widened and
  faded, it is a faint, even line at any distance, which is what makes the fans show from the floor.
- **Tubes from middle lines, not models:** 238 km of pipe with 2,800 stations is 200 KB, and one vertex buffer gives
  three LODs (24, 12 and 6 sides).
- Cost: at most 0.1 ms of GPU, beside the hub (0.95 against 0.85 ms); too little to measure from 7 km.

## Alternatives considered

- **Pipes as a pattern in `fs_endcap`**: nothing to draw, but flat close by, and the struts would need geometry anyway.
- **More metalwork in `forma_hub.py`'s spar**: the two ends share that model, and their pipes differ.
- **Bare metal jackets**: truer to industry, but on pale plating they vanish.
