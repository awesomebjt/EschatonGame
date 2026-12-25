$input v_color0, v_normal, v_up, v_relPos, v_shadowUv, v_tangent

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"
#include "tree_shadow.sh"

// Tree surfaces. v_color0: rgb colour; a < 0.5 bark, >= 0.5 foliage, with ambient
// occlusion in what is left (see tools/forma_trees.py). v_tangent.xyz is the
// tree-local position in metres, .w a per-tree seed.
uniform vec4 u_cloudShadow;   // x: shadow strength (0 = off)
uniform vec4 u_tree;          // x: bark (0 furrowed, 1 birch, 2 cherry, 3 smooth), y: 1 = ragged leaf edges
SAMPLER2D(s_cloudShadow, 0);

float hash13(vec3 p)
{
    p = fract(p * 0.1031);
    p += dot(p, p.zyx + 31.32);
    return fract((p.x + p.y) * p.z);
}

float vnoise(vec3 x)
{
    vec3 i = floor(x);
    vec3 f = fract(x);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(mix(hash13(i), hash13(i + vec3(1.0, 0.0, 0.0)), f.x),
                   mix(hash13(i + vec3(0.0, 1.0, 0.0)), hash13(i + vec3(1.0, 1.0, 0.0)), f.x), f.y),
               mix(mix(hash13(i + vec3(0.0, 0.0, 1.0)), hash13(i + vec3(1.0, 0.0, 1.0)), f.x),
                   mix(hash13(i + vec3(0.0, 1.0, 1.0)), hash13(i + vec3(1.0, 1.0, 1.0)), f.x), f.y), f.z);
}

vec3 bark(vec3 base, vec3 p, float style, float seed)
{
    if (style > 0.5 && style < 1.5) {
        // Birch: white, with dark horizontal lenticels, black patches and a dark foot.
        float dash  = vnoise(vec3(p.x * 2.2, p.y * 2.2, p.z * 11.0) + seed * 9.0);
        float blot  = vnoise(p * vec3(1.6, 1.6, 0.9) + 3.1);
        float dark  = max(step(0.78, dash) * 0.85, smoothstep(0.62, 0.7, blot) * 0.9);
        dark = max(dark, (1.0 - smoothstep(0.4, 1.6, p.z)) * smoothstep(0.35, 0.55, vnoise(p * 3.0)));
        return mix(base * (0.92 + 0.1 * vnoise(p * 6.0)), vec3(0.08, 0.08, 0.08), dark);
    }
    if (style > 1.5 && style < 2.5) {
        // Cherry: glossy, banded with pale horizontal lenticels.
        float band = smoothstep(0.82, 0.95, sin(p.z * 28.0 + 2.0 * vnoise(p * 2.0)) * 0.5 + 0.5);
        return mix(base * (0.85 + 0.25 * vnoise(p * 5.0)), base * 1.9 + 0.05, band * 0.55);
    }
    // Furrowed (oak, sugar maple) or smooth (Japanese maple): ridges along the stem.
    float k = style > 2.5 ? 0.35 : 1.0;
    float f = vnoise(vec3(p.x * 6.0, p.y * 6.0, p.z * 0.9) + seed * 5.0);
    float ridge = 1.0 - abs(2.0 * f - 1.0);
    return base * (1.0 - k * 0.32 + k * 0.5 * ridge * ridge) * (0.9 + 0.2 * vnoise(p * 9.0));
}

void main()
{
    vec3  n    = normalize(v_normal);
    vec3  up   = normalize(v_up);
    float a    = v_color0.a;
    float leaf = step(0.5, a);
    float ao   = leaf > 0.5 ? (a - 0.5) * 2.0 : a * 2.0;
    vec3  p    = v_tangent.xyz;
    float seed = v_tangent.w;
    vec3  col  = v_color0.rgb;
    vec3  view = normalize(v_relPos);

    if (leaf > 0.5) {
        float n1 = vnoise(p * 3.2 + seed * 13.0);
        float n2 = vnoise(p * 1.1 + 7.3);
        // Leaf-sized speckle, darker hollows between the larger sprays, and a little
        // per-tree variation in tone.
        col *= (0.74 + 0.34 * n1 + 0.2 * (n2 - 0.5)) * (0.9 + 0.2 * seed);
        // Near trees get ragged outlines: holes where the crown turns away.
        float edge = 1.0 - abs(dot(n, view));
        if (u_tree.y > 0.5 && n1 < 0.75 * edge * edge * edge - 0.05)
            discard;
        n = normalize(n + (vec3(n1, n2, vnoise(p * 3.2 + 4.7)) - 0.5) * 0.7);
    } else {
        col = bark(col, p, u_tree.x, seed);
    }

    float shadow = min(texture2D(s_cloudShadow, v_shadowUv.xy).r * u_cloudShadow.x, 1.0);
    float trees  = tree_shadow(v_shadowUv, tree_altitude(v_relPos, u_cylinder));
    float light  = column_light_shaded(n, up, shadow, trees) * (0.3 + 0.7 * ao);
    // Leaves are thin: the column shows through the crown's underside a little.
    light += leaf * 0.1 * max(-dot(n, up), 0.0) * (1.0 - trees) * (1.0 - shadow);
    col *= light * u_lightColor.rgb + lamp_light(v_shadowUv, tree_altitude(v_relPos, u_cylinder)) + moving_light(v_shadowUv, tree_altitude(v_relPos, u_cylinder), v_relPos, n);

    gl_FragColor = vec4(haze(col, v_relPos), 1.0);
}
