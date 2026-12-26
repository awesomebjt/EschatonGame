// The whole of vs_bridge.sc and, with MIRROR defined, of vs_bridge_mirror.sc.
#include <bgfx_shader.sh>
#include "cylinder.sh"

// A module of a bridge, a maglev line or a station (world::BridgeInstance), drawn by fs_building
// as dressed stone and iron.
// i_data0: x, y, z, rot         relative to the owning chunk's centre; z is the roadway's, or
//                               the running surface's
// i_data1: col, row, stretch, slope
uniform vec4 u_camChunk;    // xy: camera's chunk column and row, zw: camera minus that chunk's centre
uniform vec4 u_grid;        // xy: chunk size in metres, z: column count
uniform vec4 u_shadowUv;    // xy: camera's cloud-shadow uv, zw: uv per map metre
uniform vec4 u_treeShadow;  // xy: camera's uv in the tree shade window, z: uv per map metre
uniform vec4 u_stone[4];    // rgb: its colour, its paving's, its ironwork's and its paint's
uniform vec4 u_palette[18]; // rgb: the module set's own colours (glTF materials p0 .. p17, after the five),
                            // w: how much light of its own each gives, day and night; 2 for a tube's glass
uniform vec4 u_accents[8];  // rgb: colours for p0 and p1, if u_spin.z is 1: which one is the number of whole
                            // turns in the heading (tools/ground_floors.py)
uniform vec4 u_spin;        // x: 1 if the module turns about its x axis at height y, by i_data1.w radians

void main()
{
    float dcol = i_data1.x - u_camChunk.x;
    dcol -= u_grid.z * floor(dcol / u_grid.z + 0.5);
    float drow = i_data1.y - u_camChunk.y;
    vec2 origin = vec2(dcol, drow) * u_grid.xy + i_data0.xy - u_camChunk.zw;

    // Stretched to its place along the road, sheared to the ramp (uprights stay upright).
    vec3  pos   = a_position;
    vec3  nrm   = a_normal;
    vec3  tng   = a_tangent.xyz;
    float slope = i_data1.w;
    if (u_spin.x > 0.5) {
        // A wheel: turned about its axle, and nothing sheared.
        float cw = cos(slope);
        float sw = sin(slope);
        float zz = pos.z - u_spin.y;
        pos = vec3(pos.x, cw * pos.y - sw * zz, u_spin.y + sw * pos.y + cw * zz);
        nrm = vec3(nrm.x, cw * nrm.y - sw * nrm.z, sw * nrm.y + cw * nrm.z);
        tng = vec3(tng.x, cw * tng.y - sw * tng.z, sw * tng.y + cw * tng.z);
        slope = 0.0;
    }
    float cr = cos(i_data0.w);
    float sr = sin(i_data0.w);
    float x  = pos.x * i_data1.z;
    vec2  off = vec2(cr * x - sr * pos.y, sr * x + cr * pos.y);
    float alt = i_data0.z + pos.z + slope * x;

    // Laid on the cylinder vertex by vertex, as the roadway (terrain) is, not rigid like a
    // building: the parapet must not part from the road.
    vec2  rel = origin + off;
    vec3  tangent, up;
    vec3  p = cyl_position(vec3(rel, alt), tangent, up);

    vec3 ln = normalize(vec3(nrm.x / i_data1.z - slope * nrm.z, nrm.yz));
    vec3 n  = vec3(cr * ln.x - sr * ln.y, sr * ln.x + cr * ln.y, ln.z);
    vec3 t  = vec3(cr * tng.x - sr * tng.y, sr * tng.x + cr * tng.y, tng.z);

    float mat   = floor(a_tangent.w + 0.5) - 1.0;
    v_color0    = vec4(u_stone[int(clamp(mat, 1.0, 4.0)) - 1].rgb, 0.0);
    if (mat > 4.5) {
        // A palette colour, drawn as paint, with its own light if it has any. (Glass, past the palette, is
        // drawn by fs_pane, which has no use for it.)
        v_color0 = u_palette[int(clamp(mat - 5.0, 0.0, 17.0))];
        if (u_spin.z > 0.5 && mat < 6.5)
            v_color0.rgb = u_accents[int(clamp(floor((i_data0.w + 0.3) / 6.2831853), 0.0, 7.0))].rgb;
        // What a tube shows goes by the module it is in.
        if (v_color0.a > 1.95)
            v_color0.a = 2.0 + 0.9 * fract(sin(dot(i_data0.xy, vec2(12.9898, 78.233))) * 43758.5453);
        mat = 4.0;
    }
    // Paving is stone too, not a zinc roof.
    if (mat > 1.5 && mat < 2.5) mat = 1.0;
    v_normal    = cyl_direction(n, tangent, up);
    v_tangent   = vec4(cyl_direction(t, tangent, up), mat);
    v_up        = up;
    v_relPos    = p;
    v_texcoord0 = a_texcoord0;
    v_shadowUv  = vec4(u_shadowUv.xy + rel * u_shadowUv.zw, u_treeShadow.xy + rel * u_treeShadow.z);
    gl_Position = mul(u_viewProj, vec4(cyl_seen(p), 1.0));
}
