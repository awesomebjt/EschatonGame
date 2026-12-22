$input v_color0, v_normal, v_relPos

#include <bgfx_shader.sh>

uniform vec4 u_held;        // xyz: toward the axis, where the column's light comes from, in eye space
uniform vec4 u_lightColor;  // the column's colour times its strength

// Lit as the floor is: from overhead, with the air's light all round. The screen (alpha 0.5) is
// dark glass that shows the column as a sheen.
void main()
{
    vec3  n     = normalize(v_normal);
    vec3  l     = normalize(u_held.xyz);
    float wrap  = 0.5 + 0.5 * dot(n, l);
    vec3  lit   = v_color0.rgb * (0.30 + 0.75 * wrap * wrap);
    if (v_color0.a < 0.75) {
        vec3  r     = reflect(normalize(v_relPos), n);
        float sheen = pow(max(dot(r, l), 0.0), 6.0);
        lit += vec3_splat(0.10 * sheen + 0.012);
    }
    // At night the eye adapts: never quite dark in one's own hands.
    vec3 light = max(u_lightColor.rgb, vec3_splat(0.35));
    gl_FragColor = vec4(lit * light, 1.0);
}
