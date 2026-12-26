$input a_position, a_texcoord0, a_color0
$output v_texcoord0, v_color0, v_relPos

#include <bgfx_shader.sh>

// What is written on a board (render::SignRenderer), already in render space.
void main()
{
    v_texcoord0 = a_texcoord0;
    v_color0    = a_color0;
    v_relPos    = a_position;
    gl_Position = mul(u_viewProj, vec4(a_position, 1.0));
}
