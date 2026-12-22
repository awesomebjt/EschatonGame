#include "render/bridge_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "render/culling.h"
#include "render/shader.h"
#include "world/wrap.h"

namespace render {

namespace {

// As the buildings' (world_renderer.cpp): a module on a band's edge keeps its LOD while the
// player paces back and forth.
constexpr float k_lod_hysteresis = 0.10f;

template <typename H>
void destroy_handle(H& h)
{
    if (bgfx::isValid(h)) bgfx::destroy(h);
    h = BGFX_INVALID_HANDLE;
}

template <typename T>
const bgfx::Memory* copy_vector(const std::vector<T>& v)
{
    return bgfx::copy(v.data(), static_cast<uint32_t>(v.size() * sizeof(T)));
}

} // namespace

bool BridgeRenderer::create(const world::Manifest& m, std::vector<std::vector<world::BridgeInstance>> modules,
                            const world::BridgeModels& models, bool rigid)
{
    m_rigid   = rigid;
    m_radius  = m.radius;
    m_map_w   = m.map_w;
    m_map_h   = m.map_h;
    m_chunk_x = m.chunk_x;
    m_chunk_y = m.chunk_y;
    m_columns = m.columns;
    m_bands   = models.lod_bands;
    m_stone   = {models.rgb[0],  models.rgb[1],  models.rgb[2],  0, models.floor[0], models.floor[1], models.floor[2], 0,
                 models.iron[0], models.iron[1], models.iron[2], 0, models.frame[0], models.frame[1], models.frame[2], 0};
    m_stats   = {};
    if (modules.empty() || modules.size() != models.types.size()) return false;

    m_prog = load_program("vs_bridge.sc", "fs_building.sc");
    if (!bgfx::isValid(m_prog)) return false;

    u_cylinder     = bgfx::createUniform("u_cylinder",    bgfx::UniformType::Vec4);
    u_cam_chunk    = bgfx::createUniform("u_camChunk",    bgfx::UniformType::Vec4);
    u_grid         = bgfx::createUniform("u_grid",        bgfx::UniformType::Vec4);
    u_material     = bgfx::createUniform("u_material",    bgfx::UniformType::Vec4);
    u_fog          = bgfx::createUniform("u_fog",         bgfx::UniformType::Vec4, 2);
    u_fog_color    = bgfx::createUniform("u_fogColor",    bgfx::UniformType::Vec4);
    u_shadow_uv    = bgfx::createUniform("u_shadowUv",    bgfx::UniformType::Vec4);
    u_cloud_shadow = bgfx::createUniform("u_cloudShadow", bgfx::UniformType::Vec4);
    s_cloud_shadow = bgfx::createUniform("s_cloudShadow", bgfx::UniformType::Sampler);
    u_light_color  = bgfx::createUniform("u_lightColor",  bgfx::UniformType::Vec4);
    u_stone        = bgfx::createUniform("u_stone",       bgfx::UniformType::Vec4, 4);
    const uint8_t zero = 0;
    m_no_cloud = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::R8, 0, bgfx::copy(&zero, 1));
    m_shade.create();

