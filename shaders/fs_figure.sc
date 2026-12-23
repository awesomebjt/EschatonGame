$input v_color0, v_normal, v_up, v_relPos

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"

// People, pigeons and cars: their colours under the column's light, in the haze. (A wing is two faces
// back to back in the mesh, each with its own normal.)
void main()
{
    vec3 n  = normalize(v_normal);
    vec3 up = normalize(v_up);
    vec3 col = v_color0.rgb * column_light(n, up, 0.0) * u_lightColor.rgb;
    gl_FragColor = vec4(haze(col, v_relPos), 1.0);
}
