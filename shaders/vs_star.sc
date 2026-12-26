$input a_position, i_data0, i_data1
$output v_texcoord0, v_color0

#include <bgfx_shader.sh>

// One star (render::SkyWindow), a point of light a pixel or so wide, where its ray to the eye crosses the window.
// i_data0: xy its direction, east and north, z its magnitude; i_data1: rgb its colour
uniform vec4 u_eye;     // xyz: the camera in the hub's frame, w: the window's radius
uniform vec4 u_turn;    // xy: how far the sky has turned, z: the sine of the Moon's radius, w: the window's z

#define k_reach 3.0     // the quad's half side, in the core's radii (fs_star)

void main()
{
    vec2  en = i_data0.xy;
    vec3  d  = vec3(u_turn.x * en.x - u_turn.y * en.y, u_turn.y * en.x + u_turn.x * en.y,
                    -sqrt(max(1.0 - dot(en, en), 1e-4)));
    vec3  p  = u_eye.xyz + d * ((u_eye.z - u_turn.w - 0.01) / -d.z);
    vec4  c  = mul(u_viewProj, vec4(mul(u_model[0], vec4(p, 1.0)).xyz, 1.0));

    // Fainter by less than the truth, 2.5 a magnitude, which no screen could show. Past full brightness, wider.
    float light = pow(10.0, -0.24 * (i_data0.z - 3.2));
    float scale = min(u_viewRect.w, 1440.0) / 1080.0;       // pixels to the core's radius
    float core  = 0.75 * max(scale, 0.8) * clamp(sqrt(light), 1.0, 2.6);
    c.xy += a_position.xy * k_reach * core * 2.0 / u_viewRect.zw * c.w;

    v_texcoord0 = a_position.xy * k_reach;
    v_color0    = vec4(i_data1.rgb * min(light, 1.0), 1.0);
    gl_Position = c;
    if (length(p.xy) > u_eye.w)
        gl_Position = vec4(0.0, 0.0, 0.0, 0.0);
}
