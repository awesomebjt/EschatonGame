#include "render/water_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "render/shader.h"
#include "world/water.h"
#include "world/world_loader.h"
#include "world/wrap.h"

namespace render {

namespace {

// Beyond this the water is opaque (fs_water's `murk`), and the ground's own takes over.
constexpr double k_reach = 430.0;
constexpr size_t k_kept  = 48;           // chunks' meshes kept
constexpr float  k_mirror_reach = 1800.0f;
constexpr int    k_hidden = 20;         // frames: longer than the GPU's answer takes
constexpr double k_stir_height = 60.0;  // m over the water: no wave of `Wake`'s is seen from higher
constexpr double k_flow_cycle   = 3.2;   // s a copy of the ripples slides before it starts again
constexpr size_t k_max_drops    = 1500;

#pragma pack(push, 1)
struct PoolVertex
{
    float x, y, depth;
    float u, v, slope_x, slope_y;
};
#pragma pack(pop)

const bgfx::VertexLayout& pool_layout()
{
    static const bgfx::VertexLayout layout = [] {
        bgfx::VertexLayout l;
        l.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).add(bgfx::Attrib::Tangent, 4, bgfx::AttribType::Float).end();
        return l;
    }();
    return layout;
}

template <typename H>
void drop(H& h)
{
    if (bgfx::isValid(h)) bgfx::destroy(h);
    h = BGFX_INVALID_HANDLE;
}

} // namespace

