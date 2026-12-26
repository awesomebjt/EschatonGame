$input v_texcoord0, v_color0, v_relPos

#include <bgfx_shader.sh>

// The tablet's screen: a tile of the map, a flat colour, or text from the signs' distance field. It shines by itself,
// so the column's light doesn't come into it.
SAMPLER2D(s_tablet, 0);
uniform vec4 u_tablet;      // x: 0 a tile, 1 flat, 2 text; y: its brightness
uniform vec4 u_tabletClip;  // left, bottom, right, top of what may be drawn on, in the tablet's metres

void main()
{
    if (v_relPos.x < u_tabletClip.x || v_relPos.y < u_tabletClip.y || v_relPos.x > u_tabletClip.z || v_relPos.y > u_tabletClip.w)
        discard;
    vec4 c = v_color0;
    if (u_tablet.x < 0.5) {
        c.rgb *= texture2D(s_tablet, v_texcoord0).rgb;
    } else if (u_tablet.x > 1.5) {
        float d = texture2D(s_tablet, v_texcoord0).r;
        float w = max(0.75 * fwidth(d), 1e-4);
        c.a *= smoothstep(0.5 - w, 0.5 + w, d);
    }
    gl_FragColor = vec4(c.rgb * u_tablet.y, c.a);
}
