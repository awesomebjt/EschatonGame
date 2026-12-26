$input a_position, i_data0, i_data1
$output v_texcoord0, v_color0, v_relPos, v_shadowUv

#include <bgfx_shader.sh>
#include "cylinder.sh"

// Drops and foam thrown up where something hits or stirs the water (render::WaterRenderer): one quad each, facing
// the eye, drawn out along the way it flies.
// i_data0: map place relative to the camera, w: its radius, m
// i_data1: xy: how far it is drawn out along x (around) and z (up), z: how much of it there is, w: its number
uniform vec4 u_shadowUv;
uniform vec4 u_treeShadow;

void main()
{
    vec3 tangent, up;
    vec3 c     = cyl_position(i_data0.xyz, tangent, up);
    vec3 view  = normalize(c);
    vec3 along = i_data1.x * tangent + i_data1.y * up;
    along += up * 0.001;
    along -= view * dot(along, view);
    float len  = length(along);
    vec3 y_    = along / max(len, 1e-5);
    vec3 x_    = cross(y_, view);
    vec3 p     = c + (x_ * a_position.x + y_ * a_position.y * (1.0 + len)) * i_data0.w;
    v_relPos    = p;
    v_texcoord0 = a_position.xy;
    v_color0    = vec4(i_data1.zw, 0.0, 0.0);
    v_shadowUv  = vec4(u_shadowUv.xy + i_data0.xy * u_shadowUv.zw, u_treeShadow.xy + i_data0.xy * u_treeShadow.z);
    gl_Position = mul(u_viewProj, vec4(p, 1.0));
}
