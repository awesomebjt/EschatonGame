// Foam on the water, for its surface (fs_water) and the boats' wash (fs_boat_wake). Needs tree_shadow.sh for its noise.

#ifndef FROTH_SH
#define FROTH_SH

// Froth where there is `amount` of it, 0 .. 1: a sheet of small bubbles that opens into lace and then specks as it
// goes. at: map metres; px: metres a pixel.
float froth(vec2 at, float amount, float px)
{
    vec2  warp = vec2(tree_noise(at * 1.7), tree_noise(at * 1.7 + vec2(31.0, 17.0)));
    float lace = 1.0 - abs(2.0 * tree_noise(at * 2.6 + 1.6 * warp) - 1.0);
    float fine = 1.0 - abs(2.0 * tree_noise(at * 7.1 - 1.1 * warp) - 1.0);
    float bubble = mix(0.6 * tree_noise(at * 17.0) + 0.4 * tree_noise(at * 41.0 + warp), 0.5, smoothstep(0.015, 0.08, px));
    // Within arm's reach, the bubbles themselves.
    float close_ = 1.0 - smoothstep(0.002, 0.012, px);
    if (close_ > 0.0)
        bubble = mix(bubble, smoothstep(0.32, 0.68, 0.5 * tree_noise(at * 38.0 + warp) + 0.5 * tree_noise(at * 97.0)), close_);
    float v = mix(0.36 * lace + 0.30 * fine + 0.34 * bubble, 0.26 * lace + 0.26 * fine + 0.48 * bubble, close_);
    float edge = 0.95 - 0.8 * amount;
    return smoothstep(edge, edge + 0.22, v) * mix(0.55 + 0.45 * bubble, 0.25 + 0.75 * bubble, close_) * smoothstep(0.0, 0.15, amount);
}

#endif
