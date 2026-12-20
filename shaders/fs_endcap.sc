$input v_normal, v_up, v_relPos, v_texcoord0

#include <bgfx_shader.sh>
#include "fog.sh"
#include "lighting.sh"

// The end caps: the hull itself, rough whitish metal plating. Everything it shows is
// the column's light, so it all scales with u_lightColor: a soft diffuse share, the
// column's own reflection (a broad streak on rough metal, from a tube-light GGX
// lobe), and a little of the hazy interior at grazing angles.
//
// v_texcoord0: x metres around at the rim (map x), y metres of arc from the rim
// toward the pole.
uniform vec4 u_column;   // x: axis height above the camera (R - alt); y, z: the column's
                         // axial ends relative to the camera; w: column radius
uniform vec4 u_cap;      // x: circumference (map width), y: hull radius R

float hash12(vec2 p)
{
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float hash13(vec3 p3)
{
    p3 = fract(p3 * 0.1031);
    p3 += dot(p3, p3.zyx + 31.32);
    return fract((p3.x + p3.y) * p3.z);
}

// Value noise in 3-D, sampled on the sphere itself so it has no seam where the
// circumference wraps and no pinch at the pole.
float value_noise3(vec3 p)
{
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = mix(hash13(i),                    hash13(i + vec3(1.0, 0.0, 0.0)), f.x);
    float b = mix(hash13(i + vec3(0.0, 1.0, 0.0)), hash13(i + vec3(1.0, 1.0, 0.0)), f.x);
    float c = mix(hash13(i + vec3(0.0, 0.0, 1.0)), hash13(i + vec3(1.0, 0.0, 1.0)), f.x);
    float d = mix(hash13(i + vec3(0.0, 1.0, 1.0)), hash13(i + vec3(1.0, 1.0, 1.0)), f.x);
    return mix(mix(a, b, f.y), mix(c, d, f.y), f.z);
}

// Closest point on the column's axis segment to the ray o + t d, t >= 0. The axis
// is the line x = 0, y = u_column.x in render space, running along z.
vec3 column_point(vec3 o, vec3 d)
{
    vec3  w  = vec3(0.0, u_column.x, 0.0) - o;
    float b  = d.z;
    float wd = dot(w, d);
    float s  = (b * wd - w.z) / max(1.0 - b * b, 1e-4);
    float t  = wd + s * b;
    if (t < 0.0) s = o.z;                       // pointing away: nearest to the start
    s = clamp(s, u_column.y, u_column.z);
    return vec3(0.0, u_column.x, s);
}

void main()
{
    vec3  n    = normalize(v_normal);
    vec3  up   = normalize(v_up);
    vec3  P    = v_relPos;
    float dist = length(P);
    vec3  V    = -P / dist;                      // fragment to camera
    vec2  uv   = v_texcoord0;

    // -- Plating: rows of plates ~36 m wide at any latitude, staggered row to row.
    float row_h = 24.0;
    float row   = floor(uv.y / row_h);
    float lat   = (row + 0.5) * row_h / u_cap.y;
    float count = max(6.0, floor(u_cap.x * cos(lat) / 36.0));
    float pu    = uv.x / u_cap.x * count + fract(row * 0.618);
    float cell  = floor(pu);
    float plate_w = u_cap.x * cos(lat) / count;           // real metres
    vec2  f     = vec2(fract(pu), fract(uv.y / row_h));
    float d_edge = min(min(f.x, 1.0 - f.x) * plate_w, min(f.y, 1.0 - f.y) * row_h);
    // Metres per pixel, from coordinates that run on smoothly across plate rows (pu
    // jumps at every row by its stagger, which would make px spike along row lines).
    float px    = max(fwidth(uv.x) * cos(uv.y / u_cap.y), fwidth(uv.y));
    float seam  = 1.0 - smoothstep(0.12, 0.12 + 1.5 * px, d_edge);
    seam *= 1.0 - smoothstep(0.4, 1.5, px);                 // gone before it shimmers

    // Plate-to-plate differences fade out before plates are a few pixels wide, or
    // the far cap turns into a checkerboard.
    float near_ = 1.0 - smoothstep(1.5, 6.0, px);
    float h1    = (hash12(vec2(cell, row)) - 0.5) * near_;
    float h2    = (hash12(vec2(row, cell) + 7.31) - 0.5) * near_;
    // Grain, blotches and weathering, in metres on the sphere.
    float th    = uv.x / u_cap.y;                 // the circumference is 2 pi R
    float ph    = uv.y / u_cap.y;
    vec3  S     = u_cap.y * vec3(cos(ph) * cos(th), cos(ph) * sin(th), sin(ph));
    float fine  = (value_noise3(S * 0.9) - 0.5) * (1.0 - smoothstep(0.2, 0.8, px));
    float blot  = (value_noise3(S * 0.08 + 5.1) - 0.5) * (1.0 - smoothstep(2.0, 8.0, px));
    // Weathering on the scale of tens to hundreds of metres: what reads as rough from
    // afar. Each octave fades to its mean while its cells (83 and 32 m) are still
    // several pixels across; smaller, it only sparkles, in the albedo and in the
    // column's reflection through the roughness.
    float mottle = (value_noise3(S * 0.012) - 0.5) * (1.0 - smoothstep(10.0, 30.0, px))
                 + 0.5 * (value_noise3(S * 0.031 + 3.7) - 0.5) * (1.0 - smoothstep(4.0, 12.0, px));
    vec3  albedo = vec3(0.86, 0.87, 0.88)
                 * (1.0 + 0.05 * h1) * (1.0 + 0.10 * fine) * (1.0 + 0.10 * blot)
                 * (1.0 + 0.12 * mottle);
    albedo *= 1.0 - 0.45 * seam;
    float rough = clamp(0.55 + 0.10 * h2 + 0.12 * blot - 0.10 * mottle + 0.25 * seam, 0.3, 0.9);

    // -- Light. A sphere's normals all point at its centre, on the axis, so every
    // point of a cap faces the column the way the floor does: light it as floor.
    float diff = column_light(n, n, 0.0);

    // The column's reflection: GGX toward the point of the column nearest the
    // reflected ray, the lobe widened by the tube's angular radius.
    vec3  Rr  = reflect(-V, n);
    vec3  Ls  = column_point(P, Rr) - P;
    float ld  = length(Ls);
    vec3  L   = Ls / ld;
    vec3  H   = normalize(L + V);
    float NoH = max(dot(n, H), 0.0);
    float NoL = max(dot(n, L), 0.0);
    float NoV = max(dot(n, V), 1e-3);
    float VoH = max(dot(V, H), 0.0);
    float a   = rough * rough;
    float a2  = a * a;
    float aw  = min(1.0, a + u_column.w / (2.0 * ld));
    float dd  = NoH * NoH * (aw * aw - 1.0) + 1.0;
    float D   = aw * aw / (3.14159265 * dd * dd) * (a2 / (aw * aw));
    float k   = 0.5 * a;
    float G   = NoL / (NoL * (1.0 - k) + k) * NoV / (NoV * (1.0 - k) + k);
    vec3  F   = albedo + (vec3_splat(1.0) - albedo) * pow(1.0 - VoH, 5.0);
    vec3  spec = min(D * G / (4.0 * NoV), 12.0) * F;

    // The interior, hazy and lit, at grazing angles (u_fogColor is already lit).
    float fres = pow(1.0 - NoV, 5.0);
    vec3  env  = u_fogColor.rgb * (0.08 + 0.30 * fres);

    vec3 col = (albedo * diff * 0.60 + spec * 0.15) * u_lightColor.rgb + env;

    gl_FragColor = vec4(haze(col, P), 1.0);
}
