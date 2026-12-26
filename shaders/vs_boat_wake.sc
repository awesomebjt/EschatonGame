$input a_position, a_normal
$output v_texcoord0, v_color0, v_relPos, v_shadowUv

#include <bgfx_shader.sh>
#include "cylinder.sh"

// The wash a boat leaves, a ribbon along the way it came (render::WaterRenderer::trails).
// a_position: map place relative to the camera; a_normal: m behind its bow, m off its middle, its beam.
uniform vec4 u_shadowUv;
uniform vec4 u_treeShadow;

void main()
{
    vec3 tangent, up;
    vec3 p = cyl_position(a_position, tangent, up);
    v_relPos    = p;
    v_texcoord0 = a_normal.xy;
    v_color0    = vec4(a_normal.z, a_position.xy, 0.0);
    v_shadowUv  = vec4(u_shadowUv.xy + a_position.xy * u_shadowUv.zw, u_treeShadow.xy + a_position.xy * u_treeShadow.z);
    gl_Position = mul(u_viewProj, vec4(p, 1.0));
}
