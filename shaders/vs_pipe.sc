$input a_position, a_normal, a_tangent, a_texcoord0, a_color0
$output v_color0, v_normal, v_up, v_relPos, v_texcoord0, v_tangent

#include <bgfx_shader.sh>

// The cooling's pipes and what holds them (render/pipe_renderer.h), placed rigidly: u_model[0] takes the hub's
// frame, turned to the strut, to render space. A tube's vertices are on its middle line, a_normal the way out
// and a_tangent.w the radius, 0 for a support's corners. a_color0.x is the world::PipeKind.
uniform vec4 u_pipe[5];     // rgb by kind
uniform vec4 u_pipeLight;   // z: metres between flanges, w: the least radius in pixels

void main()
{
    vec3  n   = mul(u_model[0], vec4(a_normal, 0.0)).xyz;
    vec3  p   = mul(u_model[0], vec4(a_position, 1.0)).xyz;
    float r   = a_tangent.w;
    // Metres per pixel of a picture 720 lines high at most (as vs_beacon), so films in any size look alike.
    float mpp = 2.0 * max(mul(u_view, vec4(p, 1.0)).z, 0.05) / (u_proj[1][1] * min(u_viewRect.w, 720.0));
    float wide = r > 0.0 ? max(r, u_pipeLight.w * mpp) : 0.0;
    p += n * wide;

    v_color0    = vec4(u_pipe[int(a_color0.x + 0.5)].rgb, r > 0.0 ? r / wide : 1.0);
    v_normal    = n;
    v_up        = a_normal;                                         // in the hub's frame, for the lighting
    v_tangent   = vec4(a_position + a_normal * r, a_color0.x);      // likewise
    v_relPos    = p;
    v_texcoord0 = a_texcoord0;
    gl_Position = mul(u_viewProj, vec4(p, 1.0));
}
