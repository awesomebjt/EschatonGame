// What the water's surface (fs_water) and its bed (fs_bed) near the camera share. Needs water.sh.
//
// The ripples are carried by the current, Half-Life 2's and Portal 2's way: two copies of the pattern slide along the
// current's own direction there, each jumping back while the other is the one that shows, so the water runs round the
// islands and down the river's bends without ever stretching out of shape.

uniform vec4 u_flow;        // x, y: seconds the two copies have run, z: the second's share, w: seconds, for what sways
uniform vec4 u_poolAt;      // the camera's uv in the ripples' texture laid out by map metres: xy at 1.5 a metre, zw at 0.25
uniform vec4 u_wakeMap;     // xy: the camera's uv in the wakes' window, z: uv per metre, w: 0 when there are none
SAMPLER2D(s_wake, 10);      // xy: the slope of the waves that things make, z: foam, w: their height, m

vec3 flow_ripples(vec2 rel, vec2 dx, vec2 dy, vec2 flow, float dist)
{
    vec3 far = vec3(0.0, 0.0, 0.0);
    if (dist > 160.0)
        far = water_ripples(rel, dx, dy);
    if (dist > 260.0)
        return far;
    vec4  k = u_water[2];
    vec2  a = rel - flow * u_flow.x;
    vec2  b = rel - flow * u_flow.y + vec2(1.37, 4.11);
    // Quicker water is rougher.
    float rough = 0.8 + 0.5 * min(length(flow), 1.2);
    vec3  amp0  = vec3(0.034, 0.034, 0.0012) * vec3(rough, rough, rough * rough);
    vec3  amp1  = vec3(0.032, 0.032, 0.0010) * vec3(rough, rough, rough * rough);
    vec3  one = amp0 * ripple_layer(u_water[0].xy + a * k.x, dx * k.x, dy * k.x)
              + amp1 * ripple_layer(u_water[0].zw + a * k.y, dx * k.y, dy * k.y);
    vec3  two = amp0 * ripple_layer(u_water[0].xy + b * k.x, dx * k.x, dy * k.x)
              + amp1 * ripple_layer(u_water[0].zw + b * k.y, dx * k.y, dy * k.y);
    // Two patterns averaged are flatter than either: made up for.
    float w   = u_flow.z;
    vec3  r   = mix(one, two, w);
    r.xy *= 1.0 / sqrt(w * w + (1.0 - w) * (1.0 - w));
    // Close to the eye, one more, as small as a hand.
    float near = 1.0 - smoothstep(4.0, 14.0, dist);
    if (near > 0.0)
        r.xy += 0.022 * near * mix(ripple_layer(u_poolAt.xy + a * 1.5, dx * 1.5, dy * 1.5).xy,
                                   ripple_layer(u_poolAt.xy + b * 1.5, dx * 1.5, dy * 1.5).xy, w);
    r += vec3(0.024, 0.024, 0.0006) * ripple_layer(u_water[1].xy + rel * k.z, dx * k.z, dy * k.z)
       + vec3(0.014, 0.014, 0.0002) * ripple_layer(u_water[1].zw + rel * k.w, dx * k.w, dy * k.w);
    return mix(r, far, smoothstep(160.0, 260.0, dist));
}

// The waves and foam that whatever moves in the water leaves behind it (render::Wake). px: metres a pixel.
vec4 wakes(vec2 rel, float px)
{
    if (u_wakeMap.w <= 0.0)
        return vec4(0.0, 0.0, 0.0, 0.0);
    vec2  uv   = u_wakeMap.xy + rel * u_wakeMap.z;
    vec2  edge = abs(uv - 0.5);
    float in_  = 1.0 - smoothstep(0.42, 0.5, max(edge.x, edge.y));
    if (in_ <= 0.0)
        return vec4(0.0, 0.0, 0.0, 0.0);
    vec4  s = texture2DLod(s_wake, uv, 0.0) * in_;
    s.xy *= 1.0 - smoothstep(0.25, 1.2, px);
    return s;
}

// How much light is left after `d` metres of water: the red goes first.
vec3 water_clear(float d)
{
    return exp(-vec3(0.36, 0.15, 0.17) * max(d, 0.0));
}
