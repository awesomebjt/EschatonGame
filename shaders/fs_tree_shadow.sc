$input v_texcoord0

#include <bgfx_shader.sh>

// r: how much of the column this crown stops (blended max), a: the altitude of the
// surface (blended min, so the window keeps each texel's lowest crown surface).
uniform vec4 u_treeOpacity;   // x: the species' shade

void main()
{
    if (v_texcoord0.x < 0.5)
        discard;
    gl_FragColor = vec4(u_treeOpacity.x, 0.0, 0.0, clamp(v_texcoord0.y, 0.0, 1.0));
}
