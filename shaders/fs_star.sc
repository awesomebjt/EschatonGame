$input v_texcoord0, v_color0

#include <bgfx_shader.sh>

// A star's point, added to the sky behind it (vs_star).
void main()
{
    gl_FragColor = vec4(v_color0.rgb * exp(-dot(v_texcoord0, v_texcoord0)), 1.0);
}
