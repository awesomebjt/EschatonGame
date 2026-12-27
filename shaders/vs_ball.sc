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

// Its normal, about, and the spout: the sphere's last two rings.
void n_pouch(inout vec3 q, inout vec3 s, float kind)
{
    vec3 was = q;
    q = normalize(vec3(was.x * 0.6, was.y * 2.4, was.z * 0.45));
    if (kind < 5.5 && was.z > 0.9) {
        s = vec3(was.xy * 0.62, was.z > 0.99 ? 1.52 : 1.14);
        q = was.z > 0.99 ? vec3(0.0, 0.0, 1.0) : normalize(vec3(was.xy, 0.2));
    }
}

void main()
{
    vec3 tangent, up;
    vec3 base = cyl_position(i_data0.xyz, tangent, up);
    vec3 q = a_position, s = a_position;
    if (i_data2.w > 4.5) {
        // A pouch: the sphere pressed flat along y, its corners filled, its ends welded; a drink's has a spout.
        s = vec3(0.84 * sign(q.x) * pow(abs(q.x), 0.55), 0.42 * q.y * (1.0 - 0.9 * q.z * q.z * q.z * q.z), 1.18 * sign(q.z) * pow(abs(q.z), 0.55));
        n_pouch(q, s, i_data2.w);
    }
    vec3 n = q + 2.0 * cross(i_data1.xyz, cross(i_data1.xyz, q) + i_data1.w * q);
    vec3 o = s + 2.0 * cross(i_data1.xyz, cross(i_data1.xyz, s) + i_data1.w * s);
    vec3 p = base + cyl_direction(o * i_data0.w, tangent, up);
    // The pattern is drawn from the place on the ball; each corner knows both colours by its pattern.
    v_color0    = vec4(i_data2.rgb, i_data2.w);
    v_normal    = cyl_direction(n, tangent, up);
    v_up        = i_data3.rgb;
    v_relPos    = p;
    v_tangent   = vec4(a_position, 0.0);
    v_shadowUv  = vec4(u_shadowUv.xy + i_data0.xy * u_shadowUv.zw, u_treeShadow.xy + i_data0.xy * u_treeShadow.z);
    gl_Position = mul(u_viewProj, vec4(p, 1.0));
}
