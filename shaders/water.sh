// The water's surface, far off (fs_world, surface 2) and near (fs_water): gentle ripples, and what they reflect.
//
// Ripples are four layers of one wave texture, 2.5 to 63 m across, each sliding its own
// way, so the sum never repeats or marches in step. Slopes too fine for a pixel don't
// vanish: the texture carries their mean square, and what the mips average away comes
// back as roughness, which blurs the reflection the way a rippled mirror far off does.
//
// The reflection is of the habitat itself. The mirrored ray is followed to where it
// meets the hull, and the colour there read from a plan of the whole floor (the plate,
// WorldRenderer::update_plate), so the far side's rivers and parks lie in the water
// where they should; past an end it meets the cap. What stands on the bank isn't in it, except near the camera, where
// the water is drawn on its own (fs_water) with a picture of the bank mirrored in it.
// The column is a line light 73 times brighter than a white floor under it, so even the
// 2% that water reflects straight down makes the glitter path seen looking along the axis.

SAMPLER2D(s_ripples, 4);        // rg: slope, b: mean square slope (surface_textures.h)
SAMPLER2D(s_plate, 5);          // the floor from above, lit by white light, with mips
uniform vec4 u_water[4];        // [0], [1]: the layers' uv at the camera; [2]: their uv per metre;
                                // [3] x: the column's radius, y: the plate's metres per texel (0: none yet)

// One layer: its slope (xy) and the variance its filtering lost (z), of unit waves.
vec3 ripple_layer(vec2 uv, vec2 dx, vec2 dy)
{
    vec3  t = texture2DGrad(s_ripples, uv, dx, dy).xyz;
    vec2  s = (t.xy * 2.0 - 1.0) * 4.0;     // k_ripple_range
    float m = t.z * 32.0;                   // 2 k_ripple_range²
    return vec3(s, max(0.5 * (m - dot(s, s)), 0.0));
}

// The four layers together: slope (xy), and the variance of the slope within the pixel, what the filtering lost.
// rel: map metres from the camera; dx, dy: its screen derivatives.
vec3 water_ripples(vec2 rel, vec2 dx, vec2 dy)
{
    vec4 k = u_water[2];
    return vec3(0.034, 0.034, 0.0012) * ripple_layer(u_water[0].xy + rel * k.x, dx * k.x, dy * k.x)    // slope, slope, slope²
         + vec3(0.032, 0.032, 0.0010) * ripple_layer(u_water[0].zw + rel * k.y, dx * k.y, dy * k.y)
         + vec3(0.024, 0.024, 0.0006) * ripple_layer(u_water[1].xy + rel * k.z, dx * k.z, dy * k.z)
         + vec3(0.014, 0.014, 0.0002) * ripple_layer(u_water[1].zw + rel * k.w, dx * k.w, dy * k.w);
}

vec3 water_normal(vec2 slope, vec3 up)
{
    return normalize(up - slope.x * vec3(up.y, -up.x, 0.0) - slope.y * vec3(0.0, 0.0, 1.0));
}

// Schlick, with the grazing rise softened by roughness (Bruneton et al. 2010). nv: cosine to the normal.
float water_fresnel(float nv, float rough)
{
    return 0.02 + 0.98 * pow(1.0 - nv, 5.0 * exp(-2.69 * rough)) / (1.0 + 22.7 * pow(rough, 1.5));
}

// The habitat seen along m, upward from the water at map uv `at`: rgb through the air between, a how much of the
// column shows, as a multiple of a white floor. rough: the spread of slopes that m stands for; spread: how far
// apart neighbouring pixels' rays go.
vec4 water_far(vec3 m, vec3 up, vec2 at, float rough, float spread)
{
    vec3  tangent = vec3(up.y, -up.x, 0.0);
    // Follow it across the hull: in the cross-section it leaves the floor at (0, -R).
    float R  = u_cylinder.x;
    float a  = dot(m, tangent);
    float b  = dot(m, up);
    float c  = m.z;
    float k2 = max(a * a + b * b, 1e-6);
    float t  = 2.0 * R * b / k2;
    float map_h = u_ground[1].w;
    float y0    = at.y * map_h;
    float t_end = (c > 0.0 ? map_h - y0 : y0) / max(abs(c), 1e-5);
    float cap   = smoothstep(0.92, 1.08, t / max(t_end, 1.0));
    t = min(t, t_end + 0.3 * R);
    vec2  hit = vec2(a * t, b * t - R);     // from the axis
    vec2  uv  = vec2(at.x + atan2(hit.x, -hit.y) * R / u_ground[1].z, (y0 + c * t) / map_h);

    vec3 far = vec3(0.42, 0.44, 0.40);
    if (u_water[3].y > 0.0) {
        // The ray's cone where it lands, longer the lower it comes in.
        float blur = (2.0 * rough + spread) * t / sqrt(max(b, 0.05));
        far = texture2DLod(s_plate, uv, max(log2(blur / u_water[3].y), 0.0)).rgb;
    }
    far = mix(far, vec3(0.62, 0.64, 0.66), cap) * u_lightColor.rgb;
    vec3 clear = exp(-(u_fog[0].xyz + u_fog[1].x) * air_segment(vec2(0.0, -1.0), hit / R, t));
    far = far * clear + u_fogColor.rgb * (1.0 - clear);

    // The column: how far the ray passes from the axis, as an angle, against the
    // column's own half-width and the spread the roughness gives the reflected ray.
    float width2 = u_water[3].x * u_water[3].x / (R * R);
    float lobe2  = width2 + 4.0 * rough * rough;
    float glint  = 73.0 * sqrt(width2 / lobe2) * exp(-0.5 * a * a / (k2 * lobe2));
    return vec4(far, glint);
}

