$input v_normal, v_up, v_relPos, v_shadowUv, v_texcoord0, v_tangent

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"
#include "tree_shadow.sh"
#include "grass.sh"
#include "water.sh"
#include "pool.sh"

// The water's surface near the camera, over its bed (fs_bed): what it mirrors, what one sees through it, less the
// deeper it is, foam where it laps at the edge and where things stir it. From below, the round window through which
// everything above is seen, and outside that the bed's dimness mirrored.
uniform vec4 u_cloudShadow;   // x: shadow strength (0 = off), y: camera map y, z: map length
SAMPLER2D(s_cloudShadow, 0);
uniform vec4 u_pool;          // x: the surface's altitude
uniform vec4 u_waterBody;     // rgb: the water's own colour, w: 1 with the eye under it

// Froth where there is `amount` of it, 0 .. 1: a sheet of small bubbles that opens into lace and then specks as it
// goes. at: map metres; px: metres a pixel.
float froth(vec2 at, float amount, float px)
{
    vec2  warp = vec2(tree_noise(at * 1.7), tree_noise(at * 1.7 + vec2(31.0, 17.0)));
    float lace = 1.0 - abs(2.0 * tree_noise(at * 2.6 + 1.6 * warp) - 1.0);
    float fine = 1.0 - abs(2.0 * tree_noise(at * 7.1 - 1.1 * warp) - 1.0);
    float bubble = mix(0.6 * tree_noise(at * 17.0) + 0.4 * tree_noise(at * 41.0 + warp), 0.5, smoothstep(0.015, 0.08, px));
    // Within arm's reach, the bubbles themselves.
    float close_ = 1.0 - smoothstep(0.002, 0.012, px);
    if (close_ > 0.0)
        bubble = mix(bubble, smoothstep(0.32, 0.68, 0.5 * tree_noise(at * 38.0 + warp) + 0.5 * tree_noise(at * 97.0)), close_);
    float v = mix(0.36 * lace + 0.30 * fine + 0.34 * bubble, 0.26 * lace + 0.26 * fine + 0.48 * bubble, close_);
    float edge = 0.95 - 0.8 * amount;
    return smoothstep(edge, edge + 0.22, v) * mix(0.55 + 0.45 * bubble, 0.25 + 0.75 * bubble, close_) * smoothstep(0.0, 0.15, amount);
}

void main()
{
    vec3  up    = normalize(v_up);
    vec2  rel   = v_texcoord0;
    vec2  dx    = dFdx(rel);
    vec2  dy    = dFdy(rel);
    float px    = max(length(dx), length(dy));
    float dist  = length(v_relPos);
    vec3  view  = v_relPos / dist;
    float depth = v_tangent.x;
    vec2  flow  = v_tangent.yz;

    float y_map  = u_cloudShadow.y + v_relPos.z;
    float floor_ = step(0.0, y_map) * step(y_map, u_cloudShadow.z);
    float shadow = min(texture2D(s_cloudShadow, v_shadowUv.xy).r * u_cloudShadow.x * floor_, 1.0);
    float trees  = tree_shadow(v_shadowUv, u_pool.x);
    float open   = (1.0 - shadow) * (1.0 - trees);
    vec3  lit    = column_light_shaded(up, up, shadow, trees) * u_lightColor.rgb + lamp_light(v_shadowUv, u_pool.x);
    vec2  at     = v_shadowUv.xy + u_treeShadowFar.xy;

    vec3  r     = flow_ripples(rel, dx, dy, flow, dist);
    vec4  wake  = wakes(rel, px);
    // Waves die out where there is no depth for them.
    r.xy = (r.xy + wake.xy) * smoothstep(-0.02, 0.35, depth);
    float rough = sqrt(r.z + 0.00035);
    vec3  n     = water_normal(r.xy, up);

    if (u_waterBody.w > 0.5) {
        // From below. Light bends away from the normal as it leaves, by 1.33, until it can't leave.
        vec3  nd  = -n;
        float c   = clamp(-dot(nd, view), 0.0, 1.0);
        float s2  = 1.77 * (1.0 - c * c);
        vec3  dim = u_waterBody.rgb * lit * 0.9;
        vec3  col = dim;
        float out_ = 1.0 - smoothstep(0.86, 1.0, s2);
        if (out_ > 0.0) {
            vec3 t = 1.33 * view + (1.33 * c - sqrt(max(1.0 - s2, 0.0))) * nd;
            t = normalize(t + up * max(0.02 - dot(t, up), 0.0));
            vec4 far = water_far(t, up, at, rough * 0.5, 0.01);
            vec3 sky = far.rgb + 0.75 * (1.0 - exp(-0.25 * far.a)) * open * u_lightColor.rgb;
            col = mix(dim, sky * vec3(0.80, 0.95, 0.93), out_);
        }
        col = mix(col, lit * 0.8, 0.7 * froth(u_ground[1].xy + rel, wake.z, px));
        gl_FragColor = vec4(haze_apply(col, haze_transmittance(v_relPos)), 1.0);
        return;
    }

    float nv      = clamp(-dot(n, view), 0.0, 1.0);
    float fresnel = water_fresnel(nv, rough);
    vec3  bounce  = reflect(view, n);
    float spread  = max(length(dFdx(bounce)), length(dFdy(bounce)));
    vec3  m       = water_mirror_ray(view, n, up);
    vec4  far     = water_far(m, up, at, rough, spread);
    far.rgb += water_lamps(m, up, v_shadowUv);
    far = water_bank(far, view, m, up, rough);
    // Close to the eye the column's streak is a smooth ribbon, and at its full strength a white hole in the water.
    vec3  sky     = far.rgb + min(far.a, mix(9.0, 73.0, smoothstep(2.0, 25.0, dist))) * open * u_lightColor.rgb;

    // How far the light has to come through the water, bent toward the upright on its way in.
    float cosr  = sqrt(1.0 - (1.0 - nv * nv) / 1.77);
    float murk  = 1.0 - exp(-0.30 * max(depth, 0.0) / cosr);
    murk = mix(murk, 1.0, smoothstep(170.0, 420.0, dist));
    vec3  body  = u_waterBody.rgb * lit;

    // Foam: a thread of it along the edge, coming and going, and what the wakes leave.
    float lap   = 0.10 + 0.05 * sin(u_flow.w * 0.9 + 5.0 * r.x + 0.35 * (rel.x + rel.y));
    float edge  = (1.0 - smoothstep(0.3 * lap, lap + px * 0.1, depth)) * 0.62 * (1.0 - smoothstep(60.0, 160.0, dist));
    float foam  = max(edge, wake.z);
    if (foam > 0.01)
        foam = froth(u_ground[1].xy + rel - 0.2 * wake.xy, foam, max(min(length(dx), length(dy)), px * 0.15));

    // Laid over the bed: what it covers of it, and what it adds.
    float cover = 1.0 - (1.0 - fresnel) * (1.0 - murk);
    vec3  add   = fresnel * sky + (1.0 - fresnel) * murk * body;
    add   = mix(add, lit * vec3(0.86, 0.90, 0.90), foam * 0.8);
    cover = mix(cover, 1.0, foam * 0.8);
    // At its very edge it is a film with nothing to see.
    float film = smoothstep(-0.02, 0.05, depth);
    cover *= film;
    add   *= film;
    vec3 seen = haze_apply(add / max(cover, 1e-3), haze_transmittance(v_relPos));
    gl_FragColor = vec4(seen * cover, cover);
}
