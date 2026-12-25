$input a_position, i_data0, i_data1
$output v_texcoord0, v_color0

#include <bgfx_shader.sh>
#include "cylinder.sh"

// One camera-facing quad per monument light (MonumentLights), rebuilt on the CPU
// every frame.
// i_data0: xyz the light in map space relative to the camera (x wrapped; z is its
//          altitude, as cyl_position expects), w the core's radius in metres
// i_data1: rgb colour times brightness, already through the air; w the core's least
//          radius in pixels, so a far light stays a point instead of vanishing
//
// The quad holds the halo, k_reach core radii across.
#define k_reach 6.0

void main()
{
    vec3 tangent, up;
    vec3 c  = cyl_position(i_data0.xyz, tangent, up);
    vec4 vc = mul(u_view, vec4(c, 1.0));

    // Metres per pixel at this depth: the projection's y scale over the viewport, or over 720 lines if it has more,
    // so that a point keeps its share of the picture, and a big one (a film's, a 4K screen's) isn't darker for it.
    float depth = max(vc.z, 0.05);
    float mpp   = 2.0 * depth / (u_proj[1][1] * min(u_viewRect.w, 720.0));
    float core  = max(i_data0.w, i_data1.w * mpp);
    float reach = core * k_reach;

    // Pull it toward the eye by its own reach, scaling it to keep its size on
    // screen, so the monument it sits on can't cut into the halo.
    float len = length(vc.xyz);
    float f   = max(1.0 - reach / max(len, 1e-3), 0.25);
    vc.xyz *= f;
    vc.xy  += a_position.xy * reach * f;

    v_texcoord0 = a_position.xy;
    v_color0    = vec4(i_data1.rgb, 1.0);
    gl_Position = mul(u_proj, vc);
}