bool WaterRenderer::create(const world::WorldData& w)
{
    m_grid = w.water;
    if (!m_grid) return false;
    m_mirrored.level = m_grid->level;
    m_chunk_x = w.manifest.chunk_x;
    m_chunk_y = w.manifest.chunk_y;
    m_columns = w.manifest.columns;
    m_rows    = w.manifest.rows;
    for (int k = 0; k < 3; ++k) m_body[k] = w.manifest.water_rgb[k] / 255.0f;     // as the ground's vertices have it

    // Whatever stands in the water, of the bridges and the maglev: boxes of its modules that reach through the surface.
    const auto piers = [&](const world::BridgeManifest& block, const std::vector<std::vector<world::BridgeInstance>>& modules) {
        for (size_t t = 0; t < std::min(block.types.size(), modules.size()); ++t)
            for (const world::BridgeInstance& b : modules[t])
                for (const std::array<float, 6>& box : block.types[t].boxes) {
                    const float w = 0.5f * (box[3] - box[0]) * b.stretch, d = 0.5f * (box[4] - box[1]);
                    if (b.z + box[2] > m_grid->level - 0.4f || b.z + box[5] < m_grid->level + 0.2f || std::max(w, d) > 9.0f) continue;
                    const float lx = 0.5f * (box[0] + box[3]) * b.stretch, ly = 0.5f * (box[1] + box[4]);
                    const float c = std::cos(b.rot), s = std::sin(b.rot);
                    Pier p;
                    p.x = world::wrap_x((b.col + 0.5) * m_chunk_x + b.x + c * lx - s * ly);
                    p.y = (b.row + 0.5) * m_chunk_y + b.y + s * lx + c * ly;
                    world::WaterGrid::Here here;
                    if (!m_grid->at(p.x, p.y, here)) continue;
                    p.flow[0] = here.u, p.flow[1] = here.v;
                    p.speed   = std::hypot(here.u, here.v);
                    if (p.speed < 0.15f) continue;
                    const float fx = std::fabs(c * here.u + s * here.v) / p.speed, fy = std::fabs(c * here.v - s * here.u) / p.speed;
                    p.along  = fx * w + fy * d;
                    p.across = fy * w + fx * d;
                    m_piers.push_back(p);
                }
    };
    if (w.manifest.bridges) piers(*w.manifest.bridges, w.bridges);
    if (w.manifest.maglev) piers(*w.manifest.maglev, w.maglev);
    std::sort(m_piers.begin(), m_piers.end(), [](const Pier& a, const Pier& b) { return a.y < b.y; });
    // A pier is several boxes, one in another: the widest stands for it.
    size_t kept = 0;
    for (const Pier& p : m_piers) {
        size_t k = kept;
        while (k > 0 && p.y - m_piers[k - 1].y < 1.5 && std::fabs(world::wrap_dx(p.x - m_piers[k - 1].x)) > 1.5) --k;
        if (k > 0 && p.y - m_piers[k - 1].y < 1.5) {
            Pier& q  = m_piers[k - 1];
            q.along  = std::max(q.along, p.along);
            q.across = std::max(q.across, p.across);
        } else {
            m_piers[kept++] = p;
        }
    }
    m_piers.resize(kept);
    std::printf("water: %zu piers in the current\n", kept);

    m_surface = load_program("vs_water.sc", "fs_water.sc");
    m_bed     = load_program("vs_water.sc", "fs_bed.sc");
    m_spray   = load_program("vs_spray.sc", "fs_spray.sc");
    m_boat_wake = load_program("vs_boat_wake.sc", "fs_boat_wake.sc");
    if (!bgfx::isValid(m_boat_wake) || !bgfx::isValid(m_surface) || !bgfx::isValid(m_bed) || !bgfx::isValid(m_spray)) {
        destroy();
        return false;
    }
    u_offset     = bgfx::createUniform("u_offset", bgfx::UniformType::Vec4);
    u_pool       = bgfx::createUniform("u_pool", bgfx::UniformType::Vec4);
    u_flow       = bgfx::createUniform("u_flow", bgfx::UniformType::Vec4);
    u_pool_at    = bgfx::createUniform("u_poolAt", bgfx::UniformType::Vec4);
    u_wake_map   = bgfx::createUniform("u_wakeMap", bgfx::UniformType::Vec4);
    u_water_body = bgfx::createUniform("u_waterBody", bgfx::UniformType::Vec4);
    s_wake       = bgfx::createUniform("s_wake", bgfx::UniformType::Sampler);
    m_wake_tex   = bgfx::createTexture2D(Wake::k_side, Wake::k_side, false, 1, bgfx::TextureFormat::RGBA16F,
                                         BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP);
    static const float quad[12] = {-1, -1, 0, 1, -1, 0, -1, 1, 0, 1, 1, 0};
    bgfx::VertexLayout l;
    l.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();
    m_quad = bgfx::createVertexBuffer(bgfx::makeRef(quad, sizeof quad), l);
    return true;
}

void WaterRenderer::destroy()
{
    for (Chunk& c : m_chunks) {
        drop(c.vb);
        drop(c.ib);
        drop(c.shown);
    }
    m_chunks.clear();
    m_drawn.clear();
    m_drops.clear();
    m_piers.clear();
    wake.reset();
    m_grid.reset();
    m_mirror_w = m_mirror_h = 0;
    drop(m_mirror);
    drop(m_wake_tex);
    drop(m_quad);
    drop(m_surface);
    drop(m_bed);
    drop(m_spray);
    drop(m_boat_wake);
    for (bgfx::UniformHandle* h : {&u_offset, &u_pool, &u_flow, &u_pool_at, &u_wake_map, &u_water_body, &s_wake}) drop(*h);
}

// -- Meshes ------------------------------------------------------------------

