#include "render/craft_renderer.h"

#include <algorithm>
#include <cmath>

#include "game/craft.h"
#include "render/culling.h"
#include "render/shader.h"
#include "world/hub.h"
#include "world/train_shape.h"
#include "world/wrap.h"

namespace render {

namespace {

constexpr float k_lod_hysteresis = 0.10f;   // as the buildings'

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

bool CraftRenderer::create(const world::Manifest& m, const game::CraftSystem& craft, const world::CraftModels& models,
                           const world::CraftModels* ferry)
{
    if (!craft.enabled()) return false;
    m_prog = load_program("vs_craft.sc", "fs_train.sc");
    if (!bgfx::isValid(m_prog)) return false;
    u_cylinder     = bgfx::createUniform("u_cylinder",    bgfx::UniformType::Vec4);
    u_fog          = bgfx::createUniform("u_fog",         bgfx::UniformType::Vec4, 2);
    u_fog_color    = bgfx::createUniform("u_fogColor",    bgfx::UniformType::Vec4);
    u_shadow_uv    = bgfx::createUniform("u_shadowUv",    bgfx::UniformType::Vec4);
    u_cloud_shadow = bgfx::createUniform("u_cloudShadow", bgfx::UniformType::Vec4);
    s_cloud_shadow = bgfx::createUniform("s_cloudShadow", bgfx::UniformType::Sampler);
    u_light_color  = bgfx::createUniform("u_lightColor",  bgfx::UniformType::Vec4);
    u_train        = bgfx::createUniform("u_train",       bgfx::UniformType::Vec4, world::k_train_materials);
    u_accent       = bgfx::createUniform("u_accent",      bgfx::UniformType::Vec4, world::k_craft_accents);
    u_craft        = bgfx::createUniform("u_craft",       bgfx::UniformType::Vec4);
    const uint8_t zero = 0;
    m_no_cloud = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::R8, 0, bgfx::copy(&zero, 1));
    m_shade.create();

    const world::CraftShape& shape = craft.shape(0);    // the ferry is painted from the same materials
    m_radius = m.radius;
    m_map_w  = m.map_w;
    m_map_h  = m.map_h;
    m_lod.assign(craft.count(), static_cast<uint8_t>(world::k_craft_lods - 1));
    for (const auto& c : shape.colors) m_colors.insert(m_colors.end(), {c[0], c[1], c[2], 0.0f});
    m_colors.resize(4 * world::k_train_materials, 0.0f);

