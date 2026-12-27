# src/render — bgfx Renderer, Instancing, LOD, Backdrop

Scope: bgfx setup, per-type instanced building draws, chunk terrain draw, LOD
swapping, the haze, and the backdrop shell (baked plan-view mesh with parallax
occlusion mapping, re-rendered only on lighting change). See root `CLAUDE.md` →
"Rendering" (Backdrop Shell, Level of Detail Policy, Draw Call Budget) and →
"Terrain System" → "GPU Curvature Strategy" for the design intent. This file is for
bgfx-specific implementation notes: backend quirks, shader compile flags, resource
lifetime/threading rules.

## Decisions & Notes

- **Camera always at θ = 0.** Render space is camera-relative: +X tangent, +Y toward
  the axis, +Z along the axis (map +Y). `shaders/cylinder.sh` wraps map-space offsets
  onto the cylinder around the camera every frame, so circumferential movement never
  produces large coordinates and the X wrap is implicit (sin/cos are periodic). There
  is no explicit rebase step yet; the view matrix is rotation-only, eye at the origin.
- **Draw what is in view, from anywhere on the cylinder.** Terrain is merged into 160 groups of 5 × 4 chunks
  (vertices relative to the group centre, offset per draw via `u_offset`), plus one
  emissive light-column tube. Far buildings are **one instanced draw per type**: the instance carries chunk-relative position + chunk (col, row), and
  the shader rebuilds a camera-relative origin from whole-chunk steps, so no absolute
  25 km coordinate is ever held in float. This replaces the per-chunk band budget in the
  root file.
- **Frustum culling** (`culling.h`, `WorldRenderer::submit`): spheres against the four side planes.
  `CylSphere`s are worked out at load in map space and hold from everywhere.
  - *Terrain* by chunk: `TerrainGroup::chunk_ends` marks each chunk's run of indices, and a group is one
    draw from its first chunk in view to its last.
  - *Far buildings* by chunk: `m_instances` is our copy sorted by (type, chunk), so the runs in view are
    copied into a transient buffer, still one draw a type. Where at least half (`k_far_copy_share`) of the
    stretch they lie in is in view, that stretch is drawn from the static buffer instead: looking down the
    axis from a hub, copying all 227k cost 1 ms more than not culling.
  - *Near buildings* one by one: a LOD0 building behind the camera is up to 160k triangles.
  - `World.culling = false` in the console draws everything, to compare; `World` prints the counts. The two
    must match pixel for pixel (checked over 267 cameras when it was built).
  - **Culling is drawing only.** Nothing in the simulation may read it, or anything else of the
    renderer's: physics out of sight has to go on. `CollisionWorld` has its own copy of the whole
    cylinder, and trains, craft and traffic are functions of the clock.
  - Every `submit` takes a `Sight`, one frustum or several: indoors, one for each way out (`openings.h`,
    `docs/decisions/0045-seen-from-indoors.md`). Ask `view_proj.sees(centre, radius)`; don't pull planes out of a matrix.
- **Don't set a uniform before you know the draw will happen.** One left over is set again by the next
  draw, and in Debug bgfx's check for that takes ~0.6 s to report: the forests froze every 256 m because
  `draw_covers` returned with `u_tree_window` set.
- **Building LOD: far draw plus near ring.** The far draw above uses LOD3 (~20 tris)
  and leaves out the chunks within `u_ring` of the camera (7 × 7, from the LOD2 band edge
  + 10%); drawn from the static buffer it has them, and `vs_building` collapses them. The CPU walks
  those chunks every frame, picks each instance's LOD from squared distance with ±10%
  hysteresis (state per instance), buckets by (type, LOD) into transient instance
  buffers, and draws exterior, glazing (bands with openings) and interior (< 150 m,
  no culling). Door panes are a separate part bucketed by the complement: drawn only
  where the interior isn't, so near doors are open doorways the player can walk
  through, and far ones aren't holes into an empty shell. The CPU and shader agree on the ring by chunk index, so nothing is
  drawn twice or dropped. ~20 far + up to ~140 near draws.
- **`fs_building` facade modes** (`u_material.y`): masonry (photographed, `walls.sh`, faded out before
  it shimmers), parallax and flat windows on LOD2/3 walls (the arch SDF on the bay
  grid; parallax tests the opening again at the recess depth to show the reveal),
  glazing (each bay ray-cast as a 5 × 4.5 × 6 m room, seeded per window and building,
  with Fresnel toward the haze), interior (plain plaster). Lighting is shared with
  `fs_world` through `shaders/lighting.sh`. Building colour is the
  instance's facade finish (below), not baked into vertices.
- **Buildings are rigid** (tangent plane at their origin, per root CLAUDE.md); the base
  ring is sunk by x² / 2R + 0.1 m so wide footprints meet the curving floor.
- **Reversed-Z, infinite far, D32F** on [0, 1]-depth backends. Terrain layers sit 5 cm
  apart and are seen from 8 km; standard depth z-fights from ~1 km. Near plane is
  0.05 m because the eye can be a capsule radius (0.3 m) from a wall. OpenGL
  (`homogeneousDepth`) falls back to a normal projection with near = 0.1 m and
  accepts distant z-fighting.
