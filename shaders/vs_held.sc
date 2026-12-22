$input a_position, a_normal, a_color0
$output v_color0, v_normal, v_relPos

#include <bgfx_shader.sh>

// Things the player holds (render/tablet_renderer.h), in eye space: the view is the identity.
void main()
{
    v_color0    = a_color0;
    v_normal    = mul(u_modelView, vec4(a_normal, 0.0)).xyz;
    v_relPos    = mul(u_modelView, vec4(a_position, 1.0)).xyz;
    gl_Position = mul(u_modelViewProj, vec4(a_position, 1.0));
}
