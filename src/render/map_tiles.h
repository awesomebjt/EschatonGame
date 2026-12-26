#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include <bgfx/bgfx.h>

namespace render {

// The tablet's map (world/minimap/, tools/minimap_bake.cpp; docs/decisions/0014-tablet-minimap.md) as textures: a
// pyramid of 256-pixel PNG tiles of which only those asked for are in memory. They are read and decoded on a thread of
// their own, so nothing waits for them; what isn't there yet is drawn from a coarser level.
class MapTiles
{
public:
    struct Level
    {
        double metres_per_pixel = 0;
        int    columns = 0, rows = 0;
    };
    struct Tile
    {
        int level = 0, row = 0, column = 0;
    };

    bool open(const std::string& dir);      // the world's minimap/; false if there is none
    void close();
    bool ready() const { return !m_levels.empty(); }

    const std::vector<Level>& levels() const { return m_levels; }
    int    pixels() const { return m_pixels; }      // of a tile's side; the last column's and row's can be cut short
    double map_w() const { return m_map_w; }
    double y_top() const { return m_y_top; }        // map y of the north edge; row 0 is there
    double y_bottom() const { return m_y_bottom; }

    // Once a frame, with every tile the frame would draw, the most wanted first: makes textures of those that have been
    // read, asks for the rest, and forgets the longest unused. `wait`: until all are there, for a picture or a film.
    void want(const std::vector<Tile>& tiles, bool wait);
    // The tile's texture, or an invalid handle while it isn't there.
    bgfx::TextureHandle texture(const Tile& t) const;

private:
    struct Image
    {
        uint32_t             key = 0;
        uint16_t             w = 0, h = 0;      // 0: it couldn't be read
        std::vector<uint8_t> rgba;
    };
    struct Held
    {
        bgfx::TextureHandle texture = BGFX_INVALID_HANDLE;
        uint64_t            used    = 0;        // the frame it was last wanted in
    };
    static uint32_t key(const Tile& t) { return uint32_t(t.level) << 24 | uint32_t(t.row) << 12 | uint32_t(t.column); }
    void read_tiles();

    std::string         m_dir;
    std::vector<Level>  m_levels;
    int                 m_pixels = 256;
    double              m_map_w = 0, m_y_top = 0, m_y_bottom = 0;
    uint64_t            m_frame = 0;
    std::unordered_map<uint32_t, Held> m_held;

    std::thread             m_reader;
    std::mutex              m_lock;             // guards what follows
    std::condition_variable m_asked, m_read;
    std::deque<Tile>        m_queue;
    std::vector<Image>      m_done;
    uint32_t                m_reading = ~0u;    // the key of the one being read
    bool                    m_stop    = false;
};

} // namespace render
