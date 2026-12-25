#ifndef SURROUNDINGS_SH
#define SURROUNDINGS_SH

// Needs fog.sh and lighting.sh before it.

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

// How much of it a smooth surface gives back, seen along `view` (from the eye).
float mirror_share(vec3 view, vec3 n)
{
    return 0.04 + 0.96 * pow(1.0 - clamp(abs(dot(view, n)), 0.0, 1.0), 5.0);
}

#endif // SURROUNDINGS_SH
