$input v_color0, v_normal, v_up, v_relPos, v_texcoord0, v_tangent

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"

// The hubs at the apexes (render/hub_renderer.h). v_tangent.xyz is the place in the hub's frame
// (z along the axis from the apex inward; world/hub.h), v_up the normal there, .w the
// world::HubMaterial: 0 hull, 1 plate, 2 deck, 3 steel, 4 frame, 5 hatch, 6 lamp, 7 dark, 8 wood,
// 9 fabric, 10 paint, 11 accent, 12 screen, 13 plant, 14 glass (drawn in a blended pass of its own).
// In the drum, and its furniture, they are in its own frame, which turns about z: the lighting goes
// by the distance from the axis and along it, so that changes nothing.
uniform vec4 u_hubLight;    // x: 2R/π (so the floor's light is 1), y: the z where the column's light
                            // begins (its cap's far end), z: its radius, w: R
uniform vec4 u_hubShape[2]; // [0] inside is within x of the axis and short of z = y; z: the bulkhead's
                            // z, w: the steel wall's. [1] past the shell's end (z = y), where the
                            // hangar turns in the open, inside is within x: its floor, not its skin.
                            // The Heat Works': [0] the gallery, from x to y off the axis and z to w along
                            // it; [1] the garden's middle on the axis and its radius
uniform vec4 u_hubEnd;      // x: this hub's own lights, 1 on, near 0 off; y: 1 for the Heat Works

// The column's light on a face at p looking along n, both in the hub's frame, as a fraction of
// what the floor gets: a Lambertian tube (a line emitting like a cylinder's side) from where its cap
// ends. Capped where a face beside the cap sits almost against the light.
float column_at(vec3 p, vec3 n)
{
    float rho  = max(length(p.xy), 0.05);
    float nr   = dot(n.xy, p.xy) / rho;
    float dz   = u_hubLight.y - p.z;
    float d2   = rho * rho + dz * dz;
    float tube = (-nr * (1.5707963 - atan(dz / rho) - rho * dz / d2) / (2.0 * rho)
                  + n.z * rho / (2.0 * d2)) * u_hubLight.x;
    return clamp(tube, 0.0, 4.0);
}

// A lit screen's text: rows of glyphs of uneven length, fading to their average before a glyph nears a
// pixel. q: metres on the face, across and up.
float screen_text(vec2 q)
{
    vec2  s    = q * vec2(30.0, 24.0);
    vec2  cell = floor(s);
    float h    = fract(sin(dot(cell, vec2(12.9898, 78.233))) * 43758.5453);
    float run  = fract(sin(cell.y * 91.7 + floor(cell.x / 24.0) * 7.3) * 4375.85);
    float on   = step(h, 0.8) * step(fract(cell.x / 24.0), run);
    vec2  f    = fract(s);
    float g    = step(0.15, f.x) * step(f.x, 0.85) * step(0.3, f.y) * step(f.y, 0.8);
    float w    = max(fwidth(s.x), fwidth(s.y));
    return mix(on * g, 0.22, smoothstep(0.3, 0.8, w));
}

// Seams between plates of `size` metres, and a slight tint per plate, both fading to nothing before
// a plate nears a pixel. q: metres on the surface.
vec3 plates(vec3 base, vec2 q, vec2 size)
{
    vec2  w    = max(fwidth(q), vec2(1e-4, 1e-4));
    vec2  g    = abs(fract(q / size + 0.5) - 0.5) * size;
    vec2  seam = (1.0 - smoothstep(vec2(0.015, 0.015), vec2(0.015, 0.015) + w, g)) * clamp(0.03 / w, 0.0, 1.0);
    float fade = 1.0 - smoothstep(0.05, 0.25, max(w.x / size.x, w.y / size.y));
    vec2  cell = floor(q / size + 0.5);
    float tint = fract(sin(dot(cell, vec2(12.9898, 78.233))) * 43758.5453) - 0.5;
    return base * (1.0 + 0.10 * tint * fade) * (1.0 - 0.35 * max(seam.x, seam.y));
}

