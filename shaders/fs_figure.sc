$input v_color0, v_normal, v_up, v_relPos, v_shadowUv

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"
#include "tree_shadow.sh"

// People, pigeons and cars: their colours under the column's light and the street lamps', in the haze. (A wing is two faces
// back to back in the mesh, each with its own normal.)
void main()
{
    vec3 n  = normalize(v_normal);
    vec3 up = normalize(v_up);
    vec3 col = v_color0.rgb * (column_light(n, up, 0.0) * u_lightColor.rgb
                               + lamp_light(v_shadowUv, tree_altitude(v_relPos, u_cylinder)));
    gl_FragColor = vec4(haze(col, v_relPos), 1.0);
}
