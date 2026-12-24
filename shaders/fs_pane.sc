$input v_color0, v_normal, v_up, v_relPos, v_shadowUv, v_texcoord0, v_tangent

#include <bgfx_shader.sh>
#include "fog.sh"

// A shop's window glass (the module sets' `glass`), blended over the room behind it, premultiplied: a
// faint tint, and a reflection of the hazy far side that grows to nearly all of it at a grazing look.
// Only near LODs have any, so it needs no haze of its own.
void main()
{
    vec3  n    = normalize(v_normal);
    vec3  view = normalize(v_relPos);
    float f    = 1.0 - abs(dot(view, n));
    float fres = 0.04 + 0.96 * f * f * f * f * f;
    // Looking up it mirrors the bright column's side of the sky, looking down the street.
    float up   = clamp(0.5 + dot(reflect(view, n), normalize(v_up)), 0.0, 1.0);
    vec3  sky  = u_fogColor.rgb * mix(0.45, 1.0, up);
    gl_FragColor = vec4(sky * fres * 0.85, 0.05 + 0.85 * fres);
}
