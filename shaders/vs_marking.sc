$input a_position, i_data0, i_data1
$output v_up, v_relPos, v_shadowUv, v_texcoord0, v_tangent

#include <bgfx_shader.sh>
#include "cylinder.sh"

// A rectangle painted on a road (render/marking_renderer.h), a strip of short pieces along its length.
// a_position: along it 0 .. 1, across it -1 or 1.
// i_data0: x, y, z from the chunk's centre, the way its length runs; i_data1: length, width, rise, kind + wear
uniform vec4 u_offset;      // xy: chunk's centre minus camera, map space, x wrapped
uniform vec4 u_marking;     // x: metres between the terrain's cuts, y: the camera's place between two of them,
                            // z: a pixel's angle, w: how far markings are drawn
uniform vec4 u_shadowUv;    // xy: camera's cloud-shadow uv, zw: uv per map metre
uniform vec4 u_treeShadow;  // xy: camera's uv in the tree shade window, z: uv per map metre

void main()
{
    vec2 along  = vec2(cos(i_data0.w), sin(i_data0.w));
    vec2 across = vec2(-along.y, along.x);
    vec2 centre = i_data0.xy + u_offset.xy;

    // Room round it for its edges to be smoothed over a pixel, which on the ground is longer the flatter one looks.
    float d    = length(vec3(centre, u_cylinder.y));
    float grow = 1.2 * u_marking.z * d * clamp(d / max(u_cylinder.y, 1.0), 1.0, 10.0);
    float s    = (a_position.x - 0.5) * (i_data1.x + 2.0 * grow);
    float t    = a_position.y * (0.5 * i_data1.y + grow);
    vec2  rel  = centre + along * s + across * t;

    // The terrain is flat between cuts along the axis (cut_circumferential), so between them it stands a
    // little over the true curve, up to 2 cm. This is the height of that chord.
    float u    = mod(rel.x + u_marking.y, u_marking.x);
    float lift = u * (u_marking.x - u) / (2.0 * u_cylinder.x);
    float z    = i_data0.z + i_data1.z * s / max(i_data1.x, 0.01) + lift + 0.003;

    vec3 tangent, up;
    vec3 p = cyl_position(vec3(rel, z), tangent, up);

    v_up        = up;
    v_relPos    = p;
    v_texcoord0 = vec2(s + 0.5 * i_data1.x, t + 0.5 * i_data1.y);
    v_tangent   = vec4(i_data1.x, i_data1.y, floor(i_data1.w), fract(i_data1.w));
    v_shadowUv  = vec4(u_shadowUv.xy + rel * u_shadowUv.zw, u_treeShadow.xy + rel * u_treeShadow.z);
    // A little nearer along the same line of sight: the same pixel, in front of the road it lies on.
    gl_Position = mul(u_viewProj, vec4(p * 0.997, 1.0));
}