    bgfx::VertexLayout layout;   // world::BuildVertex, as the buildings
    layout.begin()
        .add(bgfx::Attrib::Position,  3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal,    3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Tangent,   4, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .end();
    for (size_t t = 0; t < modules.size(); ++t) {
        Type out;
        float z0 = 0, z1 = 0, r2 = 0, stretch = 1;
        for (const world::BridgeInstance& b : modules[t]) stretch = std::max(stretch, b.stretch);
        for (size_t l = 0; l < world::k_bridge_lods; ++l) {
            const world::PrototypeMesh& p = models.types[t].lods[l];
            for (const world::BuildVertex& v : p.vertices) {
                z0 = std::min(z0, v.pos[2]);
                z1 = std::max(z1, v.pos[2]);
                const float x = v.pos[0] * stretch;
                r2 = std::max(r2, x * x + v.pos[1] * v.pos[1]);
            }
            out.lods[l].vb        = bgfx::createVertexBuffer(copy_vector(p.vertices), layout);
            out.lods[l].ib        = bgfx::createIndexBuffer(copy_vector(p.indices), BGFX_BUFFER_INDEX32);
            out.lods[l].triangles = static_cast<uint32_t>(p.indices.size() / 3);
        }
        out.lattice = models.types[t].lattice;
        out.mid    = 0.5f * (z0 + z1);
        // The sloping ends of a ramp reach a little further: 12% of half a span.
        out.radius = std::sqrt(1.02f * r2 + 0.25f * (z1 - z0) * (z1 - z0)) + 1.0f;
        out.instances = std::move(modules[t]);
        out.lod.assign(out.instances.size(), world::k_bridge_lods - 1);
        m_types.push_back(std::move(out));
    }
    if (std::any_of(m_types.begin(), m_types.end(), [](const Type& t) { return t.lattice.has_value(); })) {
        m_ribbon_prog = load_program("vs_lattice.sc", "fs_lattice.sc");
        u_lattice     = bgfx::createUniform("u_lattice", bgfx::UniformType::Vec4, 3);
        // x: which end of the line, y: which side of it.
        std::vector<world::BuildVertex> quad(4);
        for (size_t k = 0; k < 4; ++k) {
            quad[k].pos[0] = k & 1 ? 1.0f : 0.0f;
            quad[k].pos[1] = k & 2 ? 1.0f : -1.0f;
        }
        m_ribbon_vb = bgfx::createVertexBuffer(copy_vector(quad), layout);
        m_ribbon_ib = bgfx::createIndexBuffer(copy_vector(std::vector<uint16_t>{0, 1, 2, 2, 1, 3}));
    }
    return true;
}

void BridgeRenderer::shade_covers(const world::Manifest& m, const world::BridgeManifest& block,
                                  const std::vector<std::vector<world::BridgeInstance>>& modules,
                                  const world::BridgeModels& models, std::vector<ShadeCover>& out, float underside)
{
    for (size_t t = 0; t < modules.size() && t < models.types.size() && t < block.types.size(); ++t) {
        for (const std::array<float, 6>& r : block.types[t].shade) {
            const float mx = 0.5f * (r[0] + r[2]), my = 0.5f * (r[1] + r[3]), h = 0.5f * (r[2] - r[0]);
            for (const world::BridgeInstance& b : modules[t]) {
                const float c = std::cos(b.rot), s = std::sin(b.rot);
                out.push_back({(b.col + 0.5) * m.chunk_x + b.x + c * mx * b.stretch - s * my,
                               (b.row + 0.5) * m.chunk_y + b.y + s * mx * b.stretch + c * my, h * b.stretch * c,
                               h * b.stretch * s, 0.5f * (r[3] - r[1]), b.z + r[4], b.z + r[5]});
            }
        }
        // A bridge's approaches stand on the ground.
        if (underside <= 0) continue;
        if (models.types[t].name != "span" && models.types[t].name != "long") continue;
        float hx = 0, hy = 0;
        for (const world::BuildVertex& v : models.types[t].lods.back().vertices) {
            hx = std::max(hx, v.pos[0]);
            hy = std::max(hy, v.pos[1]);
        }
        for (const world::BridgeInstance& b : modules[t]) {
            const float h = hx * b.stretch;
            out.push_back({(b.col + 0.5) * m.chunk_x + b.x, (b.row + 0.5) * m.chunk_y + b.y,
                           h * std::cos(b.rot), h * std::sin(b.rot), hy,
                           b.z - underside - b.slope * h, b.z - underside + b.slope * h});
        }
    }
}

void BridgeRenderer::destroy()
{
    for (Type& t : m_types)
        for (Mesh& mesh : t.lods) {
            destroy_handle(mesh.vb);
            destroy_handle(mesh.ib);
        }
    m_types.clear();
    destroy_handle(m_prog);
    destroy_handle(m_ribbon_prog);
    destroy_handle(m_ribbon_vb);
    destroy_handle(m_ribbon_ib);
    destroy_handle(u_lattice);
    for (bgfx::UniformHandle* h : {&u_cylinder, &u_cam_chunk, &u_grid, &u_material, &u_fog, &u_fog_color,
                                   &u_shadow_uv, &u_cloud_shadow, &s_cloud_shadow, &u_light_color, &u_stone})
        destroy_handle(*h);
    destroy_handle(m_no_cloud);
    m_shade.destroy();
}

void BridgeRenderer::submit(bgfx::ViewId view, const CameraPos& cam_in, const float view_proj[16], bool reversed_z,
                            const FogParams& fog, const LightParams& light, const CloudShadowBinding& cloud,
                            const TreeShadowBinding& shade)
{
    m_stats = {};
    if (!enabled || !ready()) return;

    CameraPos cam = cam_in;
    cam.x = world::wrap_x(cam.x);
    float planes[4][4];
    frustum_planes(view_proj, planes);
    std::array<float, world::k_bridge_lods - 1> finer, coarser;   // squared distances to step at
    for (size_t e = 0; e < m_bands.size(); ++e) {
        finer[e]   = m_bands[e] * (1 - k_lod_hysteresis);
        coarser[e] = m_bands[e] * (1 + k_lod_hysteresis);
        finer[e] *= finer[e];
        coarser[e] *= coarser[e];
    }

    for (Type& t : m_types) {
        for (auto& b : t.bucket) b.clear();
        for (size_t k = 0; k < t.instances.size(); ++k) {
            const world::BridgeInstance& b = t.instances[k];
            const double dx = world::wrap_dx((b.col + 0.5) * m_chunk_x + b.x - cam.x);
            const double dy = (b.row + 0.5) * m_chunk_y + b.y - cam.y;
            float p[3];
            cyl_position(m_radius, cam.alt, dx, dy, b.z + t.mid, p);
            const float d2  = p[0] * p[0] + p[1] * p[1] + p[2] * p[2];
            uint8_t&    lod = t.lod[k];
            while (lod > 0 && d2 < finer[lod - 1u]) --lod;
            while (lod < m_bands.size() && d2 > coarser[lod]) ++lod;
            if (sphere_visible(planes, p, t.radius)) t.bucket[lod].push_back(b);
        }
    }

    const float cylinder[4] = {static_cast<float>(m_radius), static_cast<float>(cam.alt), 0, 0};
    float fog_u[8], fog_color[4], light_color[4], cam_chunk[4];
    haze_uniform(fog, light, m_radius, fog_u);
    haze_color(fog, light, fog_color);
    light.color(light_color);
    chunk_uniform(cam.x, cam.y, m_chunk_x, m_chunk_y, cam_chunk);
    const bool   has_cloud = bgfx::isValid(cloud.texture) && cloud.strength > 0;
    const double su = (cam.x - cloud.offset_x) / m_map_w;
    const double sv = (cam.y - cloud.offset_y) / m_map_h;
    const float shadow_uv[4] = {static_cast<float>(su - std::floor(su)), static_cast<float>(sv - std::floor(sv)),
                                static_cast<float>(1.0 / m_map_w), static_cast<float>(1.0 / m_map_h)};
    const float cloud_k[4]   = {has_cloud ? cloud.strength : 0.0f, static_cast<float>(cam.y),
                                static_cast<float>(m_map_h), 0};
    const float grid[4]      = {static_cast<float>(m_chunk_x), static_cast<float>(m_chunk_y),
                                static_cast<float>(m_columns), m_rigid ? 1.0f : 0.0f};
    const float material[4]  = {0, 0, 0, 0};   // fs_building's masonry mode
    const uint64_t state = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_MSAA
                         | BGFX_STATE_CULL_CW
                         | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS);

