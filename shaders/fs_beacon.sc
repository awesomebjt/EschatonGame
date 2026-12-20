$input v_texcoord0, v_color0

#include <bgfx_shader.sh>

// A monument's light: a bright core and a faint halo, added to what is behind it.
// v_texcoord0 spans the quad, k_reach core radii across (as vs_beacon).
#define k_reach 6.0

void main()
{
    float q = length(v_texcoord0) * k_reach;   // in core radii
    if (q >= k_reach) discard;
    float core = exp(-q * q);
    float halo = 0.2 * (1.0 / (1.0 + q * q) - 1.0 / (1.0 + k_reach * k_reach));
    gl_FragColor = vec4(v_color0.rgb * (core + halo), 1.0);
}
