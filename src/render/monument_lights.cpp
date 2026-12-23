#include "render/monument_lights.h"

#include <algorithm>
#include <cmath>

#include "render/shader.h"
#include "render/world_renderer.h"
#include "world/world_loader.h"
#include "world/wrap.h"

namespace render {

namespace {

// Per monument size (S, M, L), then the skyscrapers. The statues give a gold light,
// the off-white domes a warm white one, the brightest and largest: they are the landmarks. A
// tall skyscraper carries a small red beacon, blinking softly (k_blink), so the strips are
// clusters of slow red stars that don't outshine the domes.
// lift: metres above the top (clear of the dome's apex); core_m: the core's radius
// in metres up close; core_px: its least radius in pixels, which is what a far one
// shows; level: peak brightness at full strength (over 1 saturates the core and
// brightens the halo, which is what makes the domes read as the brightest stars).
struct LightClass
{
    float lift, core_m, core_px, level;
    float rgb[3];
};
constexpr LightClass k_class[4] = {
    {1.0f, 0.5f, 1.00f, 0.55f, {1.00f, 0.80f, 0.52f}},
    {1.5f, 0.9f, 1.25f, 0.85f, {1.00f, 0.85f, 0.60f}},
    {3.0f, 5.0f, 2.00f, 1.80f, {1.00f, 0.94f, 0.84f}},
    {1.5f, 0.5f, 1.10f, 1.40f, {1.00f, 0.10f, 0.05f}},
};
constexpr float k_blink = 2.8f;   // s: a beacon's slow pulse, each tower at its own phase

struct LightInstance
{
    float x, y, alt, core_m;    // map position relative to the camera (x wrapped), altitude
    float r, g, b, core_px;     // colour times brightness, after the air
};
static_assert(sizeof(LightInstance) == 32);

// Metres of floor-density air from the eye to render-space p: air_path in
// shaders/fog.sh, in double.
double air_path(const double p[3], double R, double cam_alt, double falloff)
{
    const double rc = 1.0 - cam_alt / R;
    const double qx = p[0] / R, qy = p[1] / R;
    auto density = [falloff](double ex, double ey) { return std::exp(-falloff * (1.0 - (ex * ex + ey * ey))); };
    const double d0 = density(0.0, rc);
    const double d1 = density(0.5 * qx, rc - 0.5 * qy);
    const double d2 = density(qx, rc - qy);
    return std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]) * (d0 + 4.0 * d1 + d2) / 6.0;
}

double smoothstep(double a, double b, double x)
{
    const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

} // namespace

bool MonumentLights::create(const world::WorldData& w)
{
    const world::Manifest& m = w.manifest;
    m_radius = m.radius;
    m_map_w  = m.map_w;

    m_prog = load_program("vs_beacon.sc", "fs_beacon.sc");
    if (!bgfx::isValid(m_prog)) return false;

    bgfx::VertexLayout layout;
    layout.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();
    const float quad[6][3] = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, -1, 0}, {1, 1, 0}, {-1, 1, 0}};
    m_quad = bgfx::createVertexBuffer(bgfx::copy(quad, sizeof(quad)), layout);
    u_cylinder = bgfx::createUniform("u_cylinder", bgfx::UniformType::Vec4);

    m_lights.clear();
    auto add = [this](double x, double y, float top, uint8_t kind) {
        // A fixed scatter of twinkle phases, from the index.
        const float phase = std::fmod(static_cast<float>(m_lights.size()) * 2.39996323f, 6.2831853f);
        m_lights.push_back({x, y, top + k_class[kind].lift, kind, phase});
    };
    for (const world::Monument& mo : w.monuments) {
        const uint8_t s = std::min<uint8_t>(mo.size, 2);
        add(mo.x, mo.y, mo.z + m.monument_top[s], s);
    }
    for (size_t t = 0; t < w.buildings.size(); ++t) {
        const world::BuildingType& type = m.building_types[t];
        if (!type.light) continue;
        // Its mast stands over the middle of the plot; the instance is at its street edge.
        float px = 0, py = 0;
        for (const auto& corner : type.plot) {
            px += 0.25f * corner[0];
            py += 0.25f * corner[1];
        }
        for (const world::BuildingInstance& b : w.buildings[t]) {
            const float c = std::cos(b.rot), s = std::sin(b.rot);
            add((b.col + 0.5) * m.chunk_x + b.x + c * px - s * py, (b.row + 0.5) * m.chunk_y + b.y + s * px + c * py,
                b.z + type.height, 3);
        }
    }
    return true;
}

