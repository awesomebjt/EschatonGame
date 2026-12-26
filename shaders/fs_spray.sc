$input v_texcoord0, v_color0, v_relPos, v_shadowUv

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"
#include "tree_shadow.sh"

void main()
{
    float r2 = dot(v_texcoord0, v_texcoord0);
    if (r2 >= 1.0)
        discard;
    // A burst of drops: one to a cell, of its own size and place, or none; far off, the mist they come to.
    vec2  q    = v_texcoord0 * 2.6 + v_color0.y * vec2(37.0, 71.0);
    vec2  cell = floor(q);
    vec3  h    = fract(sin(vec3(dot(cell, vec2(127.1, 311.7)), dot(cell, vec2(269.5, 183.3)), dot(cell, vec2(419.2, 371.9)))) * 43758.5);
    float size = 0.10 + 0.24 * h.z * h.z;
    float drop = 1.0 - smoothstep(0.55 * size, size, length(q - cell - 0.35 - 0.3 * h.xy));
    float fine = 1.0 - smoothstep(0.12, 0.45, max(length(dFdx(q)), length(dFdy(q))));
    float near = smoothstep(0.25, 0.9, length(v_relPos));      // none in the eye
    float body = v_color0.x * near * mix(0.55 * (1.0 - smoothstep(0.1, 1.0, sqrt(r2))), drop * (1.0 - smoothstep(0.7, 1.0, r2)), fine);
    vec3  lit  = 0.85 * u_lightColor.rgb + lamp_light(v_shadowUv, 0.0);
    gl_FragColor = vec4(haze(vec3(0.86, 0.90, 0.92) * lit, v_relPos) * body, body);
}
