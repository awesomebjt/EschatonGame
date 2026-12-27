#include "render/tablet_renderer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <bx/math.h>

#include "render/crt_text.h"
#include "render/shader.h"
#include "render/world_renderer.h"
#include "world/wrap.h"

namespace render {

namespace {

struct Vertex
{
    float    x, y, z;
    float    nx, ny, nz;
    uint32_t abgr;          // alpha 128 marks the screen's glass
};

uint32_t rgba(float r, float g, float b, uint8_t a = 255)
{
    auto c = [](float v) { return static_cast<uint32_t>(std::lround(std::fmin(std::fmax(v, 0.0f), 1.0f) * 255.0f)); };
    return c(r) | c(g) << 8 | c(b) << 16 | static_cast<uint32_t>(a) << 24;
}

// Tablet-local metres: x along its width (right), y up its height, z into it from the screen; the
// screen faces -z, toward the eye.
class Builder
{
public:
    std::vector<Vertex>   v;
    std::vector<uint16_t> i;

    // A box with its middle at c, its half sizes h along the axes a, b and a x b.
    void box(bx::Vec3 c, bx::Vec3 h, bx::Vec3 a, bx::Vec3 b, uint32_t color)
    {
        const bx::Vec3 n = bx::cross(a, b);
        const bx::Vec3 ax[3] = {a, b, n};
        for (int k = 0; k < 3; ++k) {
            for (float sg : {-1.0f, 1.0f}) {
                const bx::Vec3 f = bx::mul(ax[k], sg);
                const bx::Vec3 u = ax[(k + 1) % 3], w = ax[(k + 2) % 3];
                const float    hf = (&h.x)[k], hu = (&h.x)[(k + 1) % 3], hw = (&h.x)[(k + 2) % 3];
                const bx::Vec3 mid = bx::add(c, bx::mul(f, hf));
                const uint16_t base = static_cast<uint16_t>(v.size());
                for (auto [su, sw] : {std::pair{-1.0f, -1.0f}, {1.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, 1.0f}}) {
                    const bx::Vec3 p = bx::add(mid, bx::add(bx::mul(u, su * hu), bx::mul(w, sw * hw)));
                    v.push_back({p.x, p.y, p.z, f.x, f.y, f.z, color});
                }
                // Wound to face outward whichever way f points.
                if (sg > 0) i.insert(i.end(), {base, uint16_t(base + 1), uint16_t(base + 2), base, uint16_t(base + 2), uint16_t(base + 3)});
                else        i.insert(i.end(), {base, uint16_t(base + 2), uint16_t(base + 1), base, uint16_t(base + 3), uint16_t(base + 2)});
            }
        }
    }
    void box(bx::Vec3 lo, bx::Vec3 hi, uint32_t color)
    {
        box(bx::mul(bx::add(lo, hi), 0.5f), bx::mul(bx::sub(hi, lo), 0.5f), {1, 0, 0}, {0, 1, 0}, color);
    }
    // A bar of square section `r` from p to q, its sides square to `side`.
    void bar(bx::Vec3 p, bx::Vec3 q, float r0, float r1, bx::Vec3 side, uint32_t color)
    {
        const bx::Vec3 d = bx::sub(q, p);
        const float    len = bx::length(d);
        const bx::Vec3 a = bx::mul(d, 1.0f / len);
        const bx::Vec3 b = bx::normalize(bx::cross(side, a));
        box(bx::mul(bx::add(p, q), 0.5f), {0.5f * len, r0, r1}, a, b, color);
    }
};

constexpr float k_w = 0.25f, k_h = 0.17f, k_t = 0.009f;   // a 10-inch tablet
constexpr float k_fov = 70.0f, k_reach = 0.29f;           // the view it is drawn in, and how far from the eye it is held
// The glass, and the bars along its top and bottom.
constexpr float k_glass_x = 0.5f * k_w - 0.010f, k_glass_y = 0.5f * k_h - 0.010f;
constexpr float k_top = 0.0135f, k_bottom = 0.0115f;
constexpr float k_over = -0.0004f;                        // the picture lies this far over the glass

} // namespace

bool TabletRenderer::create(const std::string& map_dir)
{
    m_prog = load_program("vs_held.sc", "fs_held.sc");
    if (!bgfx::isValid(m_prog)) return false;

    Builder b;
    const uint32_t body = rgba(0.10f, 0.105f, 0.11f), edge = rgba(0.30f, 0.31f, 0.33f);
    const uint32_t glass = rgba(0.012f, 0.014f, 0.018f, 128), skin = rgba(0.78f, 0.58f, 0.46f);
    const uint32_t sleeve = rgba(0.16f, 0.20f, 0.27f), cuff = rgba(0.11f, 0.14f, 0.19f);
    const float W = 0.5f * k_w, H = 0.5f * k_h;
    // The body, its rim a little lighter, and the glass over the front.
    b.box({-W, -H, 0.0015f}, {W, H, k_t}, body);
    b.box({-W - 0.0015f, -H - 0.0015f, 0.002f}, {W + 0.0015f, H + 0.0015f, k_t - 0.0015f}, edge);
    b.box({-W + 0.010f, -H + 0.010f, 0.0005f}, {W - 0.010f, H - 0.010f, 0.0015f}, glass);
    b.box({-W, -H, 0.0f}, {W, H, 0.0015f}, rgba(0.055f, 0.057f, 0.062f));        // the bezel
    // The hand, gripping the left edge: palm and fingers behind, the thumb on the bezel.
    const bx::Vec3 z{0, 0, 1};
    b.box({-W - 0.012f, -0.075f, k_t}, {-W + 0.055f, 0.025f, k_t + 0.026f}, skin);                   // palm
    b.box({-W - 0.024f, -0.075f, -0.008f}, {-W + 0.002f, -0.030f, k_t + 0.022f}, skin);               // round the edge
    for (int k = 0; k < 4; ++k) {
        const float fy = -0.058f + 0.022f * k;
        b.bar({-W + 0.05f, fy, k_t + 0.012f}, {-W + 0.105f - 0.006f * std::abs(k - 1.5f), fy + 0.004f, k_t + 0.006f},
              0.0085f, 0.0075f, z, skin);
    }
    b.bar({-W - 0.012f, -0.044f, -0.004f}, {-W + 0.014f, -0.020f, -0.0075f}, 0.0095f, 0.0065f, z, skin);  // thumb, lower joint
    b.bar({-W + 0.011f, -0.023f, -0.0075f}, {-W + 0.031f, -0.008f, -0.0065f}, 0.0085f, 0.006f, z, skin);  // ... and its tip
    b.bar({-W - 0.008f, -0.070f, 0.012f}, {-W - 0.03f, -0.13f, 0.03f}, 0.026f, 0.020f, z, skin);         // wrist
    b.bar({-W - 0.03f, -0.125f, 0.03f}, {-W - 0.06f, -0.20f, 0.05f}, 0.034f, 0.030f, z, cuff);           // cuff
    b.bar({-W - 0.055f, -0.19f, 0.048f}, {-W - 0.20f, -0.52f, 0.17f}, 0.040f, 0.036f, z, sleeve);       // forearm

    bgfx::VertexLayout layout;
    layout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .end();
    m_vb = bgfx::createVertexBuffer(bgfx::copy(b.v.data(), uint32_t(b.v.size() * sizeof(Vertex))), layout);
    m_ib = bgfx::createIndexBuffer(bgfx::copy(b.i.data(), uint32_t(b.i.size() * sizeof(uint16_t))));
    u_held        = bgfx::createUniform("u_held", bgfx::UniformType::Vec4);
    u_light_color = bgfx::createUniform("u_lightColor", bgfx::UniformType::Vec4);
    u_tablet      = bgfx::createUniform("u_tablet", bgfx::UniformType::Vec4);
    u_clip        = bgfx::createUniform("u_tabletClip", bgfx::UniformType::Vec4);
    s_tablet      = bgfx::createUniform("s_tablet", bgfx::UniformType::Sampler);
    m_layout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .end();
    m_screen_prog = load_program("vs_tablet.sc", "fs_tablet.sc");
    if (!m_tiles.open(map_dir)) std::fprintf(stderr, "map: no %s/minimap.json (tools/minimap_bake.cpp); the tablet has no picture\n", map_dir.c_str());
    return true;
}

void TabletRenderer::destroy()
{
    m_tiles.close();
    for (bgfx::UniformHandle* u : {&u_held, &u_light_color, &u_tablet, &u_clip, &s_tablet})
        if (bgfx::isValid(*u)) bgfx::destroy(*u);
    if (bgfx::isValid(m_vb)) bgfx::destroy(m_vb);
    if (bgfx::isValid(m_ib)) bgfx::destroy(m_ib);
    if (bgfx::isValid(m_prog)) bgfx::destroy(m_prog);
    if (bgfx::isValid(m_screen_prog)) bgfx::destroy(m_screen_prog);
    m_vb   = BGFX_INVALID_HANDLE;
    m_ib   = BGFX_INVALID_HANDLE;
    m_prog = m_screen_prog = BGFX_INVALID_HANDLE;
    u_held = u_light_color = u_tablet = u_clip = s_tablet = BGFX_INVALID_HANDLE;
}

void TabletRenderer::submit(bgfx::ViewId view, uint16_t width, uint16_t height, bool homogeneous_depth, float raise,
                            const float up_view[3], const LightParams& light, const TabletMap& map, const CrtText& font, bool wait,
                            const TabletPage* page, float near)
{
    if (!bgfx::isValid(m_prog) || raise <= 0.0f) return;
    float eye[16], proj[16];
    bx::mtxIdentity(eye);
    // Its own depth range: it is within half a metre, and the world's depth is cleared before it.
    bx::mtxProj(proj, k_fov, float(width) / float(height), 0.02f, 4.0f, homogeneous_depth);
    bgfx::setViewRect(view, 0, 0, width, height);
    bgfx::setViewClear(view, BGFX_CLEAR_DEPTH, 0, 1.0f, 0);
    bgfx::setViewTransform(view, eye, proj);
    bgfx::setViewMode(view, bgfx::ViewMode::Sequential);      // the screen's picture is laid on in order

    // Held low, near enough to read, tipped back toward the eyes; it comes up from below.
    const float e = raise * raise * (3.0f - 2.0f * raise);
    float model[16];
    const float n = near * near * (3.0f - 2.0f * near);
    bx::mtxRotateXYZ(model, bx::toRad(-16.0f + 7.0f * n - 60.0f * (1.0f - e)), bx::toRad(-4.0f), bx::toRad(2.0f));
    model[12] = -0.012f + 0.010f * n;
    model[13] = -0.108f - 0.32f * (1.0f - e) + 0.078f * n;
    model[14] = k_reach - 0.095f * n;
    bgfx::setTransform(model);

    const float l[4] = {up_view[0], up_view[1], up_view[2], 0.0f};
    float color[4];
    light.color(color);
    bgfx::setUniform(u_held, l);
    bgfx::setUniform(u_light_color, color);
    bgfx::setVertexBuffer(0, m_vb);
    bgfx::setIndexBuffer(m_ib);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LESS
                   | BGFX_STATE_MSAA);
    bgfx::submit(view, m_prog);