    bgfx::VertexLayout layout;   // world::BuildVertex
    layout.begin()
        .add(bgfx::Attrib::Position,  3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal,    3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Tangent,   4, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .end();
    auto upload = [&](const world::TrainMesh& src, Mesh& dst) {
        if (src.mesh.indices.empty()) return;
        dst.vb    = bgfx::createVertexBuffer(copy_vector(src.mesh.vertices), layout);
        dst.ib    = bgfx::createIndexBuffer(copy_vector(src.mesh.indices), BGFX_BUFFER_INDEX32);
        dst.solid = src.solid;
        dst.glass = static_cast<uint32_t>(src.mesh.indices.size()) - src.solid;
    };
    const world::CraftModels* from[2] = {&models, craft.ferry() >= 0 ? ferry : nullptr};
    for (int i = 0; i < 2; ++i) {
        if (!from[i]) continue;
        Model&                   to = m_models[i];
        const world::CraftShape& s  = craft.shape(i ? craft.ferry() : 0);
        for (size_t l = 0; l < world::k_craft_lods; ++l) {
            upload(from[i]->body[l], to.body[l]);
            upload(from[i]->door[l], to.door[l]);
        }
        to.bands = s.lod_bands;
        for (size_t a = 0; a < s.accents.size(); ++a)
            for (size_t c = 0; c < 3; ++c) to.accents[4 * a + c] = s.accents[a][c];
        // Its half-diagonal, and the ramp's reach beyond its nose.
        to.reach = 0.5f * std::hypot(s.length, s.span, s.height) + 3.0f;
    }
    return true;
}

void CraftRenderer::destroy()
{
    for (Model& model : m_models)
        for (auto* set : {&model.body, &model.door})
            for (Mesh& mesh : *set) {
                destroy_handle(mesh.vb);
                destroy_handle(mesh.ib);
            }
    m_lod.clear();
    m_colors.clear();
    destroy_handle(m_prog);
    for (bgfx::UniformHandle* h : {&u_cylinder, &u_fog, &u_fog_color, &u_shadow_uv, &u_cloud_shadow, &s_cloud_shadow,
                                   &u_light_color, &u_train, &u_accent, &u_craft})
        destroy_handle(*h);
    destroy_handle(m_no_cloud);
    m_shade.destroy();
}

void CraftRenderer::draw(bgfx::ViewId view, const Model& model, const Mesh& mesh, const float mtx[16], uint64_t solid, uint64_t glass)
{
    if (!bgfx::isValid(mesh.vb)) return;
    for (int pass = 0; pass < 2; ++pass) {
        const uint32_t count = pass ? mesh.glass : mesh.solid;
        if (!count) continue;
        bgfx::setTransform(mtx);
        bgfx::setUniform(u_cylinder, m_cylinder);
        bgfx::setUniform(u_fog, m_fog, 2);
        bgfx::setUniform(u_fog_color, m_fog_color);
        bgfx::setUniform(u_light_color, m_light_color);
        bgfx::setUniform(u_train, m_colors.data(), world::k_train_materials);
        bgfx::setUniform(u_accent, model.accents.data(), world::k_craft_accents);
        bgfx::setUniform(u_craft, m_craft);
        bgfx::setUniform(u_shadow_uv, m_shadow_uv);
        bgfx::setUniform(u_cloud_shadow, m_cloud_k);
        bgfx::setTexture(0, s_cloud_shadow, m_has_cloud ? m_cloud.texture : m_no_cloud);
        m_shade.bind(m_shade_binding, m_cam, m_shadow_uv, m_map_w, m_map_h);
        bgfx::setVertexBuffer(0, mesh.vb);
        bgfx::setIndexBuffer(mesh.ib, pass ? mesh.solid : 0, count);
        bgfx::setState(pass ? glass : solid);
        bgfx::submit(view, m_prog);
        m_stats.triangles += count / 3;
        ++m_stats.draws;
    }
}

void CraftRenderer::submit(bgfx::ViewId view, const CameraPos& cam_in, const Sight& view_proj, bool reversed_z,
                           const FogParams& fog, const LightParams& light, const CloudShadowBinding& cloud,
                           const TreeShadowBinding& shade, const game::CraftSystem& craft, int only)
{
    m_stats = {};
    if (!ready() || !craft.enabled()) return;
    m_cam   = cam_in;
    m_cam.x = world::wrap_x(m_cam.x);

    m_cylinder[0] = static_cast<float>(m_radius);
    m_cylinder[1] = static_cast<float>(m_cam.alt);
    haze_uniform(fog, light, m_radius, m_fog);
    haze_color(fog, light, m_fog_color);
    light.color(m_light_color);
    m_cloud         = cloud;
    m_shade_binding = shade;
    m_has_cloud     = bgfx::isValid(cloud.texture) && cloud.strength > 0;
    const double su = (m_cam.x - cloud.offset_x) / m_map_w;
    const double sv = (m_cam.y - cloud.offset_y) / m_map_h;
    m_shadow_uv[0] = static_cast<float>(su - std::floor(su));
    m_shadow_uv[1] = static_cast<float>(sv - std::floor(sv));
    m_shadow_uv[2] = static_cast<float>(1.0 / m_map_w);
    m_shadow_uv[3] = static_cast<float>(1.0 / m_map_h);
    m_cloud_k[0] = m_has_cloud ? cloud.strength : 0.0f;
    m_cloud_k[1] = static_cast<float>(m_cam.y);
    m_cloud_k[2] = static_cast<float>(m_map_h);

    const uint64_t depth = reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS;
    // Craft-local axes are a mirror, as map space's are: culled as the trains and buildings.
    const uint64_t solid = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_MSAA
                         | BGFX_STATE_CULL_CW | depth;
    // Each pane once, by the face toward the eye: with both, the bubble round a rider would dim the view by a third.
    const uint64_t glass = BGFX_STATE_WRITE_RGB | BGFX_STATE_MSAA | BGFX_STATE_CULL_CW | depth
                         | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA);

    const world::HubBasis b = world::hub_basis(craft.frame(), m_cam.x, m_cam.y, m_cam.alt);
    // A direction in the hub's frame, in render space.
    auto render_dir = [&](const double d[3], double out[3]) {
        for (int k = 0; k < 3; ++k) out[k] = d[0] * b.x[k] + d[1] * b.y[k] + d[2] * b.z[k];
    };
    const size_t edges = world::k_craft_lods - 1;
    if (m_lod.size() < craft.count()) m_lod.resize(craft.count(), static_cast<uint8_t>(edges));

