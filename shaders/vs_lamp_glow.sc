$input a_position, i_data0
$output v_texcoord0, v_color0

#include <bgfx_shader.sh>
#include "cylinder.sh"
#include "fog.sh"

// One camera-facing quad per street lamp (LampLights), from a static instance buffer: unlike
// vs_beacon's, nothing is worked out on the CPU, so the wrap and the air are done here.
// i_data0: xy the lantern in map metres (x in 0 .. width), z its altitude, w the core's radius (m)
//
// The quad holds the halo, k_reach core radii across (fs_beacon draws it).
#define k_reach 6.0
#define k_near  5000.0      // m
#define k_least 0.02        // the faintest a lamp is drawn

uniform vec4 u_lampCam;    // xy: the camera in map metres (x wrapped), z: the map's width, w: brightness
uniform vec4 u_lampGlow;   // rgb: the lamplight's colour, w: the core's least radius in pixels

void main()
{
    float dx = i_data0.x - u_lampCam.x;
    dx -= u_lampCam.z * floor(dx / u_lampCam.z + 0.5);
    vec3 tangent, up;
    vec3 c  = cyl_position(vec3(dx, i_data0.y - u_lampCam.y, i_data0.z), tangent, up);
    vec4 vc = mul(u_view, vec4(c, 1.0));

    // Metres per pixel at this depth, as vs_beacon. A lamp smaller than its least size keeps a share
    // of its light, not all of it: the far side's streets are faint strings of points.
    float depth = max(vc.z, 0.05);
    float mpp   = 2.0 * depth / (u_proj[1][1] * min(u_viewRect.w, 720.0));
    float core  = max(i_data0.w, u_lampGlow.w * mpp);
    float keep  = max(i_data0.w / core, 0.07);
    // Beyond k_near its light falls with the square of the distance, as light does. Without that the far
    // end, where a pixel holds several lamps seen at a grazing angle, was a bright ring of gold; with it a
    // field of lamps is no brighter from afar than from near by.
    float dist  = length(c);
    keep *= min(1.0, k_near * k_near / max(dist * dist, 1.0));
    // Too faint for the screen's 256 steps, a share of the lamps shows for all of them, each fading in and
    // out at a distance of its own.
    float share = clamp(keep / k_least, 0.02, 1.0);
    float h     = fract(sin(dot(i_data0.xy, vec2(12.9898, 78.233))) * 43758.5453) * 0.85;   // all of them at a share of 1
    keep = keep / share * (1.0 - smoothstep(share * 0.85, share * 1.15, h));
    // The clear air only: the night mist is a veil over the far side that its lights show through.
    vec3  t     = exp(-u_fog[0].xyz * air_path(c));
    vec3  rgb   = u_lampGlow.rgb * (u_lampCam.w * keep) * t;
    float reach = core * k_reach;

    float len = length(vc.xyz);
    float f   = max(1.0 - reach / max(len, 1e-3), 0.25);
    vc.xyz *= f;
    vc.xy  += a_position.xy * reach * f;

    v_texcoord0 = a_position.xy;
    v_color0    = vec4(rgb, 1.0);
    gl_Position = mul(u_proj, vc);
    // Behind the eye, or too faint to see: nothing to draw.
    if (vc.z <= 0.0 || max(rgb.r, max(rgb.g, rgb.b)) < 0.003)
        gl_Position = vec4(0.0, 0.0, 0.0, 0.0);
}
