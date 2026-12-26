#include "render/avatar_renderer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "render/shader.h"
#include "render/world_renderer.h"
#include "world/wrap.h"

namespace render {

namespace {

struct Vertex
{
    float pos[3];
    float nrm[3];
};

// Capsule standing on the origin along +z: a cylinder from r to h − r capped by
// two hemispheres, `segments` around and `rings` per hemisphere.
void build_capsule(float r, float h, int segments, int rings, std::vector<Vertex>& vertices,
                   std::vector<uint16_t>& indices)
{
    const float pi = std::numbers::pi_v<float>;
    // Latitude rows from the bottom pole to the top pole; the two equators are
    // separate rows, so the straight section is the quad strip between them.
    std::vector<std::pair<float, float>> rows;   // (z of the sphere centre offset, latitude)
    for (int k = 0; k <= rings; ++k) rows.push_back({r, -0.5f * pi + 0.5f * pi * k / rings});
    for (int k = 0; k <= rings; ++k) rows.push_back({h - r, 0.5f * pi * k / rings});

    for (const auto& [cz, lat] : rows) {
        for (int s = 0; s <= segments; ++s) {
            const float a  = 2.0f * pi * s / segments;
            const float nx = std::cos(lat) * std::cos(a);
            const float ny = std::cos(lat) * std::sin(a);
            const float nz = std::sin(lat);
            vertices.push_back({{r * nx, r * ny, cz + r * nz}, {nx, ny, nz}});
        }
    }
    const int stride = segments + 1;
    for (size_t row = 0; row + 1 < rows.size(); ++row) {
        for (int s = 0; s < segments; ++s) {
            const uint16_t a = static_cast<uint16_t>(row * stride + s);
            const uint16_t b = static_cast<uint16_t>(a + stride);
            // Counter-clockwise seen from outside.
            indices.insert(indices.end(), {a, static_cast<uint16_t>(a + 1), b,
                                           static_cast<uint16_t>(a + 1), static_cast<uint16_t>(b + 1), b});
        }
    }
}

// A parachute over someone standing on the origin facing +y: nine cells in an arc 8 m across and 3 m deep, 7 m over their
// shoulders, a finger thick, and four lines a side.
void build_canopy(std::vector<Vertex>& vertices, std::vector<uint16_t>& indices)
{
    const auto face = [&](std::array<std::array<float, 3>, 4> p) {
        float n[3], a[3], b[3];
        for (int k = 0; k < 3; ++k) a[k] = p[1][k] - p[0][k], b[k] = p[2][k] - p[0][k];
        n[0] = a[1] * b[2] - a[2] * b[1], n[1] = a[2] * b[0] - a[0] * b[2], n[2] = a[0] * b[1] - a[1] * b[0];
        const float l = std::max(std::hypot(n[0], n[1], n[2]), 1e-6f);
        // Both sides: cloth.
        for (const float s : {1.0f, -1.0f}) {
            const auto at = static_cast<uint16_t>(vertices.size());
            for (const auto& q : p) vertices.push_back({{q[0], q[1], q[2]}, {s * n[0] / l, s * n[1] / l, s * n[2] / l}});
            const uint16_t one = s > 0 ? 1 : 2, two = s > 0 ? 2 : 1, three = s > 0 ? 3 : 2, last = s > 0 ? 2 : 3;
            indices.insert(indices.end(), {at, static_cast<uint16_t>(at + one), static_cast<uint16_t>(at + two), at,
                                           static_cast<uint16_t>(at + last), static_cast<uint16_t>(at + three)});
        }
    };
    constexpr int   k_cells = 9;
    constexpr float k_r = 7.0f, k_arc = 1.15f, k_low = 1.4f;       // the lines' length, the arc's angle, the shoulders
    const auto rib = [&](float u, float y, float up) -> std::array<float, 3> {
        const float a = (u - 0.5f) * k_arc;
        return {(k_r + up) * std::sin(a), y, k_low + (k_r + up) * std::cos(a)};
    };
    for (int c = 0; c < k_cells; ++c) {
        const float u0 = float(c) / k_cells, u1 = float(c + 1) / k_cells, um = 0.5f * (u0 + u1);
        // The top bulges between the ribs; nose forward (+y), thin at the tail.
        for (const auto& [a, b, ha, hb] : {std::array<float, 4>{u0, um, 0.38f, 0.50f}, std::array<float, 4>{um, u1, 0.50f, 0.38f}}) {
            face({rib(a, 0.4f, ha), rib(b, 0.4f, hb), rib(b, 1.5f, hb - 0.08f), rib(a, 1.5f, ha - 0.08f)});
            face({rib(a, -1.5f, 0.05f), rib(b, -1.5f, 0.05f), rib(b, 0.4f, hb), rib(a, 0.4f, ha)});
        }
        face({rib(u0, -1.5f, 0.0f), rib(u0, 1.4f, 0.0f), rib(u1, 1.4f, 0.0f), rib(u1, -1.5f, 0.0f)});
    }
    for (int k = 0; k < 4; ++k)
        for (const float s : {-1.0f, 1.0f})
            for (const float y : {-1.0f, 1.0f}) {
                const float  u = 0.5f + s * (0.06f + 0.14f * k);
                const auto   p = rib(u, y, 0.0f);
                const float  w = 0.012f;
                face({std::array<float, 3>{s * 0.2f - w, 0, k_low}, {s * 0.2f + w, 0, k_low}, {p[0] + w, p[1], p[2]}, {p[0] - w, p[1], p[2]}});
            }
}

} // namespace

bool AvatarRenderer::create(double radius, float capsule_radius, float capsule_height)
{
    destroy();
    m_radius = radius;
    m_prog   = load_program("vs_avatar.sc", "fs_avatar.sc");
    if (!bgfx::isValid(m_prog)) return false;

    std::vector<Vertex>   vertices;
    std::vector<uint16_t> indices;
    build_capsule(capsule_radius, capsule_height, 20, 6, vertices, indices);

    bgfx::VertexLayout layout;
    layout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal, 3, bgfx::AttribType::Float)
        .end();
    m_vb = bgfx::createVertexBuffer(bgfx::copy(vertices.data(), uint32_t(vertices.size() * sizeof(Vertex))), layout);
    m_ib = bgfx::createIndexBuffer(bgfx::copy(indices.data(), uint32_t(indices.size() * sizeof(uint16_t))));
    vertices.clear();
    indices.clear();
    build_canopy(vertices, indices);
    m_canopy_vb = bgfx::createVertexBuffer(bgfx::copy(vertices.data(), uint32_t(vertices.size() * sizeof(Vertex))), layout);
    m_canopy_ib = bgfx::createIndexBuffer(bgfx::copy(indices.data(), uint32_t(indices.size() * sizeof(uint16_t))));

