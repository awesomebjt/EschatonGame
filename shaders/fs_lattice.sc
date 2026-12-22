$input v_color0, v_relPos, v_up

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"

// A far lattice's ribbon (vs_lattice): steel lit from every side, blended by how much of it there is.
void main()
{
    vec3 up    = normalize(v_up);
    vec3 view  = normalize(v_relPos);
    vec3 n     = -normalize(view - up * dot(view, up) + vec3(1e-4, 0.0, 0.0));
    // What faces the camera, a wall as a rule, and the bars' tops.
    float light = 0.8 * column_light_shaded(n, up, 0.0, 0.0) + 0.2 * column_light_shaded(up, up, 0.0, 0.0);
    gl_FragColor = vec4(haze(v_color0.rgb * light * u_lightColor.rgb, v_relPos), v_color0.a);
}
