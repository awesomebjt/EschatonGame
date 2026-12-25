$input a_position, a_normal, a_color0, i_data0, i_data1, i_data2, i_data3
$output v_color0, v_normal, v_up, v_relPos, v_shadowUv

#include <bgfx_shader.sh>
#include "cylinder.sh"

// People, pigeons and cars (render/figure_renderer.h), instanced, each with its own place, axes and colours.
// i_data0: xyz the model's origin, map metres relative to the camera in x and y (x wrapped), absolute
//          altitude in z (as cyl_position expects); w its scale
// i_data1: xyz its right, along the local map axes there; w a pigeon's wings' angle up, radians, or how
//          bright a car's lights are
// i_data2: xyz its forward; w a seed in [0, 1) for its colours
// i_data3: xyz its up; w which palette: 0 a person's, 1 a car's, 2 a person's
//          who is indoors, 3 a walker's (i_data1.w is how far through a stride)
// The vertex colour's alpha says which colour a vertex takes (tools/figures.py). What the fragment shader
// gets as alpha is how its surface answers light: 0 matt, 0.125 matt and
// indoors, 0.25 paint, 0.5 polished, 0.75 alight, 1 glass.

uniform vec4 u_shadowUv;    // xy: the camera's place in the whole floor's map, zw: uv per map metre
uniform vec4 u_treeShadow;  // xy: the camera's uv in the lamps' near window, z: uv per map metre

#define WING_ROOT 0.035

// The joints of a walker, as tools/figure_people.py's.
#define HIP      0.93
#define KNEE     0.52
#define ANKLE    0.085
#define SHOULDER 1.405

// Turned about the x axis through (y0, z0): what hangs below swings forward.
void swing(inout vec3 p, inout vec3 n, float z0, float a)
{
    float c = cos(a), s = sin(a);
    p.yz = vec2(p.y * c - (p.z - z0) * s, p.y * s + (p.z - z0) * c + z0);
    n.yz = vec2(n.y * c - n.z * s, n.y * s + n.z * c);
}

// A walker's limbs at `phase` of the stride (two steps, 1.39 m, game::StreetLife). `limb`: 1 and 2 the left
// and right legs, 3 and 4 the arms, 0 the rest. The foot behind the body carries it back while the other comes
// forward, its knee bent; the arms go against the legs; and the whole sinks as the legs part, which keeps the
// feet on the ground.
void walk(inout vec3 p, inout vec3 n, float limb, float phase)
{
    float hip = 0.384 * sin(phase);
    if (limb > 0.5) {
        float side = abs(limb - 1.0) < 0.5 || abs(limb - 3.0) < 0.5 ? 1.0 : -1.0;
        if (limb < 2.5) {
            float lift = max(side * cos(phase + 0.35), 0.0);
            float knee = 0.07 + 0.95 * lift * lift;
            float z    = p.z;
            swing(p, n, ANKLE, (knee - side * hip) * 0.75 * (1.0 - smoothstep(0.075, 0.13, z)));
            swing(p, n, KNEE, -knee * (1.0 - smoothstep(KNEE - 0.06, KNEE + 0.06, z)));
            swing(p, n, HIP, side * hip + 0.03);
        } else {
            swing(p, n, SHOULDER, -side * hip * 0.8);
        }
    }
    p.z -= HIP * (1.0 - cos(hip));
}

// Which of a palette's colours: a different irrational step for each palette takes the 256 seeds evenly over it.
float spread(float seed, float step_) { return fract(seed * 256.0 * step_); }

vec3 pick(float h, vec3 c0, vec3 c1, vec3 c2, vec3 c3, vec3 c4, vec3 c5, vec3 c6, vec3 c7)
{
    float k = floor(h * 8.0);
    return k < 1.0 ? c0 : k < 2.0 ? c1 : k < 3.0 ? c2 : k < 4.0 ? c3 : k < 5.0 ? c4 : k < 6.0 ? c5 : k < 7.0 ? c6 : c7;
}

// The codes of tools/figure_kit.py, in tenths. A figure's own colour is multiplied by the vertex's, which
// carries its shade.
#define PLAIN  10.0
#define GLOW    9.0
#define TINT_A  8.0
#define SHINY   7.0
#define TINT_B  6.0
#define GLASS   5.0
#define SKIN    4.0
#define TINT_C  3.0
#define HAIR    2.0
#define WING    1.0

bool is(float code, float c) { return abs(code - c) < 0.5; }

