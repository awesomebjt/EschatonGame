// Haze shared by every world shader: clear air, thin enough that the far side of the
// habitat stays in view (FogParams in world_renderer.h has the physics). Each colour
// has its own extinction, so distant dark ground turns blue and distant bright ground
// a little warm, and an endless view would end on the air's own colour.
//
// It is the last step of every world fragment shader, so it also takes out colour
// for night (LightParams::saturation, in u_fogColor.w).

#ifndef FOG_SH
#define FOG_SH

#include "cylinder.sh"      // u_cylinder: x radius R, y camera altitude

uniform vec4 u_fog[2];      // [0] xyz: clear-air extinction per metre at the floor (r, g, b),
                            //     w: R / 2H; [1] x: night mist per metre at the floor, y: the water's altitude, below 0,
                            //     while the eye is over it and it can be seen into
uniform vec4 u_fogColor;    // rgb: the air where it is optically thick, lit by the column;
                            // w: the light's saturation (1 = full colour)

// Air density relative to the floor at e, a point in the cross-section in units of R
// measured from the axis: exp(-(R/2H)(1 - r²/R²)), the centrifugal pressure gradient.
float air_density(vec2 e)
{
    return exp(-u_fog[0].w * (1.0 - dot(e, e)));
}

// Metres of floor-density air along a straight line of length len whose ends are at e0
// and e1 in the cross-section (as air_density takes them). Simpson's rule over the ends
// and the midpoint: the density's exponent is quadratic along the ray and changes by at
// most ~1 across the habitat, so three samples are within half a percent.
float air_segment(vec2 e0, vec2 e1, float len)
{
    return len * (air_density(e0) + 4.0 * air_density(0.5 * (e0 + e1)) + air_density(e1)) * (1.0 / 6.0);
}

// The same from the eye to p (render space: +y toward the axis, which is at (0, R - alt)).
float air_path(vec3 p)
{
    float inv_r = 1.0 / u_cylinder.x;
    vec2  eye   = vec2(0.0, 1.0 - u_cylinder.y * inv_r);   // the axis seen from the eye
    return air_segment(eye, eye - p.xy * inv_r, length(p));
}

// Optical depth, per colour, from the eye to p: clear air plus the night's mist.
vec3 haze_depth(vec3 p)
{
    return (u_fog[0].xyz + u_fog[1].x) * air_path(p);
}

vec3 haze_transmittance(vec3 p)
{
    return exp(-haze_depth(p));
}

// What reaches the eye from colour col behind air of transmittance t: what the air
// lets through, plus what it scatters in from the column's light. Then, by a dim
// light (saturation < 1), the surfaces' own colours fade, toward grey tinted like
// the lit air: silver-blue by night, so moonlight stays cool rather than going grey.
vec3 haze_apply(vec3 col, vec3 t)
{
    vec3  w    = vec3(0.2126, 0.7152, 0.0722);
    vec3  c    = col * t + u_fogColor.rgb * (1.0 - t);
    vec3  tint = u_fogColor.rgb / max(dot(u_fogColor.rgb, w), 1e-4);
    // What the street lamps and lit windows light is bright enough for the eye's cones: it keeps its
    // colour, as a lamplit street does on a moonlit night.
    float sat  = mix(u_fogColor.w, 1.0, smoothstep(0.10, 0.40, dot(c, w)));
    return mix(dot(c, w) * tint, c, sat);
}

// What stands or floats in water, seen from over it, sinks into its murk by its own depth; the surface over it, which
// is drawn after, knows only how deep the bed is.
vec3 water_murk(vec3 col, vec3 p)
{
    if (u_fog[1].y >= 0.0)
        return col;
    float R    = u_cylinder.x;
    float deep = u_fog[1].y - (R - length(vec2(p.x, R - u_cylinder.y - p.y)));
    if (deep <= 0.0)
        return col;
    vec3 clear = exp(-vec3(0.95, 0.62, 0.66) * deep);
    return col * clear + 0.45 * vec3(0.16, 0.27, 0.34) * u_fogColor.rgb * (1.0 - clear);
}

vec3 haze(vec3 col, vec3 p)
{
    col = water_murk(col, p);
    return haze_apply(col, haze_transmittance(p));
}

#endif // FOG_SH
