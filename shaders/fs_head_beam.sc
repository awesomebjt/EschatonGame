$input v_color0

#include <bgfx_shader.sh>

// One lamp's light on the ground at (side, ahead) m from it: a soft wedge, brightest a few metres out where a
// dipped beam meets the road.
float beam(vec2 p)
{
    float ahead = max(p.y, 0.05);
    float a     = p.x / (ahead + 1.2);
    float wedge = exp(-a * a * 9.0);
    return wedge * smoothstep(0.0, 3.5, p.y) * (1.0 - smoothstep(14.0, 32.0, p.y)) / (1.0 + p.y * p.y * (1.0 / 110.0));
}

// r: the light; a: the road's altitude, (m + 2) / 16, which tree_shadow.sh's head_light compares heights with.
void main()
{
    float l = 0.5 * (beam(v_color0.xy - vec2(0.68, 0.0)) + beam(v_color0.xy + vec2(0.68, 0.0)));
    if (l < 0.004)
        discard;
    gl_FragColor = vec4(l, 0.0, 0.0, (v_color0.z + 2.0) * (1.0 / 16.0));
}
