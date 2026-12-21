#include "render/train_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "game/trains.h"
#include "render/culling.h"
#include "render/shader.h"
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

bool TrainRenderer::create(const world::Manifest& m, const world::TrainShape& shape, const world::TrainModels& models)
{
    m_radius = m.radius;
    m_map_w  = m.map_w;
    m_map_h  = m.map_h;
    m_bands  = shape.lod_bands;
    m_prog   = load_program("vs_train.sc", "fs_train.sc");
    if (!bgfx::isValid(m_prog)) return false;

    u_cylinder     = bgfx::createUniform("u_cylinder",    bgfx::UniformType::Vec4);
    u_fog          = bgfx::createUniform("u_fog",         bgfx::UniformType::Vec4, 2);
    u_fog_color    = bgfx::createUniform("u_fogColor",    bgfx::UniformType::Vec4);
    u_shadow_uv    = bgfx::createUniform("u_shadowUv",    bgfx::UniformType::Vec4);
    u_cloud_shadow = bgfx::createUniform("u_cloudShadow", bgfx::UniformType::Vec4);
    s_cloud_shadow = bgfx::createUniform("s_cloudShadow", bgfx::UniformType::Sampler);
    u_light_color  = bgfx::createUniform("u_lightColor",  bgfx::UniformType::Vec4);
    u_train        = bgfx::createUniform("u_train",       bgfx::UniformType::Vec4, world::k_train_materials);
    u_accent       = bgfx::createUniform("u_accent",      bgfx::UniformType::Vec4, 2);
    const uint8_t zero = 0;
    m_no_cloud = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::R8, 0, bgfx::copy(&zero, 1));
    m_shade.create();

    m_colors.clear();
    for (const auto& c : shape.colors) m_colors.insert(m_colors.end(), {c[0], c[1], c[2], 0.0f});
    for (size_t k = 0; k < 2; ++k)
        for (size_t c = 0; c < 3; ++c) m_accents[4 * k + c] = shape.accents[k][c];

    bgfx::VertexLayout layout;   // world::BuildVertex
    layout.begin()
        .add(bgfx::Attrib::Position,  3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal,    3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Tangent,   4, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .end();
    for (size_t c = 0; c < models.cars.size(); ++c) {
        Car car;
        car.half = 0.5f * shape.cars[c].length;
        for (size_t l = 0; l < car.lods.size(); ++l) {
            const world::TrainMesh& from = models.cars[c][l];
            Mesh&                   to   = car.lods[l];
            to.vb    = bgfx::createVertexBuffer(copy_vector(from.mesh.vertices), layout);
            to.ib    = bgfx::createIndexBuffer(copy_vector(from.mesh.indices), BGFX_BUFFER_INDEX32);
            to.solid = from.solid;
            to.glass = static_cast<uint32_t>(from.mesh.indices.size()) - from.solid;
        }
        m_cars.push_back(std::move(car));
    }
    return true;
}

void TrainRenderer::destroy()
{
    for (Car& c : m_cars)
        for (Mesh& mesh : c.lods) {
            destroy_handle(mesh.vb);
            destroy_handle(mesh.ib);
        }
    m_cars.clear();
    m_lod.clear();
    destroy_handle(m_prog);
    for (bgfx::UniformHandle* h : {&u_cylinder, &u_fog, &u_fog_color, &u_shadow_uv, &u_cloud_shadow, &s_cloud_shadow,
                                   &u_light_color, &u_train, &u_accent})
        destroy_handle(*h);
    destroy_handle(m_no_cloud);
    m_shade.destroy();
}

