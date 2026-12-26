$input v_color0, v_normal, v_up, v_relPos, v_shadowUv, v_texcoord0

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"
#include "tree_shadow.sh"
#include "grass.sh"
#include "water.sh"
#include "bank.sh"
#include "paving.sh"

uniform vec4 u_material;      // x: 1 = emissive (the light column), 0 = lit; yzw: the column's glow
uniform vec4 u_cloudShadow;   // x: shadow strength (0 = off), y: camera map y, z: map length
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
    float alt    = tree_altitude(v_relPos, u_cylinder);
    float trees  = tree_shadow(v_shadowUv, alt) * (1.0 - u_material.x);
    float light  = column_light_shaded(n, up, shadow, trees);
    // The column shows its glow (LightParams::glow), not the light it gives.
    vec3 lit = mix(light * u_lightColor.rgb + lamp_light(v_shadowUv, alt) + moving_light(v_shadowUv, alt, v_relPos, n), u_material.yzw, u_material.x);

    // The surface rides in the vertex alpha (world::TerrainSurface), one for the whole face.
    float surface = floor(v_color0.a * 255.0 + 0.5);
    vec2  rel = v_texcoord0;
    vec2  dx  = dFdx(rel);
    vec2  dy  = dFdy(rel);
    vec3  col;
    if (surface == 1.0) {
        col = grass(v_color0.rgb, rel, dx, dy) * lit;
    } else if (surface == 2.0) {
        // The far shade map's uv is the map's own: (x / width, y / length).
        col = water(v_color0.rgb, rel, dx, dy, v_relPos, up, v_shadowUv.xy + u_treeShadowFar.xy, light,
                    (1.0 - shadow) * (1.0 - trees), v_shadowUv);
    } else if (surface == 3.0) {
        col = bank(v_color0.rgb, rel, dx, dy, alt, dot(n, up)) * lit;
    } else if (surface >= 4.0) {
        col = paving(surface, v_color0.rgb, rel, dx, dy) * lit;
    } else {
        col = v_color0.rgb * lit;
    }

    // The column is far brighter than anything it lights, more than this image can
    // hold; at full strength the haze would bury its far reaches, so it takes half
    // the clear air's and none of the night mist's.
    float e = u_material.x;
    vec3  t = exp(-(u_fog[0].xyz * (1.0 - 0.5 * e) + u_fog[1].x * (1.0 - e)) * air_path(v_relPos));
    gl_FragColor = vec4(haze_apply(col, t), 1.0);
}
