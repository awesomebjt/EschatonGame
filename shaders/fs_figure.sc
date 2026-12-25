$input v_color0, v_normal, v_up, v_relPos, v_shadowUv

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"
#include "tree_shadow.sh"
#include "surroundings.sh"

// People, pigeons and cars: their colours under the column's light and the street lamps', in the haze. Paint and
// what is polished mirror the sky besides, lights are as bright as they are, and glass, drawn blended, is mostly
// what it mirrors. (A wing is two faces back to back in the mesh, each with its own normal.)
void main()
{
    vec3  n    = normalize(v_normal);
    vec3  up   = normalize(v_up);
    vec3  view = normalize(v_relPos);
    float kind = v_color0.a;
    if (kind > 0.875) {
        // Premultiplied alpha.
        float share = mirror_share(view, n);
        vec3  env   = haze_apply(surroundings(reflect(view, n), up), haze_transmittance(v_relPos));
        gl_FragColor = vec4(env * share * 0.9 + v_color0.rgb * 0.2 * u_lightColor.rgb, 0.24 + 0.72 * share);
        return;
    }
    vec3 lamps = lamp_light(v_shadowUv, tree_altitude(v_relPos, u_cylinder)) + moving_light(v_shadowUv, tree_altitude(v_relPos, u_cylinder), v_relPos, n);
    vec3 col   = v_color0.rgb * (column_light(n, up, 0.0) * u_lightColor.rgb + lamps);
    if (kind > 0.0625 && kind < 0.1875)
        // In a room, under its lamps, which fs_building draws warmer at night; the street's don't reach.
        col = v_color0.rgb * (column_light(n, up, 0.0) * u_lightColor.rgb * 0.6
                              + mix(vec3(0.42, 0.42, 0.42), vec3(0.74, 0.62, 0.48), u_treeShadowMap.w) * (0.75 + 0.35 * dot(n, up)));
    else if (kind > 0.625)
        col = v_color0.rgb;
    else if (kind > 0.1875)
        col += (surroundings(reflect(view, n), up) + lamps * 0.5) * mirror_share(view, n) * (kind > 0.375 ? 0.7 : 1.0);
    gl_FragColor = vec4(haze(col, v_relPos), 1.0);
}
