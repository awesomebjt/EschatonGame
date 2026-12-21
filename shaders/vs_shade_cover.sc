$input a_position, a_texcoord0
$output v_texcoord0

#include <bgfx_shader.sh>

// Bridge decks drawn straight down into the shade window, among the crowns
// (vs_tree_shadow). a_position: map metres from the window's centre, and the altitude of
// the deck's underside; a_texcoord0.x: how much of the light it stops there.
uniform vec4 u_treeWindow;  // x: 1 / half the window (per metre), y: clip y sign, z: 1 / metres per unit of altitude

void main()
{
    v_texcoord0 = vec2(a_texcoord0.x, a_position.z * u_treeWindow.z);
    gl_Position = vec4(a_position.x * u_treeWindow.x, a_position.y * u_treeWindow.x * u_treeWindow.y, 0.5, 1.0);
}
