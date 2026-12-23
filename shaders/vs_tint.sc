$input a_position
$output v_texcoord0

#include <bgfx_shader.sh>

// A quad over the whole screen, its corners given in clip space (−1 … 1), for a tint laid over the view
// (render/screen_tint.h).
void main()
{
    gl_Position = vec4(a_position.xy, 0.0, 1.0);
    v_texcoord0 = a_position.xy;
}
