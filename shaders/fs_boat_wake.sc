$input v_texcoord0, v_color0, v_relPos, v_shadowUv

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"
#include "tree_shadow.sh"
#include "grass.sh"
#include "froth.sh"

// Foam where its screw has churned the water, and along the two arms of its bow wave, all of it going as it ages.
void main()
{
    float s    = v_texcoord0.x;
    float off  = abs(v_texcoord0.y);
    float beam = v_color0.x;
    vec2  at   = u_ground[1].xy + v_color0.yz;
    float px   = max(length(dFdx(at)), length(dFdy(at)));
    float wide = 0.22 + 0.045 * s;
    float arm  = (off - 0.06 * beam - 0.27 * s) / wide;
    float mid  = off / (0.32 * beam + 0.03 * s);
    float crest = exp(-arm * arm) * exp(-s / 20.0);
    float churn = exp(-mid * mid) * exp(-max(s - 2.8 * beam, 0.0) / 17.0) * smoothstep(1.8 * beam, 2.8 * beam, s);
    // Neither is all of a piece: the arms are a row of short crests, set across them, and the churn comes in clots.
    float row    = 0.5 + 0.5 * sin(2.6 * (s - 0.75 * off));
    float clots  = tree_noise(at * 0.9) * 0.6 + tree_noise(at * 2.3 + 17.0) * 0.55;
    crest *= mix(1.0, row, smoothstep(1.5 * beam, 4.0 * beam, s)) * (0.35 + clots);
    churn *= 0.30 + 1.1 * clots;
    float amount = clamp(0.95 * churn + 0.90 * crest, 0.0, 1.0) * (1.0 - smoothstep(50.0, 72.0, s));
    // Far off, what the lace of it comes to.
    float foam = mix(froth(at, amount, px) * 0.85, 0.62 * amount, smoothstep(0.10, 0.5, px));
    vec3  lit  = 0.85 * u_lightColor.rgb + lamp_light(v_shadowUv, 0.0);
    gl_FragColor = vec4(haze(vec3(0.86, 0.90, 0.90) * lit, v_relPos) * foam, foam);
}
