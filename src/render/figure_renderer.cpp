#include "render/figure_renderer.h"

#include <cmath>

#include "render/culling.h"
#include "render/shader.h"
#include "render/world_renderer.h"
#include "world/wrap.h"

namespace render {

namespace {

bgfx::VertexLayout figure_layout()   // world::Vertex, as the terrain and the trees
{
    bgfx::VertexLayout l;
    l.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal,   3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0,   4, bgfx::AttribType::Uint8, true)
        .end();
    return l;
}

} // namespace

void FigureInstance::face(float yaw, float pitch, float roll)
{
    const float sy = std::sin(yaw), cy = std::cos(yaw), sp = std::sin(pitch), cp = std::cos(pitch);
    const float sr = std::sin(roll), cr = std::cos(roll);
    // Forward along the heading, raised by the pitch; right level and square to it; up square to both;
    // then right and up rolled about forward.
    const float f[3] = {sy * cp, cy * cp, sp};
    const float r0[3] = {cy, -sy, 0};
    const float u0[3] = {-sy * sp, -cy * sp, cp};
    for (int k = 0; k < 3; ++k) {
        fwd[k]   = f[k];
        right[k] = r0[k] * cr - u0[k] * sr;
        up[k]    = u0[k] * cr + r0[k] * sr;
    }
}

bool FigureRenderer::create(double radius, const world::FigureModels& models)
{
    destroy();
    m_radius = radius;
    m_prog   = load_program("vs_figure.sc", "fs_figure.sc");
    if (!bgfx::isValid(m_prog)) return false;
    const bgfx::VertexLayout layout = figure_layout();
    for (int k = 0; k < world::k_figures; ++k) {
        const world::FigureModel& src = models.models[static_cast<size_t>(k)];
        Model& m = m_models[static_cast<size_t>(k)];
        m.bands = src.lod_bands;
        const auto upload = [&](const std::vector<world::TreeMesh>& meshes) {
            std::vector<Lod> lods;
            for (const world::TreeMesh& mesh : meshes) {
                Lod l;
                if (!mesh.indices.empty()) {
                    l.vb = bgfx::createVertexBuffer(
                        bgfx::copy(mesh.vertices.data(), uint32_t(mesh.vertices.size() * sizeof(world::Vertex))), layout);
                    l.triangles = static_cast<uint32_t>(mesh.indices.size() / 3);
                    l.ib = bgfx::createIndexBuffer(
                        bgfx::copy(mesh.indices.data(), uint32_t(mesh.indices.size() * sizeof(uint32_t))), BGFX_BUFFER_INDEX32);
                }
                lods.push_back(l);
            }
            return lods;
        };
        for (const world::FigureModel::Variant& v : src.variants) {
            m.variants.push_back(upload(v.lods));
            m.glass.push_back(upload(v.glass));
        }
    }
    u_cylinder    = bgfx::createUniform("u_cylinder", bgfx::UniformType::Vec4);
    u_fog         = bgfx::createUniform("u_fog", bgfx::UniformType::Vec4, 2);
    u_fog_color   = bgfx::createUniform("u_fogColor", bgfx::UniformType::Vec4);
    u_light_color = bgfx::createUniform("u_lightColor", bgfx::UniformType::Vec4);
    u_shadow_uv   = bgfx::createUniform("u_shadowUv", bgfx::UniformType::Vec4);
    m_shade.create();
    return true;
}

void FigureRenderer::destroy()
{
    for (Model& m : m_models) {
        for (auto* set : {&m.variants, &m.glass})
            for (auto& lods : *set)
                for (Lod& l : lods) {
                    if (bgfx::isValid(l.vb)) bgfx::destroy(l.vb);
                    if (bgfx::isValid(l.ib)) bgfx::destroy(l.ib);
                }
        m = {};
    }
    if (bgfx::isValid(m_prog)) bgfx::destroy(m_prog);
    for (auto* u : {&u_cylinder, &u_fog, &u_fog_color, &u_light_color, &u_shadow_uv})
        if (bgfx::isValid(*u)) bgfx::destroy(*u);
    m_shade.destroy();
    m_prog = BGFX_INVALID_HANDLE;
    u_cylinder = u_shadow_uv = u_fog = u_fog_color = u_light_color = BGFX_INVALID_HANDLE;
}

