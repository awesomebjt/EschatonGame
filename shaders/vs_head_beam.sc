$input a_position, a_texcoord0
$output v_color0

#include <bgfx_shader.sh>

// A car's headlight beams, drawn straight down into the map round the camera (render/head_lights.h).
// a_position: map metres from the map's middle, and the road's altitude; a_texcoord0: metres to the car's
// right and ahead of its front.
uniform vec4 u_headWindow;  // x: 1 / half the map (per metre), y: clip y sign

void main()
{
    v_color0    = vec4(a_texcoord0.xy, a_position.z, 0.0);
    gl_Position = vec4(a_position.x * u_headWindow.x, a_position.y * u_headWindow.x * u_headWindow.y, 0.5, 1.0);
}
