$input v_relPos

#include <bgfx_shader.sh>

// The Moon and the Milky Way along the eye's ray, both baked about the axis (tools/sky.py): east, north, and out.
// In the hub's frame, before the sky turns, east is +x, north +y, and out is -z.
SAMPLER2D(s_moon,  0);
SAMPLER2D(s_milky, 1);
uniform vec4 u_turn;    // xy: the cosine and sine of how far the sky has turned, z: the sine of the Moon's radius

#define k_moon_margin 1.02      // sky.py's MOON_MARGIN
#define k_milky       0.45      // the Milky Way's brightest, beside a sunlit Moon that would drown it to the eye

void main()
{
    vec3 d   = normalize(v_relPos);
    vec2 en  = vec2(u_turn.x * d.x + u_turn.y * d.y, u_turn.x * d.y - u_turn.y * d.x);
    float o  = max(-d.z, 0.0);

    // The textures have west to the right, as a sky seen from within does.
    vec2 q   = en / sqrt(1.0 + o);
    vec3 far = texture2D(s_milky, vec2(0.5 - 0.5 * q.x, 0.5 - 0.5 * q.y)).rgb;
    vec3 col = far * far * k_milky;

    vec2  m   = en / u_turn.z;
    float r   = length(m);
    float w   = max(fwidth(r), 1e-4);
    vec3  lit = texture2D(s_moon, vec2(0.5, 0.5) - 0.5 / k_moon_margin * m).rgb;
    col = mix(lit, col, smoothstep(1.0 - w, 1.0, r));
    gl_FragColor = vec4(col, 1.0);
}
