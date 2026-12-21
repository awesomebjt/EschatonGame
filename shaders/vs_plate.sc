$input a_position, a_normal, a_color0
$output v_color0

#include <bgfx_shader.sh>

// The plate: a plan of the whole floor (WorldRenderer::update_plate), which the river
// reflects. Map space straight onto the target, highest surface on top.
uniform vec4 u_plate;     // xy: 1 / map width and length, z: +1 or -1 for the target's row order
uniform vec4 u_offset;    // xy: mesh origin, map metres
uniform vec4 u_bank;      // rgb: the river banks' concrete, whose vertices carry a pattern (bank.sh)

void main()
{
    vec2 uv = (a_position.xy + u_offset.xy) * u_plate.xy;
    // Lit from straight above, by white light: 0.38 + 0.55 as in lighting.sh.
    vec3 rgb = floor(a_color0.a * 255.0 + 0.5) == 3.0 ? u_bank.rgb : a_color0.rgb;
    v_color0    = vec4(rgb * (0.38 + 0.55 * max(a_normal.z, 0.0)), 1.0);
    gl_Position = vec4(uv.x * 2.0 - 1.0, (uv.y * 2.0 - 1.0) * u_plate.z,
                       clamp((a_position.z + 50.0) / 2000.0, 0.0, 1.0), 1.0);
}
