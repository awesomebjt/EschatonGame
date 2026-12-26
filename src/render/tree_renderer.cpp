#include "render/tree_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "render/culling.h"
#include "render/shader.h"
#include "world/wrap.h"

namespace render {

namespace {

bgfx::VertexLayout tree_layout()   // world::Vertex, as the terrain
{
    bgfx::VertexLayout l;
    l.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal,   3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0,   4, bgfx::AttribType::Uint8, true)
        .end();
    return l;
}

template <typename T>
const bgfx::Memory* copy_vector(const std::vector<T>& v)
{
    return bgfx::copy(v.data(), static_cast<uint32_t>(v.size() * sizeof(T)));
}

template <typename H>
void destroy_handle(H& h)
{
    if (bgfx::isValid(h)) bgfx::destroy(h);
    h = BGFX_INVALID_HANDLE;
}

// fs_tree's bark styles, by species name; anything else is furrowed bark.
float bark_style(const std::string& name)
{
    if (name == "birch")     return 1;
    if (name == "cherry")    return 2;
    if (name == "red_maple") return 3;
    return 0;
}

// Whole-floor shade, a few metres a texel, for beyond the window: each crown's area
// times its shade deposited bilinearly at the trunk, spread over a crown's width,
// and taken as optical depth so overlapping crowns saturate rather than add past 1.
constexpr int   k_far_w   = 3138;   // ~8 m a texel around (25,100 m)
constexpr int   k_far_h   = 4000;   // 8 m along (32,000 m)
constexpr float k_far_max = 0.92f;  // the densest forest still lets a little through
constexpr float k_far_ground = 64.0f;   // m at G = 1: the ground under the trees (k_far_ground in tree_shadow.sh)

// Chunk bounding sphere: half the chunk's diagonal plus crowns overhanging its edges
// and the trees' height, centred a few metres up.
constexpr float k_chunk_radius = 385.0f;
constexpr float k_chunk_mid    = 8.0f;

// What a bridge's deck stops of the column's light. More than any crown, which is how
// tree_shadow.sh tells them apart; the rest reaches in from the sides, over the water.
constexpr float k_deck_shade = 0.97f;
// Its shade fades over a texel or so, inside the deck so that the pillars' outer faces are
// lit and don't look rounded. Then comes a rim of no shade still at the deck's altitude:
// where the window has nothing, its altitude is the highest there is, and filtered into
// a shaded texel that would put the road itself in the shade.
constexpr float k_deck_edge = 1.2f;    // m
constexpr float k_deck_rim  = 1.6f;    // m

} // namespace

