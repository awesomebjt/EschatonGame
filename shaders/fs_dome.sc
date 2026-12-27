$input v_relPos

#include <bgfx_shader.sh>

// The whole sky, seen from space (render::Outside): fs_sky's half of it about the Moon, the other about the Earth
// (tools/sky.py), and the Sun. East, north, and away from the Moon.
SAMPLER2D(s_moon,  0);
SAMPLER2D(s_milky, 1);
SAMPLER2D(s_back,  2);
uniform vec4 u_sun;         // xyz: to the Sun
uniform vec4 u_hull;        // x, y: the sines of the Moon's and the Earth's radii

#define k_moon_margin 1.02  // sky.py's MOON_MARGIN
#define k_milky       0.45  // as fs_sky's

float noise3(vec3 p)
{
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec4 h = fract(sin(vec4(0.0, 57.0, 113.0, 170.0) + i.x + i.y * 57.0 + i.z * 113.0) * 43758.5453);
    vec4 g = fract(sin(vec4(1.0, 58.0, 114.0, 171.0) + i.x + i.y * 57.0 + i.z * 113.0) * 43758.5453);
    vec4 m = mix(h, g, f.x);
    vec2 k = mix(m.xz, m.yw, f.y);
    return mix(k.x, k.y, f.z);
}

void main()
{
    vec3  d    = normalize(v_relPos);
    vec2  q    = d.xy / sqrt(1.0 + abs(d.z));
    vec2  uv   = vec2(0.5 - 0.5 * q.x, 0.5 - 0.5 * q.y);
    vec3  a    = texture2D(s_milky, uv).rgb;
    vec3  b    = texture2D(s_back, uv).rgb;
    vec3  far  = d.z < 0.0 ? a : b;
    vec3  col  = far * far * k_milky;

    vec2  m    = d.xy / u_hull.x;
    float r    = length(m);
    vec3  moon = texture2DLod(s_moon, vec2(0.5, 0.5) - 0.5 / k_moon_margin * m, 2.0).rgb;
    float w    = max(fwidth(r), 1e-4);
    if (d.z < 0.0)
        col = mix(moon, col, smoothstep(1.0 - w, 1.0, r));

    // The Earth, two degrees across, a crescent: sea under cloud, and air round its edge.
    vec2  e = d.xy / u_hull.y;
    r = length(e);
    w = max(fwidth(r), 1e-4);
    if (d.z > 0.0) {
        vec3  n     = vec3(e, -sqrt(max(1.0 - r * r, 0.0)));           // toward the eye
        float day   = smoothstep(-0.04, 0.35, dot(n, u_sun.xyz));
        float cloud = noise3(n * 3.1 + 2.0) * 0.6 + noise3(n * vec3(7.0, 13.0, 7.0)) * 0.4;
        vec3  sea   = mix(vec3(0.05, 0.16, 0.42), vec3(0.30, 0.27, 0.16), smoothstep(0.55, 0.62, noise3(n * 1.9 + 11.0)));
        vec3  earth = mix(sea, vec3(0.95, 0.97, 1.0), smoothstep(0.42, 0.66, cloud)) * 1.25 + vec3(0.10, 0.22, 0.45) * r * r * r;
        col = mix(earth * day + vec3(0.004, 0.005, 0.008), col, smoothstep(1.0 - w, 1.0, r));
        col += vec3(0.16, 0.34, 0.75) * exp(-max(r - 1.0, 0.0) * 26.0) * step(1.0, r) * smoothstep(-0.1, 0.5, dot(normalize(vec3(e, 0.0)), u_sun.xyz));
    }

    // The Sun, and what of it the glass and the eye spread round it.
    float off = acos(clamp(dot(d, u_sun.xyz), -1.0, 1.0));
    col += vec3(1.0, 0.97, 0.90) * (3.0 * (1.0 - smoothstep(0.0045, 0.0060, off)) + 0.55 * exp(-off * 32.0) + 0.10 * exp(-off * 6.0));
    gl_FragColor = vec4(min(col, vec3(1.0, 1.0, 1.0)), 1.0);
}