void WaterRenderer::build(Chunk& c) const
{
    const world::WaterGrid& g = *m_grid;
    const double x0 = c.col * m_chunk_x, x1 = x0 + m_chunk_x, y0 = c.row * m_chunk_y, y1 = y0 + m_chunk_y;
    const int    i0 = static_cast<int>(std::floor(x0 / g.cell)), i1 = static_cast<int>(std::ceil(x1 / g.cell));
    const int    j0 = static_cast<int>(std::floor(y0 / g.cell)), j1 = static_cast<int>(std::ceil(y1 / g.cell));
    const int    across = i1 - i0 + 1;
    std::vector<uint16_t>   number(static_cast<size_t>(across) * (j1 - j0 + 1), 0xffff);
    std::vector<PoolVertex> v;
    std::vector<uint16_t>   idx;

    const auto depth = [&](int i, int j, float or_else) {
        const world::WaterGrid::Node* n = g.node(i, j);
        return n ? 0.01f * n->depth : or_else;
    };
    // The node, moved along the grid's line to the chunk's edge if it is past it, so that neighbours meet there.
    const auto vertex = [&](int i, int j) {
        uint16_t& at = number[static_cast<size_t>(j - j0) * across + (i - i0)];
        if (at != 0xffff) return at;
        at = static_cast<uint16_t>(v.size());
        const double x = i * g.cell, y = j * g.cell, cx = std::clamp(x, x0, x1), cy = std::clamp(y, y0, y1);
        const world::WaterGrid::Node* n = g.node(i, j);
        const float d = 0.01f * n->depth;
        PoolVertex  p;
        p.x = static_cast<float>(cx - 0.5 * (x0 + x1));
        p.y = static_cast<float>(cy - 0.5 * (y0 + y1));
        p.slope_x = (depth(i + 1, j, d) - depth(i - 1, j, d)) / static_cast<float>(2 * g.cell);
        p.slope_y = (depth(i, j + 1, d) - depth(i, j - 1, d)) / static_cast<float>(2 * g.cell);
        p.depth = d;
        if (cx != x) p.depth += (depth(cx > x ? i + 1 : i - 1, j, d) - d) * static_cast<float>(std::fabs(cx - x) / g.cell);
        if (cy != y) p.depth += (depth(i, cy > y ? j + 1 : j - 1, d) - d) * static_cast<float>(std::fabs(cy - y) / g.cell);
        p.u = 0.02f * n->u;
        p.v = 0.02f * n->v;
        v.push_back(p);
        return at;
    };
    double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
    for (int j = j0; j < j1; ++j)
        for (int i = i0; i < i1; ++i) {
            const world::WaterGrid::Node* n[4];
            if (!g.corners(i, j, n)) continue;
            const uint16_t a = vertex(i, j), b = vertex(i + 1, j), e = vertex(i, j + 1), f = vertex(i + 1, j + 1);
            idx.insert(idx.end(), {a, b, f, a, f, e});    // cut as WaterGrid::at has it
        }
    if (idx.empty()) return;
    for (const PoolVertex& p : v) {
        const double q[3] = {p.x, p.y, g.level - std::max(p.depth, 0.0f)};
        for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], q[k]), hi[k] = std::max(hi[k], q[k]);
    }
    hi[2]    = g.level;
    c.bounds = cyl_box_sphere(world::kMapW / 6.283185307179586, lo, hi);
    c.vb = bgfx::createVertexBuffer(bgfx::copy(v.data(), static_cast<uint32_t>(v.size() * sizeof(PoolVertex))), pool_layout());
    c.ib = bgfx::createIndexBuffer(bgfx::copy(idx.data(), static_cast<uint32_t>(idx.size() * sizeof(uint16_t))));
}

WaterRenderer::Chunk* WaterRenderer::chunk(int col, int row, int& budget)
{
    for (Chunk& c : m_chunks)
        if (c.col == col && c.row == row) return &c;
    if (budget <= 0) return nullptr;
    --budget;
    if (m_chunks.size() >= k_kept) {
        const auto old = std::min_element(m_chunks.begin(), m_chunks.end(), [](const Chunk& a, const Chunk& b) { return a.used < b.used; });
        drop(old->vb);
        drop(old->ib);
        drop(old->shown);
        m_chunks.erase(old);
    }
    Chunk c;
    c.col = col;
    c.row = row;
    build(c);
    m_chunks.push_back(c);
    return &m_chunks.back();
}