bool TreeRenderer::create(const world::Manifest& m, world::TreeSet trees, const world::TreeModels& models)
{
    m_radius  = m.radius;
    m_map_w   = m.map_w;
    m_map_h   = m.map_h;
    m_chunk_x = m.chunk_x;
    m_chunk_y = m.chunk_y;
    m_columns = m.columns;
    m_stats   = {};
    if (trees.empty()) return false;
    const size_t S = trees.species_count();
    if (models.species.size() != S) {
        std::fprintf(stderr, "trees: %zu models for %zu species\n", models.species.size(), S);
        return false;
    }

    m_prog        = load_program("vs_tree.sc", "fs_tree.sc");
    m_shadow_prog = load_program("vs_tree_shadow.sc", "fs_tree_shadow.sc");
    m_cover_prog  = load_program("vs_shade_cover.sc", "fs_shade_cover.sc");
    m_lamp_prog   = load_program("vs_lamp_pool.sc", "fs_lamp_pool.sc");
    if (!bgfx::isValid(m_prog) || !bgfx::isValid(m_shadow_prog) || !bgfx::isValid(m_cover_prog)) {
        std::fprintf(stderr, "trees: shaders missing; no trees drawn\n");
        destroy();
        return false;
    }
    u_cylinder     = bgfx::createUniform("u_cylinder",    bgfx::UniformType::Vec4);
    u_cam_chunk    = bgfx::createUniform("u_camChunk",    bgfx::UniformType::Vec4);
    u_grid         = bgfx::createUniform("u_grid",        bgfx::UniformType::Vec4);
    u_fog          = bgfx::createUniform("u_fog",         bgfx::UniformType::Vec4, 2);
    u_fog_color    = bgfx::createUniform("u_fogColor",    bgfx::UniformType::Vec4);
    u_shadow_uv    = bgfx::createUniform("u_shadowUv",    bgfx::UniformType::Vec4);
    u_cloud_shadow = bgfx::createUniform("u_cloudShadow", bgfx::UniformType::Vec4);
    s_cloud_shadow = bgfx::createUniform("s_cloudShadow", bgfx::UniformType::Sampler);
    u_light_color  = bgfx::createUniform("u_lightColor",  bgfx::UniformType::Vec4);
    u_tree         = bgfx::createUniform("u_tree",        bgfx::UniformType::Vec4);
    u_tree_window  = bgfx::createUniform("u_treeWindow",  bgfx::UniformType::Vec4);
    u_tree_opacity = bgfx::createUniform("u_treeOpacity", bgfx::UniformType::Vec4);
    m_shadow_uniforms.create();
    const uint8_t zero = 0;
    m_no_cloud = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::R8, 0, bgfx::copy(&zero, 1));

    const bgfx::VertexLayout layout = tree_layout();
    m_species.resize(S);
    for (size_t s = 0; s < S; ++s) {
        Species&                sp = m_species[s];
        const world::TreeModel& tm = models.species[s];
        for (int l = 0; l < world::k_tree_lods; ++l) {
            const world::TreeMesh& src = tm.lods[static_cast<size_t>(l)];
            Mesh& mesh     = sp.lods[static_cast<size_t>(l)];
            mesh.vb        = bgfx::createVertexBuffer(copy_vector(src.vertices), layout);
            mesh.ib        = bgfx::createIndexBuffer(copy_vector(src.indices), BGFX_BUFFER_INDEX32);
            mesh.triangles = static_cast<uint32_t>(src.indices.size() / 3);
        }
        sp.bark   = bark_style(trees.species[s].name);
        sp.shade  = trees.species[s].shadow;
        sp.mid    = 0.5f * tm.height;
        sp.radius = std::sqrt(tm.crown_radius * tm.crown_radius + sp.mid * sp.mid) + 0.5f;
        sp.crown  = tm.crown_radius;
    }
    m_bands = models.lod_bands;
    m_trees = std::move(trees);
    m_stats.trees = m_trees.instances.size();
    m_bucket.assign(S, {});

    m_chunks.clear();
    for (int j = 0; j < m_trees.rows; ++j)
        for (int i = 0; i < m_trees.columns; ++i)
            if (m_trees.end(i, j, S - 1) > m_trees.first(i, j, 0))
                m_chunks.push_back({i, j, (i + 0.5) * m_chunk_x, (j + 0.5) * m_chunk_y});

    for (bgfx::FrameBufferHandle& fb : m_window_fb)
        fb = bgfx::createFrameBuffer(k_window_res, k_window_res, bgfx::TextureFormat::RGBA8,
                                     BGFX_TEXTURE_RT | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP);
    m_window_list.assign(S, {});
    m_window_done.assign(S, {});
    m_have_window = m_pending = m_swap_next = false;

    // The far map waits for the lamps (main.cpp loads them after the trees): update_shadow builds it.
    m_binding               = {};
    m_binding.near_extent   = k_window_extent;
    m_binding.fade_end      = k_fade_end;
    m_binding.fade_start    = k_fade_start;
    m_binding.altitude_unit = k_altitude_unit;
    m_binding.strength      = shadow_strength;
    return true;
}