    for (const Type& t : m_types) {
        for (size_t l = 0; l < world::k_bridge_lods; ++l) {
            const auto&        list   = t.bucket[l];
            const uint32_t     n      = static_cast<uint32_t>(list.size());
            constexpr uint16_t stride = sizeof(world::BridgeInstance);
            if (n == 0 || bgfx::getAvailInstanceDataBuffer(n, stride) < n) continue;
            bgfx::InstanceDataBuffer idb;
            bgfx::allocInstanceDataBuffer(&idb, n, stride);
            std::memcpy(idb.data, list.data(), static_cast<size_t>(n) * stride);
            const bool ribbon = l + 1 == world::k_bridge_lods && t.lattice && bgfx::isValid(m_ribbon_prog);
            bgfx::setUniform(u_cylinder, cylinder);
            bgfx::setUniform(u_cam_chunk, cam_chunk);
            bgfx::setUniform(u_grid, grid);
            bgfx::setUniform(u_material, material);
            bgfx::setUniform(u_fog, fog_u, 2);
            bgfx::setUniform(u_fog_color, fog_color);
            bgfx::setUniform(u_light_color, light_color);
            bgfx::setUniform(u_stone, m_stone.data(), 4);
            bgfx::setUniform(u_shadow_uv, shadow_uv);
            bgfx::setUniform(u_cloud_shadow, cloud_k);
            bgfx::setTexture(0, s_cloud_shadow, has_cloud ? cloud.texture : m_no_cloud);
            m_shade.bind(shade, cam, shadow_uv, m_map_w, m_map_h);
            if (ribbon) {
                const world::Lattice& f = *t.lattice;
                const float k[12] = {f.a[0], f.a[1], f.a[2], 0, f.b[0], f.b[1], f.b[2], 0,
                                     f.size[0], f.size[1], f.solid[0], f.solid[1]};
                bgfx::setUniform(u_lattice, k, 3);
            }
            bgfx::setVertexBuffer(0, ribbon ? m_ribbon_vb : t.lods[l].vb);
            bgfx::setIndexBuffer(ribbon ? m_ribbon_ib : t.lods[l].ib);
            bgfx::setInstanceDataBuffer(&idb);
            // Depth is written, though the ribbon is half air: the clouds are drawn later, and one
            // behind a mast would paint it out.
            bgfx::setState(ribbon ? (state & ~BGFX_STATE_CULL_MASK & ~BGFX_STATE_WRITE_A) | BGFX_STATE_BLEND_ALPHA : state);
            bgfx::submit(view, ribbon ? m_ribbon_prog : m_prog);
            m_stats.drawn[l]  += n;
            m_stats.triangles += uint64_t{ribbon ? 2u : t.lods[l].triangles} * n;
            ++m_stats.draws;
        }
    }
}

} // namespace render
