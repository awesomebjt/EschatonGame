$input a_position, a_normal, a_tangent, a_texcoord0, i_data0, i_data1
$output v_color0, v_normal, v_up, v_relPos, v_shadowUv, v_texcoord0, v_tangent

#include <bgfx_shader.sh>
#include "cylinder.sh"

// A module of a bridge, a maglev line, a station or a scaffold (world::BridgeInstance), drawn by
// fs_building as dressed stone and iron.
// i_data0: x, y, z, rot         relative to the owning chunk's centre; z is the roadway's, or
//                               the running surface's
// i_data1: col, row, stretch, slope
uniform vec4 u_camChunk;    // xy: camera's chunk column and row, zw: camera minus that chunk's centre
uniform vec4 u_grid;        // xy: chunk size in metres, z: column count, w: 1 if they are rigid
uniform vec4 u_shadowUv;    // xy: camera's cloud-shadow uv, zw: uv per map metre
uniform vec4 u_treeShadow;  // xy: camera's uv in the tree shade window, z: uv per map metre
uniform vec4 u_stone[4];    // rgb: its colour, its paving's, its ironwork's and its paint's

void main()
{
    float dcol = i_data1.x - u_camChunk.x;
    dcol -= u_grid.z * floor(dcol / u_grid.z + 0.5);
    float drow = i_data1.y - u_camChunk.y;
    vec2 origin = vec2(dcol, drow) * u_grid.xy + i_data0.xy - u_camChunk.zw;

    // Stretched to its place along the road, sheared to the ramp (uprights stay upright).
    float cr = cos(i_data0.w);
    float sr = sin(i_data0.w);
    float x  = a_position.x * i_data1.z;
    vec2  off = vec2(cr * x - sr * a_position.y, sr * x + cr * a_position.y);
    float alt = i_data0.z + a_position.z + i_data1.w * x;

    // Laid on the cylinder vertex by vertex, as the roadway (terrain) is, not rigid like a
    // building: the parapet must not part from the road. A scaffold is rigid: it goes straight up and
    // on beside the axis, where a metre round the cylinder is thirty on the map.
    float bend = 1.0 - u_grid.w;
    vec2  rel  = origin + vec2(off.x * bend, off.y);
    vec3  tangent, up;
    vec3  p = cyl_position(vec3(rel, alt), tangent, up);
    p += tangent * (off.x * u_grid.w);

    vec3 ln = normalize(vec3(a_normal.x / i_data1.z - i_data1.w * a_normal.z, a_normal.yz));
    vec3 n  = vec3(cr * ln.x - sr * ln.y, sr * ln.x + cr * ln.y, ln.z);
    vec3 t  = vec3(cr * a_tangent.x - sr * a_tangent.y, sr * a_tangent.x + cr * a_tangent.y, a_tangent.z);

    float mat   = floor(a_tangent.w + 0.5) - 1.0;
    v_color0    = vec4(u_stone[int(clamp(mat, 1.0, 4.0)) - 1].rgb, 0.5);
    // A scaffold's panels are plate, without the joints of dressed stone; and paving is stone too, not
    // a zinc roof.
    if (mat < 1.5 && u_grid.w > 0.5) mat = 3.0;
    if (mat > 1.5 && mat < 2.5) mat = 1.0;
    v_normal    = cyl_direction(n, tangent, up);
    v_tangent   = vec4(cyl_direction(t, tangent, up), mat);
    v_up        = up;
    v_relPos    = p;
    v_texcoord0 = a_texcoord0;
    v_shadowUv  = vec4(u_shadowUv.xy + rel * u_shadowUv.zw, u_treeShadow.xy + rel * u_treeShadow.z);
    gl_Position = mul(u_viewProj, vec4(p, 1.0));
}
