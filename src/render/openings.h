#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "render/culling.h"

namespace render {

// What of the view shows the habitat from inside something shut (docs/decisions/0045-seen-from-indoors.md): for each way
// out, the part of the screen it covers. Culling with sight() in place of the camera's matrix leaves out what lies
// behind the walls between. It goes by the openings alone and not by what stands in the room, so it takes in more than
// shows, never less.
class Openings
{
public:
    using Corners = std::vector<std::array<double, 3>>;     // of a flat, convex opening, in order, in render space

    explicit Openings(const float view_proj[16]) { std::copy(view_proj, view_proj + 16, m_vp); }

    // A way out: the openings one sees through one after another, all of them at once.
    void add(std::initializer_list<const Corners*> through)
    {
        Rect r{{-1, -1}, {1, 1}};
        for (const Corners* c : through) {
            const Rect q = cover(*c);
            for (int k = 0; k < 2; ++k) r.lo[k] = std::max(r.lo[k], q.lo[k]), r.hi[k] = std::min(r.hi[k], q.hi[k]);
        }
        if (r.lo[0] >= r.hi[0] || r.lo[1] >= r.hi[1]) return;
        const auto within = [](const Rect& a, const Rect& b) {
            return a.lo[0] >= b.lo[0] && a.lo[1] >= b.lo[1] && a.hi[0] <= b.hi[0] && a.hi[1] <= b.hi[1];
        };
        if (std::any_of(m_rects.begin(), m_rects.end(), [&](const Rect& b) { return within(r, b); })) return;
        std::erase_if(m_rects, [&](const Rect& a) { return within(a, r); });
        if (m_rects.size() < Sight::k_most) {
            m_rects.push_back(r);
            return;
        }
        Rect& last = m_rects.back();        // no room: one round both
        for (int k = 0; k < 2; ++k) last.lo[k] = std::min(last.lo[k], r.lo[k]), last.hi[k] = std::max(last.hi[k], r.hi[k]);
    }

    // The camera's view with its sides drawn in round each; none if nothing outside shows.
    Sight sight() const
    {
        Sight s;
        for (const Rect& r : m_rects) {
            float m[16];
            std::copy(m_vp, m_vp + 16, m);
            for (int axis = 0; axis < 2; ++axis) {
                const double mid = 0.5 * (r.lo[axis] + r.hi[axis]), half = 0.5 * (r.hi[axis] - r.lo[axis]) + 0.002;
                for (int k = 0; k < 4; ++k) m[k * 4 + axis] = static_cast<float>((m_vp[k * 4 + axis] - mid * m_vp[k * 4 + 3]) / half);
            }
            s.add(m);
        }
        return s;
    }

private:
    struct Rect { double lo[2], hi[2]; };       // -1 .. 1 across the screen and up it

    Rect cover(const Corners& corners) const
    {
        // Clipped to what is before the eye, where a corner behind it would come out on the wrong side, then to the
        // screen's sides, so that one wholly past a corner of it covers nothing.
        constexpr double k_near = 1e-3;
        constexpr int    at[3]  = {0, 1, 3};
        Corners c, in;      // x, y, w
        for (const auto& p : corners) {
            std::array<double, 3> q{};
            for (int k = 0; k < 3; ++k) q[k] = p[0] * m_vp[at[k]] + p[1] * m_vp[4 + at[k]] + p[2] * m_vp[8 + at[k]] + m_vp[12 + at[k]];
            c.push_back(q);
        }
        const auto cut = [&](double x, double y, double off) {
            in.clear();
            for (size_t k = 0; k < c.size(); ++k) {
                const auto  &a = c[k], &b = c[(k + 1) % c.size()];
                const double da = a[2] + x * a[0] + y * a[1] - off, db = b[2] + x * b[0] + y * b[1] - off;
                if (da >= 0) in.push_back(a);
                if ((da >= 0) == (db >= 0)) continue;
                const double u = da / (da - db);
                in.push_back({a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u, a[2] + (b[2] - a[2]) * u});
            }
            c.swap(in);
        };
        cut(0, 0, k_near);
        for (const double side : {-1.0, 1.0}) cut(side, 0, 0), cut(0, side, 0);
        Rect r{{1e9, 1e9}, {-1e9, -1e9}};
        for (const auto& p : c)
            for (int k = 0; k < 2; ++k) r.lo[k] = std::min(r.lo[k], p[k] / p[2]), r.hi[k] = std::max(r.hi[k], p[k] / p[2]);
        return r;
    }

    float             m_vp[16];
    std::vector<Rect> m_rects;
};

} // namespace render