// -- A frame -----------------------------------------------------------------

float WaterRenderer::under(const CameraPos& cam) const
{
    world::WaterGrid::Here here;
    if (!m_grid || cam.alt >= m_grid->level || !m_grid->at(world::wrap_x(cam.x), cam.y, here) || here.depth <= 0) return 0;
    return static_cast<float>(m_grid->level - cam.alt);
}

// The eye's height over the surface, below 0 only where it is in the water.
float WaterRenderer::over(const CameraPos& cam) const
{
    const float deep = under(cam);
    return deep > 0 ? -deep : std::max(static_cast<float>(cam.alt - m_grid->level), 0.001f);
}

void WaterRenderer::immerse(FogParams& fog, LightParams& light, float depth) const
{
    // Water as clear as a clean river's: one sees some 15 m, and red not half as far.
    fog.pressure = fog.aerosol = 0;
    fog.scale_height = 0;      // the same all the way
    fog.extra[0] = 0.24f, fog.extra[1] = 0.13f, fog.extra[2] = 0.14f;
    const float dim = 0.42f + 0.50f * std::exp(-0.28f * depth);
    fog.rgba = 0xff;
    const float rgb[3] = {0.95f * m_body[0], 1.60f * m_body[1], 1.35f * m_body[2]};
    for (int k = 0; k < 3; ++k) fog.rgba |= static_cast<uint32_t>(std::clamp(rgb[k] * dim, 0.0f, 1.0f) * 255.0f + 0.5f) << (24 - 8 * k);
    light.mist = 0;
}

void WaterRenderer::begin(WorldRenderer& world, const CameraPos& cam_in, const Sight& view_proj)
{
    m_drawn.clear();
    world.water_elsewhere.clear();
    world.mirror = BGFX_INVALID_HANDLE;
    ++m_frame;
    if (!ready() || !enabled || cam_in.alt > k_reach) return;
    CameraPos cam = cam_in;
    cam.x = world::wrap_x(cam.x);
    world.water_elsewhere.assign(static_cast<size_t>(m_columns) * m_rows, 0);

    // Nearest first, a few new ones a frame: until its mesh is made, a chunk's water stays with the ground.
    struct Want { double d; int col, row; };
    static thread_local std::vector<Want> wants;
    wants.clear();
    const int col = static_cast<int>(std::floor(cam.x / m_chunk_x)), row = static_cast<int>(std::floor(cam.y / m_chunk_y));
    for (int r = std::max(row - 1, 0); r <= std::min(row + 1, m_rows - 1); ++r)
        for (int c = col - 1; c <= col + 1; ++c) {
            const double ox = std::max(std::fabs((c + 0.5) * m_chunk_x - cam.x) - 0.5 * m_chunk_x, 0.0);
            const double oy = std::max(std::fabs((r + 0.5) * m_chunk_y - cam.y) - 0.5 * m_chunk_y, 0.0);
            const double d  = std::hypot(ox, oy);
            if (d < k_reach) wants.push_back({d, (c % m_columns + m_columns) % m_columns, r});
        }
    std::sort(wants.begin(), wants.end(), [](const Want& a, const Want& b) { return a.d < b.d; });
    int budget = 2;
    for (const Want& w : wants) {
        Chunk* c = chunk(w.col, w.row, budget);
        if (!c) continue;
        c->used = m_frame;
        if (!bgfx::isValid(c->ib)) continue;
        world.water_elsewhere[static_cast<size_t>(w.row) * m_columns + w.col] = 1;
        c->dx = world::wrap_dx((w.col + 0.5) * m_chunk_x - cam.x);
        c->dy = (w.row + 0.5) * m_chunk_y - cam.y;
        float p[3];
        cyl_position(world::kMapW / 6.283185307179586, cam.alt, c->dx + c->bounds.x, c->dy + c->bounds.y, c->bounds.z, p);
        c->seen = view_proj.sees(p, c->bounds.radius);
    }
    for (size_t k = 0; k < m_chunks.size(); ++k) {
        Chunk& c = m_chunks[k];
        if (c.used != m_frame || !bgfx::isValid(c.ib) || !c.seen) continue;
        m_drawn.push_back(k);
        // The answer is a few frames old, and from before it was out of view if it was.
        if (c.drawn + 1 != m_frame) c.hidden = 0;
        c.drawn = m_frame;
        if (bgfx::isValid(c.shown)) {
            const bgfx::OcclusionQueryResult::Enum r = bgfx::getResult(c.shown);
            c.hidden = r == bgfx::OcclusionQueryResult::Invisible ? c.hidden + 1 : 0;
        }
    }
    chunks_drawn = static_cast<uint32_t>(m_drawn.size());
}