    // The screen's own light, turned down at night as one would.
    const float pixels = float(height) / (2.0f * model[14] * std::tan(0.5f * bx::toRad(k_fov)));       // per metre of it
    if (bgfx::isValid(m_screen_prog)) screen(view, model, pixels, 1.0f - 0.38f * std::min(light.lamps, 1.0f), map, font, wait, page);
}

void TabletRenderer::draw(bgfx::ViewId view, const float* model, const std::vector<Corner>& tris, float mode, float brightness,
                          const float clip[4], bgfx::TextureHandle texture) const
{
    const uint32_t n = static_cast<uint32_t>(tris.size());
    if (!n || bgfx::getAvailTransientVertexBuffer(n, m_layout) < n) return;
    bgfx::TransientVertexBuffer tvb;
    bgfx::allocTransientVertexBuffer(&tvb, n, m_layout);
    std::copy(tris.begin(), tris.end(), reinterpret_cast<Corner*>(tvb.data));
    const float params[4] = {mode, brightness, 0, 0};
    bgfx::setTransform(model);
    bgfx::setVertexBuffer(0, &tvb);
    bgfx::setUniform(u_tablet, params);
    bgfx::setUniform(u_clip, clip);
    if (bgfx::isValid(texture)) bgfx::setTexture(0, s_tablet, texture);
    // The hand's thumb is over the glass; the picture leaves the depth alone, so that its layers don't fight.
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_DEPTH_TEST_LESS | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA);
    bgfx::submit(view, m_screen_prog);
}

