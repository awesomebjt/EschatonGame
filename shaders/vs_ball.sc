$input a_position, i_data0, i_data1, i_data2, i_data3
$output v_color0, v_normal, v_up, v_relPos, v_shadowUv, v_tangent

#include <bgfx_shader.sh>
#include "cylinder.sh"

// Thrown things (render/ball_renderer.h): a unit sphere.
// i_data0: xy its middle from the camera, map metres (x wrapped); z its altitude; w its radius
// i_data1: which way round it is, a quaternion in the local map axes
// i_data2, i_data3: rgb its two colours; i_data2.w: its pattern
uniform vec4 u_shadowUv;      // xy: camera's floor uv, zw: uv per map metre
uniform vec4 u_treeShadow;    // xy: camera's uv in the lamps' window, z: uv per map metre

void main()
{
    vec3 tangent, up;
    vec3 base = cyl_position(i_data0.xyz, tangent, up);
    vec3 n = a_position + 2.0 * cross(i_data1.xyz, cross(i_data1.xyz, a_position) + i_data1.w * a_position);
    vec3 p = base + cyl_direction(n * i_data0.w, tangent, up);
    // The pattern is drawn from the place on the ball; each corner knows both colours by its pattern.
    v_color0    = vec4(i_data2.rgb, i_data2.w);
    v_normal    = cyl_direction(n, tangent, up);
    v_up        = i_data3.rgb;
    v_relPos    = p;
    v_tangent   = vec4(a_position, 0.0);
    v_shadowUv  = vec4(u_shadowUv.xy + i_data0.xy * u_shadowUv.zw, u_treeShadow.xy + i_data0.xy * u_treeShadow.z);
    gl_Position = mul(u_viewProj, vec4(p, 1.0));
}
