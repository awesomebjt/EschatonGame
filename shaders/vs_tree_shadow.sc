$input a_position, a_color0, i_data0, i_data1
$output v_texcoord0

#include <bgfx_shader.sh>

// Tree crowns drawn straight down into the shade window (map space, no curvature:
// straight down is map -z everywhere on the floor).
uniform vec4 u_camChunk;    // xy: window centre's chunk column and row, zw: centre minus that chunk's centre
uniform vec4 u_grid;        // xy: chunk size in metres, z: column count
uniform vec4 u_treeWindow;  // x: 1 / half the window (per metre), y: clip y sign, z: 1 / metres per unit of altitude

void main()
{
    float dcol = i_data1.x - u_camChunk.x;
    dcol -= u_grid.z * floor(dcol / u_grid.z + 0.5);
    float drow = i_data1.y - u_camChunk.y;
    vec2 origin = vec2(dcol, drow) * u_grid.xy + i_data0.xy - u_camChunk.zw;

    float cr = cos(i_data0.w);
    float sr = sin(i_data0.w);
    vec3  lp = a_position * i_data1.z;
    vec2  rel = origin + vec2(cr * lp.x - sr * lp.y, sr * lp.x + cr * lp.y);

    // x: foliage (bark casts nothing worth drawing), y: altitude of this point.
    v_texcoord0 = vec2(step(0.5, a_color0.a), (i_data0.z + lp.z) * u_treeWindow.z);
    gl_Position = vec4(rel.x * u_treeWindow.x, rel.y * u_treeWindow.x * u_treeWindow.y, 0.5, 1.0);
}
