$input a_position
$output v_relPos

#include <bgfx_shader.sh>

// All of the sky round the eye (render::Outside): east, north and away from the Moon, far beyond everything.
void main()
{
    v_relPos    = a_position;
    gl_Position = mul(u_viewProj, vec4(mul(u_model[0], vec4(a_position, 1.0)).xyz, 1.0));
}
