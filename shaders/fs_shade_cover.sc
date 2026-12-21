$input v_texcoord0

#include <bgfx_shader.sh>

// As fs_tree_shadow: r the shade (blended max), a the underside's altitude (blended min).
void main()
{
    gl_FragColor = vec4(v_texcoord0.x, 0.0, 0.0, clamp(v_texcoord0.y, 0.0, 1.0));
}
