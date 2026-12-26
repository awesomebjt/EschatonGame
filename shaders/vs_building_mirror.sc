$input a_position, a_normal, a_tangent, a_texcoord0, i_data0, i_data1
$output v_color0, v_normal, v_up, v_relPos, v_shadowUv, v_texcoord0, v_tangent

// What the water near the camera mirrors (render::WaterRenderer).
#define MIRROR 1
#include "body_building.sh"