void TrainRenderer::submit(bgfx::ViewId view, const CameraPos& cam_in, const float view_proj[16], bool reversed_z,
                           const FogParams& fog, const LightParams& light, const CloudShadowBinding& cloud,
                           const TreeShadowBinding& shade, const game::TrainSystem& trains)
{
    m_stats = {};
    if (!ready() || !trains.enabled) return;

    CameraPos cam = cam_in;
    cam.x = world::wrap_x(cam.x);
    float planes[4][4];
    frustum_planes(view_proj, planes);
    for (Car& c : m_cars)
        for (Mesh& mesh : c.lods) mesh.bucket.clear();

    const auto&  place = trains.shape().train;
    const size_t edges = m_bands.size();
    m_lod.resize(trains.count() * place.size(), static_cast<uint8_t>(edges));
    for (size_t t = 0; t < trains.count(); ++t) {
        const game::TrainState s = trains.state(static_cast<int>(t), trains.clock);
        for (size_t k = 0; k < place.size(); ++k) {
            const world::TrainPlace& at  = place[k];
            Car&                     car = m_cars[static_cast<size_t>(at.car)];
            // To the camera in double, so that a car the player stands in keeps still around them.
            const double dx = world::wrap_dx(s.x + (s.axial ? 0.0 : at.x) - cam.x);
            const double dy = s.y + (s.axial ? at.x : 0.0) - cam.y;
            float p[3];
            cyl_position(m_radius, cam.alt, dx, dy, s.alt + 1.3, p);
            // To the nearest point along the car.
            const double along  = s.axial ? dy : dx, over = std::max(0.0, std::fabs(along) - car.half);
            const double across = s.axial ? dx : dy, h = cam.alt - s.alt - 1.3;
            const double d      = std::sqrt(over * over + across * across + h * h);
            const double direct = std::sqrt(double{p[0]} * p[0] + double{p[1]} * p[1] + double{p[2]} * p[2]);
            const float  dist   = static_cast<float>(direct > 400.0 ? direct : d);
            uint8_t&     lod    = m_lod[t * place.size() + k];
            while (lod > 0 && dist < m_bands[lod - 1u] * (1 - k_lod_hysteresis)) --lod;
            while (lod < edges && dist > m_bands[lod] * (1 + k_lod_hysteresis)) ++lod;
            if (!sphere_visible(planes, p, car.half + 2.5f)) continue;

            const int   turn  = (s.axial ? 1 : 0) + (at.turned ? 2 : 0);
            const int   left  = at.turned ? 1 : 0;
            const float leads = (at.turned ? -1.0f : 1.0f) * static_cast<float>(s.heading);
            car.lods[lod].bucket.push_back({{static_cast<float>(dx), static_cast<float>(dy), static_cast<float>(s.alt),
                                             static_cast<float>(turn), s.open[left], s.open[1 - left],
                                             s.axial ? 1.0f : 0.0f, leads}});
        }
    }

    const float cylinder[4] = {static_cast<float>(m_radius), static_cast<float>(cam.alt), 0, 0};
    float fog_u[8], fog_color[4], light_color[4];
    haze_uniform(fog, light, m_radius, fog_u);
    haze_color(fog, light, fog_color);
    light.color(light_color);
    const bool   has_cloud = bgfx::isValid(cloud.texture) && cloud.strength > 0;
    const double su = (cam.x - cloud.offset_x) / m_map_w;
    const double sv = (cam.y - cloud.offset_y) / m_map_h;
    const float shadow_uv[4] = {static_cast<float>(su - std::floor(su)), static_cast<float>(sv - std::floor(sv)),
                                static_cast<float>(1.0 / m_map_w), static_cast<float>(1.0 / m_map_h)};
    const float cloud_k[4]   = {has_cloud ? cloud.strength : 0.0f, static_cast<float>(cam.y),
                                static_cast<float>(m_map_h), 0};
    const uint64_t depth = reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS;
    const uint64_t solid = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_MSAA
                         | BGFX_STATE_CULL_CW | depth;
    // Both faces, since windows are looked out of as well as into; no depth, so that panes
    // behind one another all show.
    const uint64_t glass = BGFX_STATE_WRITE_RGB | BGFX_STATE_MSAA | depth
                         | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA);

    for (Car& car : m_cars) {
        for (size_t l = 0; l < car.lods.size(); ++l) {
            Mesh&              mesh   = car.lods[l];
            const uint32_t     n      = static_cast<uint32_t>(mesh.bucket.size());
            constexpr uint16_t stride = sizeof(Instance);
            if (n == 0 || bgfx::getAvailInstanceDataBuffer(n, stride) < n) continue;
            bgfx::InstanceDataBuffer idb;
            bgfx::allocInstanceDataBuffer(&idb, n, stride);
            std::memcpy(idb.data, mesh.bucket.data(), static_cast<size_t>(n) * stride);
            for (int pass = 0; pass < 2; ++pass) {
                const uint32_t count = pass ? mesh.glass : mesh.solid;
                if (!count) continue;
                bgfx::setUniform(u_cylinder, cylinder);
                bgfx::setUniform(u_fog, fog_u, 2);
                bgfx::setUniform(u_fog_color, fog_color);
                bgfx::setUniform(u_light_color, light_color);
                bgfx::setUniform(u_train, m_colors.data(), world::k_train_materials);
                bgfx::setUniform(u_accent, m_accents.data(), 2);
                bgfx::setUniform(u_shadow_uv, shadow_uv);
                bgfx::setUniform(u_cloud_shadow, cloud_k);
                bgfx::setTexture(0, s_cloud_shadow, has_cloud ? cloud.texture : m_no_cloud);
                m_shade.bind(shade, cam, shadow_uv, m_map_w, m_map_h);
                bgfx::setVertexBuffer(0, mesh.vb);
                bgfx::setIndexBuffer(mesh.ib, pass ? mesh.solid : 0, count);
                bgfx::setInstanceDataBuffer(&idb);
                bgfx::setState(pass ? glass : solid);
                bgfx::submit(view, m_prog);
                m_stats.triangles += uint64_t{count / 3} * n;
                ++m_stats.draws;
            }
            m_stats.drawn[l] += n;
        }
    }
}

} // namespace render