    // The fans turn 4.5 times a second: any faster, and five blades at 60 frames a second would seem to turn
    // back. A clock that is set turns nothing.
    const double step = craft.clock - m_clock;
    m_clock = craft.clock;
    m_spin.resize(craft.count(), 0.0f);
    if (step > 0 && step < 0.25)
        for (size_t c = 0; c < m_spin.size(); ++c)
            m_spin[c] = std::fmod(m_spin[c] + static_cast<float>(step * 28.27 * craft.fans(static_cast<int>(c), craft.clock)), 6.2831853f);

    for (int c = 0; c < static_cast<int>(craft.count()); ++c) {
        if (only >= 0 && c != only) continue;
        const game::CraftPose    p     = craft.pose(c, craft.clock);
        const world::CraftShape& shape = craft.shape(c);
        const Model&             model = m_models[c == craft.ferry() ? 1 : 0];
        double rx[3], fy[3], uz[3], o[3];
        render_dir(p.right, rx);
        render_dir(p.fwd, fy);
        render_dir(p.up, uz);
        render_dir(p.o, o);
        for (int k = 0; k < 3; ++k) o[k] += b.origin[k];
        // To its middle, for the distance and the cull.
        float mid[3];
        for (int k = 0; k < 3; ++k) mid[k] = static_cast<float>(o[k] + uz[k] * shape.middle);
        const float dist = std::sqrt(mid[0] * mid[0] + mid[1] * mid[1] + mid[2] * mid[2]);
        uint8_t& lod = m_lod[static_cast<size_t>(c)];
        while (lod > 0 && dist < model.bands[lod - 1u] * (1 - k_lod_hysteresis)) --lod;
        while (lod < edges && dist > model.bands[lod] * (1 + k_lod_hysteresis)) ++lod;
        if (!view_proj.sees(mid, model.reach)) continue;

        float mtx[16];
        for (int k = 0; k < 3; ++k) {
            mtx[k]      = static_cast<float>(rx[k]);
            mtx[4 + k]  = static_cast<float>(fy[k]);
            mtx[8 + k]  = static_cast<float>(uz[k]);
            mtx[12 + k] = static_cast<float>(o[k]);
            mtx[3 + 4 * k] = 0.0f;
        }
        mtx[15] = 1.0f;
        // Its place on the map from the camera, for the shadows on it.
        double mx, my, malt;
        craft.frame().to_map({p.o[0], p.o[1], p.o[2]}, mx, my, malt);
        m_craft[0] = static_cast<float>(world::wrap_dx(mx - m_cam.x));
        m_craft[1] = static_cast<float>(my - m_cam.y);
        m_craft[2] = static_cast<float>(craft.livery(c));
        m_craft[3] = m_spin[static_cast<size_t>(c)];
        // The ferry never leaves the hub's lamps (fs_hub's) for the day.
        if (c == craft.ferry()) m_light_color[0] = 0.50f, m_light_color[1] = 0.48f, m_light_color[2] = 0.45f;
        else light.color(m_light_color);
        draw(view, model, model.body[lod], mtx, solid, glass);

        // The door slid to the right, and about its hinge: x through (y, z) = hinge, turned in the craft's (y, z).
        {
            const double th = shape.open * p.door, ct = std::cos(th), st = std::sin(th);
            const double hy = shape.hinge[0], hz = shape.hinge[1];
            double dy[3], dz[3], dorig[3];
            for (int k = 0; k < 3; ++k) {
                dy[k] = ct * fy[k] + st * uz[k];
                dz[k] = -st * fy[k] + ct * uz[k];
                // The hinge stays put: o + hy·fwd + hz·up = o' + hy·dy + hz·dz.
                dorig[k] = o[k] + hy * fy[k] + hz * uz[k] - hy * dy[k] - hz * dz[k]
                         + shape.slide * p.door * rx[k];
            }
            float dm[16];
            for (int k = 0; k < 3; ++k) {
                dm[k]      = static_cast<float>(rx[k]);
                dm[4 + k]  = static_cast<float>(dy[k]);
                dm[8 + k]  = static_cast<float>(dz[k]);
                dm[12 + k] = static_cast<float>(dorig[k]);
                dm[3 + 4 * k] = 0.0f;
            }
            dm[15] = 1.0f;
            draw(view, model, model.door[lod], dm, solid, glass);
        }
        m_stats.drawn[lod] += 1;
    }
}

} // namespace render
