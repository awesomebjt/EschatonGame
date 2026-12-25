// Tree crowns' shade, cast straight down: the column is overhead everywhere on
// the floor, so a crown shades what is directly below it. Bridge decks do the same,
// in the near window only. Shared by every lit fragment shader that stands on the
// floor (terrain, buildings, bridges, trees).
//
// Two maps, both in map space (see render/tree_renderer.h):
//   near  a window around the camera, re-rendered as it moves: r is the fraction
//         of the column's light the crowns stop, a the altitude of the lowest crown
//         surface above (/ u_treeShadowMap.z metres), so only what is below a crown
//         is in its shade (the crown's own leaves are not).
//   far   coverage over the whole floor at a few metres a texel, splatted from the
//         trees' positions, for whatever is beyond the window and near the ground:
//         r the shade, g the ground's height there (the trees' feet; / 64 m, as
//         k_far_ground in tree_renderer.cpp), so it follows the hills.
// The same two maps carry the street lamps' light (lamp_light, below): the window's g and b, the far
// map's b.
//
// v_shadowUv.xy is the cloud map's uv (the far map is that plus an offset), .zw
// the near window's.

#include "cylinder.sh"      // u_cylinder

uniform vec4 u_treeShadow;      // xy: camera's uv in the near window, z: uv per metre, w: strength (0 = no trees)
uniform vec4 u_treeShadowFar;   // xy: far uv minus cloud uv, z: near fade start, w: near fade end (m from the camera)
uniform vec4 u_treeShadowMap;   // xy: map width and length (m), z: metres per unit of the near map's a,
                                // w: the street lamps' strength (LightParams::lamps, 0 by day)
SAMPLER2D(s_treeShadow, 1);
SAMPLER2D(s_treeShadowFar, 2);

float tree_hash(vec2 p)
{
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float tree_noise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(tree_hash(i), tree_hash(i + vec2(1.0, 0.0)), f.x),
               mix(tree_hash(i + vec2(0.0, 1.0)), tree_hash(i + vec2(1.0, 1.0)), f.x), f.y);
}

// Altitude above the floor of a fragment at render-space offset p from the eye
// (the axis is at (0, R - camera altitude) in render x, y). Needs u_cylinder.
float tree_altitude(vec3 p, vec4 cyl)
{
    return cyl.x - length(vec2(p.x, cyl.x - cyl.y - p.y));
}

// Fraction of the column's light stopped by crowns above a fragment.
float tree_shadow(vec4 uv, float alt)
{
    if (u_treeShadow.w <= 0.0)
        return 0.0;
    vec2  rel  = (uv.zw - u_treeShadow.xy) / u_treeShadow.z;   // map metres from the camera
    float near = 1.0 - smoothstep(u_treeShadowFar.z, u_treeShadowFar.w, length(rel));
    vec2  far_uv = uv.xy + u_treeShadowFar.xy;

    vec4  s = texture2D(s_treeShadow, uv.zw);
    float under = s.a * u_treeShadowMap.z;
    float s_near = s.r * smoothstep(under + 0.3, under - 1.0, alt);
    // Sun flecks: light through the gaps between leaves, fixed to the ground. A bridge
    // has none; it stops more of the light than any crown (k_deck_shade).
    vec2  m = far_uv * u_treeShadowMap.xy;
    float flecks = 0.72 + 0.28 * tree_noise(m * 0.9) + 0.12 * tree_noise(m * 2.3) - 0.06;
    s_near *= mix(flecks, 1.0, smoothstep(0.92, 0.95, s.r));

    // r: shade; g: the ground under the trees there / k_far_ground (the hills), so the
    // far shade falls on what is near the ground rather than near the floor's level.
    vec2  far = texture2D(s_treeShadowFar, far_uv).rg;
    float s_far = far.r * (1.0 - smoothstep(4.0, 10.0, alt - far.g * 64.0));
    return clamp(mix(s_far, s_near, near), 0.0, 1.0) * u_treeShadow.w;
}

