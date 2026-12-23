$input a_position, a_normal, a_tangent, a_texcoord0, i_data0, i_data1
$output v_color0

#include <bgfx_shader.sh>

// The buildings on the plate (vs_plate.sc). Reflections see them slantwise, walls as
// much as roofs, so they are drawn as half of each.
uniform vec4 u_plate;
uniform vec4 u_grid;          // xy: chunk size in metres
uniform vec4 u_facades[12];    // rgb: wall colour, w: finish
uniform vec4 u_palette[5];

void main()
{
    float cr = cos(i_data0.w);
    float sr = sin(i_data0.w);
    vec2  q  = vec2(cr * a_position.x - sr * a_position.y, sr * a_position.x + cr * a_position.y);
    vec2  uv = ((i_data1.xy + 0.5) * u_grid.xy + i_data0.xy + q) * u_plate.xy;
    vec4  facade = u_facades[int(i_data1.w + 0.5)];
    vec3  roof   = facade.w > 3.5 ? facade.rgb : u_palette[2].rgb;     // a factory's is its walls' steel
    vec3  col    = 0.5 * (roof * 0.93 + facade.rgb * 0.5);
    v_color0    = vec4(col, 1.0);
    gl_Position = vec4(uv.x * 2.0 - 1.0, (uv.y * 2.0 - 1.0) * u_plate.z,
                       clamp((a_position.z + i_data0.z + 50.0) / 2000.0, 0.0, 1.0), 1.0);
}
