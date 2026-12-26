$input a_position
$output v_relPos

#include <bgfx_shader.sh>

// The Heat Works' window as somewhere to see the sky through (render::SkyWindow): its disc, in the hub's frame.
uniform vec4 u_eye;     // xyz: the camera in the hub's frame, w: the window's radius

void main()
{
    v_relPos    = a_position - u_eye.xyz;
    gl_Position = mul(u_viewProj, vec4(mul(u_model[0], vec4(a_position, 1.0)).xyz, 1.0));
}