// The street lamps' light (TreeRenderer::lamps) on a fragment `alt` m over the floor: colour times
// strength, added to the column's (0 by day). Near the camera each lamp's own pool, from the window: g
// how bright, b the lantern's altitude, so walls are lit up to a little over it and roofs aren't.
// Beyond, the far map's average over 8 m, on whatever is within a storey or two of the ground.
#define LAMP_RGB vec3(1.0, 0.72, 0.42)
#define LAMP_LEVEL 1.15
vec3 lamp_light(vec4 uv, float alt)
{
    if (u_treeShadowMap.w <= 0.0)
        return vec3(0.0, 0.0, 0.0);
    vec2  rel    = (uv.zw - u_treeShadow.xy) / u_treeShadow.z;
    float near   = 1.0 - smoothstep(u_treeShadowFar.z, u_treeShadowFar.w, length(rel));
    vec4  s      = texture2D(s_treeShadow, uv.zw);
    float top    = s.b * u_treeShadowMap.z;
    float l_near = s.g * (1.0 - smoothstep(top + 1.0, top + 7.0, alt));
    vec3  far    = texture2D(s_treeShadowFar, uv.xy + u_treeShadowFar.xy).rgb;
    float l_far  = far.b * (1.0 - smoothstep(8.0, 20.0, alt - far.g * 64.0));
    return LAMP_RGB * (LAMP_LEVEL * mix(l_far, l_near, near) * u_treeShadowMap.w);
}

// The headlights of the cars nearby (render::HeadLights): r how bright, a the road's altitude. They light what
// stands up to the height of a car's bonnet over the road, and the road itself.
SAMPLER2D(s_headLight, 9);
uniform vec4 u_headLight;   // xy: the camera's uv in the map, z: uv per map metre, w: how bright (0: none)
vec3 head_light(vec4 uv, float alt)
{
    if (u_headLight.w <= 0.0)
        return vec3(0.0, 0.0, 0.0);
    vec2 rel = (uv.zw - u_treeShadow.xy) / u_treeShadow.z;
    vec4 s   = texture2D(s_headLight, u_headLight.xy + rel * u_headLight.z);
    float h  = alt - (s.a * 16.0 - 2.0);
    float l  = s.r * smoothstep(-0.9, -0.3, h) * (1.0 - smoothstep(0.8, 1.9, h)) * (1.0 - smoothstep(640.0, 780.0, length(rel)));
    return vec3(0.93, 0.97, 1.0) * (l * u_headLight.w);
}

// The landing lights of the aircraft nearby (render::CraftSpot): one lamp in the nose, a wide soft cone
// aimed down ahead of it. A pad's deck keeps it off whatever is under it.
#define CRAFT_SPOTS 3
uniform vec4 u_craftSpot[9];    // three each: xyz where it is, render space, w how far it reaches (m);
                                // xyz the way it points, w its strength (0: none);
                                // xyz the middle of the pad it is near, w the deck's radius (0: near none)
vec3 craft_light(vec3 p, vec3 n)
{
    vec3 sum = vec3(0.0, 0.0, 0.0);
    for (int i = 0; i < CRAFT_SPOTS; ++i) {
        vec4 aim = u_craftSpot[i * 3 + 1];
        if (aim.w <= 0.0)
            continue;
        vec4  at   = u_craftSpot[i * 3];
        vec3  ray  = p - at.xyz;
        float d    = length(ray);
        if (d >= at.w)
            continue;
        vec3  dir  = ray / max(d, 0.01);
        float cone = smoothstep(0.55, 0.93, dot(dir, aim.xyz));
        float lit  = cone * clamp(dot(n, -dir) * 1.15, 0.0, 1.0) / (1.0 + d * d * (1.0 / 324.0));
        lit *= 1.0 - smoothstep(0.6 * at.w, at.w, d);
        vec4 pad = u_craftSpot[i * 3 + 2];
        if (pad.w > 0.0) {
            // Where the ray meets the deck's level, on its way down to something lower.
            vec3  over = vec3(normalize(vec2(-pad.x, u_cylinder.x - u_cylinder.y - pad.y)), 0.0);
            float h0   = dot(at.xyz - pad.xyz, over);
            float h1   = dot(p - pad.xyz, over);
            if (h0 > 0.0 && h1 < -0.5) {
                vec3 q = mix(at.xyz, p, h0 / (h0 - h1)) - pad.xyz;
                lit *= smoothstep(pad.w - 1.0, pad.w + 1.0, length(q));
            }
        }
        sum += vec3(1.0, 0.97, 0.90) * (lit * aim.w);
    }
    return sum;
}

// Both.
vec3 moving_light(vec4 uv, float alt, vec3 p, vec3 n)
{
    return head_light(uv, alt) + craft_light(p, n);
}