void TreeRenderer::build_far_shadow()
{
    // R: crown optical depth. G: the height of the ground under them (the hills), the
    // trees' feet averaged by how much shade each gives, so the shade knows which
    // fragments are near the ground there.
    std::vector<float> depth(static_cast<size_t>(k_far_w) * k_far_h, 0.0f);
    std::vector<float> foot(depth.size(), 0.0f);
    const double tx = m_map_w / k_far_w, ty = m_map_h / k_far_h;
    const double texel_area = tx * ty;
    for (const Chunk& c : m_chunks) {
        for (size_t s = 0; s < m_species.size(); ++s) {
            // Optical depth of a crown over its own area, as a share of a texel.
            const double tau  = -std::log(1.0 - 0.98 * m_species[s].shade);
            const double area = 3.14159265 * m_species[s].crown * m_species[s].crown / texel_area;
            for (uint32_t k = m_trees.first(c.i, c.j, s); k < m_trees.end(c.i, c.j, s); ++k) {
                const world::TreeInstance& t = m_trees.instances[k];
                const double u = (c.cx + t.x) / tx - 0.5, v = (c.cy + t.y) / ty - 0.5;
                const double u0 = std::floor(u), v0 = std::floor(v);
                const double fu = u - u0, fv = v - v0;
                const double amount = tau * area * t.scale * t.scale;
                const int    iu = static_cast<int>(u0), iv = static_cast<int>(v0);
                for (int b = 0; b < 2; ++b) {
                    const int row = iv + b;
                    if (row < 0 || row >= k_far_h) continue;
                    const double wv = b ? fv : 1 - fv;
                    for (int a = 0; a < 2; ++a) {
                        const int    col = ((iu + a) % k_far_w + k_far_w) % k_far_w;
                        const size_t at  = static_cast<size_t>(row) * k_far_w + col;
                        const float  w   = static_cast<float>(amount * wv * (a ? fu : 1 - fu));
                        depth[at] += w;
                        foot[at]  += w * t.z;
                    }
                }
            }
        }
    }
    // Spread over a crown's width: two passes of a [1 2 1] / 4 blur, x wrapping.
    std::vector<float> tmp(depth.size());
    for (std::vector<float>* field : {&depth, &foot}) {
        std::vector<float>& f = *field;
        for (int pass = 0; pass < 2; ++pass) {
            for (int y = 0; y < k_far_h; ++y) {
                const float* r = &f[static_cast<size_t>(y) * k_far_w];
                float*       o = &tmp[static_cast<size_t>(y) * k_far_w];
                for (int x = 0; x < k_far_w; ++x)
                    o[x] = 0.25f * (r[(x + k_far_w - 1) % k_far_w] + 2 * r[x] + r[(x + 1) % k_far_w]);
            }
            for (int y = 0; y < k_far_h; ++y) {
                const float* up = &tmp[static_cast<size_t>(std::max(y - 1, 0)) * k_far_w];
                const float* r  = &tmp[static_cast<size_t>(y) * k_far_w];
                const float* dn = &tmp[static_cast<size_t>(std::min(y + 1, k_far_h - 1)) * k_far_w];
                float*       o  = &f[static_cast<size_t>(y) * k_far_w];
                for (int x = 0; x < k_far_w; ++x) o[x] = 0.25f * (up[x] + 2 * r[x] + dn[x]);
            }
        }
    }
    // B: the lamps' light, each pool's whole light ((1 - (d/r)^2)^2 over its disc, a third of the disc's
    // area) deposited bilinearly at the lamp and spread by one blur, as the average over a texel.
    std::vector<float> lit(depth.size(), 0.0f);
    for (const LampPool& l : lamps) {
        const double u = world::wrap_x(l.x) / tx - 0.5, v = l.y / ty - 0.5;
        const double u0 = std::floor(u), v0 = std::floor(v);
        const double fu = u - u0, fv = v - v0;
        const double amount = l.power * 3.14159265 * l.reach * l.reach / 3.0 / texel_area;
        const int    iu = static_cast<int>(u0), iv = static_cast<int>(v0);
        for (int b = 0; b < 2; ++b) {
            const int row = iv + b;
            if (row < 0 || row >= k_far_h) continue;
            for (int a = 0; a < 2; ++a) {
                const int col = ((iu + a) % k_far_w + k_far_w) % k_far_w;
                lit[static_cast<size_t>(row) * k_far_w + col] +=
                    static_cast<float>(amount * (b ? fv : 1 - fv) * (a ? fu : 1 - fu));
            }
        }
    }
    if (!lamps.empty()) {
        for (int y = 0; y < k_far_h; ++y) {
            const float* r = &lit[static_cast<size_t>(y) * k_far_w];
            float*       o = &tmp[static_cast<size_t>(y) * k_far_w];
            for (int x = 0; x < k_far_w; ++x)
                o[x] = 0.25f * (r[(x + k_far_w - 1) % k_far_w] + 2 * r[x] + r[(x + 1) % k_far_w]);
        }
        for (int y = 0; y < k_far_h; ++y) {
            const float* up = &tmp[static_cast<size_t>(std::max(y - 1, 0)) * k_far_w];
            const float* r  = &tmp[static_cast<size_t>(y) * k_far_w];
            const float* dn = &tmp[static_cast<size_t>(std::min(y + 1, k_far_h - 1)) * k_far_w];
            float*       o  = &lit[static_cast<size_t>(y) * k_far_w];
            for (int x = 0; x < k_far_w; ++x) o[x] = 0.25f * (up[x] + 2 * r[x] + dn[x]);
        }
    }
    const bgfx::Memory* mem = bgfx::alloc(static_cast<uint32_t>(4 * depth.size()));
    for (size_t k = 0; k < depth.size(); ++k) {
        const float ground = depth[k] > 1e-6f ? foot[k] / depth[k] : 0.0f;
        mem->data[4 * k]     = static_cast<uint8_t>(std::lround(255.0f * k_far_max * (1.0f - std::exp(-depth[k]))));
        mem->data[4 * k + 1] = static_cast<uint8_t>(std::lround(255.0f * std::clamp(ground / k_far_ground, 0.0f, 1.0f)));
        mem->data[4 * k + 2] = static_cast<uint8_t>(std::lround(255.0f * std::clamp(lit[k], 0.0f, 1.0f)));
        mem->data[4 * k + 3] = 0;
    }
    m_far_shadow = bgfx::createTexture2D(k_far_w, k_far_h, false, 1, bgfx::TextureFormat::RGBA8,
                                         BGFX_SAMPLER_V_CLAMP, mem);
    m_binding.far_texture = m_far_shadow;
}

