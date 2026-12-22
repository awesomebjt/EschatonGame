$input v_color0, v_normal, v_up, v_relPos, v_shadowUv, v_texcoord0, v_tangent

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"
#include "tree_shadow.sh"

// The trains, lifts and shuttles. v_tangent.xyz is the place in the car (x along, y across, z up from the running
// surface), .w the world::TrainMaterial: 0-4 the outside, 5-9 the inside, 10-11 lamps, 12 a
// window drawn dark on the far LODs, 13 glass, which is drawn in a blended pass of its own.
SAMPLER2D(s_cloudShadow, 0);
uniform vec4 u_cloudShadow;   // x: strength, y: camera y, z: map length

// What the paint and the glass mirror: the lit air above, the darker ground below, and the
// column as a bright line along the axis.
vec3 surroundings(vec3 r, vec3 up)
{
    float h     = dot(r, up);
    vec3  air   = u_fogColor.rgb;
    vec3  ground = vec3(0.30, 0.29, 0.26) * u_lightColor.rgb;
    vec3  c     = mix(ground, air, smoothstep(-0.25, 0.35, h));
    vec3  s     = vec3(r.xy, 0.0);
    float beam  = max(dot(s / max(length(s), 1e-3), up), 0.0) * smoothstep(0.05, 0.3, length(s));
    return c + u_lightColor.rgb * (1.6 * pow(beam, 900.0) + 0.25 * pow(beam, 60.0));
}

void main()
{
    vec3  n    = normalize(v_normal);
    vec3  up   = normalize(v_up);
    vec3  view = normalize(v_relPos);
    float mat  = v_tangent.w;
    vec3  car  = v_tangent.xyz;
    vec3  base = v_color0.rgb;
    float fres = 0.04 + 0.96 * pow(1.0 - clamp(abs(dot(view, n)), 0.0, 1.0), 5.0);

    if (mat > 12.5) {
        // Glass, seen from either side: a slight tint and what it mirrors. Premultiplied alpha.
        vec3 nn   = dot(view, n) > 0.0 ? -n : n;
        vec3 env  = surroundings(reflect(view, nn), up);
        vec3 t    = haze_transmittance(v_relPos);
        float a   = 0.16 + 0.8 * fres;
        gl_FragColor = vec4(haze_apply(env, t) * fres * 0.9 + base * 0.1, a);
        return;
    }

    float alt   = tree_altitude(v_relPos, u_cylinder);
    float cloud = texture2D(s_cloudShadow, v_shadowUv.xy).x * u_cloudShadow.x * (1.0 - smoothstep(1400.0, 1700.0, alt));
    float shade = tree_shadow(v_shadowUv, alt);
    vec3  col;
    if (mat < 4.5) {
        vec3 light = column_light_shaded(n, up, cloud, shade) * u_lightColor.rgb;
        float gloss = mat < 0.5 ? 1.0 : mat < 1.5 ? 1.0 : mat < 2.5 ? 1.3 : 0.25;
        // Painted panels: a seam every few metres, too fine to see from afar.
        float w    = fwidth(car.x);
        float seam = (1.0 - smoothstep(0.004, 0.004 + w, abs(mod(car.x + 1.7, 3.4) - 1.7))) * clamp(0.012 / max(w, 1e-4), 0.0, 1.0);
        col  = base * 1.25 * light * (1.0 - 0.4 * seam * step(mat, 1.5));
        col += surroundings(reflect(view, n), up) * fres * gloss * (1.0 - 0.8 * shade);
    } else if (mat < 9.5) {
        // Inside, under its own lamps: the same by day and night, plus what the windows let in,
        // most of it onto the floor and seats beside them.
        float side  = clamp(abs(car.y) / 1.4, 0.0, 1.0);
        float lamps = 0.50 + 0.34 * max(dot(n, up), 0.0) + 0.10 * abs(dot(n, cross(up, vec3(0.0, 0.0, 1.0))));
        float low   = smoothstep(0.45, 1.05, car.z);                    // under and between the seats
        float day   = (0.10 + 0.22 * side) * (0.35 + 0.65 * max(dot(n, up), 0.0));
        vec3  light = vec3(1.0, 0.96, 0.89) * lamps * mix(0.72, 1.0, low) + u_lightColor.rgb * day;
        if (mat > 5.5 && mat < 6.5) {                                   // the floor's flecks
            float near = 1.0 - smoothstep(0.01, 0.04, fwidth(v_texcoord0.x) + fwidth(v_texcoord0.y));
            base *= 1.0 + near * 0.35 * (tree_noise(v_texcoord0 * 70.0) - 0.5);
        } else if (mat > 6.5 && mat < 7.5) {                            // the seats' weave
            vec2  c    = car.xy * 26.0 + car.z * vec2(26.0, 0.0);
            float near = 1.0 - smoothstep(0.15, 0.6, max(fwidth(c.x), fwidth(c.y)));
            base *= 1.0 + near * 0.35 * (step(0.5, fract(0.5 * (floor(c.x) + floor(c.y)))) - 0.5);
        }
        col = base * light;
        if (mat > 7.5)
            col += vec3(0.5, 0.5, 0.5) * pow(max(dot(reflect(view, n), up), 0.0), 20.0);
    } else if (mat < 11.5) {
        col = base * (mat > 10.5 ? 1.0 : 0.98);
    } else {
        // A window from afar. By night the lamps behind it outshine what it mirrors.
        float dark = clamp(1.0 - dot(u_lightColor.rgb, vec3(0.33, 0.34, 0.33)), 0.0, 1.0);
        col  = base * column_light_shaded(n, up, cloud, shade) * u_lightColor.rgb;
        col += surroundings(reflect(view, n), up) * (0.10 + 0.9 * fres);
        col  = mix(col, vec3(0.95, 0.86, 0.68), 0.12 + 0.75 * dark);
    }
    gl_FragColor = vec4(haze(col, v_relPos), 1.0);
}
