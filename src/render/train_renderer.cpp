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

bool TrainRenderer::create(const world::Manifest& m, const game::TrainSystem& trains,
                           const std::vector<world::TrainModels>& models)
{
    m_radius = m.radius;
    m_map_w  = m.map_w;
    m_map_h  = m.map_h;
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
    u_accent       = bgfx::createUniform("u_accent",      bgfx::UniformType::Vec4, world::k_train_accents);
    const uint8_t zero = 0;
    m_no_cloud = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::R8, 0, bgfx::copy(&zero, 1));
    m_shade.create();

    bgfx::VertexLayout layout;   // world::BuildVertex
    layout.begin()
        .add(bgfx::Attrib::Position,  3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal,    3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Tangent,   4, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .end();
    for (size_t k = 0; k < trains.shapes() && k < models.size(); ++k) {
        const world::TrainShape& shape = trains.shape_of(k);
        Kind kind;
        kind.first = m_cars.size();
        kind.bands = shape.lod_bands;
        for (const auto& c : shape.colors) kind.colors.insert(kind.colors.end(), {c[0], c[1], c[2], 0.0f});
        for (size_t a = 0; a < shape.accents.size(); ++a)
            for (size_t c = 0; c < 3; ++c) kind.accents[4 * a + c] = shape.accents[a][c];
        for (size_t c = 0; c < models[k].cars.size(); ++c) {
            Car car;
            car.half = 0.5f * shape.cars[c].length;
            car.kind = k;
            for (size_t l = 0; l < car.lods.size(); ++l) {
                const world::TrainMesh& from = models[k].cars[c][l];
                Mesh&                   to   = car.lods[l];
                to.vb    = bgfx::createVertexBuffer(copy_vector(from.mesh.vertices), layout);
                to.ib    = bgfx::createIndexBuffer(copy_vector(from.mesh.indices), BGFX_BUFFER_INDEX32);
                to.solid = from.solid;
                to.glass = static_cast<uint32_t>(from.mesh.indices.size()) - from.solid;
            }
            m_cars.push_back(std::move(car));
        }
        m_kinds.push_back(std::move(kind));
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
    m_kinds.clear();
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

    size_t slot = 0;        // of the car, in m_lod
    // A car of kind `kind` standing `along` metres from the middle of s, facing the other way if `turned`.
    const auto put = [&](const Kind& kind, int which, const game::TrainState& s, float along_train, bool turned) {
        Car&         car   = m_cars[kind.first + static_cast<size_t>(which)];
        const size_t edges = kind.bands.size();
        if (slot >= m_lod.size()) m_lod.resize(slot + 1, static_cast<uint8_t>(edges));
        uint8_t& lod = m_lod[slot++];
        // To the camera in double, so that a car the player stands in keeps still around them.
        const double dx = world::wrap_dx(s.x + (s.axial ? 0.0 : along_train) - cam.x);
        const double dy = s.y + (s.axial ? along_train : 0.0) - cam.y;
        float p[3];
        cyl_position(m_radius, cam.alt, dx, dy, s.alt + 1.3, p);
        // To the nearest point along the car. In the distance, and beside the axis, straight to it.
        const double along  = s.axial ? dy : dx, over = std::max(0.0, std::fabs(along) - car.half);
        const double across = s.axial ? dx : dy, h = cam.alt - s.alt - 1.3;
        const double d      = std::sqrt(over * over + across * across + h * h);
        const double direct = std::sqrt(double{p[0]} * p[0] + double{p[1]} * p[1] + double{p[2]} * p[2]);
        const float  dist   = static_cast<float>(s.rigid || direct > 400.0 ? direct : d);
        while (lod > 0 && dist < kind.bands[lod - 1u] * (1 - k_lod_hysteresis)) --lod;
        while (lod < edges && dist > kind.bands[lod] * (1 + k_lod_hysteresis)) ++lod;
        if (!sphere_visible(planes, p, car.half + 3.0f)) return;

        const int   turn   = (s.axial ? 1 : 0) + (turned ? 2 : 0) + (s.rigid ? 8 : 0);
        const int   left   = turned ? 1 : 0;
        const float leads  = (turned ? -1.0f : 1.0f) * static_cast<float>(s.heading);
        const float accent = s.service == game::Service::Local ? 1.0f : s.service == game::Service::Express ? 2.0f : 0.0f;
        const double at_x  = s.rigid ? world::wrap_dx(s.anchor - cam.x) : dx;
        car.lods[lod].bucket.push_back({{static_cast<float>(at_x), static_cast<float>(dy),
                                         static_cast<float>(s.rigid ? s.up : s.alt), static_cast<float>(turn),
                                         s.open[left], s.open[1 - left],
                                         s.rigid ? static_cast<float>(s.across) : accent, leads}});
    };
    for (int t = 0; t < static_cast<int>(trains.count()); ++t) {
        if (trains.kind(t) >= m_kinds.size()) continue;
        const Kind&              kind  = m_kinds[trains.kind(t)];
        const world::TrainShape& shape = trains.shape(t);
        const game::TrainState   s     = trains.state(t, trains.clock);
        for (const world::TrainPlace& at : shape.train) put(kind, at.car, s, at.x, at.turned);
        for (size_t g = 0; g < trains.gates(t); ++g) {
            const game::TrainState landing = trains.at_gate(t, g, trains.clock);
            for (int side = 0; side < 2; ++side)
                if (trains.has_gate(t, g, side)) put(kind, shape.gate, landing, shape.gate_at, side == 1);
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
        const Kind& kind = m_kinds[car.kind];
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
                bgfx::setUniform(u_train, kind.colors.data(), world::k_train_materials);
                bgfx::setUniform(u_accent, kind.accents.data(), world::k_train_accents);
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