void TreeRenderer::draw_lamps(bgfx::ViewId view)
{
    struct PoolVertex { float x, y, top, u, v, power, pad; };
    bgfx::VertexLayout layout;
    layout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0,   4, bgfx::AttribType::Float)
        .end();
    std::vector<PoolVertex> v;
    const double half = 0.5 * k_window_extent;
    // By y, so that a window looks at a sixteenth of the 386,000.
    if (m_lamps_sorted != lamps.size()) {
        std::sort(lamps.begin(), lamps.end(), [](const LampPool& a, const LampPool& b) { return a.y < b.y; });
        m_lamps_sorted = lamps.size();
    }
    constexpr double k_reach = 64.0;    // no lamp's light falls wider
    const auto first = std::lower_bound(lamps.begin(), lamps.end(), m_pending_y - half - k_reach,
                                        [](const LampPool& l, double y) { return l.y < y; });
    for (auto it = first; it != lamps.end() && it->y < m_pending_y + half + k_reach; ++it) {
        const LampPool& l = *it;
        const double dx = world::wrap_dx(l.x - m_pending_x), dy = l.y - m_pending_y;
        if (std::fabs(dx) > half + l.reach || std::fabs(dy) > half + l.reach) continue;
        const float x = static_cast<float>(dx), y = static_cast<float>(dy), r = l.reach;
        const float top = l.top / k_altitude_unit;
        const PoolVertex q[4] = {{x - r, y - r, top, -1, -1, l.power, 0}, {x + r, y - r, top, 1, -1, l.power, 0},
                                 {x + r, y + r, top, 1, 1, l.power, 0},   {x - r, y + r, top, -1, 1, l.power, 0}};
        for (int k : {0, 1, 2, 0, 2, 3}) v.push_back(q[k]);
    }
    const uint32_t n = static_cast<uint32_t>(v.size());
    if (n == 0 || !bgfx::isValid(m_lamp_prog) || bgfx::getAvailTransientVertexBuffer(n, layout) < n) return;
    bgfx::TransientVertexBuffer tvb;
    bgfx::allocTransientVertexBuffer(&tvb, n, layout);
    std::memcpy(tvb.data, v.data(), v.size() * sizeof(PoolVertex));
    const float window[4] = {static_cast<float>(2.0 / k_window_extent),
                             bgfx::getCaps()->originBottomLeft ? 1.0f : -1.0f, 1.0f / k_altitude_unit, 0};
    bgfx::setUniform(u_tree_window, window);
    bgfx::setVertexBuffer(0, &tvb);
    // The brighter of overlapping pools, and the higher of their lamps.
    bgfx::setState(BGFX_STATE_WRITE_G | BGFX_STATE_WRITE_B
                   | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_ONE)
                   | BGFX_STATE_BLEND_EQUATION(BGFX_STATE_BLEND_EQUATION_MAX));
    bgfx::submit(view, m_lamp_prog);
}

