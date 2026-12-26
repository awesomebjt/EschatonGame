#include "physics/contact.h"

#include <algorithm>

namespace physics {

// Closest point on triangle abc to p (Ericson, Real-Time Collision Detection 5.1.5).
V3 closest_on_triangle(V3 p, V3 a, V3 b, V3 c)
{
    const V3 ab = b - a, ac = c - a, ap = p - a;
    const float d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return a;
    const V3 bp = p - b;
    const float d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return b;
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab * (d1 / (d1 - d3));
    const V3 cp = p - c;
    const float d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return c;
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac * (d2 / (d2 - d6));
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0)
        return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    const float denom = 1.0f / (va + vb + vc);
    return a + ab * (vb * denom) + ac * (vc * denom);
}

namespace {

// Closest points between segments p1q1 and p2q2 (Ericson 5.1.9).
void closest_segments(V3 p1, V3 q1, V3 p2, V3 q2, V3& c1, V3& c2)
{
    const V3 d1 = q1 - p1, d2 = q2 - p2, r = p1 - p2;
    const float a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, r);
    float s = 0, t = 0;
    constexpr float eps = 1e-8f;
    if (a <= eps && e <= eps) {
        s = t = 0;
    } else if (a <= eps) {
        t = std::clamp(f / e, 0.0f, 1.0f);
    } else {
        const float c = dot(d1, r);
        if (e <= eps) {
            s = std::clamp(-c / a, 0.0f, 1.0f);
        } else {
            const float b = dot(d1, d2), denom = a * e - b * b;
            s = denom != 0 ? std::clamp((b * f - c * e) / denom, 0.0f, 1.0f) : 0.0f;
            t = (b * s + f) / e;
            if (t < 0) {
                t = 0;
                s = std::clamp(-c / a, 0.0f, 1.0f);
            } else if (t > 1) {
                t = 1;
                s = std::clamp((b - c) / a, 0.0f, 1.0f);
            }
        }
    }
    c1 = p1 + d1 * s;
    c2 = p2 + d2 * t;
}

} // namespace

// Penetration of the capsule (segment s0s1, radius r) into triangle abc, if any.
bool capsule_triangle(V3 s0, V3 s1, float r, const Tri& t, Contact& out)
{
    // Boxes apart, nothing touches: most of what a step gathers is metres off, and a drum's furniture
    // puts hundreds of triangles round it.
    const float seg[3][2] = {{s0.x, s1.x}, {s0.y, s1.y}, {s0.z, s1.z}};
    for (int k = 0; k < 3; ++k) {
        const float lo = std::min(seg[k][0], seg[k][1]) - r, hi = std::max(seg[k][0], seg[k][1]) + r;
        if (std::max({t.a[k], t.b[k], t.c[k]}) < lo || std::min({t.a[k], t.b[k], t.c[k]}) > hi) return false;
    }
    const V3 a = load(t.a), b = load(t.b), c = load(t.c);
    V3 n = cross(b - a, c - a);
    const float area = length(n);
    if (area < 1e-8f) return false;   // degenerate sliver
    n = n * (1.0f / area);

    // Does the segment pass through the triangle? Then the face normal decides.
    const float d0 = dot(s0 - a, n), d1 = dot(s1 - a, n);
    if ((d0 < 0) != (d1 < 0)) {
        const V3 hit = s0 + (s1 - s0) * (d0 / (d0 - d1));
        if (length(closest_on_triangle(hit, a, b, c) - hit) < 1e-4f) {
            // Push toward the side the capsule's middle is on, far enough that the
            // end poking through clears the face by the radius.
            float e0 = d0, e1 = d1;
            if (d0 + d1 < 0) {
                n  = n * -1.0f;
                e0 = -d0;
                e1 = -d1;
            }
            out = {n, r - std::min(e0, e1), hit, std::fabs(n.z)};
            return true;
        }
    }

    // Otherwise the closest pair is an endpoint against the face, or an edge
    // against the segment.
    V3 best_s = s0, best_t = closest_on_triangle(s0, a, b, c);
    float best = dot(best_t - best_s, best_t - best_s);
    auto consider = [&](V3 ps, V3 pt) {
        const float d = dot(pt - ps, pt - ps);
        if (d < best) { best = d; best_s = ps; best_t = pt; }
    };
    consider(s1, closest_on_triangle(s1, a, b, c));
    const V3 edges[3][2] = {{a, b}, {b, c}, {c, a}};
    for (const auto& e : edges) {
        V3 ps, pt;
        closest_segments(s0, s1, e[0], e[1], ps, pt);
        consider(ps, pt);
    }
    if (best >= r * r) return false;
    const float dist = std::sqrt(best);
    if (dist > 1e-5f) {
        out = {(best_s - best_t) * (1.0f / dist), r - dist, best_t, std::fabs(n.z)};
    } else {
        const float dm = 0.5f * (d0 + d1);
        out = {dm < 0 ? n * -1.0f : n, r, best_t, std::fabs(n.z)};
    }
    return true;
}

} // namespace physics
