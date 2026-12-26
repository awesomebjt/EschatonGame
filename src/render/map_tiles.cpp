#include "render/map_tiles.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>

#include <bimg/decode.h>
#include <bx/allocator.h>
#include <bx/error.h>

#include "core/json.h"

namespace render {

namespace {

constexpr size_t k_keep = 200;      // textures, 256 KB each: some three screens' worth at the finest level

} // namespace

bool MapTiles::open(const std::string& dir)
{
    std::ifstream in(dir + "/minimap.json", std::ios::binary);
    if (!in) return false;
    std::ostringstream text;
    text << in.rdbuf();
    const auto doc = json::parse(text.str());
    if (!doc || (*doc)["version"].as_int() != 1) return false;
    m_dir      = dir;
    m_pixels   = static_cast<int>((*doc)["tile"].as_int());
    m_map_w    = (*doc)["map_w"].as_double();
    m_y_top    = (*doc)["y_top"].as_double();
    m_y_bottom = (*doc)["y_bottom"].as_double();
    const json::Value& levels = (*doc)["levels"];
    for (size_t k = 0; k < levels.size(); ++k)
        m_levels.push_back({levels[k]["metres_per_pixel"].as_double(), static_cast<int>(levels[k]["columns"].as_int()),
                            static_cast<int>(levels[k]["rows"].as_int())});
    if (m_levels.empty() || m_pixels <= 0 || m_map_w <= 0) {
        m_levels.clear();
        return false;
    }
    m_stop   = false;
    m_reader = std::thread([this] { read_tiles(); });
    return true;
}

void MapTiles::close()
{
    if (m_reader.joinable()) {
        {
            const std::lock_guard<std::mutex> hold(m_lock);
            m_stop = true;
        }
        m_asked.notify_all();
        m_reader.join();
    }
    for (auto& [k, h] : m_held)
        if (bgfx::isValid(h.texture)) bgfx::destroy(h.texture);
    m_held.clear();
    m_levels.clear();
    m_queue.clear();
    m_done.clear();
}

void MapTiles::read_tiles()
{
    bx::DefaultAllocator         memory;
    std::unique_lock<std::mutex> hold(m_lock);
    for (;;) {
        m_asked.wait(hold, [this] { return m_stop || !m_queue.empty(); });
        if (m_stop) return;
        const Tile t = m_queue.front();
        m_queue.pop_front();
        m_reading = key(t);
        hold.unlock();

        Image image;
        image.key = key(t);
        char name[64];
        std::snprintf(name, sizeof name, "/L%d/%03d_%03d.png", t.level, t.row, t.column);
        std::ifstream           in(m_dir + name, std::ios::binary);
        const std::vector<char> png((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        bx::Error               err;
        if (bimg::ImageContainer* c = png.empty() ? nullptr
                : bimg::imageParse(&memory, png.data(), static_cast<uint32_t>(png.size()), bimg::TextureFormat::RGBA8, &err)) {
            image.w = static_cast<uint16_t>(c->m_width);
            image.h = static_cast<uint16_t>(c->m_height);
            const auto* px = static_cast<const uint8_t*>(c->m_data);
            image.rgba.assign(px, px + size_t(image.w) * image.h * 4);
            bimg::imageFree(c);
        } else {
            std::fprintf(stderr, "map: can't read %s%s\n", m_dir.c_str(), name);
        }

        hold.lock();
        m_reading = ~0u;
        m_done.push_back(std::move(image));
        m_read.notify_all();
    }
}

void MapTiles::want(const std::vector<Tile>& tiles, bool wait)
{
    if (!ready()) return;
    ++m_frame;
    std::vector<Image> done;
    {
        std::unique_lock<std::mutex> hold(m_lock);
        // The queue is what this frame wants: whatever an earlier one did and the player has moved away from is dropped.
        m_queue.clear();
        for (const Tile& t : tiles) {
            const uint32_t k = key(t);
            if (const auto h = m_held.find(k); h != m_held.end()) {
                h->second.used = m_frame;
                continue;
            }
            const bool coming = m_reading == k || std::any_of(m_done.begin(), m_done.end(), [&](const Image& i) { return i.key == k; });
            if (!coming) m_queue.push_back(t);
        }
        if (!m_queue.empty()) m_asked.notify_one();
        if (wait) m_read.wait(hold, [this] { return m_queue.empty() && m_reading == ~0u; });
        done.swap(m_done);
    }
    for (const Image& i : done) {
        Held h;
        h.used = m_frame;
        if (i.w)
            h.texture = bgfx::createTexture2D(i.w, i.h, false, 1, bgfx::TextureFormat::RGBA8, BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP,
                                              bgfx::copy(i.rgba.data(), static_cast<uint32_t>(i.rgba.size())));
        m_held.emplace(i.key, h);
    }
    while (m_held.size() > k_keep) {
        const auto old = std::min_element(m_held.begin(), m_held.end(), [](const auto& a, const auto& b) { return a.second.used < b.second.used; });
        if (old->second.used == m_frame) break;
        if (bgfx::isValid(old->second.texture)) bgfx::destroy(old->second.texture);
        m_held.erase(old);
    }
}

bgfx::TextureHandle MapTiles::texture(const Tile& t) const
{
    const auto h = m_held.find(key(t));
    return h == m_held.end() ? bgfx::TextureHandle BGFX_INVALID_HANDLE : h->second.texture;
}

} // namespace render
