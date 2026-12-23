$input a_position, a_color0
$output v_color0

#include <bgfx_shader.sh>

// A street lamp's pool of light drawn straight down into the shade window (TreeRenderer::draw_lamps),
// among the crowns' shade (vs_tree_shadow). a_position: map metres from the window's centre, and the
// lantern's altitude / metres per unit; a_color0: xy across the pool (-1 .. 1), z the lamp's power.
uniform vec4 u_treeWindow;  // x: 1 / half the window (per metre), y: clip y sign

void main()
{
    v_color0    = vec4(a_color0.xy, a_color0.z, a_position.z);
    gl_Position = vec4(a_position.x * u_treeWindow.x, a_position.y * u_treeWindow.x * u_treeWindow.y, 0.5, 1.0);
}
