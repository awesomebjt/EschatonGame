#ifndef PHOSPHOR_SH
#define PHOSPHOR_SH

// The face of a monochrome tube (docs/decisions/0044-tubes-and-flaps.md): what a beam draws in one phosphor, on dark
// glass. Nobody can read it; from a step away it looks like something one could.

float tube_hash(vec2 p)
{
    return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453);
}

// Rows of characters, 5 dots by 7, in uneven runs. s: characters and rows; w: how many of them a pixel is.
float tube_text(vec2 s, float seed, float w)
{
    vec2  cell = floor(s);
    // Some rows are blank, some indented or short, and the words in them of any length.
    float row  = tube_hash(vec2(cell.y + 3.0, seed));
    float word = floor((cell.x + 9.0 * row) / (3.0 + 5.0 * tube_hash(vec2(cell.y, seed))));
    float on   = step(0.22, row) * step(tube_hash(vec2(word, cell.y + seed)), 0.58) * step(0.10, tube_hash(vec2(cell.x + 31.0, cell.y + seed)));
    vec2  f    = fract(s) * vec2(7.0, 9.0) - 1.0;
    float high = step(0.0, f.y) * step(f.y, 7.0);
    float dots = step(0.0, f.x) * step(f.x, 5.0) * high * step(0.42, tube_hash(floor(f) + 17.0 * cell + seed));
    // Smaller than a pixel, the dots run together, first in the rows and then over them.
    float soft = mix(high * 0.50, 0.40, smoothstep(0.35, 0.8, w));
    return on * mix(dots, soft, smoothstep(0.08, 0.30, w));
}

// rgb: the phosphor. q: metres on the glass, across and up. kind: 0 text, 1 a trace, 2 bars, 3 a sweep.
// facing: the cosine of the angle it is seen at. t: seconds.
vec3 tube(vec3 rgb, vec2 q, float seed, float kind, float facing, float t)
{
    float w    = max(max(fwidth(q.x), fwidth(q.y)), 1e-5);
    float beam = 0.0;
    if (kind < 0.5) {
        beam = tube_text(q * vec2(72.0, 42.0), seed, w * 72.0);
    } else {
        vec2  c = vec2(fract(q.x + 0.5) - 0.5, (fract(q.y / 0.72) - 0.5) * 0.72);    // from the middle of a bank's tube
        float line_ = max(0.0025, 0.7 * w);
        vec2  g = abs(fract(c / 0.08 + 0.5) - 0.5) * 0.08;
        beam = 0.22 * (1.0 - smoothstep(0.4 * line_, 1.2 * line_, min(g.x, g.y))) * clamp(0.003 / w, 0.15, 1.0);
        if (kind < 1.5) {
            float y = 0.09 * sin(17.0 * c.x + 0.9 * t + seed) + 0.05 * sin(41.0 * c.x - 1.7 * t + 2.0 * seed);
            beam += 1.0 - smoothstep(line_, 3.0 * line_, abs(c.y - y) * 0.45);
        } else if (kind < 2.5) {
            float k = floor(c.x / 0.06);
            float h = -0.20 + 0.34 * tube_hash(vec2(k, seed)) + 0.02 * sin(0.7 * t + 3.0 * k);
            beam += 0.75 * step(c.y, h) * step(-0.22, c.y) * step(0.2, fract(c.x / 0.06));
        } else {
            // The far floor's traffic, or the craft: a line that turns, and what it has passed fading.
            float r = length(c);
            float a = fract((atan2(c.y, c.x) + 1.1 * t) / 6.2831853);
            float ring = min(abs(r - 0.10), abs(r - 0.20));
            beam += 0.35 * (1.0 - smoothstep(line_, 2.0 * line_, ring));
            beam += step(r, 0.22) * (0.55 * pow(a, 6.0) + 0.9 * step(0.90, tube_hash(floor(c / 0.022) + seed)) * a);
        }
    }
    // The beam's lines, where they are wide enough to see, and the bright band that crawls up as it is redrawn.
    float rows = q.y * 260.0;
    float scan = mix(0.72 + 0.28 * cos(6.2831853 * rows), 0.72, smoothstep(0.25, 0.6, w * 260.0));
    float band = 1.0 + 0.10 * smoothstep(0.75, 1.0, fract(q.y * 1.3 - 0.35 * t));
    // Driven hard, phosphor runs whitish; unlit, the glass still glows a little.
    vec3  hot  = mix(rgb, vec3(1.0, 1.0, 1.0), 0.30 * clamp(beam, 0.0, 1.0));
    vec3  col  = rgb * 0.055 + hot * beam * scan * band * 1.15;
    // The room in the glass.
    float edge = pow(1.0 - clamp(facing, 0.0, 1.0), 4.0);
    return col * (1.0 - 0.6 * edge) + vec3(0.10, 0.11, 0.11) * (0.12 + edge);
}

#endif