bool WaterRenderer::begin_mirror(bgfx::ViewId view, WorldRenderer& world, const float view_mtx[16], const float proj[16],
                                 uint16_t width, uint16_t height, bool reversed_z)
{
    // Nothing to see it in, or seen from below. A river behind a wood or a street of houses is in the view all the same,
    // so the surface is asked whether any of it showed.
    const bool shows = std::any_of(m_drawn.begin(), m_drawn.end(), [&](size_t k) { return m_chunks[k].hidden < k_hidden; });
    if (!mirrors || !shows || width < 8 || height < 8) {
        m_mirror_in = m_drawn.empty() ? 1.0f : 0.0f;    // fades in where it comes out from behind something
        return false;
    }
    m_mirror_in = std::min(m_mirror_in + 0.125f, 1.0f);
    const uint16_t w = width / 2, h = height / 2;
    if (w != m_mirror_w || h != m_mirror_h) {
        drop(m_mirror);
        bgfx::TextureHandle t[2] = {
            bgfx::createTexture2D(w, h, true, 1, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_RT | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP),
            bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::D32F, BGFX_TEXTURE_RT_WRITE_ONLY)};
        bgfx::Attachment at[2];
        at[0].init(t[0]);
        at[1].init(t[1], bgfx::Access::Write, 0, 1, 0, BGFX_ATTACHMENT_NONE);
        m_mirror   = bgfx::createFrameBuffer(2, at, true);
        m_mirror_w = w;
        m_mirror_h = h;
    }
    if (!bgfx::isValid(m_mirror)) return false;
    m_mirrored = {m_grid->level, k_mirror_reach};
    bgfx::setViewName(view, "mirror");
    bgfx::setViewFrameBuffer(view, m_mirror);
    bgfx::setViewRect(view, 0, 0, w, h);
    bgfx::setViewClear(view, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x00000000, reversed_z ? 0.0f : 1.0f, 0);
    bgfx::setViewTransform(view, view_mtx, proj);
    bgfx::touch(view);
    world.mirror = bgfx::getTexture(m_mirror);
    const float map[4] = {m_mirror_in, bgfx::getCaps()->originBottomLeft ? 1.0f : -1.0f, static_cast<float>(h), 0};
    std::copy(map, map + 4, world.mirror_map);
    return true;
}

