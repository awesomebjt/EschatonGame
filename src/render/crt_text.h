#pragma once

#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include <bgfx/bgfx.h>

namespace render {

// Text drawn as if on an amber phosphor screen: the title, the menu and the pause screen. The glyphs
// are a signed-distance atlas made from a TrueType font at startup, so one atlas draws crisp edges at
// any size, and the distance past the edge gives the phosphor's glow for nothing. Scan lines are
// drawn by the shader in screen pixels, so they stay one pitch at every text size.
class CrtText
{
public:
    bool create(const std::string& font_path);
    void destroy();
    bool ready() const { return bgfx::isValid(m_prog); }

    // Width in pixels of `text` at `px` (the font's ascent-to-descent height in pixels).
    float width(std::string_view text, float px) const;

    // Queues `text` centred on x, its capitals centred on y (pixels from the top left). `level` 0..1
    // dims it, for a menu's unselected items. UTF-8; what the atlas hasn't got is skipped.
    void print(std::string_view text, float x, float y, float px, float level = 1.0f);
    // The same from x on.
    void print_from(std::string_view text, float x, float y, float px, float level = 1.0f);
    // `text` broken at its spaces into lines no wider than `room` pixels.
    std::vector<std::string> wrap(std::string_view text, float px, float room) const;
    // A translucent black sheet under this frame's text, pixels from the top left.
    void panel(float x0, float y0, float x1, float y1, float dark);

    // Draws a translucent black sheet over everything drawn so far in earlier views (the pause
    // screen's), then the queued text, and empties the queue. Call once a frame at most.
    void submit(bgfx::ViewId view, uint16_t width, uint16_t height, float dim = 0.0f);

    // The atlas, for text drawn elsewhere (SignRenderer).
    struct Glyph {
        float u0 = 0, v0 = 0, u1 = 0, v1 = 0;   // atlas rectangle
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;   // quad from the pen, in atlas pixels, y down
        float advance = 0;                      // in atlas pixels
    };
    // Beyond ASCII, the letters the streets' names need (LETTERS in tools/street_names.py), and the rest of the Irish
    // ones, for the player's first name.
    static constexpr char32_t k_letters[] = U"ØáâèéîöČčőíóúÁÉÍÓÚ";
    static constexpr int      k_glyphs    = 95 + static_cast<int>(std::size(k_letters)) - 1;
    const Glyph*              glyph(char32_t c) const;      // null if the atlas hasn't got it
    static char32_t           next(std::string_view& utf8); // takes a character off the front
    float               cap() const { return m_cap; }       // capital height, in atlas pixels
    bgfx::TextureHandle atlas() const { return m_atlas; }

private:
    struct Vertex {
        float    x, y, z;
        float    u, v;
        uint32_t abgr;
    };

    Glyph                    m_glyphs[k_glyphs]; // ' ' .. '~', then k_letters
    float                    m_base_px  = 0;     // the size the atlas was made at
    float                    m_cap      = 0;
    float                    m_spread   = 0;     // distance field's reach past an edge, atlas pixels
    std::vector<Vertex>      m_quads;
    struct Panel { float x0, y0, x1, y1, dark; };
    std::vector<Panel>       m_panels;
    bgfx::TextureHandle      m_atlas    = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle      m_prog     = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle      m_dim_prog = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      s_glyphs   = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_crt      = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle      u_overlay  = BGFX_INVALID_HANDLE;
    bgfx::VertexLayout       m_layout;
    bgfx::VertexLayout       m_dim_layout;
};

} // namespace render
