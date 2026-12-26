$input v_normal, v_up, v_relPos, v_shadowUv, v_texcoord0, v_tangent

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"
#include "tree_shadow.sh"
#include "grass.sh"
#include "water.sh"
#include "paving.sh"
#include "pool.sh"

// The bed of the river and the lakes near the camera, seen through the water or from in it: sand and gravel, weed in
// patches, the light in moving threads on it. Seen from above it sways with the ripples it is seen through.
uniform vec4 u_cloudShadow;
SAMPLER2D(s_cloudShadow, 0);
uniform vec4 u_waterBody;     // w: 1 with the eye under it
uniform vec4 u_pool;          // x: the surface's altitude, z: the eye's height over it

void main()
{
    vec3  up    = normalize(v_up);
    vec3  n     = normalize(v_normal);
    vec2  rel   = v_texcoord0;
    float depth = max(v_tangent.x, 0.0);
    vec2  flow  = v_tangent.yz;
    float dist  = length(v_relPos);
    vec2  dx    = dFdx(rel);
    vec2  dy    = dFdy(rel);
    float px    = max(length(dx), length(dy));
    float above = 1.0 - u_waterBody.w;

    float y_map  = u_cloudShadow.y + v_relPos.z;
    float floor_ = step(0.0, y_map) * step(y_map, u_cloudShadow.z);
    float shadow = min(texture2D(s_cloudShadow, v_shadowUv.xy).r * u_cloudShadow.x * floor_, 1.0);
    float trees  = tree_shadow(v_shadowUv, u_pool.x);
    float open   = (1.0 - shadow) * (1.0 - trees);

    if (above > 0.5 && dist < 120.0) {
        // Where the ray to it passed the surface, and how the ripples there bent it.
        vec2 cross_ = rel * (u_pool.z / max(u_pool.z + depth, 0.01));
        vec4 k = u_water[2];
        vec2 a = cross_ - flow * u_flow.x;
        vec2 b = cross_ - flow * u_flow.y + vec2(1.37, 4.11);
        vec2 s = 0.034 * mix(ripple_layer(u_water[0].xy + a * k.x, dx * k.x, dy * k.x).xy,
                             ripple_layer(u_water[0].xy + b * k.x, dx * k.x, dy * k.x).xy, u_flow.z)
               + 0.032 * ripple_layer(u_water[0].zw + cross_ * k.y, dx * k.y, dy * k.y).xy
               + wakes(cross_, px).xy;
        float slant = min(dist / max(u_pool.z + depth, 0.1), 5.0);
        rel += s * depth * (0.25 + 0.12 * slant);
    }

    // Sand, drawn into ripples across the current; gravel where it runs quick; weed.
    float slow  = ground_noise(rel, 20.0, px);
    float mid   = ground_noise(rel + vec2(3.1, 7.7), 4.0, px);
    float fine  = ground_noise(rel + vec2(1.3, 2.9), 1.0, px);
    vec3  sand  = mix(vec3(0.46, 0.41, 0.30), vec3(0.37, 0.35, 0.28), 0.5 + 0.5 * slow);
    float quick = smoothstep(0.35, 0.9, length(flow) + 0.25 * mid);
    float ridge = dot(rel, normalize(flow + vec2(0.02, 0.01))) * 9.0 + 2.6 * mid + 1.3 * fine;
    sand *= 1.0 + 0.10 * sin(ridge) * (1.0 - quick) * (1.0 - smoothstep(0.05, 0.22, px));
    float grain = 1.0 - smoothstep(0.03, 0.15, max(min(length(dx), length(dy)), px / 16.0));
    vec3  grit  = vec3(1.0, 1.0, 1.0);
    if (grain > 0.0) {
        vec4 lay = u_paving[0] * vec4(1.0, 1.0, 1.0, 1.0);
        grit += (0.5 + 1.2 * quick) * grain * (2.0 * texture2DGrad(s_asphalt, paving_uv(lay, rel), dx * lay.zw, dy * lay.zw).rgb - 1.0);
    }
    vec3  col   = mix(sand, vec3(0.36, 0.35, 0.32), quick * 0.7) * grit * (1.0 + 0.10 * mid + 0.08 * fine);
    float weed  = smoothstep(0.15, 0.6, mid + 0.6 * slow + 0.35 * fine) * smoothstep(0.7, 1.8, depth) * (1.0 - quick);
    col = mix(col, vec3(0.13, 0.19, 0.08) * (0.8 + 0.4 * grit.g), 0.75 * weed);

    // The surface's ripples gather the light into threads that wander over the bed.
    float threads = 0.0;
    float sharp   = 1.0 - smoothstep(0.04, 0.25, px);
    if (sharp > 0.0 && open > 0.02) {
        vec2 q  = u_poolAt.zw + v_texcoord0 * 0.25;
        vec2 gx = dx * 0.25;
        vec2 gy = dy * 0.25;
        vec2 c1 = texture2DGrad(s_ripples, q + vec2(0.021, 0.013) * u_flow.w, gx, gy).xy;
        vec2 c2 = texture2DGrad(s_ripples, q.yx + vec2(0.4, 0.1) + vec2(-0.017, 0.019) * u_flow.w, gx.yx, gy.yx).xy;
        float web = abs(c1.x + c2.y - 1.0) + 0.6 * abs(c1.y - c2.x);
        threads = pow(clamp(1.0 - 2.6 * web, 0.0, 1.0), 3.0) * sharp * open;
        threads = (threads - 0.12 * sharp * open) * smoothstep(0.05, 0.5, depth) * exp(-0.16 * depth);
    }

    float light = column_light_shaded(n, up, shadow, trees) * (1.0 + 1.5 * threads);
    vec3  lit   = light * u_lightColor.rgb * water_clear(0.45 * depth)
                + (lamp_light(v_shadowUv, u_pool.x) + moving_light(v_shadowUv, u_pool.x, v_relPos, n)) * water_clear(depth);
    col *= lit;
    // On its way up to an eye over the water, the red goes as well; the murk itself is fs_water's.
    if (above > 0.5)
        col *= water_clear(0.6 * depth);
    // Wet, so darker than dry sand.
    col *= mix(1.0, 0.72, smoothstep(-0.05, 0.10, v_tangent.x));
    gl_FragColor = vec4(haze_apply(col, haze_transmittance(v_relPos)), 1.0);
}
