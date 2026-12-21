// The river channel's concrete (fs_world, surface 3): slabs cast in place, with open
// joints, uneven curing, rain streaks, and a dark weedy band where the water laps.
//
// The vertex colour isn't a colour here (Channel in tools/paris_city.py): r runs 0 to 1
// along each 20 m section of bank, so the slabs follow its bends exactly, and g is the
// section's own number. Every part fades to its average before it nears pixel size.
//
// Needs tree_hash, tree_noise (tree_shadow.sh) and ground_noise (grass.sh).

uniform vec4 u_bank;            // rgb: the concrete, w: the water's level, metres from the ground

#define BANK_SLABS 4.0          // along a section, so a slab is ~5 m
#define BANK_SLAB_M 5.0
#define BANK_COURSE 1.0         // m of height between the joints that run along the bank
#define BANK_GRADE 2.236        // m of slope to a metre of height (1 in 2)

// rel: map metres from the camera; dx, dy: its screen derivatives; alt: height above the
// ground's level; up_n: the face's normal along the vertical.
vec3 bank(vec3 data, vec2 rel, vec2 dx, vec2 dy, float alt, float up_n)
{
    float px    = max(length(dx), length(dy));            // metres a pixel, the long way
    float along = data.r * BANK_SLABS;
    float slab  = floor(along);
    float flat_ = smoothstep(0.97, 0.99, up_n);           // the coping and the islands' concrete
    float row   = floor(alt / BANK_COURSE) * (1.0 - flat_);
    float seed  = floor(data.g * 255.0 + 0.5);
    // Metres along and down the face: small numbers, so fine noise stays sharp.
    vec2  uv    = vec2(along * BANK_SLAB_M + seed * 3.0, alt * BANK_GRADE);

    // Joints, a few centimetres of shadow each.
    float ax = max(fwidth(along) * BANK_SLAB_M, 1e-4);
    float ay = max(fwidth(alt) * BANK_GRADE, 1e-4);
    float ex = abs(along - floor(along + 0.5)) * BANK_SLAB_M;
    float ey = abs(alt / BANK_COURSE - floor(alt / BANK_COURSE + 0.5)) * BANK_COURSE * BANK_GRADE;
    float jx = (1.0 - smoothstep(0.02 - ax, 0.02 + ax, ex)) * (1.0 - smoothstep(0.05, 0.30, ax));
    float jy = (1.0 - smoothstep(0.02 - ay, 0.02 + ay, ey)) * (1.0 - smoothstep(0.05, 0.30, ay))
             * (1.0 - flat_) * step(alt, -0.3);
    float joint = max(jx, jy);

    // Each slab cured a little differently; blotches; the grain of the surface.
    float tone  = (tree_hash(vec2(slab + 5.0 * seed, row + 9.0)) - 0.5) * (1.0 - smoothstep(0.8, 2.5, px));
    float blot  = 0.6 * ground_noise(rel, 2.0, px) + 0.4 * ground_noise(rel + vec2(11.3, 4.9), 10.0, px);
    float grain = (tree_noise(mix(uv, rel, flat_) * 23.0) - 0.5) * (1.0 - smoothstep(0.008, 0.03, px));
    // Rain runs down from the coping: long thin streaks, fainter the further they get.
    float run    = 1.0 - flat_;
    float streak = smoothstep(0.45, 0.85, tree_noise(vec2(uv.x * 1.9, uv.y * 0.13 + 3.0)))
                 * (1.0 - smoothstep(0.10, 0.40, ax)) + 0.22 * smoothstep(0.10, 0.40, ax);
    streak *= run * smoothstep(-3.2, -0.2, alt);

    float v = 1.0 + 0.13 * tone + 0.09 * blot + 0.12 * grain - 0.17 * streak;
    vec3  col = u_bank.rgb * v * (1.0 - 0.45 * joint);

    // Above the water: wet to a wavering line, then weed and silt fading out over a metre.
    float h     = alt - u_bank.w;
    float waver = 0.10 * ground_noise(rel, 2.0, px) + 0.06 * (tree_noise(uv * vec2(2.7, 0.4)) - 0.5);
    float weed  = (1.0 - smoothstep(0.15, 1.05, h + 3.0 * waver)) * run;
    float wet   = (1.0 - smoothstep(0.10, 0.22 + px * 0.2, h + waver)) * run;
    col *= mix(vec3(1.0, 1.0, 1.0), vec3(0.74, 0.78, 0.62), weed);
    col *= mix(1.0, 0.58, wet);
    return max(col, vec3(0.0, 0.0, 0.0));
}
