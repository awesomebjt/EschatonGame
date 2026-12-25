// Walls close to: photographed stone, plaster, concrete, brick and sheet metal (assets/textures/walls,
// tools/surface_textures.py), an array with a layer to a finish.
//
// As with the roads (paving.sh) these aren't colours but how each spot differs from the average, 0.5 for no
// difference, so a wall keeps its block's colour and looks the same far off as it did without them.

SAMPLER2DARRAY(s_walls, 3);

#define WALL_METAL 4.0

// Metres across a layer's tile, as in WALLS in the tool.
float wall_tile(float layer)
{
    return layer < 0.5 ? 3.0 : layer < 2.5 ? 2.0 : layer < 3.5 ? 3.0 : 2.5;
}

// What to multiply a wall's colour by. uv: metres along it and up it; aa: how many of them a pixel covers.
// Call it outside any branch on something that varies over a triangle: it picks its own mip.
vec3 wall_detail(float layer, vec2 uv, float aa)
{
    vec2 at   = vec2(uv.x, -uv.y) / wall_tile(layer);
    vec3 t    = texture2DArray(s_walls, vec3(at, layer)).rgb;
    float fade = 1.0 - smoothstep(0.04, 0.20, aa);
    return 1.0 + fade * (2.0 * t - 1.0);
}