void WaterRenderer::bind(const CameraPos& cam, const Chunk& c, bool bed, float eye) const
{
    const float offset[4] = {static_cast<float>(c.dx), static_cast<float>(c.dy), 0, 0};
    const float pool[4]   = {m_grid->level, bed ? 1.0f : 0.0f, std::max(eye, 0.0f), 0};
    const double a = m_time / k_flow_cycle, fa = a - std::floor(a), fb = a + 0.5 - std::floor(a + 0.5);
    // Each fades out as it is about to start again. They run from half a cycle before to half after, so that the
    // ripples are pulled as far back as on.
    const float flow[4] = {static_cast<float>((fa - 0.5) * k_flow_cycle), static_cast<float>((fb - 0.5) * k_flow_cycle),
                           static_cast<float>(std::fabs(1.0 - 2.0 * fa)), static_cast<float>(std::fmod(m_time, 3600.0))};
    const float body[4] = {m_body[0], m_body[1], m_body[2], eye < 0 ? 1.0f : 0.0f};
    bgfx::setUniform(u_offset, offset);
    bgfx::setUniform(u_pool, pool);
    bgfx::setUniform(u_flow, flow);
    bgfx::setUniform(u_water_body, body);
    const auto  part  = [](double v) { return static_cast<float>(v - std::floor(v)); };
    const float at[4] = {part(1.5 * cam.x), part(1.5 * cam.y), part(0.25 * cam.x), part(0.25 * cam.y)};
    bgfx::setUniform(u_pool_at, at);
    bgfx::setUniform(u_wake_map, m_wake_map);
    bgfx::setTexture(10, s_wake, m_wake_tex);
    bgfx::setVertexBuffer(0, c.vb);
    bgfx::setIndexBuffer(c.ib);
}

void WaterRenderer::submit_bed(bgfx::ViewId view, WorldRenderer& world, const CameraPos& cam, bool reversed_z)
{
    if (m_drawn.empty()) return;
    m_time = world.time;
    // The waves' texture, if they moved, and where the camera is on it.
    if (wake.stirred() && wake.version() != m_wake_version) {
        m_wake_version = wake.version();
        const std::vector<uint16_t>& t = wake.texels();
        bgfx::updateTexture2D(m_wake_tex, 0, 0, 0, 0, Wake::k_side, Wake::k_side,
                              bgfx::copy(t.data(), static_cast<uint32_t>(t.size() * sizeof(uint16_t))));
    }
    const double side = Wake::k_side * Wake::k_cell;
    m_wake_map[0] = static_cast<float>(world::wrap_dx(cam.x - wake.x()) / side);
    m_wake_map[1] = static_cast<float>((cam.y - wake.y()) / side);
    m_wake_map[2] = static_cast<float>(1.0 / side);
    m_wake_map[3] = wake.stirred() ? 1.0f : 0.0f;

    const float eye = over(cam);
    for (const size_t k : m_drawn) {
        world.bind_ground(cam);
        bind(cam, m_chunks[k], true, eye);
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_MSAA
                       | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS));
        bgfx::submit(view, m_bed);
    }
}

void WaterRenderer::submit(bgfx::ViewId view, WorldRenderer& world, const CameraPos& cam, bool reversed_z)
{
    bgfx::setViewMode(view, bgfx::ViewMode::Sequential);     // foam and drops over the surface, whatever their programs
    const float eye = m_grid ? over(cam) : 0.0f;
    for (const size_t k : m_drawn) {
        world.bind_ground(cam);
        bind(cam, m_chunks[k], false, eye);
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_Z | BGFX_STATE_MSAA
                       | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA)
                       | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS));
        Chunk& c = m_chunks[k];
        if (!bgfx::isValid(c.shown)) c.shown = bgfx::createOcclusionQuery();
        if (bgfx::isValid(c.shown)) bgfx::submit(view, m_surface, c.shown);
        else                        bgfx::submit(view, m_surface);
    }
    if (under(cam) <= 0) submit_trails(view, world, cam, reversed_z);
    submit_drops(view, world, cam, reversed_z);
}

