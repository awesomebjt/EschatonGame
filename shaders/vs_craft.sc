$input a_position, a_normal, a_tangent, a_texcoord0
$output v_color0, v_normal, v_up, v_relPos, v_shadowUv, v_texcoord0, v_tangent

#include <bgfx_shader.sh>
#include "cylinder.sh"

// A passenger craft (render/craft_renderer.h), placed rigidly: u_model[0] takes craft-local metres (x
// right, y forward, z up from its feet: a mirror, as map space's axes are) to render space; the door is
// drawn with its own, turned about its hinge. a_tangent.w is 1 + world::TrainMaterial, and fs_train
// draws it.
uniform vec4 u_shadowUv;    // xy: camera's cloud-shadow uv, zw: uv per map metre
uniform vec4 u_treeShadow;  // xy: camera's uv in the tree shade window, z: uv per map metre
uniform vec4 u_train[14];   // rgb by material
uniform vec4 u_accent[3];
uniform vec4 u_craft;       // xy: its map position from the camera, for the shadows; z: which accent;
                            // w: how far its fans have turned (radians)

void main()
{
    vec3  q   = a_position;
    vec3  nl  = a_normal;
    if (a_tangent.z > 0.5) {
        // A fan's blade, about its duct's middle (a_tangent.xy).
        float c = cos(u_craft.w), s = sin(u_craft.w);
        vec2  d = q.xy - a_tangent.xy;
        q.xy  = a_tangent.xy + vec2(d.x * c - d.y * s, d.x * s + d.y * c);
        nl.xy = vec2(nl.x * c - nl.y * s, nl.x * s + nl.y * c);
    }
    vec3  p   = mul(u_model[0], vec4(q, 1.0)).xyz;
    float mat = floor(a_tangent.w + 0.5) - 1.0;
    vec3  rgb = u_train[int(mat)].rgb;
    if (mat > 0.5 && mat < 1.5)
        rgb = u_accent[int(u_craft.z + 0.5)].rgb;
    if (mat > 10.5 && mat < 11.5) {
        // Its lights' lenses (CraftLights draws their light): the fore wingtips' red on the left and green
        // on the right, the beacons' red on its back and belly, the rest white.
        rgb = vec3(1.0, 1.0, 0.94);
        if (abs(a_position.x) > 3.0 && a_position.y > 0.0)
            rgb = a_position.x < 0.0 ? vec3(0.95, 0.06, 0.03) : vec3(0.04, 0.85, 0.28);
        else if (abs(a_position.x) < 0.3 && abs(a_position.y) < 6.0)
            rgb = vec3(0.80, 0.05, 0.03);
    }

    // The habitat's up where the vertex is: toward the axis, which runs through (0, R - alt) of render
    // space. A craft can come within a few metres of it.
    vec2 toward = vec2(-p.x, u_cylinder.x - u_cylinder.y - p.y);

    v_color0    = vec4(rgb, 1.0);
    v_normal    = mul(u_model[0], vec4(nl, 0.0)).xyz;
    v_tangent   = vec4(a_position, mat);
    v_up        = vec3(toward / max(length(toward), 1e-3), 0.0);
    v_relPos    = p;
    v_texcoord0 = a_texcoord0;
    v_shadowUv  = vec4(u_shadowUv.xy + u_craft.xy * u_shadowUv.zw, u_treeShadow.xy + u_craft.xy * u_treeShadow.z);
    gl_Position = mul(u_viewProj, vec4(p, 1.0));
}
