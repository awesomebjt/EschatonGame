$input a_position, a_normal, a_color0, i_data0, i_data1, i_data2, i_data3
$output v_color0, v_normal, v_up, v_relPos, v_shadowUv

#include <bgfx_shader.sh>
#include "cylinder.sh"

// People, pigeons and cars (render/figure_renderer.h): a low-polygon mesh, instanced, each with its own
// place, axes and colours.
// i_data0: xyz the model's origin, map metres relative to the camera in x and y (x wrapped), absolute
//          altitude in z (as cyl_position expects); w its scale
// i_data1: xyz its right, along the local map axes there; w a pigeon's wings' angle up, radians
// i_data2: xyz its forward; w a seed in [0, 1) for its colours
// i_data3: xyz its up; w which palette: 0 a person's, 1 a car's
// The vertex colour's alpha says which colour a vertex takes (tools/figures.py).

uniform vec4 u_shadowUv;    // xy: the camera's place in the whole floor's map, zw: uv per map metre
uniform vec4 u_treeShadow;  // xy: the camera's uv in the lamps' near window, z: uv per map metre

#define WING_ROOT 0.035

float hash1(float x) { return fract(sin(x * 91.3458) * 47453.5453); }

vec3 pick(float h, vec3 c0, vec3 c1, vec3 c2, vec3 c3, vec3 c4, vec3 c5, vec3 c6, vec3 c7)
{
    float k = floor(h * 8.0);
    return k < 1.0 ? c0 : k < 2.0 ? c1 : k < 3.0 ? c2 : k < 4.0 ? c3 : k < 5.0 ? c4 : k < 6.0 ? c5 : k < 7.0 ? c6 : c7;
}

vec3 colour_of(float code, vec3 rgb, float seed, float palette)
{
    if (code > 0.9) return rgb;
    if (code > 0.7) {
        float h = hash1(seed * 17.0 + 1.0);
        if (palette > 0.5)       // paint
            return pick(h, vec3(0.82, 0.82, 0.80), vec3(0.55, 0.57, 0.60), vec3(0.07, 0.07, 0.08), vec3(0.50, 0.08, 0.07),
                        vec3(0.10, 0.20, 0.42), vec3(0.30, 0.32, 0.34), vec3(0.85, 0.72, 0.20), vec3(0.18, 0.33, 0.22));
        return pick(h, vec3(0.72, 0.20, 0.16), vec3(0.18, 0.30, 0.55), vec3(0.85, 0.84, 0.78), vec3(0.20, 0.45, 0.30),
                    vec3(0.80, 0.62, 0.22), vec3(0.35, 0.22, 0.40), vec3(0.12, 0.12, 0.14), vec3(0.55, 0.55, 0.58));
    }
    if (code > 0.5) {
        float h = hash1(seed * 29.0 + 2.0);
        return pick(h, vec3(0.10, 0.12, 0.20), vec3(0.22, 0.22, 0.24), vec3(0.30, 0.25, 0.18), vec3(0.08, 0.08, 0.09),
                    vec3(0.45, 0.40, 0.32), vec3(0.18, 0.24, 0.36), vec3(0.50, 0.48, 0.44), vec3(0.28, 0.16, 0.12));
    }
    if (code > 0.3) {
        float h = hash1(seed * 43.0 + 3.0);
        return pick(h, vec3(0.93, 0.76, 0.64), vec3(0.85, 0.65, 0.50), vec3(0.72, 0.52, 0.38), vec3(0.58, 0.40, 0.28),
                    vec3(0.44, 0.29, 0.20), vec3(0.32, 0.21, 0.15), vec3(0.90, 0.72, 0.58), vec3(0.65, 0.47, 0.34));
    }
    if (code > 0.15) {
        float h = hash1(seed * 61.0 + 4.0);
        return pick(h, vec3(0.06, 0.05, 0.05), vec3(0.20, 0.13, 0.08), vec3(0.40, 0.27, 0.14), vec3(0.75, 0.62, 0.38),
                    vec3(0.55, 0.53, 0.50), vec3(0.12, 0.08, 0.06), vec3(0.50, 0.22, 0.10), vec3(0.85, 0.84, 0.80));
    }
    return rgb;                  // a wing: its own colour, flapped below
}

void main()
{
    vec3 lp = a_position;
    vec3 ln = a_normal;
    if (a_color0.a < 0.15) {
        // A wing, turned about the line along y where it meets the body: up by the angle on either side.
        float side = lp.x < 0.0 ? -1.0 : 1.0;
        float ang  = i_data1.w * side;
        float c = cos(ang), s = sin(ang);
        float dx = lp.x - side * WING_ROOT;
        lp = vec3(side * WING_ROOT + dx * c - lp.z * s, lp.y, dx * s + lp.z * c);
        ln = vec3(ln.x * c - ln.z * s, ln.y, ln.x * s + ln.z * c);
    }
    lp *= i_data0.w;

    vec3 tangent, up;
    vec3 base = cyl_position(i_data0.xyz, tangent, up);
    vec3 q = lp.x * i_data1.xyz + lp.y * i_data2.xyz + lp.z * i_data3.xyz;
    vec3 n = ln.x * i_data1.xyz + ln.y * i_data2.xyz + ln.z * i_data3.xyz;
    vec3 p = base + cyl_direction(q, tangent, up);

    v_color0    = vec4(colour_of(a_color0.a, a_color0.rgb, i_data2.w, i_data3.w), 1.0);
    v_normal    = cyl_direction(n, tangent, up);
    v_up        = up;
    v_relPos    = p;
    vec2 rel    = i_data0.xy + q.xy;
    v_shadowUv  = vec4(u_shadowUv.xy + rel * u_shadowUv.zw, u_treeShadow.xy + rel * u_treeShadow.z);
    gl_Position = mul(u_viewProj, vec4(p, 1.0));
}
