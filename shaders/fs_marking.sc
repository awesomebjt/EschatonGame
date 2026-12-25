$input v_up, v_relPos, v_shadowUv, v_texcoord0, v_tangent

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"
#include "tree_shadow.sh"

// Road paint and manhole covers, blended over the asphalt. Every pattern is the share of the pixel it
// covers, so thin lines fade with distance instead of breaking up.
uniform vec4 u_marking;       // w: how far markings are drawn
uniform vec4 u_cloudShadow;   // x: shadow strength (0 = off)
SAMPLER2D(s_cloudShadow, 0);

// The share of the w metres round x that lies in [a, b].
float covered(float x, float a, float b, float w)
{
    return clamp((min(x + 0.5 * w, b) - max(x - 0.5 * w, a)) / w, 0.0, 1.0);
}

// The same for [a, b) repeated every `period`.
float stripes(float x, float period, float a, float b, float w)
{
    vec2 e    = x + vec2(-0.5, 0.5) * w;
    vec2 k    = floor(e / period);
    vec2 area = k * (b - a) + clamp(e - k * period - a, 0.0, b - a);
    return (area.y - area.x) / w;
}

void main()
{
    vec2  p    = v_texcoord0;
    vec2  size = v_tangent.xy;
    float kind = floor(v_tangent.z + 0.5);
    float seed = v_tangent.w;
    vec2  w    = max(vec2(length(vec2(dFdx(p.x), dFdy(p.x))), length(vec2(dFdx(p.y), dFdy(p.y)))), vec2(0.001, 0.001));
    float dist = length(v_relPos);

    vec3  col   = vec3(0.80, 0.80, 0.77);
    float cover;
    if (kind > 3.5) {
        // A cast-iron cover: a frame, a gap, and a plate with raised studs in rings.
        vec2  q  = p - 0.5 * size;
        float r  = length(q);
        float a  = max(w.x, w.y);
        float R  = 0.5 * size.x;
        cover    = 1.0 - smoothstep(R - a, R + a, r);
        if (cover <= 0.0)
            discard;
        float near  = 1.0 - smoothstep(0.012, 0.05, a);
        float gap   = 1.0 - smoothstep(0.006, 0.006 + a, abs(r - (R - 0.05)));
        float ring  = floor(r / 0.055);
        float turn  = atan2(q.y, q.x) / 6.2831853 + 0.5;
        float studs = max(floor(ring * 5.0), 1.0);
        vec2  cell  = vec2((fract(turn * studs) - 0.5) * 6.2831853 * r / studs, r - (ring + 0.5) * 0.055);
        float stud  = (1.0 - smoothstep(0.012, 0.012 + a, max(abs(cell.x), abs(cell.y)))) * step(r, R - 0.07);
        float shade = mix(1.0, (0.86 + 0.42 * stud) * (1.0 - 0.7 * gap), near);
        float rust  = tree_noise(q * 7.0 + seed * 91.0);
        col = mix(vec3(0.205, 0.20, 0.195), vec3(0.25, 0.19, 0.15), 0.5 * rust) * shade;
    } else {
        cover = covered(p.x, 0.0, size.x, w.x) * covered(p.y, 0.0, size.y, w.y);
        if (kind > 2.5) {
            // Bars half a metre wide, as many as fit, centred.
            float bars = floor(size.x + 0.5);
            float x    = p.x - 0.5 * (size.x - bars);
            cover = stripes(x, 1.0, 0.25, 0.75, w.x) * covered(x, 0.0, bars, w.x) * covered(p.y, 0.0, size.y, w.y);
        } else if (kind > 1.5) {
            col    = vec3(0.80, 0.56, 0.13);
            cover  = covered(p.x, 0.0, size.x, w.x)
                   * (covered(p.y, 0.0, 0.12, w.y) + covered(p.y, size.y - 0.12, size.y, w.y));
        } else if (kind > 0.5) {
            cover = stripes(p.x, 9.0, 0.0, 3.0, w.x) * covered(p.x, 0.0, size.x, w.x) * covered(p.y, 0.0, size.y, w.y);
        }
        if (cover <= 0.004)
            discard;
        // Worn by wheels: thin in patches, and specks of asphalt through it close to.
        vec2  q     = p + seed * 173.0;
        float a     = max(w.x, w.y);
        float patch_ = tree_noise(q * 0.9) * 0.6 + tree_noise(q * 3.7) * 0.4;
        float speck = tree_noise(q * 60.0) * 0.6 + tree_noise(q * 23.0) * 0.4;
        float wear  = 0.90 - 0.30 * smoothstep(0.45, 0.85, patch_);
        wear *= mix(0.95, 1.0 - 0.38 * smoothstep(0.58, 0.85, speck + 0.25 * (patch_ - 0.5)), 1.0 - smoothstep(0.01, 0.05, a));
        cover *= wear;
    }
    cover *= 1.0 - smoothstep(0.55 * u_marking.w, u_marking.w, dist);

    vec3  up     = normalize(v_up);
    float shadow = min(texture2D(s_cloudShadow, v_shadowUv.xy).r * u_cloudShadow.x, 1.0);
    float alt    = tree_altitude(v_relPos, u_cylinder);
    float light  = column_light_shaded(up, up, shadow, tree_shadow(v_shadowUv, alt));
    vec3  lit    = light * u_lightColor.rgb + lamp_light(v_shadowUv, alt) + moving_light(v_shadowUv, alt, v_relPos, up);
    gl_FragColor = vec4(haze(col * lit, v_relPos), cover);
}