void main()
{
    vec3  n      = normalize(v_normal);
    vec3  hn     = normalize(v_up);
    vec3  p      = v_tangent.xyz;
    float mat    = v_tangent.w;
    vec3  base   = v_color0.rgb;
    vec3  view   = normalize(v_relPos);
    vec3  t      = haze_transmittance(v_relPos);
    float rho    = length(p.xy);
    float nr     = dot(hn.xy, p.xy) / max(rho, 0.05);
    bool  inside = rho < (p.z < u_hubShape[1].y ? u_hubShape[0].x : u_hubShape[1].x) && p.z < u_hubShape[0].y;
    vec3  lamps  = vec3(1.0, 0.96, 0.90);
    bool  works  = u_hubEnd.y > 0.5;
    if (works)
        inside = (rho > u_hubShape[0].x && rho < u_hubShape[0].y + 0.02 && p.z > u_hubShape[0].z && p.z < u_hubShape[0].w)
               || length(vec2(rho, p.z - u_hubShape[1].x)) < u_hubShape[1].y - 0.1 || (rho < 3.9 && p.z > 0.4);

    float own = u_hubEnd.x;
    if (mat > 13.5) {
        // Glass, seen from either side: a slight tint and the lit air it mirrors. Premultiplied.
        float fres = 0.04 + 0.96 * pow(1.0 - clamp(abs(dot(view, n)), 0.0, 1.0), 5.0);
        float a    = 0.10 + 0.75 * fres;
        vec3  env  = u_fogColor.rgb * 1.1;
        // The Heat Works' window mirrors only the dim tunnel, and nothing tints the dark behind it.
        if (works && rho < 6.5 && p.z < 1.0) {
            a   *= 0.35;
            env *= 0.10;
        }
        vec3  col  = mix(base * 0.25 * (inside ? lamps * own : u_lightColor.rgb), env, fres / a);
        gl_FragColor = vec4(haze_apply(col, t) * a, a);
        return;
    }
    if (abs(mat - 6.0) < 0.5) {             // lamps: lit panels, the same by day and night
        gl_FragColor = vec4(haze_apply(base * mix(0.15, 1.1, own), t), 1.0);
        return;
    }
    if (abs(mat - 12.0) < 0.5) {            // screens, lit by themselves
        float text = screen_text(v_texcoord0);
        gl_FragColor = vec4(haze_apply(base * own * (0.35 + 0.9 * text), t), 1.0);
        return;
    }

    // Plates: around and along on the curved walls, across on the flat ones.
    vec2 q = abs(hn.z) > 0.7 ? p.xy : vec2(atan2(p.y, p.x) * max(rho, 0.05), p.z);
    if (mat < 0.5)      base = plates(base, q, vec2(6.0, 3.0));
    else if (mat < 1.5) base = plates(base, q, vec2(2.5, 1.25));
    else if (mat < 2.5) base = plates(base, q, vec2(1.2, 1.2));
    else if (mat > 3.5 && mat < 4.5 && (rho < 6.5 || (rho > u_hubShape[1].x - 0.35 && p.z > u_hubShape[0].z))) {
        // The hatches' rims and the trap doors' borders: hazard stripes.
        float s = (rho < 6.5 ? p.x + p.y : q.x + q.y) / 0.5;
        float w = fwidth(s);
        float k = clamp(0.5 + (abs(fract(s) - 0.5) - 0.25) / max(w, 1e-4), 0.0, 1.0);
        base *= mix(0.5, mix(1.0, 0.12, k), clamp(0.4 / max(w, 1e-4), 0.0, 1.0));
    }

    vec3 light;
    if (inside) {
        // Under the hub's own lamps, plus what comes through the glass, the hangar's and the
        // bulkhead's beyond it: the column, and the lit habitat filling the view through the end.
        light = lamps * own * 0.9 * (0.55 + 0.45 * max(-nr, 0.0));
        float through = works ? (rho < 3.9 ? 0.0 : 0.6) : p.z > u_hubShape[0].z ? 0.7 : p.z > u_hubShape[0].w ? 0.3 : 0.0;
        light += u_lightColor.rgb * through * (0.93 * column_at(p, hn) + 0.15 * (0.6 + 0.4 * max(-nr, 0.0)));
    } else {
        // Outside: the column, and the lit floor and caps all round, which near the axis are in
        // every direction but along it. The cap round a hub is lit as the floor is (fs_endcap), so
        // this is more than the floor's own ambient, or the hub is a dark plug in a bright dome.
        light = u_lightColor.rgb * (0.93 * column_at(p, hn) + 0.62 * (0.8 + 0.2 * nr));
        // Among the Heat Works' stacks little of that comes in.
        if (works && p.z > 2.0 && p.z < 95.0) light *= mix(0.30, 1.0, smoothstep(18.0, 47.0, rho));
    }
    vec3 col = base * light;
    float edge = pow(1.0 - clamp(abs(dot(view, n)), 0.0, 1.0), 3.0);
    if (abs(mat - 3.0) < 0.5)               // steel: a dull sheen of what's around it
        col += u_fogColor.rgb * 0.15 * edge;
    else if (abs(mat - 7.0) < 0.5)          // the cap's dark metal: the lit air, and the light beside it
        col += (u_fogColor.rgb * 0.25 + u_lightColor.rgb * 0.12) * edge;
    gl_FragColor = vec4(haze_apply(col, t), 1.0);
}
