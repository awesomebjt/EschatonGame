$input v_color0, v_normal, v_up, v_relPos, v_texcoord0, v_tangent

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"

// The cooling's pipes (render/pipe_renderer.h): painted sheet over insulation, in lengths with a steel flange
// between them at every saddle, and white arrows the way the brine runs (as its stations do). v_tangent.xyz is the place in the
// hub's frame (world/hub.h), .w the world::PipeKind: 0 cold, 1 warm, 2 hot, 3 steel, 4 concrete; v_texcoord0
// is round the pipe from its top, in turns, and metres along it.
uniform vec4 u_pipeLight;   // x: 2R/pi (so the floor's light is 1), y: the z where the column's light begins,
                            // z: metres between flanges

// The column's light on a face at p looking along n, as fs_hub's column_at.
float column_at(vec3 p, vec3 n)
{
    float rho  = max(length(p.xy), 0.05);
    float nr   = dot(n.xy, p.xy) / rho;
    float dz   = u_pipeLight.y - p.z;
    float d2   = rho * rho + dz * dz;
    float tube = (-nr * (1.5707963 - atan(dz / rho) - rho * dz / d2) / (2.0 * rho)
                  + n.z * rho / (2.0 * d2)) * u_pipeLight.x;
    return clamp(tube, 0.0, 4.0);
}

// 1 within `half_` of 0, its edge a pixel wide, thinning to its share of the pixel when that is wider.
float band(float d, float half_, float w)
{
    return clamp((half_ - abs(d)) / w + 0.5, 0.0, 1.0) * min(1.0, 2.0 * half_ / w);
}

float hash11(float x)
{
    return fract(sin(x * 12.9898) * 43758.5453);
}

void main()
{
    vec3  n    = normalize(v_normal);
    vec3  hn   = normalize(v_up);
    vec3  p    = v_tangent.xyz;
    float kind = v_tangent.w;
    vec3  base = v_color0.rgb;
    vec3  view = normalize(v_relPos);
    float every = u_pipeLight.z;
    float metal = kind > 2.5 && kind < 3.5 ? 1.0 : 0.0;

    if (kind < 2.5) {
        float along = v_texcoord0.y;
        float round_ = abs(fract(v_texcoord0.x + 0.5) - 0.5);     // from the top, in turns
        float w     = max(fwidth(along), 1e-3);
        float cell  = along / every;
        float d     = (fract(cell + 0.5) - 0.5) * every;          // metres from the nearest flange
        // Sheets 5 m long, each a shade of its own, and lapped seams between them.
        float sheet = along / 5.0;
        float fade  = 1.0 - smoothstep(0.5, 2.5, w);
        base *= 1.0 + 0.10 * (hash11(floor(sheet)) - 0.5) * fade;
        base *= 1.0 - 0.35 * band((fract(sheet + 0.5) - 0.5) * 5.0, 0.04, w);
        // Weathering: streaks down from the top, and grime below.
        float streak = hash11(floor(v_texcoord0.x * 96.0) + 7.0 * floor(sheet));
        base *= 1.0 - 0.10 * streak * fade * smoothstep(0.08, 0.3, round_);
        base  = mix(base, base * 0.72, smoothstep(0.30, 0.5, round_));
        // Arrows along the top, halfway between flanges, at every other length: a chevron.
        float mid  = (fract(cell) - 0.5) * every;
        float chev = band(mid + round_ * 22.0 - 1.2, 0.55, w) * step(round_, 0.11) * step(0.5, fract(floor(cell) * 0.5));
        base = mix(base, vec3(0.86, 0.87, 0.86), chev * 0.9);
        // The flange: a steel collar with a painted band either side.
        float ring = band(d, 0.35, w);
        base  = mix(base, vec3(0.80, 0.81, 0.80), band(abs(d) - 0.75, 0.22, w));
        base  = mix(base, vec3(0.40, 0.42, 0.44), ring);
        metal = ring;
    }

    // Outside, as fs_hub: the column, and the lit floor and caps all round, less of them underneath where a
    // pipe lies on the dome and looks at its own shadow.
    float R     = 0.5 * 3.14159265 * u_pipeLight.x;
    vec3  up    = vec3(0.0, 0.0, R) - p;                              // to the dome's middle
    float lies  = 1.0 - smoothstep(8.0, 30.0, R - length(up));
    float open_ = mix(1.0, 0.60 + 0.40 * dot(hn, normalize(up)), lies);
    vec3  light = u_lightColor.rgb * (0.80 * column_at(p, hn) + 0.62 * open_);
    vec3  col   = base * light;
    float edge  = pow(1.0 - clamp(abs(dot(view, n)), 0.0, 1.0), 3.0);
    col += u_fogColor.rgb * (0.08 + 0.12 * metal) * edge * open_;     // painted sheet has a little sheen
    // The column's own reflection, a soft streak along the pipe.
    vec3  r    = reflect(view, n);
    vec3  axis = vec3(0.0, u_cylinder.x - u_cylinder.y, 0.0) - vec3(v_relPos.xy, 0.0);
    float glint = pow(max(dot(normalize(r.xy + vec2(1e-5, 0.0)), normalize(axis.xy)), 0.0), 24.0) * length(r.xy);
    col += u_lightColor.rgb * 0.10 * glint * (1.0 - step(3.5, kind));

    gl_FragColor = vec4(haze(col, v_relPos), v_color0.a);
}
