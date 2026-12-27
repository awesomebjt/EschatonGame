$input v_color0, v_normal, v_up, v_relPos, v_shadowUv, v_tangent

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"
#include "tree_shadow.sh"

// Thrown things, in two colours so that their spin shows. v_up: the second colour, v_color0.a: the pattern.
void main()
{
    vec3  n    = normalize(v_normal);
    // Straight up, from where this is: the axis is at (0, R - altitude) in render space.
    vec3  up   = normalize(vec3(-v_relPos.x, u_cylinder.x - u_cylinder.y - v_relPos.y, 0.0));
    vec3  q    = normalize(v_tangent.xyz);
    float kind = floor(v_color0.a + 0.5);
    float two  = 0.0;
    float w    = max(length(fwidth(q)), 0.002);
    if (kind < 0.5) {
        two = tree_noise(q.xy * 3.1 + q.zx * 2.3 + 5.0);                               // stone, and crumpled paper
    } else if (kind < 1.5) {
        // A ball's seam: one line that winds round it.
        float a = atan2(q.y, q.x);
        two = 1.0 - smoothstep(0.045, 0.045 + w, abs(q.z - 0.45 * cos(2.0 * a)));
    } else if (kind < 2.5) {
        two = smoothstep(-w, w, sin(3.0 * atan2(q.y, q.x)) * length(q.xy));            // a beach ball's six panels
    } else if (kind < 3.5) {
        two = smoothstep(-w, w, q.z);                                                  // halves
    } else if (kind > 4.5) {
        // A pouch's label, with a line across it, and what closes it.
        float band = smoothstep(0.62, 0.62 - w, abs(q.z + 0.06));
        two = kind < 5.5 ? max(band * (1.0 - step(abs(q.z - 0.22), 0.05)), step(0.9, q.z)) : band * (1.0 - step(abs(q.x), 0.10) * 0.8);
    } else {
        two = 1.0 - smoothstep(-0.96, -0.90, q.z);                                     // a balloon's knot
    }
    vec3 base = mix(v_color0.rgb, v_up, two);
    vec3 col  = base * (column_light(n, up, 0.0) * u_lightColor.rgb
                        + lamp_light(v_shadowUv, tree_altitude(v_relPos, u_cylinder)) + moving_light(v_shadowUv, tree_altitude(v_relPos, u_cylinder), v_relPos, n));
    gl_FragColor = vec4(haze(col, v_relPos), 1.0);
}
