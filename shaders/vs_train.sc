$input a_position, a_normal, a_tangent, a_texcoord0, i_data0, i_data1
$output v_color0, v_normal, v_up, v_relPos, v_shadowUv, v_texcoord0, v_tangent

#include <bgfx_shader.sh>
#include "cylinder.sh"

// A car of a maglev train, a lift, a shuttle, or a landing's gate (render/train_renderer.h).
// i_data0: xy its middle, map metres from the camera; z the running surface's altitude;
//          w quarter turns from facing +x, plus 8 for a scaffold's rigid things: then x is the
//          scaffold's place, and i_data1.z how many metres toward +x of that the car's middle is
// i_data1: xy how far the doors on its left and right are open (0..1); z which accent colour;
//          w 1 if its nose leads, -1 if it trails
// a_tangent: x how far the vertex moves when its door is open, y on which side that door is,
//          w 1 + world::TrainMaterial
uniform vec4 u_shadowUv;    // xy: camera's cloud-shadow uv, zw: uv per map metre
uniform vec4 u_treeShadow;  // xy: camera's uv in the tree shade window, z: uv per map metre
uniform vec4 u_train[14];   // rgb by material
uniform vec4 u_accent[3];

void main()
{
    vec3  q     = a_position;
    q.x += a_tangent.x * (a_tangent.y > 0.0 ? i_data1.x : i_data1.y);

    // Whole quarter turns, exactly.
    float turn  = floor(i_data0.w + 0.5);
    float rigid = turn > 7.5 ? 1.0 : 0.0;
    turn -= 8.0 * rigid;
    vec2  cs   = turn < 0.5 ? vec2(1.0, 0.0) : turn < 1.5 ? vec2(0.0, 1.0) : turn < 2.5 ? vec2(-1.0, 0.0) : vec2(0.0, -1.0);
    vec2  off  = vec2(cs.x * q.x - cs.y * q.y, cs.y * q.x + cs.x * q.y);

    // On the cylinder vertex by vertex, as the guideway is; or straight, as the scaffold is.
    vec2 rel = i_data0.xy + vec2(off.x * (1.0 - rigid), off.y);
    vec3 tangent, up;
    vec3 p = cyl_position(vec3(rel, i_data0.z + q.z), tangent, up);
    p += tangent * ((i_data1.z + off.x) * rigid);
    vec3 n = vec3(cs.x * a_normal.x - cs.y * a_normal.y, cs.y * a_normal.x + cs.x * a_normal.y, a_normal.z);

    float mat = floor(a_tangent.w + 0.5) - 1.0;
    vec3  rgb = u_train[int(mat)].rgb;
    if (mat > 0.5 && mat < 1.5)
        rgb = u_accent[int((1.0 - rigid) * i_data1.z + 0.5)].rgb;
    if (mat > 10.5 && mat < 11.5)           // headlamps: white ahead, red behind
        rgb = i_data1.w > 0.0 ? vec3(1.0, 1.0, 0.94) : vec3(0.95, 0.06, 0.03);

    v_color0    = vec4(rgb, 1.0);
    v_normal    = cyl_direction(n, tangent, up);
    v_tangent   = vec4(a_position, mat);
    v_up        = up;
    v_relPos    = p;
    v_texcoord0 = a_texcoord0;
    v_shadowUv  = vec4(u_shadowUv.xy + rel * u_shadowUv.zw, u_treeShadow.xy + rel * u_treeShadow.z);
    gl_Position = mul(u_viewProj, vec4(p, 1.0));
}