void TreeRenderer::destroy()
{
    for (Species& sp : m_species)
        for (Mesh& mesh : sp.lods) {
            destroy_handle(mesh.vb);
            destroy_handle(mesh.ib);
        }
    m_species.clear();
    for (bgfx::FrameBufferHandle& fb : m_window_fb) destroy_handle(fb);
    destroy_handle(m_far_shadow);
    destroy_handle(m_prog);
    destroy_handle(m_shadow_prog);
    destroy_handle(m_mirror_prog);
    destroy_handle(u_mirror);
    destroy_handle(m_cover_prog);
    destroy_handle(m_lamp_prog);
    for (bgfx::UniformHandle* h : {&u_cylinder, &u_cam_chunk, &u_grid, &u_fog, &u_fog_color, &u_shadow_uv,
                                   &u_cloud_shadow, &s_cloud_shadow, &u_light_color, &u_tree, &u_tree_window,
                                   &u_tree_opacity})
        destroy_handle(*h);
    destroy_handle(m_no_cloud);
    m_shadow_uniforms.destroy();
    m_trees = {};
    m_chunks.clear();
    m_bucket.clear();
    m_window_list.clear();
    m_window_done.clear();
    m_binding = {};
    m_have_window = m_pending = m_swap_next = false;
}

uint32_t TreeRenderer::draw(bgfx::ViewId view, bgfx::ProgramHandle prog, const Mesh& mesh, const Bucket& list,
                            size_t first, size_t count, uint64_t state)
{
    constexpr uint16_t stride = sizeof(world::TreeInstance);
    const uint32_t want  = static_cast<uint32_t>(count);
    const uint32_t avail = bgfx::getAvailInstanceDataBuffer(want, stride);
    if (avail == 0) return 0;
    bgfx::InstanceDataBuffer idb;
    bgfx::allocInstanceDataBuffer(&idb, avail, stride);
    std::memcpy(idb.data, list.data() + first, static_cast<size_t>(avail) * stride);
    bgfx::setVertexBuffer(0, mesh.vb);
    bgfx::setIndexBuffer(mesh.ib);
    bgfx::setInstanceDataBuffer(&idb);
    bgfx::setState(state);
    bgfx::submit(view, prog);
    return avail;
}

void TreeRenderer::draw_covers(bgfx::ViewId view, uint64_t state, const float window[4])
{
    struct CoverVertex { float x, y, z, shade; };
    bgfx::VertexLayout layout;
    layout.begin()
        .add(bgfx::Attrib::Position,  3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 1, bgfx::AttribType::Float)
        .end();

    std::vector<CoverVertex> v;
    const double half = 0.5 * k_window_extent;
    for (const ShadeCover& c : covers) {
        const double dx = world::wrap_dx(c.x - m_pending_x), dy = c.y - m_pending_y;
        const float  len = std::hypot(c.ax, c.ay);
        if (len <= 0 || std::fabs(dx) > half + len + c.half_width || std::fabs(dy) > half + len + c.half_width)
            continue;
        // A full shade inside a rim fading to none; where two lengths of a deck meet, the
        // darker of each one's shade and the other's rim is kept.
        const float tx = c.ax / len, ty = c.ay / len;
        const float w = c.half_width, ends = len + k_deck_edge;
        const float across[6] = {-w - k_deck_rim, -w, -w + k_deck_edge, w - k_deck_edge, w, w + k_deck_rim};
        const float along[6]  = {-ends - k_deck_rim, -ends, -len, len, ends, ends + k_deck_rim};
        auto at = [&](int i, int k) {
            const bool inside = (i == 2 || i == 3) && (k == 2 || k == 3);
            return CoverVertex{static_cast<float>(dx) + along[i] * tx - across[k] * ty,
                               static_cast<float>(dy) + along[i] * ty + across[k] * tx, i < 3 ? c.z0 : c.z1,
                               inside ? k_deck_shade : 0.0f};
        };
        for (int i = 0; i < 5; ++i)
            for (int k = 0; k < 5; ++k)
                for (const CoverVertex& p : {at(i, k), at(i + 1, k), at(i + 1, k + 1), at(i, k), at(i + 1, k + 1),
                                             at(i, k + 1)})
                    v.push_back(p);
    }
    const uint32_t n = static_cast<uint32_t>(v.size());
    if (n == 0 || bgfx::getAvailTransientVertexBuffer(n, layout) < n) return;
    bgfx::TransientVertexBuffer tvb;
    bgfx::allocTransientVertexBuffer(&tvb, n, layout);
    std::memcpy(tvb.data, v.data(), v.size() * sizeof(CoverVertex));
    // Only once it is certain to submit: a uniform left set for a draw that never comes is set
    // again by the next one, and bgfx's debug check for that takes ~0.6 s to report.
    bgfx::setUniform(u_tree_window, window);
    bgfx::setVertexBuffer(0, &tvb);
    bgfx::setState(state);
    bgfx::submit(view, m_cover_prog);
}

