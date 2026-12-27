$input v_relPos, v_normal, v_tangent, v_texcoord0

#include <bgfx_shader.sh>

// The hulls of the cylinders, their radiators, the bands and beams that hold the two together, and the lights round the lock
// (render::Outside). All of the pattern is in metres on the thing itself, and each size of it fades to its average before it
// nears a pixel. Sunlight comes from one side with nothing to soften it; the rest is a little light off the Earth and the Moon.
uniform vec4 u_sun;         // xyz: to the Sun, in this thing's frame, w: the time
uniform vec4 u_hull;        // x: the inside's radius, y: from pole to pole, z: 1 for the one ahead, w: a pixel, rad
uniform vec4 u_accent;      // rgb: its paint

float hash2(vec2 p)
{
    vec3 q = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

// How much of a pixel, px m wide, a line of half width w is over, at d m from its middle.
float stroke(float d, float w, float px)
{
    return (1.0 - smoothstep(w - 0.5 * px, w + 0.5 * px + 1e-3, d)) * min(1.0, 2.0 * w / px);
}

// Metres from the nearest whole number of x, each `size` m.
float from_joint(float x, float size)
{
    return abs(fract(x + 0.5) - 0.5) * size;
}

// What a pattern of that size is worth at this distance.
float shows(float size, float px)
{
    return 1.0 - smoothstep(0.15, 0.6, px / size);
}

void main()
{
    vec3  p    = v_tangent.xyz;
    vec3  n    = normalize(v_normal);
    float kind = floor(v_texcoord0.x + 0.5);
    float dist = length(v_relPos);
    // The pixel's size there, a third way between its two sides on a surface seen aslant.
    vec3  face = normalize(cross(dFdx(v_relPos), dFdy(v_relPos)) + vec3(0.0, 0.0, 1e-12));
    float slant = max(abs(dot(face, v_relPos)) / max(dist, 1e-3), 0.03);
    float px   = max(dist * u_hull.w / pow(slant, 0.6), 1e-3);
    float R    = u_hull.x;
    vec3  base = vec3(0.5, 0.5, 0.5);
    vec3  glow = vec3(0.0, 0.0, 0.0);

    if (kind < 0.5) {
        float rho = length(p.xy);
        float s   = p.z < 0.5 * u_hull.y ? p.z : u_hull.y - p.z;        // from the nearer pole's end
        if (u_hull.z > 0.5 && rho < 5.6 && p.z < 0.0)
            discard;                                                    // the lock goes through
        float turn = atan2(p.y, p.x) / 6.2831853 + 0.5;
        float cap  = step(s, R);
        // Metres along the meridian: round the cap, then down the barrel.
        float along = cap > 0.5 ? R * acos(clamp((R - s) / (R + 10.0), -1.0, 1.0)) : 1.5707963 * R + s - R;
        // As many plates round as keep them about as wide as long.
        float round_ = 48.0 * exp2(clamp(floor(log2(max(rho, 1.0) / R) + 1.02), -4.0, 0.0));
        float wide  = 6.2831853 * max(rho, 1.0) / round_;
        vec2  big   = vec2(turn * round_, along / 500.0);
        vec2  mid   = big * 8.0;
        vec2  small_ = big * 64.0;
        float tone = 1.0 + 0.16 * (hash2(floor(big) + 7.0) - 0.5)
                   + 0.22 * (hash2(floor(mid) + 31.0) - 0.5) * shows(62.0, px)
                   + 0.12 * (hash2(floor(small_) + 57.0) - 0.5) * shows(8.0, px);
        base = vec3(0.62, 0.61, 0.585) * tone;
        // Joints, wider between bigger plates.
        float dark = max(stroke(from_joint(big.x, wide), 3.0, px), stroke(from_joint(big.y, 500.0), 3.0, px)) * 0.55;
        dark = max(dark, max(stroke(from_joint(mid.x, wide / 8.0), 0.7, px), stroke(from_joint(mid.y, 62.5), 0.7, px)) * 0.4 * shows(30.0, px));
        dark = max(dark, max(stroke(from_joint(small_.x, wide / 64.0), 0.09, px), stroke(from_joint(small_.y, 7.8), 0.09, px)) * 0.35 * shows(4.0, px));
        base *= 1.0 - dark;
        // Hoops every 2 km down the barrel, and eight keels from end to end, dark, by which one sees it turn.
        float hoop = cap > 0.5 ? 0.0 : stroke(from_joint((s - R) / 2000.0 + 0.5, 2000.0), 45.0, px);
        base = mix(base, vec3(0.74, 0.73, 0.70) * (0.9 + 0.2 * hash2(floor(mid))), hoop);
        float keel = stroke(from_joint(turn * 8.0, 6.2831853 * rho / 8.0), 70.0, px) * smoothstep(900.0, 1100.0, rho);
        base = mix(base, vec3(0.22, 0.225, 0.24) * tone, keel);
        // Its paint, in a ring round the cap, and the deck round the lock.
        base = mix(base, u_accent.rgb * (0.85 + 0.15 * tone), stroke(abs(along - 1500.0), 90.0, px) * 0.9);
        float deck = 1.0 - smoothstep(149.0, 151.0 + px, rho);
        base = mix(base, vec3(0.30, 0.305, 0.32) * tone, deck);
        base = mix(base, u_accent.rgb, stroke(abs(rho - 140.0), 3.0, px));
        float spoke = stroke(from_joint(turn * 12.0 + 0.5, 6.2831853 * rho / 12.0), 0.5, px) * step(48.0, rho) * deck;
        base = mix(base, vec3(0.85, 0.84, 0.80), spoke * 0.8);
        // Lamps where plates meet, and along the hoops: seen on the side away from the Sun.
        vec2  cell = vec2(from_joint(big.x * 2.0, wide / 2.0), from_joint(big.y * 2.0, 250.0));
        float lamp = 1.0 - smoothstep(2.5, 3.5 + px, length(cell));
        glow += vec3(1.0, 0.86, 0.62) * lamp * min(1.0, 40.0 / (px * px + 1e-3)) * 1.4;
        cell  = vec2(from_joint(mid.x, wide / 8.0), from_joint((s - R) / 2000.0 + 0.5, 2000.0));
        lamp  = cap > 0.5 ? 0.0 : 1.0 - smoothstep(3.0, 4.0 + px, length(cell));
        glow += vec3(1.0, 0.93, 0.80) * lamp * min(1.0, 90.0 / (px * px + 1e-3)) * 1.6;
    } else if (kind < 1.5) {
        // Black panels in white seams, their long ribs along the flow.
        base = vec3(0.105, 0.115, 0.14) * (1.0 + 0.35 * (hash2(floor(p.xz / vec2(200.0, 500.0)) + 3.0) - 0.5));
        float seam = max(stroke(from_joint(p.x / 200.0, 200.0), 2.0, px), stroke(from_joint(p.z / 500.0, 500.0), 3.0, px));
        base = mix(base, vec3(0.55, 0.56, 0.58), seam * 0.8);
        base = mix(base, vec3(0.62, 0.61, 0.60), stroke(from_joint(p.x / 1331.6 + 0.5, 1331.6), 18.0, px));
    } else if (kind < 2.5) {
        base = vec3(0.52, 0.53, 0.55);
        base = mix(base, u_accent.rgb, step(abs(p.z + 20.5), 0.4));
    } else if (kind < 3.5) {
        float which = v_texcoord0.y;
        base = vec3(0.1, 0.1, 0.1);
        if (which < 1.5)      glow = vec3(1.0, 0.96, 0.88) * 1.3;
        else if (which < 2.5) glow = vec3(1.0, 0.22, 0.12) * (0.25 + 1.2 * step(0.75, fract(u_sun.w * 0.8)));
        else                  glow = vec3(0.75, 0.90, 1.0) * (0.12 + 1.5 * exp(-5.0 * fract(u_sun.w * 1.1 + which / 6.0)));
    } else {
        base = vec3(0.45, 0.46, 0.48) * (1.0 + 0.2 * (hash2(floor(p.yz / 60.0) + floor(p.x / 60.0)) - 0.5) * shows(60.0, px));
        if (kind > 4.5) {
            // A lattice: chords along its edges, and struts to and fro between them.
            float along  = p.y / 110.0;
            float across = abs(n.x) > 0.5 ? p.z - (p.z < 0.5 * u_hull.y ? R + 420.0 : u_hull.y - R - 420.0) : abs(p.x) - 1500.0;
            float tri    = abs(fract(along * 0.5) * 2.0 - 1.0) * 110.0 - 55.0;
            float solid  = max(step(44.0, abs(across)), step(abs(across - tri), 9.0));
            float fine   = shows(26.0, px);
            if (fine > 0.02 && solid < 0.5)
                discard;
            base *= mix(0.6, 1.0, fine);
        }
        float lamp = kind < 4.5 ? step(0.985, fract(atan2(p.y - (p.y > 6000.0 ? 12000.0 : 0.0), p.x) * 25.4648)) : 0.0;
        glow = vec3(1.0, 0.35, 0.2) * lamp * step(R + 149.0, length(vec2(p.x, p.y - (p.y > 6000.0 ? 12000.0 : 0.0)))) * 0.9;
    }

    float sun  = max(dot(n, u_sun.xyz), 0.0);
    float home = 0.5 - 0.5 * n.z;                                       // toward the Earth
    vec3  lit  = vec3(1.75, 1.70, 1.60) * sun + vec3(0.016, 0.020, 0.030) + vec3(0.018, 0.026, 0.040) * home;
    vec3  col  = base * lit + glow;
    gl_FragColor = vec4(col / (1.0 + 0.18 * col), 1.0);
}