void FigureRenderer::submit(bgfx::ViewId view, const CameraPos& cam, const Sight& view_proj, bool reversed_z, const FogParams& fog,
                            const LightParams& light, const TreeShadowBinding& shade, double map_w, double map_h,
                            const std::vector<FigureInstance>& figures)
{
    m_drawn = 0;
    m_triangles = 0;
    if (!enabled || !ready() || figures.empty()) return;
    // Sort into (model, variant, LOD), by seed and distance.
    constexpr size_t k_max_lods = 4, k_max_variants = 8, k_per_model = k_max_lods * k_max_variants;
    m_buckets.resize(world::k_figures * k_per_model);
    for (auto& b : m_buckets) b.clear();
    for (uint32_t i = 0; i < figures.size(); ++i) {
        const FigureInstance& f = figures[i];
        const size_t kind = static_cast<size_t>(f.kind);
        if (kind >= world::k_figures || m_models[kind].variants.empty()) continue;
        const double dx = world::wrap_dx(f.x - cam.x), dy = f.y - cam.y, dz = f.alt - cam.alt;
        // Up by the axis a metre of the map's x is far less than one: what counts is how far off they really are.
        const double wide = dx * (1.0 - 0.5 * (f.alt + cam.alt) / m_radius);
        const double d    = std::sqrt(wide * wide + dy * dy + dz * dz);
        if (d > far[kind]) continue;
        {
            // Out of view: a sphere of its reach round its middle, in render space (as cyl_position).
            const bool   car = f.kind == world::Figure::Car || f.kind == world::Figure::Van;
            const double mid = car ? 0.8 : f.kind == world::Figure::Stand || f.kind == world::Figure::Walk ? 0.9 : 0.4;
            const double r = m_radius - f.alt - mid, th = dx / m_radius, sh = std::sin(0.5 * th);
            const float  c[3] = {static_cast<float>(r * std::sin(th)), static_cast<float>(dz + mid + 2.0 * r * sh * sh),
                                 static_cast<float>(dy)};
            if (!view_proj.sees(c, car ? 2.8f : 1.2f)) continue;
        }
        const Model& m = m_models[kind];
        size_t lod = 0;
        while (lod < m.bands.size() && d > m.bands[lod]) ++lod;
        lod = std::min(lod, std::min(m.variants[0].size(), k_max_lods) - 1);
        // Not the seed itself, whose hashes pick the colours: a step of its own, so that any two seeds next to
        // each other differ.
        const size_t variant = (f.variant >= 0 ? static_cast<size_t>(f.variant) : f.seed * 5u + (f.seed >> 3)) % std::min(m.variants.size(), k_max_variants);
        m_buckets[kind * k_per_model + variant * k_max_lods + lod].push_back(i);
    }

    const float cylinder[4] = {static_cast<float>(m_radius), static_cast<float>(cam.alt), 0, 0};
    float fog_u[8], fog_color[4], light_color[4];
    haze_uniform(fog, light, m_radius, fog_u);
    haze_color(fog, light, fog_color);
    light.color(light_color);
    // As the other lit renderers', but with no drift: there are no clouds' shadows here.
    const float shadow_uv[4] = {static_cast<float>(world::wrap_x(cam.x) / map_w), static_cast<float>(cam.y / map_h),
                                static_cast<float>(1.0 / map_w), static_cast<float>(1.0 / map_h)};
    const uint16_t stride = 64;
    for (size_t kind = 0; kind < world::k_figures; ++kind) {
        for (size_t slot = 0; slot < k_per_model; ++slot) {
            const auto& bucket = m_buckets[kind * k_per_model + slot];
            const size_t variant = slot / k_max_lods, lod = slot % k_max_lods;
            const uint32_t n = static_cast<uint32_t>(bucket.size());
            if (n == 0 || bgfx::getAvailInstanceDataBuffer(n, stride) < n) continue;
            bgfx::InstanceDataBuffer idb;
            bgfx::allocInstanceDataBuffer(&idb, n, stride);
            float* out = reinterpret_cast<float*>(idb.data);
            const bool  car     = kind == static_cast<size_t>(world::Figure::Car) || kind == static_cast<size_t>(world::Figure::Van);
            const float palette = car ? 1.0f : 0.0f;
            for (uint32_t i : bucket) {
                const FigureInstance& f = figures[i];
                // Camera-relative in double first, so only small numbers reach the GPU.
                out[0]  = static_cast<float>(world::wrap_dx(f.x - cam.x));
                out[1]  = static_cast<float>(f.y - cam.y);
                out[2]  = static_cast<float>(f.alt);
                out[3]  = f.scale;
                out[4]  = f.right[0];
                out[5]  = f.right[1];
                out[6]  = f.right[2];
                out[7]  = car ? f.lights : f.flap;
                out[8]  = f.fwd[0];
                out[9]  = f.fwd[1];
                out[10] = f.fwd[2];
                out[11] = (f.seed + 0.5f) / 256.0f;
                out[12] = f.up[0];
                out[13] = f.up[1];
                out[14] = f.up[2];
                out[15] = !car && f.indoors ? 2.0f : f.kind == world::Figure::Walk ? 3.0f : palette;
                out += 16;
            }
            const uint64_t depth = reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS;
            const auto draw = [&](const Lod& l, uint64_t state) {
                if (!bgfx::isValid(l.vb)) return;
                bgfx::setUniform(u_cylinder, cylinder);
                bgfx::setUniform(u_fog, fog_u, 2);
                bgfx::setUniform(u_fog_color, fog_color);
                bgfx::setUniform(u_light_color, light_color);
                bgfx::setUniform(u_shadow_uv, shadow_uv);
                m_shade.bind(shade, cam, shadow_uv, map_w, map_h);
                bgfx::setVertexBuffer(0, l.vb);
                bgfx::setIndexBuffer(l.ib);
                bgfx::setInstanceDataBuffer(&idb);
                bgfx::setState(state | depth | BGFX_STATE_WRITE_RGB | BGFX_STATE_MSAA | BGFX_STATE_CULL_CW);
                bgfx::submit(view, m_prog);
                m_triangles += uint64_t(l.triangles) * n;
            };
            draw(m_models[kind].variants[variant][lod], BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z);
            // Premultiplied, and sorted by bgfx after what is solid in the view.
            draw(m_models[kind].glass[variant][lod], BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA));
            m_drawn += n;
        }
    }
}

} // namespace render
