$input a_position, a_texcoord0, a_color0
$output v_texcoord0, v_color0, v_relPos

#include <bgfx_shader.sh>

// What the tablet's screen shows (render/tablet_renderer.h), in the tablet's own metres.
void main()
{
    v_texcoord0 = a_texcoord0;
    v_color0    = a_color0;
    v_relPos    = a_position;
    gl_Position = mul(u_modelViewProj, vec4(a_position, 1.0));
}
