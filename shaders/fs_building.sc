$input v_color0, v_normal, v_up, v_relPos, v_shadowUv, v_texcoord0, v_tangent

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"
#include "tree_shadow.sh"
#include "walls.sh"
#include "phosphor.sh"

// Building surfaces. UVs are metric (u along the wall, v up from the base) and
// every wall is phased so its bay centres sit at u = bay/2 (mod bay), which is
// what lets the windows redrawn on coarse LODs land on the real openings.
uniform vec4 u_material;      // x: seconds; w: 1 for a module set (vs_bridge), whose v_color0.a is a colour's own light,
                              // y: mode, see world_renderer.cpp (masonry, parallax, flat, glazing, interior),
                              // z: opening recess depth
uniform vec4 u_facade;        // x: bay, y: window width, z: window height incl. arch, w: sill
uniform vec4 u_tower[3];      // the skyscrapers' walls, [0]: bay, pier width, storey, ground storey,
                              // [1]: sill and head of a window, and of the ground storey's,
                              // [2].x: how far the windows lie behind the piers
uniform vec4 u_cloudShadow;   // x: shadow strength (0 = off)
SAMPLER2D(s_cloudShadow, 0);

float hash12(vec2 p)
{
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

// Signed distance to the arched window opening, in metres within one bay.
float window_sdf(vec2 p)
{
    float hw     = 0.5 * u_facade.y;
    float spring = u_facade.w + u_facade.z - hw;
    vec2  q      = vec2(p.x - 0.5 * u_facade.x, p.y);
    vec2  d      = abs(q - vec2(0.0, 0.5 * (u_facade.w + spring))) - vec2(hw, 0.5 * (spring - u_facade.w));
    float box    = length(max(d, 0.0)) + min(max(d.x, d.y), 0.0);
    float arch   = length(q - vec2(0.0, spring)) - hw;
    return min(box, arch);
}

// Window coverage at uv, antialiased over `aa` metres. Once a bay shrinks to a
// few pixels the pattern can only alias, so it fades to its average coverage.
float window_mask(vec2 uv, float aa)
{
    float bay    = u_facade.x;
    float hw     = 0.5 * u_facade.y;
    float spring = u_facade.w + u_facade.z - hw;
    float mean   = (2.0 * hw * (spring - u_facade.w) + 1.5708 * hw * hw) / (bay * bay);
    float m      = 1.0 - smoothstep(-aa, aa, window_sdf(mod(uv, bay)));
    return mix(m, mean, smoothstep(0.08 * bay, 0.3 * bay, aa));
}

// At night some windows are lit from inside: a pattern of the building's own (seed) by window `cell`,
// most of them warm lamplight, a few a cooler office white. `far` (0 near, 1 where a window is under a
// few pixels) fades it to its average, which is what the far side shows. Light, not colour: added
// after the column's light, times the city's lights (u_treeShadowMap.w).
vec3 window_glow(vec2 cell, float seed, float far)
{
    float share = 0.16 + 0.24 * fract(seed * 7.31);
    float h     = hash12(cell * 1.37 + seed * 211.0);
    float cool  = step(0.78, hash12(cell.yx * 0.71 + seed * 17.0));
    vec3  warm  = vec3(1.0, 0.68, 0.36);
    vec3  white = vec3(0.80, 0.86, 0.95);
    vec3  c     = mix(mix(warm, white, cool), mix(warm, white, 0.22), far);
    float level = 0.45 + 0.35 * hash12(cell + seed * 5.0);
    return c * mix(step(h, share) * level, share * 0.6, far);
}

// Dressed stone (the LOD0 models' trim): large ashlar blocks with fine joints.
vec3 ashlar(vec3 base, vec2 uv, float aa)
{
    float course = floor(uv.y / 0.36);
    float bu     = mod(uv.x + mod(course, 2.0) * 0.45, 0.9);
    float bv     = mod(uv.y, 0.36);
    float edge   = min(min(bu, 0.9 - bu), min(bv, 0.36 - bv));
    float joint  = 1.0 - smoothstep(0.004 - aa, 0.004 + aa, edge);
    float fade   = 1.0 - smoothstep(0.006, 0.03, aa);
    float tone   = 1.0 + 0.04 * (hash12(vec2(floor((uv.x + mod(course, 2.0) * 0.45) / 0.9), course)) - 0.5);
    return base * mix(1.0, tone * (1.0 - 0.12 * joint), fade);
}

// Zinc roofing: standing seams every 0.5 m along the plan's x.
vec3 zinc(vec3 base, vec2 uv, float aa)
{
    float s    = mod(uv.x, 0.5);
    float seam = 1.0 - smoothstep(0.01 - aa, 0.01 + aa, min(s, 0.5 - s));
    float fade = 1.0 - smoothstep(0.01, 0.05, aa);
    return base * (1.0 + 0.15 * seam * fade);
}

// Red brick: the bricks and the pale mortar between them as one colour, which the texture parts again.
vec3 red_brick(vec3 base)
{
    return mix(base, vec3(0.66, 0.60, 0.53), 0.16);
}

// Lime plaster: slow unevenness and a little rain staining; the texture has what is finer.
vec3 plaster(vec3 base, vec2 uv, float aa)
{
    // Turned off the wall's own axes, and two sizes, so the noise's squares don't show.
    vec2  q      = vec2(0.80 * uv.x + 0.60 * uv.y, 0.80 * uv.y - 0.60 * uv.x);
    float trowel = (0.6 * tree_noise(q * 1.7) + 0.4 * tree_noise(q.yx * 4.3 + 11.0) - 0.5)
                 * (1.0 - smoothstep(0.05, 0.18, aa));
    float stain  = (tree_noise(uv * vec2(0.9, 0.11) + 40.0) - 0.5) * (1.0 - smoothstep(0.2, 0.6, aa));
    return base * (1.0 + 0.05 * trowel + 0.05 * stain);
}

// Cast concrete: panels a bay wide and half a storey high with open joints, the bolt
// holes of the shuttering, and blotchy curing.
vec3 concrete(vec3 base, vec2 uv, float aa)
{
    vec2  size  = vec2(u_facade.x, 0.5 * u_facade.x);
    vec2  id    = floor(uv / size);
    vec2  p     = uv - id * size;
    vec2  e     = min(p, size - p);
    float joint = (1.0 - smoothstep(0.012 - aa, 0.012 + aa, min(e.x, e.y))) * (1.0 - smoothstep(0.02, 0.12, aa));
    float hole  = (1.0 - smoothstep(0.022 - aa, 0.022 + aa, length(e - vec2(0.6, 0.6))))
                * (1.0 - smoothstep(0.01, 0.04, aa));
    float tone  = (hash12(id) - 0.5) * (1.0 - smoothstep(0.3, 0.9, aa));
    float blot  = (tree_noise(uv * 1.7) - 0.5) * (1.0 - smoothstep(0.1, 0.35, aa));
    return base * (1.0 + 0.08 * tone + 0.08 * blot) * (1.0 - 0.38 * joint) * (1.0 - 0.45 * hole);
}

// How much of the `w` metres around x lies in [a, b), repeated every `period`: a stripe
// pattern that never aliases, and is its own average once it is finer than a pixel.
float stripes(float x, float period, float a, float b, float w)
{
    vec2 e    = x + vec2(-0.5, 0.5) * w;
    vec2 k    = floor(e / period);
    vec2 area = k * (b - a) + clamp(e - k * period - a, 0.0, b - a);
    return (area.y - area.x) / w;
}

// Corrugated steel, the factories': uv.x across the ribs, uv.y along them (up a wall, down a
// roof's slope). Painted sheets lapped every 6 m, rust running from the laps and the bolts,
// and on a roof (`up_facing`) a translucent sheet every 12 m to light the hall.
vec3 steel(vec3 base, vec2 uv, float up_facing)
{
    vec2  w = max(1.4 * fwidth(uv), vec2(0.002, 0.002));
    float k_rib = 0.30;
    // A trapezoid's crest, valley and two flanks, one toward the light and one away.
    float crest  = stripes(uv.x, k_rib, 0.00, 0.12, w.x);
    float shade  = stripes(uv.x, k_rib, 0.12, 0.15, w.x);
    float valley = stripes(uv.x, k_rib, 0.15, 0.27, w.x);
    float bright = stripes(uv.x, k_rib, 0.27, 0.30, w.x);
    float ribs   = 1.10 * crest + 0.58 * shade + 0.88 * valley + 1.30 * bright;

    float coarse = max(w.x, w.y);
    vec2  sheet  = floor(uv / vec2(1.2, 6.0));
    float tone   = (hash12(sheet) - 0.5) * (1.0 - smoothstep(0.4, 1.2, coarse));
    float lap    = stripes(uv.y, 6.0, 0.0, 0.035, w.y);
    float below  = 1.0 - fract(uv.y / 6.0);     // 0 just over a lap, 1 just under the next
    float streak = tree_noise(vec2(uv.x * 2.3, uv.y * 0.16) + 17.0);
    float blot   = tree_noise(uv * 0.35 + 5.0);
    float rust   = smoothstep(0.55, 0.95, 0.65 * streak + 0.35 * blot + 0.12 * (1.0 - below))
                 * (1.0 - smoothstep(0.15, 0.6, coarse));
    // The far view keeps the rust's average, or every roof would change colour with distance.
    rust = mix(0.06, rust, 1.0 - smoothstep(0.15, 0.6, coarse));

    vec3 col = base * ribs * (1.0 + 0.12 * tone) * (1.0 - 0.45 * lap);
    col = mix(col, vec3(0.40, 0.23, 0.14) * ribs, 0.55 * rust);
    float bolt = (1.0 - smoothstep(0.012 - coarse, 0.012 + coarse,
                                   length(vec2(mod(uv.x, k_rib) - 0.06, mod(uv.y, 1.5) - 0.75))))
               * (1.0 - smoothstep(0.006, 0.02, coarse));
    col *= 1.0 - 0.5 * bolt;
    float light_sheet = up_facing * stripes(uv.x, 12.0, 5.4, 6.6, w.x);
    return mix(col, vec3(0.78, 0.84, 0.82) * (0.7 + 0.3 * ribs), light_sheet);
}

// Which of walls.sh's textures a material takes: a wall its finish's, dressed stone the plaster's fine grain
// (its joints are ashlar()'s), zinc and steel the sheet metal's.
float wall_layer(float mat)
{
    if (mat < -9.5) mat += 10.0;
    if (mat < -3.5 || mat > 1.5) return WALL_METAL;
    return mat > 0.5 ? 1.0 : floor(0.5 - mat);
}

// Rain splash and street dirt on the foot of a wall. The same at every distance.
float splash(vec2 uv, float aa)
{
    float ragged = mix(0.5, tree_noise(uv * vec2(1.3, 0.4) + 9.0), 1.0 - smoothstep(0.2, 0.7, aa));
    return 1.0 - 0.22 * exp(-max(uv.y, 0.0) * mix(2.6, 0.9, ragged));
}

// A wall in its block's finish: `mat` is minus a world::FacadeFinish. (Regolith is its texture alone.)
vec3 wall_finish(vec3 base, vec2 uv, float aa, float mat)
{
    if (mat > -0.5) return base;
    if (mat > -1.5) return plaster(base, uv, aa);
    if (mat > -2.5) return concrete(base, uv, aa);
    return red_brick(base);
}

// The room behind a window, ray-cast as a box `size` wide and high (less the slab) and
// `depth` deep. Lit from the window, so it darkens inward.
vec3 room(vec2 uv, vec3 dir, float seed, vec2 size)
{
    float bay   = size.x;
    float depth = 6.0;
    float ceil_ = size.y - 0.5;
    vec2  cell  = floor(uv / size);
    vec2  p     = uv - cell * size;
    float h     = hash12(cell + seed * 97.0);

    // Keep every component off zero so the slab distances below stay finite.
    vec3 rd = vec3(dir.x >= 0.0 ? max(dir.x, 1e-4) : min(dir.x, -1e-4),
                   dir.y >= 0.0 ? max(dir.y, 1e-4) : min(dir.y, -1e-4),
                   max(dir.z, 1e-3));
    vec3 inv = 1.0 / rd;
    float tx = (rd.x > 0.0 ? bay - p.x : -p.x) * inv.x;
    float ty = (rd.y > 0.0 ? ceil_ - p.y : -p.y) * inv.y;
    float tz = depth * inv.z;
    float t  = min(min(tx, ty), tz);
    vec3 hit = vec3(p, 0.0) + rd * t;

    vec3 wall = mix(vec3(0.72, 0.66, 0.56), vec3(0.58, 0.64, 0.66), h);
    vec3 col  = wall;
    if (t == ty) col = rd.y > 0.0 ? vec3(0.88, 0.86, 0.82) : vec3(0.42, 0.30, 0.20);
    else if (t == tx) col = wall * (rd.x > 0.0 ? 0.70 : 0.82);   // light comes in at an angle
    // Lit through the window, so the room darkens toward the back.
    float lit = mix(1.0, 0.45, hit.z / depth);
    // Some rooms have their blinds down.
    float blind = step(0.82, h);
    return mix(col * lit * 0.8, vec3(0.78, 0.72, 0.60) * 0.6, blind);
}

// A skyscraper's wall: slim fins in the wall's own finish running up all of it, and between them a
// curtain wall of tinted glass, a storey to a pane, its spandrels glass too (opaque, darker), in
// metal frames. Every twelfth pair of storeys, from a place of the tower's own, is one double storey
// of Gothic lancets. Each tower's glass has its own tint and its frames their own metal, from its
// seed. LOD0 and 1 have real fins standing in front; the uvs put the painted ones exactly behind.
// On the flat LODs (`relief` over 0) the fins' flanks are drawn too, as wide as a view from this
// angle would show: without them every tower would turn darker where it changes LOD.
vec3 tower_strip(vec3 wall, vec2 uv, vec3 dir, float light, float flank_light, float seed, float relief,
                 out vec3 emit)
{
    float bay = u_tower[0].x;
    float hp  = 0.5 * u_tower[0].y;
    vec2  w   = max(1.4 * fwidth(uv), vec2(0.002, 0.002));

    float along = relief * dir.x / max(dir.z, 0.05);     // from the fins' plane to the glass
    float hides = min(abs(along), bay - 2.0 * hp);
    float ahead = dir.x > 0.0 ? uv.x + hp : hp - uv.x;   // the next fin along the view is at `bay`
    float flank = relief > 0.0 ? stripes(ahead, bay, bay - hides, bay, w.x) : 0.0;
    uv.x += along;

    // The ground storey is taller, with shopfronts. Near, those are modules (tools/ground_shapes.py) and this is
    // never drawn; far off it is what their LOD3 is: lit panes over a darker foot, and a signboard to every two
    // bays, their colours and lights (p15, p4 and the accents in tools/forma_shops.py).
    float pier = stripes(uv.x - along + hp, bay, 0.0, 2.0 * hp, w.x);
    if (uv.y < u_tower[0].w) {
        float v = uv.y, storey = u_tower[0].w;
        float coarse = smoothstep(0.2, 0.9, w.x / (2.0 * bay));
        float one    = floor(uv.x / (2.0 * bay));
        float h1     = mix(hash12(vec2(one, seed * 83.0)), 0.5, coarse);
        float h2     = mix(hash12(vec2(one, seed * 47.0 + 9.0)), 0.5, coarse);
        float board  = stripes(v, storey, 4.5, 5.7, w.y) * (1.0 - stripes(uv.x - along, 2.0 * bay, 0.0, 0.6, w.x)
                                                                - stripes(uv.x - along, 2.0 * bay, 2.0 * bay - 0.6, 2.0 * bay, w.x));
        float open_  = stripes(v, storey, 0.0, u_tower[1].w + 0.6, w.y);
        vec3  pane   = mix(vec3(0.44, 0.33, 0.23), vec3(0.90, 0.80, 0.62) * (0.8 + 0.4 * h2), stripes(v, storey, 1.5, storey, w.y));
        vec3  sign_  = mix(vec3(0.52, 0.10, 0.07), vec3(0.06, 0.20, 0.27), h1) * (0.6 + 0.8 * h2);
        float lit    = open_ * (1.0 - pier) * (1.0 - flank);
        vec3  front  = mix(wall * light, mix(pane * (light + 0.9), wall * flank_light, flank), open_ * (1.0 - pier));
        emit = pane * vec3(1.05, 0.88, 0.66) * lit * (1.0 - board);
        return mix(front, sign_ * light, board);
    }
    float storey = u_tower[0].z;
    vec2  sh     = u_tower[1].xy;
    float v      = uv.y - u_tower[0].w;

    float window = stripes(v, storey, sh.x, sh.y, w.y);
    // Frames: jambs and a mullion, sill and head rails, a transom over the shopfronts.
    float bars = stripes(uv.x - hp, bay, 0.0, 0.06, w.x) + stripes(uv.x + hp, bay, bay - 0.06, bay, w.x)
               + stripes(uv.x, bay, 0.5 * bay - 0.03, 0.5 * bay + 0.03, w.x);
    float rails = stripes(v, storey, sh.x, sh.x + 0.06, w.y) + stripes(v, storey, sh.y - 0.06, sh.y, w.y);

    // The lancets: a double storey, each bay one pointed (equilateral) arch on a centre mullion.
    float k     = floor(v / storey);
    float band  = mod(k + floor(fract(seed * 7.13) * 12.0), 12.0);
    float fine  = 1.0 - smoothstep(0.15, 0.6, max(w.x, w.y));   // fades to the plain grid far off
    if (band > 9.5 && fine > 0.0) {
        float vb  = v - (k - (band - 10.0)) * storey;          // up from the double storey's floor
        float x   = uv.x - bay * floor(uv.x / bay) - 0.5 * bay; // from the bay's middle
        float hw  = 0.5 * bay - hp - 0.2;
        float top = storey + sh.y;
        float spring = top - 1.732 * hw;
        float r   = length(vec2(abs(x) + hw, max(vb - spring, 0.0)));
        float in_ = min(min(hw - abs(x), 2.0 * hw - r), vb - sh.x);
        float lan = smoothstep(-w.x, w.x, in_);
        float tracery = (1.0 - smoothstep(0.05, 0.05 + w.x, abs(x))) * step(sh.x, vb)
                      + (1.0 - smoothstep(0.07, 0.07 + w.x, abs(in_))) * step(sh.x, vb);
        window = mix(window, lan, fine);
        bars   = mix(bars, tracery * lan + (1.0 - smoothstep(0.07, 0.07 + w.x, abs(in_))), fine);
        rails  = mix(rails, 0.0, fine);
    }
    float frame = clamp(bars + rails, 0.0, 1.0);

    // The glass's tint and the frames' metal, the tower's own.
    float g = fract(seed * 13.7 + 0.31);
    vec3 tint = g < 0.30 ? vec3(0.13, 0.21, 0.24)       // sea green
              : g < 0.55 ? vec3(0.17, 0.19, 0.23)       // grey
              : g < 0.78 ? vec3(0.23, 0.19, 0.14)       // bronze
                         : vec3(0.10, 0.14, 0.22);      // deep blue
    vec3 metal = (fract(seed * 5.3) < 0.6 ? vec3(0.50, 0.52, 0.53) : vec3(0.30, 0.24, 0.17)) * light;

    vec2  cell  = floor(vec2(uv.x / bay, v / storey + 8.0));
    float tone  = mix(hash12(cell + seed * 61.0), 0.5, smoothstep(0.2, 0.9, max(w.x / bay, w.y / storey)));
    vec3  glass = tint * (0.80 + 0.4 * tone) * (0.45 + 0.55 * light);
    if (relief <= 0.0 && band <= 9.5) {
        // Near: the rooms show a little through the tint.
        vec3 inside = room(vec2(uv.x, v + 8.0 * storey), dir, seed, vec2(bay, storey))
                    * (0.55 + 0.4 * light) * 0.45;
        glass = mix(glass + inside * 0.6, glass, smoothstep(0.04, 0.16, max(w.x, w.y)));
    }
    // Reflective: the far side's haze, and the bright column when the view looks up the wall.
    float fres = 0.18 + 0.82 * pow(1.0 - clamp(dir.z, 0.0, 1.0), 4.0);
    vec3  sky  = mix(u_fogColor.rgb * 0.85, vec3(0.75, 0.74, 0.70) * light, clamp(dir.y, 0.0, 1.0));
    glass = mix(glass, sky, 0.7 * fres);

    // Spandrels: the same glass, opaque and darker, so the wall reads as one sheet.
    vec3 spandrel = mix(tint * 0.55 * light, sky * 0.6, 0.6 * fres);
    vec3 between  = mix(spandrel, mix(glass, metal, frame), window);
    // At night: offices lit here and there.
    float far = smoothstep(0.2, 0.9, max(w.x / bay, w.y / storey));
    emit = window_glow(cell, seed, far)
         * window * (1.0 - frame) * (1.0 - flank) * (1.0 - pier);
    return mix(mix(between, wall * flank_light, flank), wall * light, pier);
}

// The old city's street fronts far off, where the modules that fill them (tools/front_shapes.py) are no longer drawn: shops
// and offices as lit panes between painted pilasters under a signboard, and now and then a stone front with one
// window. uv.x runs from the middle of a pier, a bay (u_facade.x) to a front. `wall` is the wall's own colour.
#define FRONT_UV 5000.0
vec3 street_front(vec3 wall, vec2 uv, float seed, out vec3 emit)
{
    float bay = u_facade.x;
    vec2  w   = max(1.4 * fwidth(uv), vec2(0.002, 0.002));
    float coarse = smoothstep(0.2, 0.9, w.x / bay);
    float one  = floor(uv.x / bay);
    float h1   = mix(hash12(vec2(one, seed * 83.0)), 0.5, coarse);
    float h2   = mix(hash12(vec2(one, seed * 47.0 + 9.0)), 0.5, coarse);
    float home = mix(step(0.66, hash12(vec2(one, seed * 29.0 + 3.0))), 0.34, coarse);
    float top  = 100.0;     // a period that never comes round
    vec3  paint = mix(vec3(0.42, 0.10, 0.08), vec3(0.07, 0.18, 0.24), h1) * (0.6 + 0.8 * h2);
    float open_ = stripes(uv.x, bay, 0.4, bay - 0.4, w.x) * stripes(uv.y, top, 0.0, 4.05, w.y);
    float pane  = stripes(uv.x, bay, 0.5, bay - 0.5, w.x) * stripes(uv.y, top, 0.8, 3.22, w.y);
    vec3  lit   = vec3(0.90, 0.80, 0.62) * (0.7 + 0.4 * h2);
    vec3  shop  = mix(paint, lit, pane);
    float hole  = stripes(uv.x, bay, 0.5 * bay - 0.8, 0.5 * bay + 0.8, w.x) * stripes(uv.y, top, 0.95, 3.15, w.y);
    vec3  flat_ = mix(vec3(1.06, 1.02, 0.92), lit * 0.8, hole);
    emit = vec3(0.95, 0.78, 0.55) * open_ * mix(pane, hole * 0.6, home);
    return mix(wall, mix(shop, flat_, home), open_);
}

void main()
{
    vec3  n    = normalize(v_normal);
    vec3  up   = normalize(v_up);
    vec3  t    = normalize(v_tangent.xyz);
    float mat  = v_tangent.w;   // world::BuildingMaterial, or for walls minus their finish
    vec2  uv   = v_texcoord0;
    bool  front = uv.x > 0.5 * FRONT_UV;
    if (front)
        uv.x -= FRONT_UV;
    float mode = u_material.y;
    vec3  view = normalize(v_relPos);   // camera to fragment

    // The scaffolds rise through the clouds, out of their shadow.
    float alt    = tree_altitude(v_relPos, u_cylinder);
    float shadow = min(texture2D(s_cloudShadow, v_shadowUv.xy).r * u_cloudShadow.x, 1.0) * (1.0 - smoothstep(1400.0, 1700.0, alt));
    float trees  = tree_shadow(v_shadowUv, alt);
    float light  = column_light_shaded(n, up, shadow, trees);
    vec3  lamp   = lamp_light(v_shadowUv, alt) + moving_light(v_shadowUv, alt, v_relPos, n);
    vec3  emit   = vec3(0.0, 0.0, 0.0);   // lit windows, at night
    vec3  own    = vec3(0.0, 0.0, 0.0);   // light of its own, day and night
    float aa     = max(length(fwidth(uv)), 1e-4);
    vec3  base   = v_color0.rgb;
    // Window glass seen from far off: the average of what the rooms show.
    vec3  glass  = vec3(0.17, 0.17, 0.18);
    vec3  col;
    // Close to, what the wall is made of. Here, before anything branches on the material (walls.sh).
    vec3  grain  = wall_detail(wall_layer(mat), uv, aa);

    if (mode > 3.5) {
        // Interior: plain plaster, lit like everything else. A factory's hall has a steel liner
        // instead, a slab floor, painted steelwork, and daylight in its windows.
        col = vec3(0.80, 0.77, 0.71) * light;
        if (mat > 5.5)
            col = vec3(0.86, 0.93, 0.96);
        else if (mat > 1.5)
            col = base * light;
        else if (mat > 0.5) {
            vec2 w = max(1.4 * fwidth(uv), vec2(0.002, 0.002));
            float joint = max(stripes(uv.x, 6.0, 0.0, 0.03, w.x), stripes(uv.y, 6.0, 0.0, 0.03, w.y));
            col = vec3(0.50, 0.50, 0.48) * (0.94 + 0.12 * tree_noise(uv * 0.8)) * (1.0 - 0.4 * joint) * light;
        } else if (mat < -3.5 && mat > -9.5) {
            col = steel(vec3(0.92, 0.94, 0.94), uv, step(dot(n, up), -0.6)) * light;
        }
    } else if (mode > 2.5) {
        // Glazing: the view ray in the wall's frame (x along, y up, z into the room).
        vec3 dir  = vec3(dot(view, t), dot(view, up), -dot(view, n));
        col = room(uv, dir, v_color0.a, u_facade.xx) * (0.6 + 0.4 * light);
        emit = window_glow(floor(uv / u_facade.xx), v_color0.a, 0.0);
        float fres = 0.04 + 0.96 * pow(1.0 - clamp(dir.z, 0.0, 1.0), 5.0);
        col = mix(col, u_fogColor.rgb * 0.8, 0.5 * fres);
    } else if (mat < -9.5) {
        vec3 dir = vec3(dot(view, t), dot(view, up), -dot(view, n));
        float flank = column_light_shaded(dir.x > 0.0 ? -t : t, up, shadow, trees);
        col = tower_strip(wall_finish(base, uv, aa, mat + 10.0) * grain, uv, dir, light, flank, v_color0.a,
                          mode > 0.5 ? u_tower[2].x : 0.0, emit);
    } else if (mat > 0.5) {
        // The LOD0 models' detail materials. Only ever drawn as masonry mode.
        if (mat < 1.5)      col = ashlar(base, uv, aa) * grain;
        else if (mat < 2.5) col = zinc(base, uv, aa) * grain;
        else                col = base;   // iron, painted casements
        col *= light;
        // What a room's own lamps light, or a neon tube: in a module set only, a building has its seed here.
        // At night the eye opens up to it, and it is warm beside the moonlight; a tube (1 and over) is as it is.
        own = base * (v_color0.a * u_material.w * step(2.5, mat))
            * mix(vec3(1.0, 1.0, 1.0), vec3(1.75, 1.5, 1.2), u_treeShadowMap.w * step(v_color0.a, 0.95));
        if (u_material.w > 0.5 && mat > 2.5 && v_color0.a > 1.95) {
            float seed = floor((v_color0.a - 2.0) * 1000.0 + 0.5);
            own = tube(base, uv, seed, base.r > base.g ? 0.0 : mod(seed, 4.0), -dot(view, n), u_material.x);
            col = vec3(0.0, 0.0, 0.0);
        }
        // A lit room is indoors, where the street lamps' pools (they have no walls) don't reach.
        if (own.r + own.g + own.b > 0.0)
            lamp = vec3(0.0, 0.0, 0.0);
        if (mat > 5.5)                    // a factory's windows
            col = mix(col, u_fogColor.rgb * 0.85, 0.15 + 0.5 * pow(1.0 - clamp(-dot(view, n), 0.0, 1.0), 5.0));
    } else if (mat < -3.5) {
        // Steel, and what the column's reflection adds where the sheet throws it at the eye.
        float up_facing = step(0.6, dot(n, up));
        // Walls get about half the light a roof does; paint them up, or the sheds look like coal.
        col = steel(base * mix(1.30, 1.0, up_facing), uv, up_facing) * grain * light;
        float gloss = pow(clamp(dot(reflect(view, n), up), 0.0, 1.0), 14.0);
        col += vec3(0.16, 0.16, 0.16) * gloss * light;
    } else {
        col = wall_finish(base, uv, aa, mat) * grain;
        // Walls only: roofs and slabs carry plan uvs, not facade uvs.
        bool wall = abs(dot(n, up)) < 0.5;
        if (wall && u_material.w < 0.5)
            col *= splash(uv, aa);
        if (front) {
            col = street_front(col, uv, v_color0.a, emit);
        } else if (mode > 0.5 && wall) {
            float hole = window_mask(uv, aa);
            if (mode < 1.5) {
                // Parallax: a fragment inside an opening sees glass if its ray is
                // still inside the opening at the recess depth, otherwise the reveal.
                float vn   = max(-dot(view, n), 0.05);
                vec2  off  = vec2(dot(view, t), dot(view, up)) * (u_material.z / vn);
                float back = window_mask(uv + off, aa);
                col = mix(col, mix(col * 0.62, glass, back), hole);
            } else {
                col = mix(col, glass, hole);
            }
            float bay = u_facade.x;
            emit = window_glow(floor(uv / bay), v_color0.a, smoothstep(0.08 * bay, 0.3 * bay, aa)) * hole;
        }
        col *= light;
    }

    // The lamps' light on what col has the column's on: col is the surface's colour times `light`.
    col *= u_lightColor.rgb + lamp * 0.75 / max(light, 0.25);
    col += emit * u_treeShadowMap.w + own;
    gl_FragColor = vec4(haze(col, v_relPos), 1.0);
}
