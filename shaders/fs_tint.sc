$input v_texcoord0

#include <bgfx_shader.sh>

uniform vec4 u_tint;   // rgb, and the strength at the screen's edges (straight alpha)

// Stronger toward the edges than in the middle, as blood in the eyes is seen: the centre keeps 45%.
void main()
{
    vec2  p = v_texcoord0 * vec2(1.0, 0.8);
    float r = clamp(dot(p, p) / 1.64, 0.0, 1.0);
    float a = u_tint.a * mix(0.45, 1.0, smoothstep(0.05, 0.9, r));
    gl_FragColor = vec4(u_tint.rgb, clamp(a, 0.0, 1.0));
}