void WaterRenderer::submit_trails(bgfx::ViewId view, WorldRenderer& world, const CameraPos& cam, bool reversed_z)
{
    if (trails.empty() || !ready() || !enabled) return;
    struct Vertex { float x, y, z, s, off, beam; };
    static const bgfx::VertexLayout layout = [] {
        bgfx::VertexLayout l;
        l.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).add(bgfx::Attrib::Normal, 3, bgfx::AttribType::Float).end();
        return l;
    }();
    constexpr int  n  = Trail::k_points;
    const uint32_t nv = static_cast<uint32_t>(trails.size()) * n * 2, ni = static_cast<uint32_t>(trails.size()) * (n - 1) * 6;
    if (nv > 65535 || bgfx::getAvailTransientVertexBuffer(nv, layout) < nv || bgfx::getAvailTransientIndexBuffer(ni) < ni) return;
    bgfx::TransientVertexBuffer vb;
    bgfx::TransientIndexBuffer  ib;
    bgfx::allocTransientVertexBuffer(&vb, nv, layout);
    bgfx::allocTransientIndexBuffer(&ib, ni);
    Vertex*   v = reinterpret_cast<Vertex*>(vb.data);
    uint16_t* i = reinterpret_cast<uint16_t*>(ib.data);
    uint16_t  base = 0;
    for (const Trail& t : trails) {
        for (int k = 0; k < n; ++k) {
            const int    a = std::max(k - 1, 0), b = std::min(k + 1, n - 1);
            const double dx = world::wrap_dx(t.x[a] - t.x[b]), dy = t.y[a] - t.y[b], d = std::max(std::hypot(dx, dy), 1e-6);
            const float  s = Trail::k_step * static_cast<float>(k), half = 0.45f * t.beam + 0.7f + 0.38f * s;
            const float  x = static_cast<float>(world::wrap_dx(t.x[k] - cam.x)), y = static_cast<float>(t.y[k] - cam.y);
            for (const float side : {-half, half})      // to its right, (dy, -dx)
                *v++ = {x + static_cast<float>(dy / d) * side, y - static_cast<float>(dx / d) * side, m_grid->level + 0.03f, s, side, t.beam};
            if (k + 1 < n)
                for (const int q : {0, 1, 2, 1, 3, 2}) *i++ = static_cast<uint16_t>(base + 2 * k + q);
        }
        base = static_cast<uint16_t>(base + 2 * n);
    }
    world.bind_ground(cam);
    bgfx::setVertexBuffer(0, &vb);
    bgfx::setIndexBuffer(&ib);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_MSAA | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA)
                   | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS));
    bgfx::submit(view, m_boat_wake);
}

// -- What is thrown up ---------------------------------------------------------

static float unit(uint32_t& s)
{
    s ^= s << 13, s ^= s >> 17, s ^= s << 5;
    return static_cast<float>(s >> 8) / 16777216.0f;
}

void WaterRenderer::spray(double x, double y, const float v[3], int count, float size)
{
    if (!ready()) return;
    for (int k = 0; k < count && m_drops.size() < k_max_drops; ++k) {
        Drop d;
        const float a = 6.2831853f * unit(m_rng), out = 0.4f + unit(m_rng), up = 0.5f + unit(m_rng);
        d.v[0] = v[0] + v[2] * 0.35f * out * std::cos(a);
        d.v[1] = v[1] + v[2] * 0.35f * out * std::sin(a);
        d.v[2] = v[2] * up;
        d.x = x + size * 2.0f * out * std::cos(a);
        d.y = y + size * 2.0f * out * std::sin(a);
        d.z = m_grid->level;
        d.size = size * (0.5f + unit(m_rng));
        d.life = 0.35f + 0.22f * d.v[2];
        d.age  = 0;
        d.seed = unit(m_rng);
        m_drops.push_back(d);
    }
}

void WaterRenderer::splash(double x, double y, float speed, float radius)
{
    if (!ready() || speed < 0.4f) return;
    wake.strike(x, y, radius, std::min(0.05f + 0.035f * speed, 0.5f) * std::min(1.0f, 0.4f + 2.0f * radius));
    const float v[3] = {0, 0, std::min(0.8f + 0.42f * speed, 9.0f) * (0.6f + std::min(radius, 0.4f))};
    spray(x, y, v, static_cast<int>(std::min(6.0f + 220.0f * radius * std::min(speed, 14.0f) * 0.12f, 220.0f)),
          0.03f + 0.16f * radius);
}

