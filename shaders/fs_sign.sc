$input v_texcoord0, v_color0, v_relPos

#include <bgfx_shader.sh>
#include "fog.sh"

// A lit screen's bars (texcoord x < 0) and text, premultiplied. The atlas is a signed distance field: 0.5 on
// a glyph's edge (render/crt_text.h).
SAMPLER2D(s_glyphs, 0);

void main()
{
    float d = texture2D(s_glyphs, max(v_texcoord0, vec2(0.0, 0.0))).r;
    // Antialiased over a pixel; where a stroke is thinner than that, it dims rather than breaks up.
    float w = clamp(0.75 * fwidth(d), 1e-4, 0.5);
    float a = v_texcoord0.x < -0.5 ? 1.0 : smoothstep(0.5 - w, 0.5 + w, d);
    a *= v_color0.a;
    gl_FragColor = vec4(haze_apply(v_color0.rgb, haze_transmittance(v_relPos)) * a, a);
}