void TabletRenderer::screen(bgfx::ViewId view, const float* model, float pixels, float brightness, const TabletMap& map,
                            const CrtText& font, bool wait, const TabletPage* page)
{
    const float glass[4]  = {-k_glass_x, -k_glass_y, k_glass_x, k_glass_y};
    const float window[4] = {-k_glass_x, -k_glass_y + k_bottom, k_glass_x, k_glass_y - k_top};
    const bgfx::TextureHandle none = BGFX_INVALID_HANDLE;

    const float  mid = 0.5f * (window[1] + window[3]) - (map.ahead ? 0.016f : 0.0f);
    const double scale = 2.0 * k_glass_x / map.across;      // tablet metres to one of the floor's
    const float  cs = std::cos(map.turn), sn = std::sin(map.turn);
    const auto   at = [&](double dx, double dy) {
        return Point{static_cast<float>((dx * cs - dy * sn) * scale), static_cast<float>((dx * sn + dy * cs) * scale) + mid};
    };

    std::vector<Corner> flat, text;
    const auto tri = [&](std::vector<Corner>& to, Point a, Point b, Point c, uint32_t color) {
        for (const Point& p : {a, b, c}) to.push_back({p.x, p.y, k_over, 0, 0, color});
    };
    const auto quad = [&](Point a, Point b, Point c, Point d, uint32_t color) {
        tri(flat, a, b, c, color);
        tri(flat, a, c, d, color);
    };
    const auto rect = [&](float x0, float y0, float x1, float y1, uint32_t color) { quad({x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}, color); };
    const auto disc = [&](Point c, float r, uint32_t color) {
        constexpr int k_sides = 20;
        for (int k = 0; k < k_sides; ++k) {
            const float a = bx::kPi2 * k / k_sides, b = bx::kPi2 * (k + 1) / k_sides;
            tri(flat, c, {c.x + r * std::cos(a), c.y + r * std::sin(a)}, {c.x + r * std::cos(b), c.y + r * std::sin(b)}, color);
        }
    };
    const auto width = [&](std::string_view s, float cap) {
        float sum = 0;
        while (!s.empty())
            if (const CrtText::Glyph* g = font.glyph(CrtText::next(s))) sum += g->advance;
        return font.ready() ? sum * cap / font.cap() : 0.0f;
    };
    // Written from `from` along the direction (dx, dy), `from` being the foot of the first letter.
    const auto write = [&](std::string_view s, Point from, float dx, float dy, float cap, uint32_t color) {
        if (!font.ready()) return;
        const float k   = cap / font.cap();
        float       pen = 0;
        while (!s.empty()) {
            const CrtText::Glyph* g = font.glyph(CrtText::next(s));
            if (!g) continue;
            if (g->x1 > g->x0) {
                const auto corner = [&](float x, float y, float u, float v) {      // the atlas's y is down
                    const float a = pen + x * k, b = -y * k;
                    return Corner{from.x + a * dx - b * dy, from.y + a * dy + b * dx, k_over, u, v, color};
                };
                const Corner a = corner(g->x0, g->y0, g->u0, g->v0), b = corner(g->x1, g->y0, g->u1, g->v0);
                const Corner c = corner(g->x1, g->y1, g->u1, g->v1), d = corner(g->x0, g->y1, g->u0, g->v1);
                text.insert(text.end(), {a, b, c, a, c, d});
            }
            pen += g->advance * k;
        }
    };
    const auto flush = [&](const float clip[4]) {
        draw(view, model, flat, 1.0f, brightness, clip, none);
        if (font.ready()) draw(view, model, text, 2.0f, brightness, clip, font.atlas());
        flat.clear();
        text.clear();
    };

    if (page) {
        // -- A page: whose, and what, a rule under each; the selected one lit, the held one in a box -----------------
        constexpr float k_cap = 0.0041f, k_line = 0.0080f, k_gap = 0.0042f, k_edge = 0.0065f, k_left = 0.020f, k_who = 0.042f;       // k_left: clear of the thumb
        const auto amber = [](float level, int alpha = 255) { return rgba(1.0f * level, 0.69f * level, 0.12f * level, alpha); };
        rect(glass[0], glass[1], glass[2], glass[3], rgba(0.020f, 0.014f, 0.006f));
        const auto wrap = [&](const std::string& s, float room) {
            std::vector<std::string> lines{""};
            std::istringstream       in(s);
            for (std::string word; in >> word;) {
                const std::string more = lines.back().empty() ? word : lines.back() + " " + word;
                if (width(more, k_cap) <= room || lines.back().empty()) lines.back() = more;
                else lines.push_back(word);
            }
            return lines;
        };
        struct Laid { std::vector<std::string> who, text; float y, high; };
        std::vector<Laid> laid;
        const float text_x = glass[0] + k_left + k_who, room = glass[2] - k_edge - text_x;
        float       y = 0;
        for (const TabletPage::Row& r : page->rows) {
            Laid l{wrap(r.who, k_who - 0.004f), wrap(r.text, room), y, 0};
            l.high = k_line * static_cast<float>(std::max(l.who.size(), l.text.size())) + k_gap;
            y += l.high;
            laid.push_back(std::move(l));
        }
        // Scrolled so that the selected entry shows, with the one after it if there is room.
        const float top = window[3] - 0.002f, high = top - window[1];
        float       from = 0;
        if (page->selected >= 0 && page->selected < static_cast<int>(laid.size())) {
            const Laid& s = laid[static_cast<size_t>(page->selected)];
            const Laid& t = laid[std::min(laid.size() - 1, static_cast<size_t>(page->selected) + 1)];
            from = std::clamp(t.y + t.high - high, 0.0f, s.y);
        }
        for (size_t k = 0; k < laid.size(); ++k) {
            const Laid& l = laid[k];
            const float y1 = top - (l.y - from), y0 = y1 - l.high;
            if (y0 > window[3] || y1 < window[1]) continue;
            const bool sel = static_cast<int>(k) == page->selected, held = page->rows[k].held, own = page->rows[k].own;
            if (sel || held) rect(glass[0] + 0.002f, y0, glass[2] - 0.002f, y1, amber(sel ? 0.20f : 0.11f));
            if (held) rect(glass[0] + 0.002f, y0, glass[0] + 0.0036f, y1, amber(1.0f));
            rect(glass[0] + k_left, y0 - 0.00015f, glass[2] - k_edge, y0 + 0.00015f, amber(0.22f));
            const float level = sel || held ? 1.0f : 0.72f;
            for (size_t n = 0; n < l.who.size(); ++n)
                write(l.who[n], {glass[0] + k_left, y1 - 0.5f * k_gap - k_line * (n + 1) + 0.5f * (k_line - k_cap)}, 1, 0, k_cap, amber(0.62f * level));
            for (size_t n = 0; n < l.text.size(); ++n)
                write(l.text[n], {text_x, y1 - 0.5f * k_gap - k_line * (n + 1) + 0.5f * (k_line - k_cap)}, 1, 0, k_cap,
                      own ? rgba(1.0f * level, 0.90f * level, 0.66f * level) : amber(level));
        }
        flush(window);
        rect(glass[0], window[3], glass[2], glass[3], amber(0.13f));
        rect(glass[0], glass[1], glass[2], window[1], amber(0.13f));
        const float at_top = window[3] + 0.5f * (k_top - 0.0045f), at_foot = glass[1] + 0.5f * (k_bottom - 0.0036f);
        write(page->title, {glass[0] + k_edge, at_top}, 1, 0, 0.0045f, amber(1.0f));
        write(page->corner, {glass[2] - k_edge - width(page->corner, 0.0036f), at_top}, 1, 0, 0.0036f, amber(0.7f));
        write(page->foot, {glass[0] + k_edge, at_foot}, 1, 0, 0.0034f, amber(0.8f));
        // How far through it one is.
        if (y > high) {
            const float a = window[3] - (window[3] - window[1]) * from / y, b = a - (window[3] - window[1]) * high / y;
            rect(glass[2] - 0.0016f, b, glass[2] - 0.0006f, a, amber(0.6f));
        }
        flush(glass);
        return;
    }

    // -- The picture -----------------------------------------------------------------------
    rect(glass[0], glass[1], glass[2], glass[3], rgba(0.05f, 0.06f, 0.08f));
    flush(glass);
    if (m_tiles.ready()) {
        // The level whose pixels are nearest the screen's in size, over a coarse one that is quickly there.
        const auto& levels = m_tiles.levels();
        const double metres = 1.0 / (scale * pixels);
        size_t       fine   = 0;
        while (fine + 1 < levels.size() && levels[fine + 1].metres_per_pixel < 1.42 * metres) ++fine;
        const size_t coarse = std::max(fine, std::min(levels.size() - 1, fine + 3));
        const double reach  = (std::hypot(double(k_glass_x), double(k_glass_y)) + std::fabs(mid)) / scale;
        const double half   = 0.5 * m_tiles.map_w();

        struct Piece { MapTiles::Tile tile; double x0, x1, y0, y1; float u0, u1, v1; };
        std::vector<Piece> pieces;
        for (const size_t l : {coarse, fine}) {
            if (l == fine && fine == coarse && !pieces.empty()) break;
            const MapTiles::Level& level = levels[l];
            const double side = level.metres_per_pixel * m_tiles.pixels();
            const int r0 = std::max(0, static_cast<int>(std::floor((m_tiles.y_top() - map.y - reach) / side)));
            const int r1 = std::min(level.rows - 1, static_cast<int>(std::floor((m_tiles.y_top() - map.y + reach) / side)));
            // The map goes round: its copies side by side, once round at most.
            for (int round = -1; round <= 1; ++round)
                for (int c = 0; c < level.columns; ++c) {
                    const double left = c * side + round * m_tiles.map_w() - map.x, right = std::min((c + 1) * side, m_tiles.map_w()) + round * m_tiles.map_w() - map.x;
                    const double x0 = std::max(left, -half), x1 = std::min(right, half);
                    if (x1 <= x0 || x0 > reach || x1 < -reach) continue;
                    for (int r = r0; r <= r1; ++r) {
                        const double top = m_tiles.y_top() - r * side, bottom = std::max(top - side, m_tiles.y_bottom());
                        pieces.push_back({{static_cast<int>(l), r, c}, x0, x1, bottom - map.y, top - map.y,
                                          static_cast<float>((x0 - left) / (right - left)), static_cast<float>((x1 - left) / (right - left)), 1.0f});
                    }
                }
        }
        std::vector<MapTiles::Tile> want;
        for (const Piece& p : pieces) want.push_back(p.tile);
        m_tiles.want(want, wait);
        for (const Piece& p : pieces) {
            const bgfx::TextureHandle t = m_tiles.texture(p.tile);
            if (!bgfx::isValid(t)) continue;
            const Point a = at(p.x0, p.y1), b = at(p.x1, p.y1), c = at(p.x1, p.y0), d = at(p.x0, p.y0);
            const uint32_t white = rgba(1, 1, 1);
            draw(view, model, {{a.x, a.y, k_over, p.u0, 0, white}, {b.x, b.y, k_over, p.u1, 0, white}, {c.x, c.y, k_over, p.u1, p.v1, white},
                               {a.x, a.y, k_over, p.u0, 0, white}, {c.x, c.y, k_over, p.u1, p.v1, white}, {d.x, d.y, k_over, p.u0, p.v1, white}},
                 0.0f, brightness, window, t);
        }
    }

    // -- The names, each where it would lie over no other ------------------------------------
    const uint32_t dark = rgba(0.03f, 0.04f, 0.05f), white = rgba(1, 1, 1);
    const Point    me   = map.whole ? at(0, 0) : at(world::wrap_dx(map.me_x - map.x), map.me_y - map.y);
    struct Plate { Point c; float dx, dy, hx, hy; };
    std::vector<Plate> plates;
    if (!map.whole) plates.push_back({me, 1, 0, 0.006f, 0.006f});
    const Point compass{window[2] - 0.0105f, window[3] - 0.0105f};
    plates.push_back({compass, 1, 0, 0.0078f, 0.0078f});
    const auto apart = [](const Plate& p, const Plate& q) {         // the separating axes of two rectangles
        const float ex = q.c.x - p.c.x, ey = q.c.y - p.c.y;
        for (const Plate* a : {&p, &q})
            for (const auto& [x, y] : {std::pair{a->dx, a->dy}, std::pair{-a->dy, a->dx}}) {
                const auto spread = [&](const Plate& r) {
                    return r.hx * std::fabs(r.dx * x + r.dy * y) + r.hy * std::fabs(-r.dy * x + r.dx * y);
                };
                if (std::fabs(ex * x + ey * y) > spread(p) + spread(q) + 0.0012f) return true;
            }
        return false;
    };
    for (const TabletMap::Dot& d : map.dots) {
        const Point p = at(world::wrap_dx(d.x - map.x), d.y - map.y);
        if (d.square) {
            const float r = d.size, e = r + 0.0006f;
            rect(p.x - e, p.y - e, p.x + e, p.y + e, white);
            rect(p.x - r, p.y - r, p.x + r, p.y + r, rgba(d.rgb[0], d.rgb[1], d.rgb[2]));
            plates.push_back({p, 1, 0, e, e});
        } else {
            disc(p, d.size + 0.0005f, white);
            disc(p, d.size, rgba(d.rgb[0], d.rgb[1], d.rgb[2]));
        }
    }
    std::vector<std::pair<std::string_view, Point>> written;
    for (const TabletMap::Name& n : map.names) {
        const Point p = at(world::wrap_dx(n.x - map.x), n.y - map.y);
        if (p.x < window[0] + 0.006f || p.x > window[2] - 0.006f || p.y < window[1] + 0.004f || p.y > window[3] - 0.004f) continue;
        // One of a name is enough for a stretch of the street.
        if (std::any_of(written.begin(), written.end(), [&](const auto& w) { return w.first == n.text && std::hypot(w.second.x - p.x, w.second.y - p.y) < 0.085f; }))
            continue;
        const float a = n.heading;
        float dx = n.upright ? 1.0f : std::cos(a) * cs - std::sin(a) * sn, dy = n.upright ? 0.0f : std::cos(a) * sn + std::sin(a) * cs;
        if (dx < -0.02f || (dx < 0.02f && dy < 0)) dx = -dx, dy = -dy;         // never upside down
        const float w = width(n.text, n.size);
        const Plate q{p, dx, dy, 0.5f * w + 0.45f * n.size, 0.85f * n.size};
        if (std::any_of(plates.begin(), plates.end(), [&](const Plate& o) { return !apart(o, q); })) continue;
        plates.push_back(q);
        written.emplace_back(n.text, p);
        const auto corner = [&](float x, float y) { return Point{p.x + x * dx - y * dy, p.y + x * dy + y * dx}; };
        quad(corner(-q.hx, -q.hy), corner(q.hx, -q.hy), corner(q.hx, q.hy), corner(-q.hx, q.hy), rgba(n.plate[0], n.plate[1], n.plate[2]));
        write(n.text, corner(-0.5f * w, -0.5f * n.size), dx, dy, n.size, rgba(n.ink[0], n.ink[1], n.ink[2]));
    }

    // -- The player: where they look, and an arrow -------------------------------------------
    const float hx = std::sin(map.heading) * cs - std::cos(map.heading) * sn, hy = std::sin(map.heading) * sn + std::cos(map.heading) * cs;
    const auto  ahead = [&](Point c, float dx, float dy, float f, float r) { return Point{c.x + f * dx + r * dy, c.y + f * dy - r * dx}; };
    if (!map.whole) {
        constexpr int   k_fan   = 10;
        constexpr float k_sight = 0.030f, k_spread = 0.62f;        // its length, and half its angle
        for (int k = 0; k < k_fan; ++k) {
            const float a = k_spread * (2.0f * k / k_fan - 1.0f), b = k_spread * (2.0f * (k + 1) / k_fan - 1.0f);
            const Point p = ahead(me, hx, hy, k_sight * std::cos(a), k_sight * std::sin(a)), q = ahead(me, hx, hy, k_sight * std::cos(b), k_sight * std::sin(b));
            flat.push_back({me.x, me.y, k_over, 0, 0, rgba(0.45f, 0.80f, 1.0f, 150)});
            flat.push_back({p.x, p.y, k_over, 0, 0, rgba(0.45f, 0.80f, 1.0f, 0)});
            flat.push_back({q.x, q.y, k_over, 0, 0, rgba(0.45f, 0.80f, 1.0f, 0)});
        }
    }
    const auto arrow = [&](Point c, float dx, float dy, float s, uint32_t color) {
        const Point tip = ahead(c, dx, dy, 1.25f * s, 0), left = ahead(c, dx, dy, -0.80f * s, -0.62f * s), right = ahead(c, dx, dy, -0.80f * s, 0.62f * s);
        const Point notch = ahead(c, dx, dy, -0.55f * s, 0);
        tri(flat, tip, notch, left, color);
        tri(flat, tip, right, notch, color);
    };
    if (!map.whole) {
        disc(me, 0.0062f, rgba(1, 1, 1, 235));
        arrow(me, hx, hy, 0.0046f, rgba(0.08f, 0.40f, 0.95f));
    }
    if (map.about) {
        const Point c = at(0, 0);
        for (const auto& [w, color] : {std::pair{0.0011f, rgba(0, 0, 0, 170)}, std::pair{0.0005f, white}}) {
            rect(c.x - 0.0070f, c.y - w, c.x - 0.0020f, c.y + w, color);
            rect(c.x + 0.0020f, c.y - w, c.x + 0.0070f, c.y + w, color);
            rect(c.x - w, c.y - 0.0070f, c.x + w, c.y - 0.0020f, color);
            rect(c.x - w, c.y + 0.0020f, c.x + w, c.y + 0.0070f, color);
        }
    }
    // North.
    disc(compass, 0.0078f, rgba(0.03f, 0.04f, 0.05f, 200));
    arrow({compass.x - sn * 0.0038f, compass.y + cs * 0.0038f}, -sn, cs, 0.0026f, rgba(0.95f, 0.25f, 0.20f));
    write("N", {compass.x + sn * 0.0028f - 0.5f * width("N", 0.0038f), compass.y - cs * 0.0028f - 0.0019f}, 1, 0, 0.0038f, white);
    flush(window);

    // -- The bars ----------------------------------------------------------------------------
    rect(glass[0], window[3], glass[2], glass[3], dark);
    rect(glass[0], glass[1], glass[2], window[1], dark);
    const float edge = 0.005f, cap = 0.0050f, small = 0.0042f;
    const float top = window[3] + 0.5f * (k_top - cap), bottom = glass[1] + 0.5f * (k_bottom - small);
    const float corner = width(map.corner, small);
    write(map.corner, {glass[2] - edge - corner, top}, 1, 0, small, rgba(0.62f, 0.68f, 0.75f));
    // The title as large as there is room for.
    const float room = 2.0f * k_glass_x - 2.0f * edge - (corner > 0 ? corner + 0.006f : 0.0f), full = width(map.title, cap);
    const float fit  = full > room ? cap * room / full : cap;
    write(map.title, {glass[0] + edge, top + 0.5f * (cap - fit)}, 1, 0, fit, white);
    // A scale: the longest round length that fits.
    float length = 1.0f;
    for (float step = 1.0f; step * scale < 0.045f; step *= 10.0f)
        for (const float k : {1.0f, 2.0f, 5.0f})
            if (k * step * scale < 0.045f) length = k * step;
    const float bar = static_cast<float>(length * scale), x0 = glass[0] + edge, y0 = glass[1] + 0.0032f;
    rect(x0, y0, x0 + bar, y0 + 0.0007f, white);
    for (const float x : {x0, x0 + bar - 0.0007f}) rect(x, y0, x + 0.0007f, y0 + 0.0030f, white);
    char unit[32];
    if (length >= 1000.0f) std::snprintf(unit, sizeof unit, "%.0f km", length / 1000.0f);
    else                   std::snprintf(unit, sizeof unit, "%.0f m", length);
    write(unit, {x0 + bar + 0.003f, bottom}, 1, 0, small, white);
    if (!map.to.empty()) {
        const float w = width(map.to, small);
        write(map.to, {glass[2] - edge - w, bottom}, 1, 0, small, white);
        const double ex = world::wrap_dx(map.to_x - map.me_x), ey = map.to_y - map.me_y;
        const float  d  = static_cast<float>(std::hypot(ex, ey));
        if (d > 1.0f) {
            const float dx = static_cast<float>((ex * cs - ey * sn) / d), dy = static_cast<float>((ex * sn + ey * cs) / d);
            arrow({glass[2] - edge - w - 0.007f, glass[1] + 0.5f * k_bottom}, dx, dy, 0.0034f, rgba(0.35f, 0.90f, 0.75f));
        }
    }
    flush(glass);
}

} // namespace render
