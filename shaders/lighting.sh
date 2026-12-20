// Light from the central column, shared by every lit world fragment shader.
//
// The column is a line light along the axis. Faces toward the axis get most of
// it, faces looking along the axis catch its oblique run, and faces looking
// around the circumference see it edge-on and get mostly ambient. The small
// tangent term only separates the two circumferential wall directions. Cloud
// shadow (0..1, the fraction of the column hidden) dims the column's share, not
// the ambient.
//
// u_lightColor is the column's light, colour times strength (white by day; the light
// modes in light_modes.h and the console's Light set it). Every lit shader multiplies
// its result by it, since the column is the only light there is.
uniform vec4 u_lightColor;

// Tree crowns (trees, 0..1, see tree_shadow.sh) stop the column's light like a
// cloud does, and being right overhead they also take a share of the ambient.
float column_light_shaded(vec3 n, vec3 up, float shadow, float trees)
{
    vec3 side = cross(up, vec3(0.0, 0.0, 1.0));
    return 0.38 * (1.0 - 0.45 * trees)
         + (0.55 * max(dot(n, up), 0.0)
            + 0.18 * abs(n.z)
            + 0.08 * dot(n, side)) * (1.0 - shadow) * (1.0 - trees);
}

float column_light(vec3 n, vec3 up, float shadow)
{
    return column_light_shaded(n, up, shadow, 0.0);
}
