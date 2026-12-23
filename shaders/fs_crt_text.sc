$input v_texcoord0, v_color0

#include <bgfx_shader.sh>

// Text on an amber phosphor screen (render::CrtText). The atlas is a signed distance field: 0.5 on a
// glyph's edge, rising to 1 a spread inside it and falling to 0 a spread outside. Premultiplied: the
// stroke covers what is behind it, so it reads over a bright scene, and the glow is added to it.
SAMPLER2D(s_glyphs, 0);
uniform vec4 u_crt;   // x: the scan lines' pitch in pixels

void main()
{
    float d = texture2D(s_glyphs, v_texcoord0).r;

    // The stroke, antialiased over about a pixel at any size.
    float w    = max(0.75 * fwidth(d), 1e-4);
    float core = smoothstep(0.5 - w, 0.5 + w, d);
    // Phosphor runs whitish where it is driven hardest, toward the middle of a stroke.
    float hot  = smoothstep(0.58, 0.8, d);
    vec3  lit  = mix(vec3(1.0, 0.69, 0.0), vec3(1.0, 0.86, 0.55), 0.55 * hot);

    // The glow: the light the phosphor spills round the stroke, deeper in colour, gone by the spread.
    float out_ = clamp(1.0 - 2.0 * d, 0.0, 1.0);
    float glow = (1.0 - core) * (0.55 * pow(1.0 - out_, 3.0) + 0.25 * pow(1.0 - out_, 8.0));

    // Scan lines: the beam's rows, dark between. The glow is light already spread through the glass,
    // so the lines cross it more faintly.
    float scan = 0.5 + 0.5 * cos(6.2831853 * gl_FragCoord.y / u_crt.x);
    vec3  col  = lit * core * mix(0.5, 1.0, scan) + vec3(1.0, 0.45, 0.02) * glow * mix(0.75, 1.0, scan);

    gl_FragColor = vec4(col * v_color0.a, core * v_color0.a);
}