void TreeRenderer::update_shadow(bgfx::ViewId view, const CameraPos& cam_in)
{
    if (!ready()) return;
    if (!bgfx::isValid(m_far_shadow)) build_far_shadow();
    m_binding.strength = shadow_strength;
    if (m_swap_next) {
        m_front = 1 - m_front;
        m_binding.near_texture = bgfx::getTexture(m_window_fb[m_front]);
        m_binding.near_x = m_pending_x;
        m_binding.near_y = m_pending_y;
        m_have_window = true;
        m_swap_next   = false;
    }
    const double cx = world::wrap_x(cam_in.x);
    const double moved = std::hypot(world::wrap_dx(cx - m_binding.near_x), cam_in.y - m_binding.near_y);
    // Only as far as the window reaches from here, should the camera have outrun it.
    const float reach_left = static_cast<float>(0.5 * k_window_extent - moved) - 8.0f;
    m_binding.fade_end   = reach_left > 100.0f ? std::min(reach_left, k_fade_end) : 0.0f;
    m_binding.fade_start = k_fade_start * m_binding.fade_end / k_fade_end;
    if (!m_pending) {
        if (m_have_window && moved < k_window_move) return;
        // High over the floor the far map is as fine as the eye, and near the axis a step (or a drum's turn)
        // sweeps the camera over kilometres of floor.
        if (m_have_window && cam_in.alt > k_window_ceiling) return;

        // Gather every tree whose crown reaches into the window around the camera
        // (snapped, so the texel grid holds still from one window to the next).
        m_pending_x = world::wrap_x(std::round(cx / 64.0) * 64.0);
        m_pending_y = std::round(cam_in.y / 64.0) * 64.0;
        const double half = 0.5 * k_window_extent;
        for (auto& per : m_window_list)
            for (Bucket& b : per) b.clear();
        for (auto& d : m_window_done) d = {0, 0};
        for (const Chunk& c : m_chunks) {
            const double dx = world::wrap_dx(c.cx - m_pending_x), dy = c.cy - m_pending_y;
            if (std::fabs(dx) > half + 0.5 * m_chunk_x + 20 || std::fabs(dy) > half + 0.5 * m_chunk_y + 20)
                continue;
            for (size_t s = 0; s < m_species.size(); ++s) {
                const double reach = m_species[s].crown * 1.3 + 1.0;
                for (uint32_t k = m_trees.first(c.i, c.j, s); k < m_trees.end(c.i, c.j, s); ++k) {
                    const world::TreeInstance& t = m_trees.instances[k];
                    const double x = dx + t.x, y = dy + t.y;
                    if (std::fabs(x) > half + reach || std::fabs(y) > half + reach) continue;
                    const bool detail = x * x + y * y < k_window_detail * k_window_detail;
                    m_window_list[s][detail ? 0 : 1].push_back(t);
                }
            }
        }
        m_pending     = true;
        m_first_slice = true;
        if (m_have_window) return;      // the drawing starts with the next frame
    }

    // Draw the next slice into the back window.
    const int back = 1 - m_front;
    bgfx::setViewFrameBuffer(view, m_window_fb[back]);
    bgfx::setViewRect(view, 0, 0, k_window_res, k_window_res);
    // r: no shade, a: no crown below k_altitude_unit.
    bgfx::setViewClear(view, m_first_slice ? BGFX_CLEAR_COLOR : BGFX_CLEAR_NONE, 0x000000ff, 1.0f, 0);
    bgfx::touch(view);
    const bool first_slice = m_first_slice;
    m_first_slice = false;

    float cam_chunk[4];
    chunk_uniform(m_pending_x, m_pending_y, m_chunk_x, m_chunk_y, cam_chunk);
    const float grid[4]   = {static_cast<float>(m_chunk_x), static_cast<float>(m_chunk_y),
                             static_cast<float>(m_columns), 0};
    const float window[4] = {static_cast<float>(2.0 / k_window_extent),
                             bgfx::getCaps()->originBottomLeft ? 1.0f : -1.0f, 1.0f / k_altitude_unit, 0};
    const uint64_t state = BGFX_STATE_WRITE_R | BGFX_STATE_WRITE_A
                         | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_ONE)
                         | BGFX_STATE_BLEND_EQUATION_SEPARATE(BGFX_STATE_BLEND_EQUATION_MAX,
                                                              BGFX_STATE_BLEND_EQUATION_MIN);
    if (first_slice) {
        draw_covers(view, state, window);
        draw_lamps(view);
    }
    size_t budget = std::max<uint32_t>(shadow_slice, 1000);
    bool   done   = true;
    for (size_t s = 0; s < m_species.size(); ++s) {
        for (size_t part = 0; part < 2; ++part) {
            const Bucket& list = m_window_list[s][part];
            size_t&       at   = m_window_done[s][part];
            if (budget && at < list.size()) {
                const size_t n = std::min(budget, list.size() - at);
                const float  opacity[4] = {m_species[s].shade, 0, 0, 0};
                bgfx::setUniform(u_cam_chunk, cam_chunk);
                bgfx::setUniform(u_grid, grid);
                bgfx::setUniform(u_tree_window, window);
                bgfx::setUniform(u_tree_opacity, opacity);
                // Whatever the transient pool can't take this frame goes next frame.
                const uint32_t drawn = draw(view, m_shadow_prog, m_species[s].lods[part ? 3 : 2], list, at, n, state);
                at     += drawn;
                budget -= n;
            }
            if (at < list.size()) done = false;
        }
    }
    if (done) {
        m_pending   = false;
        m_swap_next = true;
    }
}

