$input a_position, a_normal, a_color0, i_data0, i_data1
$output v_color0, v_normal, v_up, v_relPos, v_shadowUv, v_tangent

#include <bgfx_shader.sh>
#include "cylinder.sh"

// Trees: rigid like the buildings, standing in the tangent plane at their base.
// i_data0: x, y, z, rot   position relative to the owning chunk's centre
// i_data1: col, row, scale, spread
uniform vec4 u_camChunk;    // xy: camera's chunk column and row, zw: camera minus that chunk's centre
uniform vec4 u_grid;        // xy: chunk size in metres, z: column count
uniform vec4 u_shadowUv;    // xy: camera's cloud-shadow uv, zw: uv per map metre
uniform vec4 u_treeShadow;  // xy: camera's uv in the tree shade window, z: uv per map metre

void main()
{
    // Camera-relative origin from whole-chunk steps plus small offsets, as vs_building.
    float dcol = i_data1.x - u_camChunk.x;
    dcol -= u_grid.z * floor(dcol / u_grid.z + 0.5);
    float drow = i_data1.y - u_camChunk.y;
    vec2 origin = vec2(dcol, drow) * u_grid.xy + i_data0.xy - u_camChunk.zw;

    vec3 tangent, up;
    vec3 base = cyl_position(vec3(origin, i_data0.z), tangent, up);

    // A distant tree drawn for thinned-out neighbours spreads its crown to cover
    // their ground; the trunk stays, and the crown grows less in height.
    float leaf   = step(0.5, a_color0.a);
    float spread = mix(1.0, i_data1.w, leaf);
    float s      = i_data1.z;
    vec3  lp     = vec3(a_position.xy * spread, a_position.z * mix(1.0, 1.0 + 0.25 * (i_data1.w - 1.0), leaf)) * s;

    float cr = cos(i_data0.w);
    float sr = sin(i_data0.w);
    vec3 q = vec3(cr * lp.x - sr * lp.y, sr * lp.x + cr * lp.y, lp.z);
    vec3 n = vec3(cr * a_normal.x - sr * a_normal.y, sr * a_normal.x + cr * a_normal.y, a_normal.z);
    vec3 p = base + cyl_direction(q, tangent, up);

    // Per-tree seed for colour variation, from its position.
    float seed = fract(sin(dot(i_data0.xy + i_data1.xy * vec2(31.7, 17.3), vec2(12.9898, 78.233))) * 43758.5453);

    vec2 rel    = origin + q.xy;
    v_color0    = a_color0;
    v_normal    = cyl_direction(n, tangent, up);
    v_up        = up;
    v_relPos    = p;
    v_shadowUv  = vec4(u_shadowUv.xy + rel * u_shadowUv.zw, u_treeShadow.xy + rel * u_treeShadow.z);
    // Tree-local position (unrotated, so the procedural detail stays on the tree).
    v_tangent   = vec4(a_position * s, seed);
    gl_Position = mul(u_viewProj, vec4(p, 1.0));
}
