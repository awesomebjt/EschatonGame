// Roads, pavements and footpaths (fs_world, surfaces 4 to 8; the parks' paths, 5, are slabs too): photographed
// asphalt, hexagonal paving and concrete slabs (assets/textures/ground, tools/surface_textures.py).
//
// The textures aren't colours but how each spot differs from the average, 0.5 for no difference, so the ground
// keeps the colour the world gave it and distant streets look as they did without them. Once their detail is
// too small to see they aren't read at all, which is most of the ground in view.
//
// Needs ground_noise (grass.sh).

SAMPLER2D(s_asphalt,  6);
SAMPLER2D(s_hexagons, 7);
SAMPLER2D(s_slabs,    8);
uniform vec4 u_paving[4];       // asphalt, its slow patches, hexagons, slabs. xy: the camera's place in the
                                // tile, zw: tiles a map metre; k_paving in world_renderer.cpp

vec2 paving_uv(vec4 lay, vec2 rel) { return lay.xy + rel * lay.zw; }

// base: the ground's colour; rel: map metres from the camera; dx, dy: its screen derivatives.
vec3 paving(float surface, vec3 base, vec2 rel, vec2 dx, vec2 dy)
{
    float lx = length(dx);
    float ly = length(dy);
    float px = max(min(lx, ly), max(lx, ly) / 16.0);   // as in grass()
    float pixel = max(lx, ly);

    vec3  detail = vec3(1.0, 1.0, 1.0);
    if (surface == 6.0) {
        float fade = 1.0 - smoothstep(0.03, 0.15, px);
        if (fade > 0.0) {
            vec4 lay = u_paving[0];
            // Softened: at full strength it reads as gravel beside the plain cars and walls.
            detail += 0.6 * fade * (2.0 * texture2DGrad(s_asphalt, paving_uv(lay, rel), dx * lay.zw, dy * lay.zw).rgb - 1.0);
        }
        // The same photograph a street wide and turned a quarter: worn and patched areas, which also
        // break up the small one's repeat.
        float wide = 1.0 - smoothstep(0.15, 0.8, px);
        if (wide > 0.0) {
            vec4 lay = u_paving[1];
            detail *= 1.0 + 0.8 * wide * (2.0 * texture2DGrad(s_asphalt, paving_uv(lay, rel.yx), dx.yx * lay.zw, dy.yx * lay.zw).g - 1.0);
        }
    } else if (surface == 4.0) {
        // The forests' earth: trodden grit, from the asphalt's grain laid larger, over damp and dry patches.
        float fade = 1.0 - smoothstep(0.03, 0.15, px);
        if (fade > 0.0) {
            vec4 lay = u_paving[0];
            detail += 1.1 * fade * (2.0 * texture2DGrad(s_asphalt, paving_uv(lay, rel), dx * lay.zw, dy * lay.zw).ggg - 1.0);
        }
        float damp = 0.16 * ground_noise(rel + vec2(9.3, 2.1), 0.7, pixel) + 0.18 * ground_noise(rel + vec2(1.7, 5.9), 2.6, pixel);
        detail *= vec3(1.0, 0.98, 0.94) * (1.0 + damp);
    } else {
        float fade = 1.0 - smoothstep(0.04, 0.20, px);
        if (fade > 0.0) {
            vec4 lay = surface == 7.0 ? u_paving[2] : u_paving[3];
            vec2 uv  = paving_uv(lay, rel);
            vec2 gx  = dx * lay.zw;
            vec2 gy  = dy * lay.zw;
            vec3 t   = surface == 7.0 ? texture2DGrad(s_hexagons, uv, gx, gy).rgb : texture2DGrad(s_slabs, uv, gx, gy).rgb;
            detail  += fade * (2.0 * t - 1.0);
        }
    }
    // Wear and dirt at every size, so that no two stretches look the same.
    float dirt = 0.04 * ground_noise(rel, 4.0, pixel) + 0.05 * ground_noise(rel + vec2(3.1, 7.7), 20.0, pixel);
    return max(base * detail * (1.0 + dirt), vec3(0.0, 0.0, 0.0));
}
