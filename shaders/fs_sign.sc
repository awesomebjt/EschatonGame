$input v_texcoord0, v_color0, v_relPos, v_normal, v_up, v_shadowUv

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"
#include "tree_shadow.sh"

// A board's bars (texcoord x < 0) and text, lit already, or a street sign's paint, premultiplied. The atlas is a signed
// distance field: 0.5 on a glyph's edge (render/crt_text.h).
SAMPLER2D(s_glyphs, 0);

void main()
{
    float d = texture2D(s_glyphs, max(v_texcoord0, vec2(0.0, 0.0))).r;
    // Antialiased over a pixel; where a stroke is thinner than that, it dims rather than breaks up.
    float w = clamp(0.75 * fwidth(d), 1e-4, 0.5);
    float a = v_texcoord0.x < -0.5 ? 1.0 : smoothstep(0.5 - w, 0.5 + w, d);
    a *= v_color0.a;
    // Paint takes the light its blade does (fs_building, which draws that).
    vec3  n     = v_normal;
    float alt   = tree_altitude(v_relPos, u_cylinder);
    float light = column_light_shaded(n, v_up, 0.0, tree_shadow(v_shadowUv, alt));
    vec3  lamp  = lamp_light(v_shadowUv, alt) + moving_light(v_shadowUv, alt, v_relPos, n);
    vec3  lit   = light * u_lightColor.rgb + lamp * 0.75 * light / max(light, 0.25);
    vec3  col   = v_color0.rgb * mix(vec3(1.0, 1.0, 1.0), lit, step(0.5, dot(n, n)));
    gl_FragColor = vec4(haze_apply(col, haze_transmittance(v_relPos)) * a, a);
}
