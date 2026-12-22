$input a_position, a_normal, a_tangent, a_texcoord0
$output v_color0, v_normal, v_up, v_relPos, v_texcoord0, v_tangent

#include <bgfx_shader.sh>

// A part of a hub (render/hub_renderer.h), placed rigidly: u_model[0] takes the hub's frame (or the
// turning drum's) to render space. a_tangent.w is 1 + world::HubMaterial.
uniform vec4 u_hub[15];     // rgb by material, the hatch's this end's

void main()
{
    vec3  p   = mul(u_model[0], vec4(a_position, 1.0)).xyz;
    float mat = floor(a_tangent.w + 0.5) - 1.0;

    v_color0    = vec4(u_hub[int(mat)].rgb, 1.0);
    v_normal    = mul(u_model[0], vec4(a_normal, 0.0)).xyz;
    v_up        = a_normal;                 // in the part's frame, for the lighting
    v_tangent   = vec4(a_position, mat);    // likewise
    v_relPos    = p;
    v_texcoord0 = a_texcoord0;
    gl_Position = mul(u_viewProj, vec4(p, 1.0));
}
