$input a_position, a_normal, a_tangent, a_texcoord0, i_data0, i_data1
$output v_color0, v_normal, v_up, v_relPos, v_shadowUv, v_texcoord0, v_tangent

#include <bgfx_shader.sh>
#include "cylinder.sh"

// i_data0: x, y, z, rot   position relative to the owning chunk's centre
// i_data1: col, row, shade, facade
uniform vec4 u_camChunk;    // xy: camera's chunk column and row, zw: camera minus that chunk's centre
uniform vec4 u_grid;        // xy: chunk size in metres, z: column count
uniform vec4 u_shadowUv;    // xy: camera's cloud-shadow uv, zw: uv per map metre
uniform vec4 u_treeShadow;  // xy: camera's uv in the tree shade window, z: uv per map metre
uniform vec4 u_ring;        // x: near ring radius in chunks; y: 1 = drop instances inside it
uniform vec4 u_facades[12];     // per facade (world::Facade), rgb: wall colour, w: finish
uniform vec4 u_facadeTrim[12];  // rgb: its dressed stone
uniform vec4 u_palette[5];     // rgb per material (facade, trim, roof, iron, frame); first two unused

void main()
{
    // Rebuild the camera-relative origin from small exact pieces: whole-chunk
    // steps (exact in float) plus two sub-chunk offsets.
    float dcol = i_data1.x - u_camChunk.x;
    dcol -= u_grid.z * floor(dcol / u_grid.z + 0.5);
    float drow = i_data1.y - u_camChunk.y;
    vec2 origin = vec2(dcol, drow) * u_grid.xy + i_data0.xy - u_camChunk.zw;

    vec3 tangent, up;
    vec3 base = cyl_position(vec3(origin, i_data0.z), tangent, up);

    // Buildings are rigid: the prototype stands in the tangent plane at its origin.
    float cr = cos(i_data0.w);
    float sr = sin(i_data0.w);
    vec3 q = vec3(cr * a_position.x - sr * a_position.y,
                  sr * a_position.x + cr * a_position.y,
                  a_position.z);
    // The floor curves away under a rigid footprint (x² / 2R, 0.3 m at 50 m), so
    // sink the base ring to meet it rather than leave the corners floating.
    if (a_position.z < 0.01)
        q.z -= q.x * q.x / (2.0 * u_cylinder.x) + 0.1;

    vec3 n = vec3(cr * a_normal.x - sr * a_normal.y,
                  sr * a_normal.x + cr * a_normal.y,
                  a_normal.z);
    vec3 t = vec3(cr * a_tangent.x - sr * a_tangent.y,
                  sr * a_tangent.x + cr * a_tangent.y,
                  a_tangent.z);

    vec3 p = base + cyl_direction(q, tangent, up);

    // Material rides in the tangent's w as 1 + index (world::BuildingMaterial);
    // prototypes.bin meshes carry 1 throughout, the facade.
    float mat = floor(a_tangent.w + 0.5) - 1.0;
    // The greybox LODs' roofs are facade too; show them as the models' zinc so the
    // roofline doesn't change colour at the LOD0 handover. Up-facing faces above
    // the ground are only ever roofs and the courtyard ring (interior slabs are
    // drawn in interior mode, which ignores colour). A factory's roof is its own steel.
    int  facade = int(i_data1.w + 0.5);
    if (mat < 0.5 && a_normal.z > 0.9 && a_position.z > 0.5 && u_facades[facade].w < 3.5)
        mat = 2.0;
    // Small per-building brightness variation so identical rows don't read as one
    // slab; alpha carries the same seed for per-window variation. Dressed stone
    // varies less than the masonry; paint, zinc and iron not at all.
    vec3 rgb = u_facades[facade].rgb * (0.86 + 0.24 * i_data1.z);
    bool glass = mat > 5.5;             // a factory's windows (world::k_mat_glass)
    bool strip = mat > 4.5 && !glass;   // a skyscraper's windows and piers (world::k_mat_strip)
    if (glass)
        rgb = vec3(0.17, 0.20, 0.22);
    else if (mat > 1.5 && !strip)
        rgb = u_palette[int(mat)].rgb;
    else if (mat > 0.5 && !strip)
        rgb = u_facadeTrim[facade].rgb * (0.93 + 0.1 * i_data1.z);
    // Walls carry their finish (world::FacadeFinish) below zero.
    if (mat < 0.5)
        mat = -u_facades[facade].w;
    else if (strip)
        mat = -10.0 - u_facades[facade].w;
    v_color0    = vec4(rgb, i_data1.z);
    v_normal    = cyl_direction(n, tangent, up);
    v_tangent   = vec4(cyl_direction(t, tangent, up), mat);
    v_up        = up;   // also the wall's bitangent: v runs up the building
    v_relPos    = p;
    v_texcoord0 = a_texcoord0;
    // Rigid footprint: shadow by the vertex's map position, ignoring the tiny tilt.
    vec2 rel    = origin + q.xy;
    v_shadowUv  = vec4(u_shadowUv.xy + rel * u_shadowUv.zw, u_treeShadow.xy + rel * u_treeShadow.z);
    gl_Position = mul(u_viewProj, vec4(p, 1.0));

    // The far draw covers the whole cylinder; the near ring draws its own chunks
    // at per-instance LOD, so collapse those here to a point that rasterises nothing.
    if (u_ring.y > 0.5 && abs(dcol) <= u_ring.x && abs(drow) <= u_ring.x)
        gl_Position = vec4(0.0, 0.0, 0.0, 1.0);
}
