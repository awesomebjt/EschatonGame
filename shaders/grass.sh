// Grass on the parks, forests' floors and hills (fs_world, surface 1).
//
// One 2 m texture of blades (render/surface_textures.cpp), laid so its repeat can't be
// seen: the ground is a honeycomb of overlapping patches 1 m apart, each showing the
// texture from its own offset and turned its own way, blended where they meet. Patches
// are numbered over the whole map, so none of it repeats. Slow noise over it (4, 20 and
// 100 m) gives the lawns lighter, darker and drier areas, which is what is left to see
// once the blades are too small. Everything averages out to the ground's own colour.
//
// Needs tree_hash (tree_shadow.sh).

SAMPLER2D(s_grass, 3);          // r: tone, g: dryness; both average 0.5
uniform vec4 u_ground[2];       // [0] xy: the camera's honeycomb cell, zw: its place in it;
                                // [1] xy: camera, map metres, zw: map width and length

#define GRASS_CELL 1.0          // m between patch centres; k_grass_cell in world_renderer.cpp
#define GRASS_TILE 2.0          // m across the texture; k_grass_tile

vec2 grass_patch(vec2 corner, vec2 cell, vec2 f, vec2 dx, vec2 dy)
{
    // The patch's own number, wrapped around the circumference.
    vec2 id = u_ground[0].xy + cell + corner;
    id.x = mod(id.x, floor(u_ground[1].z / GRASS_CELL + 0.5));
    float h1 = tree_hash(id);
    float h2 = tree_hash(id + vec2(17.0, 59.0));
    float h3 = tree_hash(id + vec2(83.0, 7.0));
    float a = 6.2831853 * h1;
    float c = cos(a);
    float s = sin(a);
    // Metres from the patch's centre: small numbers, however far around the map it is.
    vec2 k = f - corner;
    vec2 p = vec2(k.x + 0.5 * k.y, k.y * 0.8660254) * (GRASS_CELL / GRASS_TILE);
    vec2 uv = vec2(c * p.x - s * p.y, s * p.x + c * p.y) + vec2(h2, h3);
    vec2 gx = vec2(c * dx.x - s * dx.y, s * dx.x + c * dx.y) / GRASS_TILE;
    vec2 gy = vec2(c * dy.x - s * dy.y, s * dy.x + c * dy.y) / GRASS_TILE;
    return texture2DGrad(s_grass, uv, gx, gy).rg - 0.5;
}

// Value noise over the map, -1..1, with cells `size` metres across; size must divide the
// circumference. Fades out before its cells are a few pixels wide (px: metres a pixel).
float ground_noise(vec2 rel, float size, float px)
{
    float fade = 1.0 - smoothstep(0.15, 0.45, px / size);
    if (fade <= 0.0)
        return 0.0;
    vec2  p = (u_ground[1].xy + rel) / size;
    vec2  i = floor(p);
    vec2  f = p - i;
    f = f * f * (3.0 - 2.0 * f);
    float n  = floor(u_ground[1].z / size + 0.5);
    float x0 = mod(i.x, n);
    float x1 = mod(i.x + 1.0, n);
    float v = mix(mix(tree_hash(vec2(x0, i.y)), tree_hash(vec2(x1, i.y)), f.x),
                  mix(tree_hash(vec2(x0, i.y + 1.0)), tree_hash(vec2(x1, i.y + 1.0)), f.x), f.y);
    return (v * 2.0 - 1.0) * fade;
}

// The ground's colour with grass on it. rel: map metres from the camera; dx, dy: its
// screen derivatives.
vec3 grass(vec3 base, vec2 rel, vec2 dx, vec2 dy)
{
    float lx = length(dx);
    float ly = length(dy);
    // The narrow side of the pixel's footprint, or a sixteenth of the long one: what
    // anisotropic filtering resolves.
    float px = max(min(lx, ly), max(lx, ly) / 16.0);

    vec2  blades = vec2(0.0, 0.0);
    float fade   = 1.0 - smoothstep(0.10, 0.35, px);
    if (fade > 0.0) {
        vec2 q    = vec2(rel.x - rel.y * 0.5773503, rel.y * 1.1547005) / GRASS_CELL + u_ground[0].zw;
        vec2 cell = floor(q);
        vec2 f    = q - cell;
        // The triangle of patch centres around the point, and how near it is to each.
        float upper = step(1.0, f.x + f.y);
        vec2  c0 = vec2(upper, upper);
        vec3  w  = mix(vec3(1.0 - f.x - f.y, f.x, f.y), vec3(f.x + f.y - 1.0, 1.0 - f.y, 1.0 - f.x), upper);
        w = w * w * w;
        w /= w.x + w.y + w.z;
        blades = w.x * grass_patch(c0, cell, f, dx, dy)
               + w.y * grass_patch(vec2(1.0, 0.0), cell, f, dx, dy)
               + w.z * grass_patch(vec2(0.0, 1.0), cell, f, dx, dy);
        // Averaging patches flattens them; give the contrast back.
        blades *= fade / sqrt(dot(w, w));
    }

    float pixel = max(lx, ly);
    float n4    = ground_noise(rel, 4.0, pixel);
    float n20   = ground_noise(rel + vec2(3.1, 7.7), 20.0, pixel);
    float n100  = ground_noise(rel + vec2(31.0, 57.0), 100.0, pixel);
    float tone  = 1.0 + 1.5 * blades.x + 0.07 * n4 + 0.09 * n20 + 0.07 * n100;
    float dry   = 0.9 * blades.y + 0.16 * n4 + 0.22 * n20 + 0.20 * n100;
    // Dry grass goes to straw, fresh grass to a deeper, bluer green.
    vec3  hue   = vec3(1.0, 1.0, 1.0) + dry * vec3(0.55, 0.10, -0.25);
    return max(base * hue * tone, vec3(0.0, 0.0, 0.0));
}