void MonumentLights::destroy()
{
    if (bgfx::isValid(m_prog))       bgfx::destroy(m_prog);
    if (bgfx::isValid(m_quad))       bgfx::destroy(m_quad);
    if (bgfx::isValid(u_cylinder))   bgfx::destroy(u_cylinder);
    m_prog = BGFX_INVALID_HANDLE;
    m_quad = BGFX_INVALID_HANDLE;
    u_cylinder = BGFX_INVALID_HANDLE;
    m_lights.clear();
}

void MonumentLights::submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, const FogParams& fog,
                            const LightParams& light)
{
    m_drawn = 0;
    const float strength = light.beacons * scale;
    if (!enabled || strength <= 1e-3f || !bgfx::isValid(m_prog) || m_lights.empty()) return;

    float beta[3];
    fog.extinction(beta);
    const double falloff = fog.falloff(m_radius);
    const double R       = m_radius;
    const double cam_x   = world::wrap_x(cam.x);
    const double t       = m_time;

    std::vector<LightInstance> out;
    out.reserve(m_lights.size());
    for (const Light& l : m_lights) {
        const double dx = world::wrap_dx(l.x - cam_x), dy = l.y - cam.y;
        // Render space, as cyl_position in shaders/cylinder.sh.
        const double th = dx / R, r = R - l.alt, sh = std::sin(0.5 * th);
        const double p[3] = {r * std::sin(th), l.alt - cam.alt + 2.0 * r * sh * sh, dy};
        const double d    = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
        const double air  = air_path(p, R, cam.alt, falloff);

        // Twinkle: the long path through moving air, so none up close.
        const double w = 0.3 * smoothstep(1500.0, 8000.0, d);
        const double twinkle = 1.0 + w * (0.5 * std::sin(t * 5.1 + l.phase) + 0.3 * std::sin(t * 8.7 + 2.3 * l.phase)
                                          + 0.2 * std::sin(t * 13.9 + 4.1 * l.phase));
        const LightClass& c = k_class[l.kind];
        double b = strength * c.level * twinkle;
        if (l.kind == 3) {
            // Rising and falling smoothly, never quite out.
            const double s = 0.5 + 0.5 * std::sin(6.283185307 * t / k_blink + l.phase);
            b *= 0.08 + 0.92 * s * s * s;
        }
        float rgb[3];
        for (int k = 0; k < 3; ++k) rgb[k] = static_cast<float>(c.rgb[k] * b * std::exp(-beta[k] * air));
        if (std::max({rgb[0], rgb[1], rgb[2]}) < 0.004f) continue;
        out.push_back({static_cast<float>(dx), static_cast<float>(dy), l.alt, c.core_m, rgb[0], rgb[1], rgb[2],
                       c.core_px});
    }
    if (out.empty()) return;

    const uint32_t n = bgfx::getAvailInstanceDataBuffer(static_cast<uint32_t>(out.size()), sizeof(LightInstance));
    if (n == 0) return;
    bgfx::InstanceDataBuffer idb;
    bgfx::allocInstanceDataBuffer(&idb, n, sizeof(LightInstance));
    std::copy_n(out.data(), n, reinterpret_cast<LightInstance*>(idb.data));
    m_drawn = n;

    const float cylinder[4] = {static_cast<float>(R), static_cast<float>(cam.alt), 0, 0};
    bgfx::setUniform(u_cylinder, cylinder);
    bgfx::setVertexBuffer(0, m_quad);
    bgfx::setInstanceDataBuffer(&idb);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_BLEND_ADD | BGFX_STATE_MSAA
                   | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS));
    bgfx::submit(view, m_prog);
}

} // namespace render