- **Clear-air haze, no fog wall** (`docs/decisions/0005-clear-air-haze.md`). `FogParams`
  (`world_renderer.h`, live via `WorldRenderer::fog` and the console's `Fog`) holds
  pressure (1.5 atm), aerosol (1e-5 /m), scale height and the thick-haze colour.
  `haze_uniform(fog, light, R)` packs `u_fog[2]`: [0] per-colour extinction at the floor
  (Rayleigh at 680/550/440 nm × pressure, plus aerosol) and R / 2H, [1].x the light's
  night mist (below). `shaders/fog.sh`: `air_path` integrates metres of floor-density
  air eye → fragment by Simpson's rule over three points, with density
  exp(-(R/2H)(1 - r²/R²)) from the axis distance (it includes `cylinder.sh` for
  `u_cylinder`; both headers have include guards); `haze_depth` multiplies it by
  extinction + mist; then `col·T + u_fogColor·(1 - T)`. Visibility is ~130 km by day:
  the far side keeps a faint blue cast and nothing is hidden, so nothing culls by
  distance any more. The light column takes half the clear air's optical depth and none
  of the mist's, standing in for the brightness an LDR image can't hold. Clouds take
  theirs per puff in `vs_cloud` (passed in `v_color0`).
- **Views, in render order:** 0 the world (cleared to the haze colour), 1 the clouds
  (same camera and target, no clear), 2 the trees' shade window (a render target), 3 what the
  player holds (depth cleared), 5 the plate (a render target, drawn once), 6 the amber title, menu
  and pause screen, 7 the console, over everything. The clouds can't share view 0: bgfx sorts a view's blended draws by program,
  not submission, and they must cover the monuments' lights, which are blended too.
- **The title, menu, conversations and pause screen** (`crt_text.*`, `vs_crt_text`/`fs_crt_text`): amber text on a
  phosphor screen. `CrtText` makes a signed-distance atlas from `assets/fonts/AdwaitaMono-Bold.ttf`
  with stb_truetype at startup (96 px, a 24 px spread, R8, 1024 wide), so one atlas is crisp from the
  menu's 46 px to the title's 210; the glow is the field past the edge, so it reaches a quarter of the
  text's size. Scan lines go by `gl_FragCoord.y` at a pitch of height / 240 (3 px at 720 lines).
  Premultiplied blend: the stroke covers the scene (the pause screen lies over the player's view,
  frozen and darkened by half with a black sheet), the glow is added. The view is sequential so the
  sheet goes down before the text. Without the font, the menus fall back to debug text.
- **The boards' cards and wheels** (`sign_renderer.*`, `vs_sign`/`fs_sign`; `docs/decisions/0036-signs-and-countdowns.md`, `0044-tubes-and-flaps.md`):
  `game::SignSystem::gather` gives the faces that can be read from the camera, already in render space, with their bars, cards, wheels
  and enamelled text; they are one blended draw from a transient buffer, in that order, the glyphs from `CrtText`'s atlas, without the
  glow. A falling leaf is squashed toward its hinge and cut there; a board's light (the lamp under its hood, and the day) is in the
  colours already. The boards' cases are models like any other and write the depth. A face stands ~1 cm off its board.
  A street sign's face is `painted` (a normal in the vertex): lit as `fs_building` lights its blade, lamps and headlights too.
- **`BGFX_CAPS_INSTANCING` no longer exists.** bgfx raised its renderer baseline
  (upstream 8c8b6b569) and removed caps every backend supports; no fallback needed.
- **`--shot file.png [--pos x y alt] [--view yaw pitch] [--noclip] [--console ruby]... [--exec ruby]...`** renders one frame and exits,
  for visual checks without driving the menu; the mouse is ignored. `--exec` runs a
  console line without showing the console. PNGs come from the bgfx callback in
  `main.cpp`. The startup lines all run in one frame, before the shot waits for the tree shadows to
  settle: game time runs meanwhile (about 0.35 s; the shot prints the clock it was taken at), so to
  catch a moving train or craft, set `Trains.clock` that much early. `Trains.rate = 0` holds the clock instead. Their output goes to the
  console, not stdout: use `--console` to see it in the picture.
- **`--film out.mkv [--film-size WxH] [--film-fps n] [--film-secs s] [--film-blur n] [--script file.rb]`** records a
  video at a fixed step (`core/film.*`, `docs/decisions/0029-recording-films.md`; examples: `tools/films/landing.rb`, and
  `flight.rb`, whose path `flight.py` plans):
  a screenshot request a picture, averaged and piped to `ffmpeg` from bgfx's thread. The first call of the script's
  block has t = -1 and repeats until the tree shadows settle, so set the clock there. It needs room for the film twice
  over (~2 MB a frame at 1080p): not in a `/tmp` held in memory.
- **Clouds are sorted sphere-impostor puffs** (`cloud_renderer.*`, `vs_cloud`/`fs_cloud`):
  ~370 cumulus × ~14 puffs from `world/clouds.*` (seeded, wraps in x and y). Each frame
  the CPU builds camera-relative instances for all ~5k puffs (no distance cull; each cloud
  at its one position along the axis), sorts back to front and submits one instanced
  draw, in view 1 after the whole world. Between 2 and 7 km
  a puff's rim goes soft all the way in and its shading flattens, so far clouds (the far
  side's, seen from above) read as soft masses rather than clusters of shaded balls. The fragment shader ray-traces each puff as a sphere sliced flat at
  the cloud base: a ray meeting the sphere below the base may still enter through the
  base and then sees the flat underside. (Merely discarding below-base fragments, the
  first version, showed rings and crescents from underneath: the near cap is cut away
  and an impostor has nothing behind it.) Downward faces all get the same ambient
  shade so bases and puff undersides meet without seams; the base softens only when
  seen edge-on. Ray-marched volumetrics remain an option later and can reuse the same
  seeded field.
- **Puff offsets are true metres at the cloud's radius**, so map x is stretched by
  R / (R − alt) (1.6× at 1.5 km), or clouds would look 38% too narrow around.
- **Cloud shadow map:** R8, 512 × 653 (~49 m/texel) over the whole floor, built once per
  field and sampled by map position in `fs_world` (terrain and buildings). Light is
  radial, so a puff's shadow is its outline stretched 1.6× around the circumference;
  the line light smears it along the axis with the kernel (2/π)/(1 + u²)², u = axial
  offset / height. Physically weak: ~40% of the column's light at most, applied only to
  the direct term, so ~13–24% darker. `Clouds.shadow` scales it (default 1 = physical).
  Wind drift is an offset into the map, never a rebuild.
- **Wind defaults to 5 m/s spinward** and towers lean spinward (`CloudParams::lean`):
  rising air keeps the floor's angular momentum, which exceeds the frame's at smaller
  radius, so the habitat's analogue of a Hadley cell gives spinward winds aloft and an
  anti-spinward surface breeze (not modelled yet). Horizontal winds are never deflected
  sideways (ω ∥ axis), so there are no cyclones; axial winds run straight.
- **`clouds_check`** (target) checks floor coverage (target 12%, measured 13.4%) and the
  peak shadow, and can dump the shadow map as a PGM.
- **End caps** (`build_cap`, `vs_endcap`/`fs_endcap`): one lat/long hemisphere per end,
  512 × 128 quads, authored in map space (y beyond the end, z = R(1 − cos φ) up to R at
  the pole) so `cyl_position` puts it exactly on the sphere; drawn without culling.
  Texcoords are metres around at the rim and metres of arc from it. Shading:
  - Plating: staggered rows of ~36 × 24 m plates with seams, per-plate tint and roughness
    that fade before plates are a few pixels wide. The pixel footprint comes from the
    smooth texcoords (`fwidth(uv.x)·cos φ`, `fwidth(uv.y)`), not the staggered plate
    coordinate, which jumps at every row.
  - 3-D value noise on the sphere for grain, blotches and weathering, because 2-D noise
    in (u, v) seams where the circumference wraps. Every octave, the 83 m and 32 m
    weathering included, fades to its mean while its cells are still several pixels
    across; unfiltered, the cap glittered past a few km once the haze stopped hiding it.
  - Diffuse lit as floor (`column_light(n, n)`: every normal of a sphere points at its
    centre, on the column).
  - A GGX reflection of the column: the representative point on the axis segment
    nearest the reflected ray (`u_column`), with the lobe widened by the tube's angular
    radius.
  - All of it scaled by `u_lightColor`.
  The light column stops `Manifest::column_gap` (500 m) short of each apex, closed by a flat disc;
  without a gap it runs on until it meets the cap. Its radius is the manifest's too.
- **Light colour** (`LightParams`, `u_lightColor`): the column's light, colour times
  strength. Every lit shader multiplies by it (`fs_building`, `fs_world`, `fs_tree`,
  `fs_avatar`, `fs_cloud`, `fs_endcap`), and the haze colour sent to shaders and the
  view clear is `haze_color(fog, light)`, so `FogParams` stays the haze under white
  light. Five more parts:
  - `saturation` (night 0.5) rides in `u_fogColor.w`; `haze_apply` in `fog.sh`, the last
    step of every world fragment shader, fades surface colour toward grey tinted like
    the lit air, so night is silver-blue rather than plain grey.
  - The column itself draws its **glow** (`LightParams::glow`, in `u_material.yzw` for
    the emissive draw): its hue at 55% + 45% of its strength, so it stays the brightest
    thing in view at night, like the moon, while lighting the floor dimly.
  - `mist` (night 3e-4 /m, else 0): grey extinction added to the clear air's in
    `haze_depth`.
  - `air` (night 0.1, else 1) scales the haze colour, so the mist is a dark veil rather
    than a grey one. Together they take the far side overhead nearly to black at night
    (`docs/decisions/0006-night-sky.md`); 26% at 1 km, 3% at 100 m.
  - `beacons` (night 1, dusk 0.5, dawn 0.2, day 0): the monuments' lights.
  - `lamps` (night 1, dusk 0.5, dawn 0.25, day 0): the street lamps' glow and pools, and the lit
    windows (below). Anything lit brightly enough keeps its colour through `saturation`: `haze_apply`
    brings it back between luminance 0.1 and 0.4, as the eye's cones take over.
- **Light modes** (`light_modes.{h,cpp}`): dawn 4,200 K at 0.8, day 6,600 K (white) at
  1, dusk 3,500 K at 0.7, night 9,000 K at 0.25 with saturation 0.5 and the mist, in one
  table (with each mode's mist, air and beacons; a fade blends all of them).
  Colour temperature → RGB is Tanner Helland's fit, normalised so 6,600 K is exactly
  white. Dawn and dusk are milder than a real sunrise because the column is the only
  light (no blue sky fill), so warmer turns the whole scene sepia. `LightControl`
  (`g_light` in `main.cpp`, updated each frame) switches at once or cross-fades with a
  smoothstep. Console: `Light.mode = :night`, `Light.dusk(30)` (fade over 30 s),
  `Light.fade_to(:dawn, 30)`, `Light.kelvin(k, intensity, seconds)`, `Light.color`,
  `Light.saturation`, `Light.mist`, `Light.air`, `Light.beacons`, `Light.modes`,
  `Light.reset`, `Light.lamps`.
  - **The day** (`light_cycle`): a pure function of the clock, noon at 0, then each preset fading
    into the next (day, dusk, night, dawn) over a quarter of the period, smoothstepped. `main.cpp`
    starts it at load (`k_day_length`, 1,200 s) and passes `TrainSystem::clock`, the server's in a
    session, to `LightControl::update`, so players share the sky. Any `set` (a mode, a fade, a
    field from the console) stops it; `Light.cycle = 1200` starts it again, `0` stops it.
- **Monument lights** (`monument_lights.*`, `vs_beacon`/`fs_beacon`; `g_beacons` in
  `main.cpp`): a painted light above each of the 547 monuments and each skyscraper of the two
  tallest types (`BuildingType::light`), which at night read as stars across the darkened far
  side (`docs/decisions/0006-night-sky.md`). Positions come
  from the chunks' monument tables (`WorldData::monuments`, absolute map metres), heights
  from the manifest (`Manifest::monument_top`: 6.8 / 11.6 / 106.5 m: a statue's head, a hall's finial) plus a small lift; a
  tower's is over the middle of its plot at the type's height.
  - Each frame the CPU builds 32-byte instances: the camera-relative position (x
    wrapped), the core's radius in metres and its least radius in pixels, and the colour
    times `LightParams::beacons` × `scale` × the clear air's transmittance (the CPU
    mirror of `air_path`; the mist doesn't dim them) × a twinkle that grows from 1.5 to
    8 km. One instanced draw in view 0: additive, depth-tested, no depth write.
  - `vs_beacon` sizes the camera-facing quad at max(metres, pixels of a 720-line picture × metres-per-pixel),
    so a far light stays 1–2 px instead of vanishing, and pulls it toward the eye by its
    halo's reach (scaled to keep its size) so the monument under it can't cut the halo.
    A building within that reach in front of the light won't hide it: 6 core radii, 30 m
    for a near dome, ~190 m for one 8 km away (seen from below there, nothing is in front).
  - Per size (S, M, L): gold, gold, warm white; the domes' level is 1.8, which saturates
    the core and brightens the halo, so they read as the brightest stars. Towers carry small red
    beacons (level 1.4), pulsing smoothly over 2.8 s from 8% to full, each at its own phase.
  - They light nothing. Console: `Beacons.enabled`, `Beacons.scale`, `Beacons.drawn`.
- **Beyond the ends** there are no clouds (`CloudRenderer::submit` skips clouds whose
  centre is past y = 0 / map_h; the field itself repeats) and no cloud shadow
  (`u_cloudShadow.yz` = camera y and map length, `fs_world` masks outside [0, map_h]).
- **Building materials.** `vs_building` reads the material from `a_tangent.w`
  (1 + `world::BuildingMaterial`) and passes it in `v_tangent.w`; colour comes from
  `u_facades` / `u_facadeTrim` (by the instance's finish) for the facade and trim, and `u_palette[5]` (from the models' `index.json`) for
  the rest. `fs_building`'s masonry mode shades them apart: the finish (facade), large
  ashlar blocks (trim), standing-seam zinc (roof), flat iron and paint. Up-facing
  exterior faces above ground on the greybox LODs are drawn as roof too, so the roofline
  doesn't change colour at the LOD0 → LOD1 handover. `v_tangent` became a vec4 for
  this; the avatar shaders carry their visor position in `.xyz`.
- **Skyscrapers** (`tools/towers.py`; types with `BuildingType::tower`) draw like any building,
  with one more material, `k_mat_strip`: the glass between the fins, and the glass crowns. `vs_building` passes it as
  `v_tangent.w = -10 - finish`, and `tower_strip` in `fs_building` draws the storeys from
  `u_tower` (`prototypes.json`'s `tower_facade`), so a tower of 100 storeys is ~2–5k triangles.
  - Its patterns are `stripes()`, the exact average of a stripe pattern over a pixel's width:
    nothing to fade by hand, and nothing shimmers.
  - LOD2 and 3 have no modelled piers, so it draws them, and their flanks as wide as the angle
    of view would show. Without the flanks towers turn darker at the LOD1 handover.
  - The glass is tinted by the instance's seed (`v_color0.a`: sea green, grey, bronze or deep blue),
    reflects the haze and, looking up the wall, the column; spandrels are the same glass, opaque and
    darker; frames silver or bronze. Every twelfth pair of storeys (offset by the seed) is a double
    storey of equilateral lancets, fading to the plain grid before it nears a pixel.
  - Near LODs show rooms faintly behind the tint (`room()`, as the old city's glazing does).
  - A building's LOD goes by the distance to the nearest height of it, not to its foot, or a
    camera at a tower's top would see the coarse one.
- **Factories** (`tools/factories.py`; types with `BuildingType::factory`) are buildings with the
  `steel` finish, drawn by `steel()` in `fs_building` from metric uvs: ribs, laps, rust and
  rooflights, each fading to its average. `k_mat_glass` is glass at every LOD. A shed can be
  300 m long, so its LOD goes by the distance to its footprint, not to its origin.
- **Facade finishes.** `BuildingInstance::facade` picks one of the manifest's `facades`
  (up to 12, `u_facades` in `vs_building` and `vs_plate_building`), among those of its `use`: the
  city's, the factories' or the towers'. `vs_building` passes wall fragments' finish as `v_tangent.w = -finish`, and
  `fs_building`'s `wall_finish` draws it: ashlar-like regolith, red brick, plaster or
  concrete, each fading to its average before it nears pixel size.
- **Walls' textures** (`walls.sh`, sampler 3, `s_walls`): one BC1 array of five layers (stone, plaster,
  concrete, brick, steel; `k_wall_layers`), each texel how much a spot differs from the photograph's
  average, multiplied into the finish's colour. `wall_layer(mat)` picks the layer; joints, seams and ribs are
  still drawn by the shader over it, and `splash` darkens the foot of a wall. The module sets
  (`bridge_renderer`) share `fs_building`, so `submit` takes the array too (`WorldRenderer::walls()`).
- **Terrain surfaces.** The loader puts a `TerrainSurface` in the vertex alpha (0 plain, 1
  grass, 2 water, 3 bank, 4 earth path, 5 paved path, 6 road, 7 hexagonal paving, 8 slabs) and
  `fs_world` branches on it. The paths (4 and 5) take no branch yet and are drawn in their flat
  vertex colour (TODO.md). Rationale and cost: `docs/decisions/0008-surfaces-and-facades.md`, and
  0023 for roads and pavements.
  - **Roads and pavements** (`paving.sh`, samplers 6 to 8): the textures
    (`assets/textures/ground`, `tools/surface_textures.py`) hold the difference from the average,
    0.5 for none, and multiply the vertex colour. Each must average 0.5, or streets change colour
    with distance. `k_paving` in `world_renderer.cpp` has their sizes, rounded to whole repeats
    around the circumference; `u_paving` carries the camera's place in the tile, from doubles.
    Each fades out as a pixel nears the size of its detail and then isn't sampled.
  - **Grass** (`grass.sh`, sampler 3): patch numbers are integers counted from the
    camera's honeycomb cell (`u_ground`) and wrapped around the circumference, so there is
    no seam at x = 0 and no large coordinate in float. The texture (`surface_textures.*`)
    must average 0.5, or distant parks change colour.
  - **Water** (`water.sh`, samplers 4 and 5): `k_ripples` in `world_renderer.cpp` holds
    each layer's repeats around the circumference (whole numbers, so it wraps) and its
    drift. `WorldRenderer::time` moves them; it is per client.
  - **River banks** (`bank.sh`, surface 3): cast slabs, ~5 m along the bank by 1 m of height,
    with joints, curing blotches, rain streaks, and weed and wet above `u_bank.w`, the water's
    level. The slabs' place along the bank comes in the vertex colour (`r`, 0 to 1 over a 20 m
    section), so joints follow every bend and meet at the sections' ends; the colour itself is
    `u_bank.rgb` (the plate's vertex shader needs it too).
  - **The plate** (`update_plate`, `vs_plate*`/`fs_plate`): terrain and LOD3 buildings from
    above, 2048 × 2612 (~12 m a texel) with mips, under white light, so it survives light
    changes; `water` applies `u_lightColor` and the haze along the reflected path. It has
    no trees, and buildings on the near bank aren't in reflections.
  - A depth attachment can't use `BGFX_ATTACHMENT_AUTO_GEN_MIPS`, `init`'s default: pass
    `BGFX_ATTACHMENT_NONE` or bgfx asserts.
- **Water near by** (`water_renderer.*`, `wake.*`; `docs/decisions/0042-water.md`): a mesh per chunk from the grid, 48 kept, 2 built a frame;
  `begin` picks them and `WorldRenderer::water_elsewhere` leaves those chunks' far water out, so the two never overlap. The exported water reaches up to 138 m over a chunk's border, so
  `WorldRenderer::add_water` cuts it there at load and gives each piece a run of its own under the chunk it lies in. The boats' wash (`trails`) is drawn after the surface: `k_view_water` is Sequential.
  - Order: `k_view_mirror` first (`submit_mirror`, and the bridges' and trees' `submit` with a `Mirrored`), then the world with the bed in it,
    then `k_view_water` (surface, premultiplied, then spray), then the glows. The mirror is skipped with no water in view, above it all, or when the
    chunks' occlusion queries say that none has shown for 20 frames; `u_mirrorMap.x` fades it in again.
  - The mirror's vertex shaders are the ordinary ones with `MIRROR` defined: the bodies are in `body_*.sh`, and `cyl_seen` turns a point over
    about the water's level. It is turned about the cylinder's surface, not a plane, so far banks still meet their reflections.
  - `Wake` is a CPU grid (256², 0.2 m, 60 Hz), uploaded only while something stirs. Who is in the water calls `body` each frame with a number
    of their own; `strike` and `foam` are for once. When it moves on, only the strips it uncovers are looked up in the world (`shore`).
  - `water_murk` (`fog.sh`) fades anything the eye sees under the surface by its own depth; the surface knows only the bed's.
  - With the eye under, `immerse` swaps the fog and light for the frame; `main.cpp` puts them back after `render_scene`.
- **Bridges** (`bridge_renderer.*`, `vs_bridge` with `fs_building`): ~7,150 stone modules, the
  roadways being terrain. A second `BridgeRenderer` (`g_maglev`) draws the maglev lines' ~13,000. Every module has its own LOD wherever it is (the buildings' bands
  and hysteresis), so there is no far draw or ring: the CPU culls and buckets all of them each
  frame into transient buffers, at most 5 types × 4 LODs.
  - `vs_bridge` stretches a module along the road, shears it to the ramp and lays it on the
    cylinder vertex by vertex. Buildings are rigid; a parapet must stay on its road.
  - It is drawn as the buildings' trim (ashlar), and the lines' rails as iron. The colours are
    `u_stone[4]` (stone, paving, iron, paint), from the models' `index.json`: past 0.9 because walls
    only get ~0.4–0.6 of the light. Paving faces the light and has to be darker, or it dazzles.
  - `g_stations` is one more, and `g_props` (the parks' ~14,000 benches) another,
    with a `far` cut-off (600 m): past it a bench is under a pixel, and without it every bench on
    the cylinder would be bucketed each frame.
  - `g_lamps` (the ~386,000 street and park lamps) has `far` 450 m too, and with it the renderer
    indexes a set's instances by chunk at the first submit (`index_chunks`), so a frame visits
    only the chunks within `far`; without the index every lamp would be bucketed each frame.
  - `g_landmarks` (the roundabouts' statues and domed halls) and `g_features` (the strips' stadium,
    fairs and zoo) are two more. Their models' `index.json` has a `palette` of up to 18 colours:
    materials `p0`–`p17` (5 + k in the tangent's w) take `u_palette[k]` in `vs_bridge` and are drawn as
    paint.
  - `g_diners` (the corner diners, `docs/decisions/0021-corner-diners.md`; `far` 3 km) is another, and has two
    things the others don't:
    - **Glass**: triangles of the material `glass` (`k_glass`) come last in the index buffer (`Mesh::solid` is
      where they start) and go in a second draw, blended, with `fs_pane`.
    - **Colours with light of their own**: a palette colour's fourth number goes through `v_color0.a` to
      `own` in `fs_building`, added after all other light, with the lamps' left out. Under 1 it is a lit
      room's surface, made warmer and brighter at night; at 1 and over, a tube, the same at any hour.
      `u_material.w` is 1 only for module sets: a building's alpha is its seed.
  - `g_shops`, `g_eateries` and `g_lobbies` (the skyscrapers' ground floors, `docs/decisions/0022-skyscraper-ground-floors.md`;
    `far` 620 m) stand in the bays that the towers' LOD0 and 1 leave open. Past 440 m the shell is closed again and
    `tower_strip` in `fs_building` draws the shopfronts, whose colours should match the units' LOD3. **Accents**: a set with
    `accents` in its `index.json` (the shops) has p0 and p1 replaced per instance by `u_accents[turns]`, the whole turns in its
    heading (`u_spin.z` says it is such a set). `main.cpp`'s `shade_ground_floors` covers each tower's
    floor in the trees' shade window.
  - `g_fronts` (the old city's, `docs/decisions/0039-old-city-ground-floors.md`) is the same again, with `street_front` for the far. `g_cathedrals`
    (`docs/decisions/0040-cathedrals.md`) has no `far`: 1.3–3.9k triangles each at LOD3, 128 of them.
  - `g_riverwalk` and `g_marina` (`docs/decisions/0043-riverwalks-and-marinas.md`) end at 4 km, and are drawn in the water's mirror too.
  - With `far`, a frame visits only the chunks within it and in view (`m_near`); without that test, ~10,000 units
    were looked at a frame, 0.4 ms.
  - **Rides.** A feature type with a `spin` turns. `main.cpp` (`find_rides`, `move_rides`) keeps each
    instance's loaded place and sets it from `TrainSystem::clock` every frame, as the table decks are:
    - about z: through the heading;
    - a wheel about its x axis: through the slope, which `vs_bridge` reads as an angle when
      `BridgeRenderer::spin(type, axle_z)` has set `u_spin` for the type;
    - a wheel's cars: moved round the axle, level.
  - **Wide flat faces rise.** A module bent vertex by vertex turns a flat face into a chord,
    c²/8R higher in its middle (0.24 m over 88 m), so a wider slab laid under a narrower one rises
    through it. The stadium's pitch was hidden by its surround until both were cut into 4 m strips
    (`forma_features.Features.flat`).
  - Module types list what they shade (`shade`), and `shade_covers` puts those near the camera in the
    trees' shade window with the bridge decks. The clouds' shadow fades out from 1,400 to 1,700 m up
    (`fs_building`, `fs_train`), or anything high up would be dappled by clouds far below it.
- **Trains** (`train_renderer.*`, `vs_train`/`fs_train`): 300 cars, wherever `TrainSystem` says they
  are at its clock, with the bridges' scheme of a LOD each and a bucket per (car, LOD). Bands
  are 70 / 300 / 1,300 m, from `index.json`.
  - Near LODs have two draws: everything solid, the inside included, then the glass (last in the
    index buffer), blended, both faces, without depth. The far ones have opaque dark windows.
  - Car positions are subtracted from the camera's in double, so the car a player stands in
    doesn't shiver. `vs_train` lays every vertex on the cylinder, as `vs_bridge` does the
    guideway: a rigid 26 m car would dip 2 cm into it.
  - Doors are vertices that move by `a_tangent.x` × how far that side is open.
  - The stripe is `u_accent[3]`: round the cylinder, local, express.
  - The inside (materials 5–9) is lit by the car's own lamps, mostly regardless of
    `u_lightColor`, so windows glow at night with nothing drawn for it.
- **The transfer tables' decks** are station modules (`table_deck`) that move: `main.cpp` finds them at
  load (`find_table_decks`, by the manifest's `maglev.tables`) and sets each one's x every frame from
  `TrainSystem::table_x` through `BridgeRenderer::instances`, before the submit.
- **Figures** (`figure_renderer.*`, `vs_figure`/`fs_figure`): people, pigeons, cars and vans
  (`world::load_figure_models`, `assets/models/figures/`). `main.cpp`'s `gather_figures` builds a
  `FigureInstance` list each frame (still ones and moving cars within 1.1 km, nothing from higher than
  that, pigeons within 500 m, the riders in train and craft seats within 200 m, the drivers and
  passengers), and the renderer buckets
  it by (kind, variant, LOD) into transient buffers, 64 bytes an instance: position (x, y relative, altitude
  absolute) and scale, then the right, forward and up axes, carrying the wings' flap, a seed and the
  palette. Orienting by axes, not a yaw, lets a pigeon bank and a craft's rider tilt with the cabin.
  - `vs_figure` colours a vertex by its alpha code (`tools/figure_kit.py`): the tints from 8-entry
    palettes picked by a hash of the seed, skin, hair, or the plain vertex colour; a wing vertex turns
    about its root by the flap angle, and a walker's limbs (codes a few hundredths low) swing by its
    place in the stride (`walk()`; palette 3, the phase in the flap). It hands `fs_figure` what the surface is in `v_color0.a`.
  - `fs_figure` is lit as floor (`column_light`) under `u_lightColor`, plus the street lamps' light
    (`lamp_light`, from the trees' shade maps; it doesn't take the crowns' shade), then hazed. Someone
    indoors (`FigureInstance::indoors`, palette 2) gets a room's lamps instead of the street's. Paint and
    polished parts mirror `surroundings()` (`shaders/surroundings.sh`, shared with `fs_train`); a moving
    car's lights brighten with the street lamps (`FigureInstance::lights`), a parked one's are off. The
    wings are two-sided in the mesh, so there is no back-face flip. Cull CW, as the trees.
  - Glass is a mesh of its own, drawn in the same instances after what is solid, premultiplied.
  - LOD per instance by distance with the bands from `index.json`, no hysteresis; nothing past
    `far` (650 m for people standing or walking, 300 seated, 85 for drivers, 450 for pigeons, 1,100 for cars and
    vans), and those indoors only within 260 m (`StreetLife::still_near`). `submit` culls each to the view.
    The last LOD of people and cars is ~50 triangles. All of it is ~0.1–0.2 ms of GPU in a busy
    street (`Figures.enabled = false` to compare; `Figures.drawn` counts them and their triangles).
- **Hubs** (`hub_renderer.*`, `vs_hub`/`fs_hub`): both ends' shells, drums and spars (the column's
  cap and trusses), from `assets/models/hub/` (`world::load_hub_models`), and the drums' furniture.
  Each part is one rigid draw (`bgfx::setTransform`) from its hub's frame to render space:
  `world::hub_basis` in double on the CPU, the drum turned by `world::drum_angle` at
  `TrainSystem::clock`. One LOD a hub by the distance to its shell (bands from `index.json`, ±10%
  hysteresis), frustum-culled as a sphere; the spar, 300 m long, has its own LOD and sphere. Solid,
  then glass (last in the index buffer) blended without depth, as the trains' windows. At most 16
  draws.
  - **The furniture** is one mesh a hub, baked at load (`world::bake_hub_interior`) from the props'
    glbs and `interior.json` into the drum's frame, drawn with the drum's transform at LOD0 only. The
    drum map is a mirror of the hub frame, so the bake flips each triangle's winding.
  - **Cull is CCW**, the other way from everything laid out in map space: a hub's frame maps to
    render space without a mirror.
  - **Lighting** (`fs_hub`) is done in the part's own frame (`v_tangent.xyz` the position,
    `v_up` the normal), where the column is the z axis from `column_gap` on; rotation about z
    changes nothing, so the drum needs no angle in the shader. Outside: the column as a Lambertian
    tube from the far face of its dark cap (`column_at`, normalised to the floor's light; the cap's
    face gives no light), plus 0.5–0.6 of ambient for the lit floor and caps all round, more than
    `column_light`'s because the cap beside it is lit as floor and a darker hub reads as a hole.
    Inside (within the hull, short of the glass end, and past the shell's end within the drum's
    floor, since the hangar's skin is outside): the hub's own panels, untinted, the same by day
    and night, times `u_hubEnd.x` (1 in a lit hub, 0.04 in a dark one), plus what comes through
    the glass in the hangar (0.7) and the Control Can (0.3): the column, and a little of the lit
    habitat filling the end. Plates and seams fade before they near a pixel; hazard stripes on the
    hatches' rims and round the trap doors.
  - **The Heat Works** (`m_works`, an end with `works`): one part in place of the shell, drum, furniture and bays.
    `u_hubEnd.y` is 1 for them, and `u_hubShape` then gives their rooms, which are what is inside; among the
    stacks the light falls off toward the axis.
  - **Materials** (`world::HubMaterial`, the vertex's `tan[3]`): the shell's and drum's metals, then
    dark (the cap and trusses, with a faint sheen), wood, fabric, paint, accent and plant for the
    furniture, screen and amber (the monitors' tubes, `shaders/phosphor.sh`; the uv's hundreds say which, `bake_hub_interior`), glass.
    Lamps and screens dim with `u_hubEnd.x`.
  - `line` is a reserved word in HLSL: shaderc fails on it with only "';' expected".
  - **The bays' moving parts** (`HubBayPart`: two trap-door leaves, the harness, two gate leaves,
    two LODs, the hub's LOD clamped to 1) are modelled once, in bay 0, and drawn six times a hub,
    each turned by the drum's angle plus the bay's and moved by `game::CraftSystem::bay` at the
    clock: the leaves turned round the floor, the harness along the bay's radius, the gates apart.
    Gates are drawn only at the hub's LOD0 and LOD1. A hub without craft has them shut, the harness
    parked at the top of its travel.
- **The cooling's pipes** (`pipe_renderer.*`, `vs_pipe`/`fs_pipe`; `docs/decisions/0031-brine-pipes.md`): tubes swept at
  load from `world::load_pipes`' middle lines, in the hub's frame, one bundle an end drawn once a strut. A vertex holds its
  place on the middle line, the way out (`a_normal`) and the radius (`a_tangent.w`, 0 for a support's box), and
  `vs_pipe` stands it off by the radius or 0.6 pixels, its alpha the share that is pipe. Sections by distance from the
  apex (450 m), a LOD each (24 / 12 / 6 sides to 120 / 700 m, the same vertices), neighbours at one LOD in one draw; the
  last LOD is blended and writes no depth, since the widened tubes overlap. Supports within 2.5 km. Culled CCW, as the hubs.
- **Craft** (`craft_renderer.*`, `vs_craft` with `fs_train`): 26, wherever
  `game::CraftSystem::pose` says at its clock, one rigid draw each (`u_model[0]`, built from the pose
  through `world::hub_basis`), a LOD each with ±10% hysteresis (bands 70 / 300 / 1,300 m from
  `index.json`), sphere-culled; solid, then glass blended, as the trains. The nose door is a part of
  its own, turned about its hinge by how far it is open. Craft-local axes are a mirror, as map
  space's are, so the craft cull CW like the trains and buildings, not CCW like the hubs. `vs_craft`
  takes up from the render position toward the axis, for the haze and light; `u_craft` carries its
  map offset from the camera, for the cloud and tree shadows on it, and its accent (one stripe
  colour a north pad, and one for the gallery's: `CraftSystem::livery`), and colours the lights' lenses by where they are.
- **Craft lights** (`craft_lights.*`): the navigation lights, beacons, strobes and landing light as
  points (`point_lights.*`, `vs_beacon`/`fs_beacon`, shared with the monuments' lights), up to 8 a craft,
  worked out on the CPU from `CraftShape::lights` (the model's `index.json`), the pose and the craft's
  clock. Sectors are by the eye's bearing in the craft's own axes. On by day too, weaker.
  `spots()` gives what the landing lights fall on: the three nearest lit craft within 2.5 km, in
  `TreeShadowBinding::spots`, which every lit shader gets with the shade maps (`craft_light()` in
  `tree_shadow.sh`: a cone, no shadows but a pad's deck). The craft's own body isn't lit by them.
- **Headlights** (`head_lights.*`, `vs_head_beam`/`fs_head_beam`): a 2,048² map of the 1,600 m round the camera, into
  which each moving car near it (`gather_figures`' `g_beams`) draws one quad of light, 32 m ahead of it, in view 8, at
  night only. View 8 comes after the world, so what samples it (`head_light()` in `tree_shadow.sh`, stage 9, every lit
  shader, by `moving_light()`) has the frame before's, with that frame's centre. Red is the light, summed; alpha the
  road's height, the greatest, so a bridge's beams stay on it and light ends ~1.9 m over the road. ~0.07 ms of GPU.
- **The craft's fans** turn in `vs_craft`: `world::load_craft_models` marks the blades' vertices with their
  duct's middle (tangent xy, z = 1; `fans` in the model's index), `u_craft.w` is the angle.
- **The tablet** (`tablet_renderer.*`, `vs_held`/`fs_held`): boxes in eye space, the view matrix the
  identity and a projection of its own (near 2 cm), in view 3 with the depth cleared, so nothing in
  the world can cut into it. Lit from the axis (`u_held`, render space's +Y in eye space) with a
  floor of 0.35 under `u_lightColor`, so it never goes dark in one's hands. TAB raises it over
  0.35 s while `main.cpp` lowers the view's pitch by 12° (`view_pitch`); the mouse's pitch is
  untouched. Its screen (`vs_tablet`/`fs_tablet`; `docs/decisions/0038-tablet-map.md`) shows a `TabletMap`, filled by
  `fill_tablet_map` in `main.cpp`: tiles of `world/minimap/` (`map_tiles.*`, read on a thread), flat shapes and text, laid on in
  order (the view is sequential) in the tablet's own metres. `Hud.tablet`, `Hud.map_across`, `Hud.map_north` in the console.
- **Trees** (`tree_renderer.*`, `vs_tree`/`fs_tree`): ~2.03M instances, so nothing is
  drawn from a static buffer. Each frame the CPU walks the chunks that have trees:
  - It skips a chunk outside the four side planes of view × proj (`main.cpp` passes
    `bx::mtxMul(view, proj)`); there is no distance cull, the thinning keeps far chunks
    to a few trees.
  - Chunks within 430 m: each tree is frustum-tested and gets LOD 0–3 by its own distance
    (bands from `index.json`, 40 / 120 / 400 m, no hysteresis yet).
  - Farther chunks are LOD3. Past `thin_distance` (900 m) they take only the first
    ⌈n·(900/d)²⌉ of each species' list, with `spread` set so the crown widens (xy, and
    z by a quarter as much) to cover the rest, at most 2.5×. `world_loader` stores each
    (chunk, species) list in a hashed order, so any prefix is an even sample.
  - Instances (32 bytes, like the buildings') are bucketed per (species, LOD) and drawn
    from transient instance buffers: about 20 draws, 100–200k instances, 3–6M triangles.

  `init.limits.minTransientVbSize` is 32 MB (this bgfx grows the pool, it has no
  maximum). Cull is CW like the buildings (the glb → render mapping mirrors).
  `fs_tree` does leaf noise and per-tree tone, ragged silhouettes by discard at LOD0/1,
  and a little translucency on undersides. Bark is procedural by `u_tree.x`: furrowed,
  birch (lenticels, black blots, dark foot), cherry bands, smooth. Measured +3.6 ms GPU
  (RX 7600, Debug) over a 27 km² forest from 60 m up.
- **Tree shade** (`tree_shadow.{h,sh,cpp}`): the crowns shade straight down.
  - **Near window.** Two RGBA8 2048² render targets over 2048 m, map space, centred on
    the camera snapped to 64 m. View 2 draws the crowns into one of them with
    `vs_tree_shadow`/`fs_tree_shadow` (LOD2 within 400 m of the centre, LOD3 beyond; bark
    discarded). It blends R = species shade with MAX and A = altitude / 64 m with MIN,
    cleared to (0, 1), so A keeps each texel's lowest crown surface.
  - **Bridge decks** (`TreeRenderer::covers`, `vs_shade_cover`/`fs_shade_cover`) go into the
    same window as rectangles at their underside's altitude, so the water, banks and pillars
    under a bridge are in its shade and the road on it isn't. They stop 97% of the light, more
    than any crown, which is how `tree_shadow.sh` knows not to give them sun flecks. Around
    each is a rim of no shade at the deck's altitude: an empty texel's altitude is 64 m, and
    filtered into a shaded one it would darken the road above. Not in the far map: past
    ~700 m the water under a bridge isn't shaded.
  - **Redraw.** After 256 m of travel the window is regathered and drawn
    `shadow_slice` (60k) trees a frame. It is swapped in a frame after the last slice,
    because view 2 renders after view 0 within a frame. `--shot` waits for
    `shadow_settled()`.
  - **Far map.** An RGBA8 3138 × 4000 map (~8 m), splatted bilinearly at the first
    `update_shadow` (so the lamps, loaded after the trees, are in it) and blurred
    twice with [1 2 1]: R the crowns' optical depth, G the height of the ground under
    them (each tree's foot weighted by its shade, / 64 m), because on the hills
    (`tools/hills.py`, up to 20 m) "near the ground" isn't near the floor's level. It
    replaces the window beyond ~600–760 m from the camera, and only within ~4–10 m of
    that ground.
  - **Sampling.** `tree_shadow()` in `fs_world`, `fs_building` and `fs_tree`: shaded where
    the fragment's altitude (from `v_relPos`) is below the window's underside, with
    ground-fixed flecks. `column_light_shaded()` removes the direct light and 45% of the
    ambient.
  - **Uniforms.** `v_shadowUv` became a vec4: xy is the cloud uv (the far map is that plus
    `u_treeShadowFar.xy`), zw the window uv. Samplers 1 and 2. `WorldRenderer::tree_shadow`
    takes `TreeRenderer::shadow()` each frame; the default binding (strength 0, 1×1
    textures) means no trees. The console's `Trees.enabled = false` drops the shade too,
    but not the lamps' light, which the same maps carry.
- **Street lamps' light** (`lamp_lights.*`; `docs/decisions/0019-night-lights-and-the-day.md`):
  - **Glows** (`LampLights`, `vs_lamp_glow` with `fs_beacon`): a camera-facing quad at every
    lantern, from a static instance buffer (`setInstanceDataBuffer` from a vertex buffer: x, y in
    map metres, altitude, core radius), one draw, additive, after the opaque world in view 0. The
    vertex shader wraps x against `u_lampCam`, takes the clear air's transmittance and the least
    size in pixels as `vs_beacon` does, but keeps only core_m / core of a far lamp's light (at least
    7%), and past `k_near`, 5 km, less with the square of the distance: a pixel at the far end holds
    several lamps, which made it a ring of gold. Where that is under `k_least`, too faint for 8 bits, a
    share of the lamps shows for all. The monuments' lights fall off likewise past 9 km (`k_full`). Skipped by
    day.
  - **Pools** ride on the tree shade maps. In the near window `TreeRenderer::draw_lamps` draws
    each lamp within it (`TreeRenderer::lamps`, from `LampLights::pools`) as a quad
    (`vs_lamp_pool`/`fs_lamp_pool`): G the light, (1 − (d/r)²)² × power, and B the lantern's
    altitude / 64 m, both blended MAX, written only to G and B. The far map's B is each pool's whole
    light averaged over the texel, blurred once. `lamp_light()` in `tree_shadow.sh` returns
    `LAMP_RGB × LAMP_LEVEL × light × u_treeShadowMap.w` (`TreeShadowBinding::lamps`, set from
    `LightParams::lamps` in `main.cpp`): near, lighting nothing more than 1–7 m above the lantern;
    far, within 8–20 m of the ground. `fs_world` and `fs_tree` add it to the column's light;
    `fs_building` multiplies its colour (which already holds `light`) by
    `u_lightColor + 0.75 lamp / max(light, 0.25)`.
- **Lit windows** (`window_glow` in `fs_building`): light, not colour, added after the column's
  light times `u_treeShadowMap.w`. A window cell (old city: uv / bay, as `room()` and
  `window_mask` cut them; towers: `tower_strip`'s storey cells) is lit if a hash of it and the
  instance's seed is under 16–40% (by the seed): warm mostly, a fifth office white, each its own
  level. Far off (`window_mask`'s fade, or the tower's) it fades to the share × 0.6, so the
  average stays. The towers' far shopfronts are lit throughout; factories aren't.
- **Road markings** (`marking_renderer.*`, `vs_marking`/`fs_marking`): one instanced draw per chunk within
  1.4 km, from a static instance buffer, blended onto the road with a depth bias of 0.997 and lifted onto the
  terrain's chords. Paint wears by the record's seed; the manhole covers' relief is drawn by the shader.
  `docs/decisions/0024-road-markings-and-wall-textures.md`.
- **The cylinders from outside** (`outside.*`, `vs_outside`/`fs_outside`, `vs_dome`/`fs_dome`, `vs_dome_star`; `docs/decisions/0055-in-from-earth.md`): out of the ferry's portholes on the way in from Earth
  (`submit_outside` in `main.cpp`). Hulls, radiators and what joins them are built in `create`; every pattern on them fades by the pixel's size. The far sky is a cube and points round the eye. While the ferry is `far_out`
  neither the hub nor the other craft are drawn. Without reversed depth it is all drawn nearer and smaller.
- **Thrown things** (`ball_renderer.*`, `vs_ball`/`fs_ball`): a unit sphere, one instanced draw, turned by a
  quaternion in the local map axes, in two colours by pattern so that the spin shows. They cast no shadow.
