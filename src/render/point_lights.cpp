#include "render/point_lights.h"

#include <algorithm>
#include <cmath>

#include "render/shader.h"
#include "render/world_renderer.h"

namespace render {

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

bool PointLights::create()
{
    m_prog = load_program("vs_beacon.sc", "fs_beacon.sc");
    if (!bgfx::isValid(m_prog)) return false;
    bgfx::VertexLayout layout;
    layout.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();
    const float quad[6][3] = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, -1, 0}, {1, 1, 0}, {-1, 1, 0}};
    m_quad     = bgfx::createVertexBuffer(bgfx::copy(quad, sizeof(quad)), layout);
    u_cylinder = bgfx::createUniform("u_cylinder", bgfx::UniformType::Vec4);
    return true;
}

void PointLights::destroy()
{
    if (bgfx::isValid(m_prog))     bgfx::destroy(m_prog);
    if (bgfx::isValid(m_quad))     bgfx::destroy(m_quad);
    if (bgfx::isValid(u_cylinder)) bgfx::destroy(u_cylinder);
    m_prog = BGFX_INVALID_HANDLE;
    m_quad = BGFX_INVALID_HANDLE;
    u_cylinder = BGFX_INVALID_HANDLE;
}

uint32_t PointLights::submit(bgfx::ViewId view, const CameraPos& cam, double radius, bool reversed_z,
                             const std::vector<PointLight>& lights)
{
    if (lights.empty() || !bgfx::isValid(m_prog)) return 0;
    const uint32_t n = bgfx::getAvailInstanceDataBuffer(static_cast<uint32_t>(lights.size()), sizeof(PointLight));
    if (n == 0) return 0;
    bgfx::InstanceDataBuffer idb;
    bgfx::allocInstanceDataBuffer(&idb, n, sizeof(PointLight));
    std::copy_n(lights.data(), n, reinterpret_cast<PointLight*>(idb.data));

    const float cylinder[4] = {static_cast<float>(radius), static_cast<float>(cam.alt), 0, 0};
    bgfx::setUniform(u_cylinder, cylinder);
    bgfx::setVertexBuffer(0, m_quad);
    bgfx::setInstanceDataBuffer(&idb);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_BLEND_ADD | BGFX_STATE_MSAA
                   | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS));
    bgfx::submit(view, m_prog);
    return n;
}

} // namespace render