void WaterRenderer::update(double dt, const CameraPos& cam)
{
    if (!ready()) return;
    // The current piles up against the piers near by and leaves a trail of foam behind them.
    m_ran += dt;
    constexpr double k_near = 24.0;
    if (cam.alt < k_stir_height)
        for (auto p = std::lower_bound(m_piers.begin(), m_piers.end(), cam.y - k_near, [](const Pier& a, double y) { return a.y < y; });
             p != m_piers.end() && p->y < cam.y + k_near; ++p) {
            if (std::fabs(world::wrap_dx(p->x - cam.x)) > k_near) continue;
            const float  ux = p->flow[0] / p->speed, uy = p->flow[1] / p->speed, r = p->along, side_r = p->across;
            const uint32_t id = 1000000u + static_cast<uint32_t>(p - m_piers.begin());
            const double bob = std::sin(m_ran * 5.1 + id) + 0.6 * std::sin(m_ran * 3.3 + 2.0 * id);
            wake.body(id, p->x - ux * r, p->y - uy * r, 0.6f * side_r, static_cast<float>(0.06 * p->speed * bob));
            for (const float side : {-0.95f, 0.95f})
                wake.foam(p->x + ux * 0.9f * r - uy * side * side_r, p->y + uy * 0.9f * r + ux * side * side_r, 0.35f,
                          std::min(1.25f * p->speed, 0.75f) * static_cast<float>(0.75 + 0.25 * std::sin(m_ran * 1.3 + id + side)));
        }
    if (cam.alt < k_stir_height) wake.step(dt, cam.x, cam.y, *m_grid);
    else                         wake.reset();
    const float t = static_cast<float>(std::min(dt, 0.1));
    for (size_t k = 0; k < m_drops.size();) {
        Drop& d = m_drops[k];
        d.age += t;
        d.v[2] -= 9.8f * t;
        for (float& c : d.v) c *= 1.0f - 0.7f * t;
        d.x = world::wrap_x(d.x + d.v[0] * t);
        d.y += d.v[1] * t;
        d.z += d.v[2] * t;
        if (d.age > d.life || d.z < m_grid->level - 0.05f) {
            if (d.size > 0.05f && d.age > 0.1f) wake.foam(d.x, d.y, 0.3f, 0.35f);
            d = m_drops.back();
            m_drops.pop_back();
        } else {
            ++k;
        }
    }
}

void WaterRenderer::submit_drops(bgfx::ViewId view, WorldRenderer& world, const CameraPos& cam, bool reversed_z)
{
    if (m_drops.empty() || !ready() || !enabled) return;
    constexpr uint16_t stride = 32;
    const uint32_t     n      = static_cast<uint32_t>(m_drops.size());
    if (bgfx::getAvailInstanceDataBuffer(n, stride) < n) return;
    bgfx::InstanceDataBuffer idb;
    bgfx::allocInstanceDataBuffer(&idb, n, stride);
    float* out = reinterpret_cast<float*>(idb.data);
    for (const Drop& d : m_drops) {
        const float q = d.age / d.life;
        out[0] = static_cast<float>(world::wrap_dx(d.x - cam.x));
        out[1] = static_cast<float>(d.y - cam.y);
        out[2] = d.z;
        out[3] = d.size * (1.0f + 1.6f * q);         // a burst comes apart as it flies
        out[4] = d.v[0] * 0.18f;
        out[5] = d.v[2] * 0.18f;
        out[6] = 0.75f * std::min(1.0f, 8.0f * q) * (1.0f - q);
        out[7] = d.seed;
        out += 8;
    }
    world.bind_ground(cam);
    bgfx::setVertexBuffer(0, m_quad);
    bgfx::setInstanceDataBuffer(&idb);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_MSAA | BGFX_STATE_PT_TRISTRIP
                   | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA)
                   | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS));
    bgfx::submit(view, m_spray);
}

} // namespace render