    u_cylinder  = bgfx::createUniform("u_cylinder", bgfx::UniformType::Vec4);
    u_fog       = bgfx::createUniform("u_fog", bgfx::UniformType::Vec4, 2);
    u_fog_color = bgfx::createUniform("u_fogColor", bgfx::UniformType::Vec4);
    u_light_color = bgfx::createUniform("u_lightColor", bgfx::UniformType::Vec4);
    return true;
}

void AvatarRenderer::destroy()
{
    if (bgfx::isValid(m_vb)) bgfx::destroy(m_vb);
    if (bgfx::isValid(m_ib)) bgfx::destroy(m_ib);
    if (bgfx::isValid(m_canopy_vb)) bgfx::destroy(m_canopy_vb);
    if (bgfx::isValid(m_canopy_ib)) bgfx::destroy(m_canopy_ib);
    m_canopy_vb = BGFX_INVALID_HANDLE;
    m_canopy_ib = BGFX_INVALID_HANDLE;
    if (bgfx::isValid(m_prog)) bgfx::destroy(m_prog);
    for (auto* u : {&u_cylinder, &u_fog, &u_fog_color, &u_light_color}) if (bgfx::isValid(*u)) bgfx::destroy(*u);
    m_vb = BGFX_INVALID_HANDLE;
    m_ib = BGFX_INVALID_HANDLE;
    m_prog = BGFX_INVALID_HANDLE;
    u_cylinder = u_fog = u_fog_color = u_light_color = BGFX_INVALID_HANDLE;
}

void AvatarRenderer::submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, const FogParams& fog,
                            const LightParams& light, const std::vector<Avatar>& avatars)
{
    if (!bgfx::isValid(m_prog) || avatars.empty()) return;
    const uint16_t stride = 64;
    for (const bool canopies : {false, true}) {
    uint32_t n = 0;
    for (const Avatar& a : avatars) n += canopies ? a.canopy > 0 : !a.only_canopy;
    if (!n || bgfx::getAvailInstanceDataBuffer(n, stride) < n) continue;

    bgfx::InstanceDataBuffer idb;
    bgfx::allocInstanceDataBuffer(&idb, n, stride);
    float* out = reinterpret_cast<float*>(idb.data);
    for (const Avatar& a : avatars) {
        if (canopies ? a.canopy <= 0 : a.only_canopy) continue;
        // Camera-relative in double first, so only small numbers reach the GPU.
        out[0] = static_cast<float>(world::wrap_dx(a.x - cam.x));
        out[1] = static_cast<float>(a.y - cam.y);
        out[2] = static_cast<float>(a.alt);
        out[3] = 0;
        for (int k = 0; k < 3; ++k) out[4 + k] = a.rgb[k], out[8 + k] = a.fwd[k], out[12 + k] = a.up[k];
        out[7]  = canopies ? 1.0f : 0.0f;                             // no visor
        out[11] = canopies ? 0.15f + 0.85f * a.canopy : 1.0f;         // how far it has spread
        out[15] = 0;
        out += 16;
    }

    const float cylinder[4] = {static_cast<float>(m_radius), static_cast<float>(cam.alt), 0, 0};
    float fog_u[8];
    haze_uniform(fog, light, m_radius, fog_u);
    float fog_color[4];
    haze_color(fog, light, fog_color);
    bgfx::setUniform(u_cylinder, cylinder);
    bgfx::setUniform(u_fog, fog_u, 2);
    bgfx::setUniform(u_fog_color, fog_color);
    float light_color[4];
    light.color(light_color);
    bgfx::setUniform(u_light_color, light_color);
    bgfx::setVertexBuffer(0, canopies ? m_canopy_vb : m_vb);
    bgfx::setIndexBuffer(canopies ? m_canopy_ib : m_ib);
    bgfx::setInstanceDataBuffer(&idb);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_MSAA
                   | BGFX_STATE_CULL_CW
                   | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS));
    bgfx::submit(view, m_prog);
    }
}

} // namespace render
