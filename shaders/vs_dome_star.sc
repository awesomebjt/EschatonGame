$input a_position, i_data0, i_data1
$output v_texcoord0, v_color0

#include <bgfx_shader.sh>

// One star of the whole sky (render::Outside), as vs_star's, but with no window to cross.
// i_data0: xy its direction, east and north, z its magnitude, w 1 on the side away from the Moon; i_data1: rgb its colour
#define k_reach 3.0     // the quad's half side, in the core's radii (fs_star)

void main()
{
    vec2  en = i_data0.xy;
    float o  = sqrt(max(1.0 - dot(en, en), 0.0));
    vec3  d  = vec3(en, i_data0.w > 0.5 ? o : -o);
    vec4  c  = mul(u_viewProj, vec4(mul(u_model[0], vec4(d, 1.0)).xyz, 1.0));

    float light = pow(10.0, -0.24 * (i_data0.z - 3.2));
    float scale = min(u_viewRect.w, 1440.0) / 1080.0;       // pixels to the core's radius
    float core  = 0.75 * max(scale, 0.8) * clamp(sqrt(light), 1.0, 2.6);
    c.xy += a_position.xy * k_reach * core * 2.0 / u_viewRect.zw * c.w;

    v_texcoord0 = a_position.xy * k_reach;
    v_color0    = vec4(i_data1.rgb * min(light, 1.0), 1.0);
    gl_Position = c;
}