vec3 colour_of(float code, vec3 rgb, float seed, float palette)
{
    if (is(code, TINT_A)) {
        float h = spread(seed, 0.6180340);
        if (abs(palette - 1.0) < 0.5) {     // paint: most cars are white, grey or black
            vec3 c = h < 0.22 ? vec3(0.86, 0.87, 0.87) : h < 0.38 ? vec3(0.56, 0.58, 0.60) : h < 0.54 ? vec3(0.17, 0.18, 0.20)
                   : h < 0.68 ? vec3(0.03, 0.031, 0.035) : h < 0.76 ? vec3(0.48, 0.05, 0.05) : h < 0.87 ? vec3(0.05, 0.17, 0.46)
                   : h < 0.94 ? vec3(0.30, 0.47, 0.45) : vec3(0.50, 0.43, 0.35);
            return rgb * c;
        }
        return rgb * pick(h, vec3(0.72, 0.20, 0.16), vec3(0.18, 0.30, 0.55), vec3(0.85, 0.84, 0.78), vec3(0.20, 0.45, 0.30),
                          vec3(0.80, 0.62, 0.22), vec3(0.35, 0.22, 0.40), vec3(0.12, 0.12, 0.14), vec3(0.55, 0.55, 0.58));
    }
    if (is(code, TINT_B)) {
        float h = spread(seed, 0.7548777);
        return rgb * pick(h, vec3(0.10, 0.12, 0.20), vec3(0.22, 0.22, 0.24), vec3(0.30, 0.25, 0.18), vec3(0.08, 0.08, 0.09),
                          vec3(0.45, 0.40, 0.32), vec3(0.18, 0.24, 0.36), vec3(0.50, 0.48, 0.44), vec3(0.28, 0.16, 0.12));
    }
    if (is(code, TINT_C)) {      // a scarf, a hat, a shirt
        float h = spread(seed, 0.4142136);
        return rgb * pick(h, vec3(0.88, 0.87, 0.83), vec3(0.62, 0.12, 0.12), vec3(0.16, 0.20, 0.32), vec3(0.75, 0.58, 0.28),
                          vec3(0.30, 0.42, 0.36), vec3(0.20, 0.20, 0.22), vec3(0.60, 0.68, 0.76), vec3(0.58, 0.40, 0.44));
    }
    if (is(code, SKIN)) {
        float h = spread(seed, 0.5698403);
        return rgb * pick(h, vec3(0.93, 0.76, 0.64), vec3(0.85, 0.65, 0.50), vec3(0.72, 0.52, 0.38), vec3(0.58, 0.40, 0.28),
                          vec3(0.44, 0.29, 0.20), vec3(0.32, 0.21, 0.15), vec3(0.90, 0.72, 0.58), vec3(0.65, 0.47, 0.34));
    }
    if (is(code, HAIR)) {
        float h = spread(seed, 0.8191725);
        return rgb * pick(h, vec3(0.06, 0.05, 0.05), vec3(0.20, 0.13, 0.08), vec3(0.40, 0.27, 0.14), vec3(0.75, 0.62, 0.38),
                          vec3(0.55, 0.53, 0.50), vec3(0.12, 0.08, 0.06), vec3(0.50, 0.22, 0.10), vec3(0.85, 0.84, 0.80));
    }
    return rgb;                  // as it is
}

void main()
{
    vec3 lp = a_position;
    vec3 ln = a_normal;
    float code = floor(a_color0.a * 10.0 + 0.5);
    if (is(code, WING)) {
        // A wing, turned about the line along y where it meets the body: up by the angle on either side.
        float side = lp.x < 0.0 ? -1.0 : 1.0;
        float ang  = i_data1.w * side;
        float c = cos(ang), s = sin(ang);
        float dx = lp.x - side * WING_ROOT;
        lp = vec3(side * WING_ROOT + dx * c - lp.z * s, lp.y, dx * s + lp.z * c);
        ln = vec3(ln.x * c - ln.z * s, ln.y, ln.x * s + ln.z * c);
    }
    if (i_data3.w > 2.5)
        walk(lp, ln, floor((code * 0.1 - a_color0.a) * 100.0 + 0.5), i_data1.w);
    lp *= i_data0.w;

    vec3 tangent, up;
    vec3 base = cyl_position(i_data0.xyz, tangent, up);
    vec3 q = lp.x * i_data1.xyz + lp.y * i_data2.xyz + lp.z * i_data3.xyz;
    vec3 n = ln.x * i_data1.xyz + ln.y * i_data2.xyz + ln.z * i_data3.xyz;
    vec3 p = base + cyl_direction(q, tangent, up);

    vec3  colour = colour_of(code, a_color0.rgb, i_data2.w, i_data3.w);
    float answer = abs(i_data3.w - 2.0) < 0.5 ? 0.125 : 0.0;
    if (is(code, SHINY)) answer = 0.5;
    if (is(code, GLASS)) answer = 1.0;
    if (is(code, TINT_A) && abs(i_data3.w - 1.0) < 0.5) answer = 0.25;
    if (is(code, GLOW)) {
        answer = 0.75;
        if (abs(i_data3.w - 1.0) < 0.5) colour *= mix(0.30, 1.5, i_data1.w);    // a car's lights; a phone is always lit
    }
    v_color0    = vec4(colour, answer);
    v_normal    = cyl_direction(n, tangent, up);
    v_up        = up;
    v_relPos    = p;
    vec2 rel    = i_data0.xy + q.xy;
    v_shadowUv  = vec4(u_shadowUv.xy + rel * u_shadowUv.zw, u_treeShadow.xy + rel * u_treeShadow.z);
    gl_Position = mul(u_viewProj, vec4(p, 1.0));
}
