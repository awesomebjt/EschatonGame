$input v_color0, v_normal, v_up, v_relPos, v_tangent

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"

// Flat player colour under the column light, with a dark visor band at eye
// height on the front so facing reads at a glance.
void main()
{
    vec3 n  = normalize(v_normal);
    vec3 up = normalize(v_up);
    vec3 col = v_color0.rgb * column_light(n, up, 0.0) * u_lightColor.rgb;

    vec3  lp    = v_tangent.xyz;
    float front = lp.y / max(length(lp.xy), 1e-4);
    if (v_color0.a > 0.5 && lp.z > 1.48 && lp.z < 1.70 && front > 0.35)
        col = vec3(0.05, 0.06, 0.08) + 0.25 * max(dot(n, up), 0.0);

    gl_FragColor = vec4(haze(col, v_relPos), 1.0);
}
