$input a_position, a_texcoord0, a_color0, a_normal
$output v_texcoord0, v_color0, v_relPos, v_normal, v_up, v_shadowUv

#include <bgfx_shader.sh>

uniform vec4 u_cylinder;    // x: the habitat's radius, y: the camera's altitude
uniform vec4 u_shadowUv;    // xy: camera's uv in the whole-floor maps, zw: uv per map metre
uniform vec4 u_treeShadow;  // xy: camera's uv in the tree shade window, z: uv per map metre

// What is written on a board (render::SignRenderer), already in render space.
void main()
{
    v_texcoord0 = a_texcoord0;
    v_color0    = a_color0;
    v_relPos    = a_position;
    // A board's comes as the middle of its range, and is 0 here: its light is in its colours. A blade is painted, and
    // where it is on the floor matters.
    v_normal    = a_normal * 2.0 - 1.0;
    vec2 axis   = vec2(-a_position.x, u_cylinder.x - u_cylinder.y - a_position.y);
    vec2 rel    = vec2(atan2(a_position.x, axis.y) * u_cylinder.x, a_position.z);
    v_up        = vec3(axis / max(length(axis), 1.0), 0.0);
    v_shadowUv  = vec4(u_shadowUv.xy + rel * u_shadowUv.zw, u_treeShadow.xy + rel * u_treeShadow.z);
    gl_Position = mul(u_viewProj, vec4(a_position, 1.0));
}
