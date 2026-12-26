$input a_position, a_tangent
$output v_normal, v_up, v_relPos, v_shadowUv, v_texcoord0, v_tangent

#include <bgfx_shader.sh>
#include "cylinder.sh"

// The water near the camera (render::WaterRenderer): one grid of nodes a chunk, drawn as the bed (fs_bed) and as the
// surface over it (fs_water). a_position: x, y from the chunk's centre, z the depth, m, below 0 past the water's edge.
// a_tangent: the current along x and y, m/s, and how the depth grows along each.
uniform vec4 u_offset;      // xy: the chunk's centre minus the camera, map space, x wrapped
uniform vec4 u_shadowUv;    // xy: camera's cloud-shadow uv, zw: uv per map metre
uniform vec4 u_treeShadow;  // xy: camera's uv in the tree shade window, z: uv per map metre
uniform vec4 u_pool;        // x: the surface's altitude, y: 1 for the bed

void main()
{
    vec3  tangent, up;
    vec2  rel   = a_position.xy + u_offset.xy;
    float depth = a_position.z;
    // Past the edge the bed goes on under the bank's concrete rather than in the same plane.
    float under = depth > 0.0 ? depth : 0.6 * depth + 0.02;
    vec3  p     = cyl_position(vec3(rel, u_pool.x - u_pool.y * under), tangent, up);

    v_normal    = normalize(cyl_direction(vec3(a_tangent.zw, 1.0), tangent, up));
    v_up        = up;
    v_relPos    = p;
    v_texcoord0 = rel;
    v_shadowUv  = vec4(u_shadowUv.xy + rel * u_shadowUv.zw, u_treeShadow.xy + rel * u_treeShadow.z);
    v_tangent   = vec4(depth, a_tangent.xy, 0.0);
    gl_Position = mul(u_viewProj, vec4(p, 1.0));
}