void TreeRenderer::submit(bgfx::ViewId view, const CameraPos& cam_in, const float view_proj[16], bool reversed_z,
                          const FogParams& fog, const LightParams& light, const CloudShadowBinding& cloud,
                          const Mirrored* mirrored)
{
    if (mirrored && ready() && !bgfx::isValid(m_mirror_prog)) {
        m_mirror_prog = load_program("vs_tree_mirror.sc", "fs_tree.sc");
        u_mirror      = bgfx::createUniform("u_mirror", bgfx::UniformType::Vec4);
        if (!bgfx::isValid(m_mirror_prog)) return;
    }
    // Where something at altitude z is seen.
    const auto seen = [&](double z) { return mirrored ? 2.0 * mirrored->level - z : z; };
    m_stats.chunks_drawn = 0;
    m_stats.drawn        = {};
    m_stats.triangles    = 0;
    m_stats.draws        = 0;
    m_stats.dropped      = 0;
    if (!enabled || !ready()) return;

    CameraPos cam = cam_in;
    cam.x = world::wrap_x(cam.x);
    float planes[4][4];
    frustum_planes(view_proj, planes);

    for (auto& per : m_bucket)
        for (Bucket& b : per) b.clear();

    const float band2[3]   = {m_bands[0] * m_bands[0], m_bands[1] * m_bands[1], m_bands[2] * m_bands[2]};
    const float near_reach = m_bands[2] / 0.875f + 5.0f;
    for (const Chunk& c : m_chunks) {
        const double dx = world::wrap_dx(c.cx - cam.x), dy = c.cy - cam.y;
        float centre[3];
        cyl_position(m_radius, cam.alt, dx, dy, seen(k_chunk_mid), centre);
        const float dist = std::sqrt(centre[0] * centre[0] + centre[1] * centre[1] + centre[2] * centre[2]);
        if (!sphere_visible(planes, centre, k_chunk_radius)) continue;
        if (mirrored && dist > mirrored->reach + k_chunk_radius) continue;
        ++m_stats.chunks_drawn;
        const float dmin = std::max(dist - k_chunk_radius, 0.0f);

        if (dmin < near_reach) {
            // Near: each tree gets its own LOD and its own cull.
            for (size_t s = 0; s < m_species.size(); ++s) {
                const Species& sp = m_species[s];
                for (uint32_t k = m_trees.first(c.i, c.j, s); k < m_trees.end(c.i, c.j, s); ++k) {
                    const world::TreeInstance& t = m_trees.instances[k];
                    float p[3];
                    cyl_position(m_radius, cam.alt, dx + t.x, dy + t.y, seen(t.z + sp.mid * t.scale), p);
                    if (!sphere_visible(planes, p, sp.radius * t.scale)) continue;
                    // Each at a distance of its own, up to an eighth nearer or farther, or a whole ring of them would
                    // change at once as one walks.
                    const uint32_t h   = k * 0x9E3779B1u;
                    const float    own = 0.875f + 0.25f * static_cast<float>(h >> 16) / 65535.0f;
                    const float    d2  = (p[0] * p[0] + p[1] * p[1] + p[2] * p[2]) * own * own;
                    const int   lod = mirrored ? (d2 < band2[2] ? 2 : 3) : d2 < band2[0] ? 0 : d2 < band2[1] ? 1 : d2 < band2[2] ? 2 : 3;
                    m_bucket[s][static_cast<size_t>(lod)].push_back(t);
                }
            }
            continue;
        }

        // Far: LOD3, and past thin_distance only the first share of each species'
        // (shuffled) list, crowns spread to cover the ground of the rest.
        const float keep = dmin > thin_distance ? (thin_distance / dmin) * (thin_distance / dmin) : 1.0f;
        for (size_t s = 0; s < m_species.size(); ++s) {
            const uint32_t first = m_trees.first(c.i, c.j, s), count = m_trees.count(c.i, c.j, s);
            if (!count) continue;
            const uint32_t n = std::min(count, std::max<uint32_t>(1, static_cast<uint32_t>(std::ceil(count * keep))));
            const float spread = std::min(max_spread, std::sqrt(static_cast<float>(count) / static_cast<float>(n)));
            Bucket& b = m_bucket[s][3];
            const size_t base = b.size();
            b.insert(b.end(), m_trees.instances.begin() + first, m_trees.instances.begin() + first + n);
            if (spread > 1.0f)
                for (size_t k = base; k < b.size(); ++k) b[k].spread = spread;
        }
    }

    // -- Submit: one draw per (species, LOD) ---------------------------------
    const float cylinder[4] = {static_cast<float>(m_radius), static_cast<float>(cam.alt), 0, 0};
    float fog_u[8];
    haze_uniform(fog, light, m_radius, fog_u);
    float fog_color[4], light_color[4];
    haze_color(fog, light, fog_color);
    light.color(light_color);
    const bool   has_cloud = bgfx::isValid(cloud.texture) && cloud.strength > 0;
    const double su = (cam.x - cloud.offset_x) / m_map_w;
    const double sv = (cam.y - cloud.offset_y) / m_map_h;
    const float shadow_uv[4] = {static_cast<float>(su - std::floor(su)), static_cast<float>(sv - std::floor(sv)),
                                static_cast<float>(1.0 / m_map_w), static_cast<float>(1.0 / m_map_h)};
    const float cloud_k[4]   = {has_cloud ? cloud.strength : 0.0f, static_cast<float>(cam.y),
                                static_cast<float>(m_map_h), 0};
    float cam_chunk[4];
    chunk_uniform(cam.x, cam.y, m_chunk_x, m_chunk_y, cam_chunk);
    const float grid[4] = {static_cast<float>(m_chunk_x), static_cast<float>(m_chunk_y),
                           static_cast<float>(m_columns), 0};
    const uint64_t state = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_MSAA
                         | (mirrored ? BGFX_STATE_CULL_CCW : BGFX_STATE_CULL_CW)
                         | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS);

    for (size_t s = 0; s < m_species.size(); ++s) {
        for (size_t l = 0; l < world::k_tree_lods; ++l) {
            const Bucket& list = m_bucket[s][l];
            if (list.empty()) continue;
            const float tree[4] = {m_species[s].bark, l < 2 ? 1.0f : 0.0f, 0, 0};
            bgfx::setUniform(u_cylinder, cylinder);
            bgfx::setUniform(u_fog, fog_u, 2);
            bgfx::setUniform(u_fog_color, fog_color);
            bgfx::setUniform(u_light_color, light_color);
            bgfx::setUniform(u_shadow_uv, shadow_uv);
            bgfx::setUniform(u_cloud_shadow, cloud_k);
            bgfx::setTexture(0, s_cloud_shadow, has_cloud ? cloud.texture : m_no_cloud);
            m_shadow_uniforms.bind(m_binding, cam, shadow_uv, m_map_w, m_map_h);
            bgfx::setUniform(u_cam_chunk, cam_chunk);
            bgfx::setUniform(u_grid, grid);
            bgfx::setUniform(u_tree, tree);
            if (mirrored) {
                const float mirror[4] = {mirrored->level, 0, 0, 0};
                bgfx::setUniform(u_mirror, mirror);
            }
            const uint32_t drawn = draw(view, mirrored ? m_mirror_prog : m_prog, m_species[s].lods[l], list, 0, list.size(), state);
            m_stats.drawn[l]  += drawn;
            m_stats.dropped   += static_cast<uint32_t>(list.size()) - drawn;
            m_stats.triangles += static_cast<uint64_t>(m_species[s].lods[l].triangles) * drawn;
            if (drawn) ++m_stats.draws;
        }
    }
}

} // namespace render