// The quays' lamps mirrored along m: each hangs some 8 m over the water, so the ray meets it where it has risen that
// far. What lies there in the shade window is its pool on the ground, brighter the nearer under it; the ripples draw
// it out.
vec3 water_lamps(vec3 m, vec3 up, vec4 shade_uv)
{
    vec3 lamps = vec3(0.0, 0.0, 0.0);
    if (u_treeShadowMap.w > 0.0) {
        vec2 go = vec2(dot(m, vec3(up.y, -up.x, 0.0)), m.z) / max(dot(m, up), 0.06);
        for (int k = 0; k < 4; ++k) {
            vec2 to = go * (5.0 + 2.2 * float(k));
            lamps += lamp_light(vec4(shade_uv.xy, shade_uv.zw + to * u_treeShadow.z), 0.0);
        }
    }
    return lamps * 1.1;
}

// The bank near the camera as flat water would mirror it, drawn into a picture of its own as large as the view
// (render::WaterRenderer), laid over `sky`, what m finds farther off (rgb, and the column's share in a).
SAMPLER2D(s_mirror, 11);        // a: 0 where nothing stands
uniform vec4 u_mirrorMap;       // x: how much of it to show, 0 if there is none, y: -1 where pictures start at the top, z: its height, pixels
vec4 water_bank(vec4 sky, vec3 view, vec3 m, vec3 up, float rough)
{
    if (u_mirrorMap.x <= 0.0)
        return sky;
    // This spot shows what flat water shows along the way that would be mirrored into m: only part of the way there,
    // or the feet of the quays come loose from the water's edge.
    vec3 flat_ = m - 2.0 * dot(m, up) * up;
    vec4 clip  = mul(u_viewProj, vec4(normalize(mix(view, flat_, 0.6)), 0.0));
    vec2 uv    = clip.xy / max(clip.w, 1e-4) * 0.5;
    uv = vec2(uv.x, uv.y * u_mirrorMap.y) + 0.5;
    vec4 near = texture2DLod(s_mirror, clamp(uv, 0.002, 0.998), clamp(log2(rough * u_mirrorMap.z * 0.45), 0.6, 4.0)) * u_mirrorMap.x;
    return vec4(sky.rgb * (1.0 - near.a) + near.rgb, sky.a * (1.0 - near.a));
}

// The mirrored view ray; one mirrored into the water would bounce again: it is sent back up.
vec3 water_mirror_ray(vec3 view, vec3 n, vec3 up)
{
    vec3  m    = reflect(view, n);
    float rise = dot(m, up);
    return normalize(m + up * (max(abs(rise), 0.01) - rise));
}

// Water too far off to see into. base: its own colour; p: render position; up: toward the axis; at: map uv (x / width,
// y / length); light: the column's light on it; open: how much of the column it sees.
// shade_uv: the shade maps' (tree_shadow.sh), which carry the street lamps' light.
vec3 water(vec3 base, vec2 rel, vec2 dx, vec2 dy, vec3 p, vec3 up, vec2 at, float light, float open, vec4 shade_uv)
{
    vec3  r       = water_ripples(rel, dx, dy);
    float rough   = sqrt(r.z + 0.00035);     // with the capillary ripples finer than the texture holds
    vec3  n       = water_normal(r.xy, up);
    vec3  view    = normalize(p);
    float fresnel = water_fresnel(clamp(-dot(n, view), 0.0, 1.0), rough);
    vec3  bounce  = reflect(view, n);
    float spread  = max(length(dFdx(bounce)), length(dFdy(bounce)));     // before anything folds them
    vec3  m       = water_mirror_ray(view, n, up);
    vec4  far     = water_far(m, up, at, rough, spread);
    far.rgb += water_lamps(m, up, shade_uv);
    far = water_bank(far, view, m, up, rough);
    vec3  body    = base * (light * u_lightColor.rgb + lamp_light(shade_uv, -3.0));
    return mix(body, far.rgb, fresnel) + fresnel * far.a * open * u_lightColor.rgb;
}
