$input v_color0, v_normal, v_up, v_relPos, v_shadowUv

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"
#include "tree_shadow.sh"

uniform vec4 u_material;      // x: 1 = emissive (the light column), 0 = lit
uniform vec4 u_cloudShadow;   // x: shadow strength (0 = off), y: camera map y, z: map length
uniform vec4 u_cylinder;      // x: radius R, y: camera altitude
SAMPLER2D(s_cloudShadow, 0);  // fraction of the column hidden by cloud, over the map

void main()
{
    vec3 n  = normalize(v_normal);
    vec3 up = normalize(v_up);

    // The shadow map repeats along the axis like the cloud field, but there are no
    // clouds over the mountains beyond the ends.
    float y_map  = u_cloudShadow.y + v_relPos.z;
    float floor_ = step(0.0, y_map) * step(y_map, u_cloudShadow.z);
    float shadow = min(texture2D(s_cloudShadow, v_shadowUv.xy).r * u_cloudShadow.x * floor_, 1.0);
    float trees  = tree_shadow(v_shadowUv, tree_altitude(v_relPos, u_cylinder)) * (1.0 - u_material.x);
    float light  = column_light_shaded(n, up, shadow, trees);
    vec3 col = v_color0.rgb * mix(light, 1.0, u_material.x) * u_lightColor.rgb;

    float fog = fog_amount(length(v_relPos)) * (1.0 - 0.7 * u_material.x);
    gl_FragColor = vec4(mix(col, u_fogColor.rgb, fog), 1.0);
}
