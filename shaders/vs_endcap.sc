$input a_position, a_normal, a_texcoord0
$output v_normal, v_up, v_relPos, v_texcoord0

#include <bgfx_shader.sh>
#include "cylinder.sh"

// The hemispherical end caps, authored in map space like the terrain (x around,
// y along the axis, z up off the wall); z reaches R at the pole, where r = 0.
uniform vec4 u_offset;      // xy: mesh origin minus camera, map space, x wrapped

void main()
{
    vec3 tangent, up;
    vec2 rel = a_position.xy + u_offset.xy;
    vec3 p   = cyl_position(vec3(rel, a_position.z), tangent, up);

    v_normal    = cyl_direction(a_normal, tangent, up);
    v_up        = up;
    v_relPos    = p;
    v_texcoord0 = a_texcoord0;
    gl_Position = mul(u_viewProj, vec4(p, 1.0));
}
