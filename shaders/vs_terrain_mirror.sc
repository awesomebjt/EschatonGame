$input a_position, a_normal, a_color0
$output v_color0, v_normal, v_up, v_relPos, v_shadowUv, v_texcoord0

// What the water near the camera mirrors (render::WaterRenderer).
#define MIRROR 1
#include "body_terrain.sh"
