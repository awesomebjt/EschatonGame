#include "render/crt_text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include <bx/math.h>

#include "render/shader.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

namespace render {

namespace {

// The atlas is made at 96 px, so the title (~200 px) magnifies it about twice, which a distance field
// takes without softening. The spread is how far past an edge the field reaches, and so how far the
// glow can: a quarter of the size, ~50 px round the title.
constexpr float k_base_px = 96.0f;
constexpr int   k_spread  = 24;
constexpr int   k_atlas_w = 1024;

bool read_file(const std::string& path, std::vector<unsigned char>& out)
{
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out.resize(n > 0 ? size_t(n) : 0);
    const bool ok = n > 0 && std::fread(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    return ok;
}

} // namespace

bool CrtText::create(const std::string& font_path)
{
    std::vector<unsigned char> ttf;
    stbtt_fontinfo             font;
    if (!read_file(font_path, ttf) || !stbtt_InitFont(&font, ttf.data(), stbtt_GetFontOffsetForIndex(ttf.data(), 0))) {
        std::fprintf(stderr, "ui: can't read the font %s; menus fall back to plain text\n", font_path.c_str());
        return false;
    }
    const float scale = stbtt_ScaleForPixelHeight(&font, k_base_px);
    m_base_px = k_base_px;
    m_spread  = float(k_spread);
    int hx0, hy0, hx1, hy1;
    stbtt_GetCodepointBox(&font, 'H', &hx0, &hy0, &hx1, &hy1);
    m_cap = float(hy1) * scale;

    // Each glyph's field, then packed in shelves. 128 is the edge; the value falls to 0 a spread outside.
    struct Bitmap { unsigned char* px = nullptr; int w = 0, h = 0, x = 0, y = 0; };
    Bitmap bitmaps[k_glyphs];
    int    pen_x = 1, pen_y = 1, shelf = 0;
    for (int i = 0; i < k_glyphs; ++i) {
        Bitmap&   b    = bitmaps[i];
        const int code = i < 95 ? 32 + i : static_cast<int>(k_letters[i - 95]);
        int     xoff = 0, yoff = 0;
        b.px = stbtt_GetCodepointSDF(&font, scale, code, k_spread, 128, 128.0f / k_spread, &b.w, &b.h, &xoff, &yoff);
        int advance = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(&font, code, &advance, &lsb);
        Glyph& g  = m_glyphs[i];
        g.advance = float(advance) * scale;
        if (!b.px) continue;   // the space has no outline
        if (pen_x + b.w + 1 > k_atlas_w) { pen_x = 1; pen_y += shelf + 1; shelf = 0; }
        b.x = pen_x;
        b.y = pen_y;
        pen_x += b.w + 1;
        shelf = std::max(shelf, b.h);
        g.x0 = float(xoff);
        g.y0 = float(yoff);
        g.x1 = float(xoff + b.w);
        g.y1 = float(yoff + b.h);
    }
    int atlas_h = 64;
    while (atlas_h < pen_y + shelf + 1) atlas_h *= 2;

    const bgfx::Memory* mem = bgfx::alloc(uint32_t(k_atlas_w * atlas_h));
    std::memset(mem->data, 0, mem->size);
    for (int i = 0; i < k_glyphs; ++i) {
        const Bitmap& b = bitmaps[i];
        if (!b.px) continue;
        for (int r = 0; r < b.h; ++r)
            std::memcpy(mem->data + size_t(b.y + r) * k_atlas_w + b.x, b.px + size_t(r) * b.w, size_t(b.w));
        Glyph& g = m_glyphs[i];
        g.u0 = float(b.x) / k_atlas_w;
        g.v0 = float(b.y) / atlas_h;
        g.u1 = float(b.x + b.w) / k_atlas_w;
        g.v1 = float(b.y + b.h) / atlas_h;
        stbtt_FreeSDF(b.px, nullptr);
    }
    m_atlas = bgfx::createTexture2D(uint16_t(k_atlas_w), uint16_t(atlas_h), false, 1, bgfx::TextureFormat::R8,
                                    BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP, mem);

    m_layout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .end();
    m_dim_layout.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();
    m_prog     = load_program("vs_crt_text.sc", "fs_crt_text.sc");
    m_dim_prog = load_program("vs_overlay.sc", "fs_overlay.sc");
    s_glyphs   = bgfx::createUniform("s_glyphs", bgfx::UniformType::Sampler);
    u_crt      = bgfx::createUniform("u_crt", bgfx::UniformType::Vec4);
    u_overlay  = bgfx::createUniform("u_overlayColor", bgfx::UniformType::Vec4);
    if (!bgfx::isValid(m_prog)) {
        std::fprintf(stderr, "ui: no text shader; menus fall back to plain text\n");
        destroy();
        return false;
    }
    return true;
}

const CrtText::Glyph* CrtText::glyph(char32_t c) const
{
    if (c >= 32 && c < 127) return &m_glyphs[c - 32];
    for (int i = 95; i < k_glyphs; ++i)
        if (k_letters[i - 95] == c) return &m_glyphs[i];
    return nullptr;
}

char32_t CrtText::next(std::string_view& utf8)
{
    const auto byte = [&](size_t k) { return k < utf8.size() ? static_cast<unsigned char>(utf8[k]) : 0u; };
    const uint32_t b = byte(0);
    const size_t   n = b < 0x80 ? 1 : b < 0xE0 ? 2 : b < 0xF0 ? 3 : 4;
    uint32_t       c = n == 1 ? b : b & (0xFFu >> (n + 1));
    for (size_t k = 1; k < n; ++k) c = c << 6 | (byte(k) & 0x3Fu);
    utf8.remove_prefix(std::min(n, utf8.size()));
    return c;
}

void CrtText::destroy()
{
    if (bgfx::isValid(m_atlas)) bgfx::destroy(m_atlas);
    for (bgfx::ProgramHandle* p : {&m_prog, &m_dim_prog})
        if (bgfx::isValid(*p)) bgfx::destroy(*p);
    for (bgfx::UniformHandle* u : {&s_glyphs, &u_crt, &u_overlay})
        if (bgfx::isValid(*u)) bgfx::destroy(*u);
    m_atlas    = BGFX_INVALID_HANDLE;
    m_prog     = m_dim_prog = BGFX_INVALID_HANDLE;
    s_glyphs   = u_crt = u_overlay = BGFX_INVALID_HANDLE;
    m_quads.clear();
}

float CrtText::width(std::string_view text, float px) const
{
    float w = 0.0f;
    while (!text.empty())
        if (const Glyph* g = glyph(next(text))) w += g->advance;
    return w * px / m_base_px;
}

std::vector<std::string> CrtText::wrap(std::string_view text, float px, float room) const
{
    std::vector<std::string> lines(1);
    while (!text.empty()) {
        const size_t      k    = text.find(' ');
        const std::string word(text.substr(0, k));
        text = k == std::string_view::npos ? std::string_view{} : text.substr(k + 1);
        const std::string with = lines.back().empty() ? word : lines.back() + " " + word;
        if (!lines.back().empty() && width(with, px) > room) lines.push_back(word);
        else lines.back() = with;
    }
    return lines;
}

void CrtText::panel(float x0, float y0, float x1, float y1, float dark) { m_panels.push_back({x0, y0, x1, y1, dark}); }

void CrtText::print(std::string_view text, float x, float y, float px, float level)
{
    print_from(text, x - 0.5f * width(text, px), y, px, level);
}

void CrtText::print_from(std::string_view text, float x, float y, float px, float level)
{
    if (!ready()) return;
    const float    s    = px / m_base_px;
    const uint32_t abgr = uint32_t(bx::clamp(level, 0.0f, 1.0f) * 255.0f + 0.5f) << 24 | 0x00FFFFFFu;
    float          pen  = x;
    const float    base = y + 0.5f * m_cap * s;
    while (!text.empty()) {
        const Glyph* found = glyph(next(text));
        if (!found) continue;
        const Glyph& g = *found;
        if (g.x1 > g.x0) {
            const float x0 = pen + g.x0 * s, x1 = pen + g.x1 * s;
            const float y0 = base + g.y0 * s, y1 = base + g.y1 * s;
            const Vertex a{x0, y0, 0, g.u0, g.v0, abgr}, b{x1, y0, 0, g.u1, g.v0, abgr};
            const Vertex d{x0, y1, 0, g.u0, g.v1, abgr}, e{x1, y1, 0, g.u1, g.v1, abgr};
            m_quads.insert(m_quads.end(), {a, b, e, a, e, d});
        }
        pen += g.advance * s;
    }
}

void CrtText::submit(bgfx::ViewId view, uint16_t width, uint16_t height, float dim)
{
    if (!ready()) return;
    float proj[16];
    bx::mtxOrtho(proj, 0.0f, float(width), float(height), 0.0f, 0.0f, 1.0f, 0.0f, bgfx::getCaps()->homogeneousDepth);
    bgfx::setViewRect(view, 0, 0, width, height);
    bgfx::setViewTransform(view, nullptr, proj);
    // In submission order: bgfx would otherwise sort the sheet and the text by program.
    bgfx::setViewMode(view, bgfx::ViewMode::Sequential);
    bgfx::touch(view);

    if (dim > 0.0f) m_panels.insert(m_panels.begin(), {0.0f, 0.0f, float(width), float(height), dim});
    for (const Panel& p : m_panels) {
        if (!bgfx::isValid(m_dim_prog) || bgfx::getAvailTransientVertexBuffer(6, m_dim_layout) != 6) break;
        bgfx::TransientVertexBuffer tvb;
        bgfx::allocTransientVertexBuffer(&tvb, 6, m_dim_layout);
        const float quad[6][3] = {{p.x0, p.y0, 0}, {p.x1, p.y0, 0}, {p.x1, p.y1, 0}, {p.x0, p.y0, 0}, {p.x1, p.y1, 0}, {p.x0, p.y1, 0}};
        std::memcpy(tvb.data, quad, sizeof(quad));
        const float black[4] = {0.0f, 0.0f, 0.0f, p.dark};
        bgfx::setVertexBuffer(0, &tvb);
        bgfx::setUniform(u_overlay, black);
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_BLEND_ALPHA);
        bgfx::submit(view, m_dim_prog);
    }
    m_panels.clear();

    const uint32_t n = uint32_t(m_quads.size());
    if (n > 0 && bgfx::getAvailTransientVertexBuffer(n, m_layout) == n) {
        bgfx::TransientVertexBuffer tvb;
        bgfx::allocTransientVertexBuffer(&tvb, n, m_layout);
        std::memcpy(tvb.data, m_quads.data(), n * sizeof(Vertex));
        // One scan line every three pixels at 720 lines, as many lines at any resolution.
        const float crt[4] = {std::max(2.0f, float(height) / 240.0f), 0.0f, 0.0f, 0.0f};
        bgfx::setVertexBuffer(0, &tvb);
        bgfx::setTexture(0, s_glyphs, m_atlas);
        bgfx::setUniform(u_crt, crt);
        // Premultiplied: the stroke covers the scene behind it, so it reads over a bright one, and the
        // glow, light spilled round it, is added and never darkens anything.
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA));
        bgfx::submit(view, m_prog);
    }
    m_quads.clear();
}

} // namespace render
