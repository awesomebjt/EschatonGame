$input a_position, a_normal, a_texcoord0
$output v_relPos, v_normal, v_tangent, v_texcoord0

#include <bgfx_shader.sh>

// The cylinders from outside (render::Outside), in their own frames: metres, z along the axis from the north pole.
void main()
{
    vec3 p      = mul(u_model[0], vec4(a_position, 1.0)).xyz;
    v_relPos    = p;
    v_normal    = a_normal;
    v_tangent   = vec4(a_position, a_texcoord0.x);
    v_texcoord0 = a_texcoord0;
    gl_Position = mul(u_viewProj, vec4(p, 1.0));
}
