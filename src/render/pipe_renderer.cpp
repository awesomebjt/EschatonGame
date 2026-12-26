#include "render/pipe_renderer.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "render/culling.h"
#include "render/shader.h"
#include "world/formats.h"
#include "world/wrap.h"

namespace render {

namespace {

constexpr uint32_t             k_sides = 24;
constexpr std::array<uint32_t, 3> k_step{1, 2, 4};             // every how manyth side, by LOD
constexpr std::array<float, 2> k_bands{120.0f, 700.0f};
constexpr float                k_supports_to = 2500.0f;     // a saddle is a pixel there
constexpr float                k_section     = 450.0f;      // metres from the apex
constexpr float                k_pixel       = 0.6f;        // the least radius a pipe is drawn with, in pixels

using V3 = std::array<double, 3>;
V3     operator+(const V3& a, const V3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V3     operator-(const V3& a, const V3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V3     operator*(const V3& a, double k) { return {a[0] * k, a[1] * k, a[2] * k}; }
double dot(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3     cross(const V3& a, const V3& b)
{
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
V3 unit(const V3& a) { return a * (1.0 / std::max(std::sqrt(dot(a, a)), 1e-12)); }

struct Vertex
{
    float pos[3];       // on the pipe's middle line; a support's corner
    float nrm[3];
    float tan[4];       // the direction along; w: the radius, 0 for what isn't a tube
    float uv[2];        // round it from its top, in turns; metres along
    float kind[4];
};

Vertex vertex(const V3& p, const V3& n, const V3& t, double r, double u, double v, uint32_t kind)
{
    auto f = [](double x) { return static_cast<float>(x); };
    return {{f(p[0]), f(p[1]), f(p[2])}, {f(n[0]), f(n[1]), f(n[2])}, {f(t[0]), f(t[1]), f(t[2]), f(r)},
            {f(u), f(v)}, {static_cast<float>(kind), 0, 0, 1}};
}

template <typename H>
void destroy_handle(H& h)
{
    if (bgfx::isValid(h)) bgfx::destroy(h);
    h = BGFX_INVALID_HANDLE;
}

} // namespace

bool PipeRenderer::create(const world::Manifest& m, const std::vector<world::PipeBundle>& ends)
{
    if (!m.hubs || ends.size() != m.hubs->ends.size()) return false;
    m_prog = load_program("vs_pipe.sc", "fs_pipe.sc");
    if (!bgfx::isValid(m_prog)) return false;
    u_cylinder    = bgfx::createUniform("u_cylinder",   bgfx::UniformType::Vec4);
    u_fog         = bgfx::createUniform("u_fog",        bgfx::UniformType::Vec4, 2);
    u_fog_color   = bgfx::createUniform("u_fogColor",   bgfx::UniformType::Vec4);
    u_light_color = bgfx::createUniform("u_lightColor", bgfx::UniformType::Vec4);
    u_pipe        = bgfx::createUniform("u_pipe",       bgfx::UniformType::Vec4, world::k_pipe_kinds);
    u_pipe_light  = bgfx::createUniform("u_pipeLight",  bgfx::UniformType::Vec4);

    m_radius  = m.radius;
    m_bundles = m.hubs->pipes.bundles;
    for (const auto& c : m.hubs->pipes.colors) m_colors.insert(m_colors.end(), {c[0], c[1], c[2], 0.0f});
    // As the hubs': the column shines from its cap's far end on, and lights the floor with 1.
    m_light[0] = static_cast<float>(2.0 * m.radius / std::numbers::pi);
    m_light[1] = m.hubs->cap_z[1];
    m_light[2] = m.hubs->pipes.saddle_every;
    m_light[3] = static_cast<float>(m.radius);

    bgfx::VertexLayout layout;
    layout.begin()
        .add(bgfx::Attrib::Position,  3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal,    3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Tangent,   4, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0,    4, bgfx::AttribType::Float)
        .end();

    for (size_t e = 0; e < ends.size(); ++e) {
        std::vector<Vertex> verts;
        // By section, then the tubes' LODs and the supports.
        std::vector<std::array<std::vector<uint32_t>, k_lods + 1>> idx;
        std::vector<std::array<V3, 2>> bounds;
        auto section = [&](const V3& p) -> size_t {
            const size_t s = static_cast<size_t>(std::sqrt(dot(p, p)) / k_section);
            while (idx.size() <= s) {
                idx.emplace_back();
                bounds.push_back({V3{1e9, 1e9, 1e9}, V3{-1e9, -1e9, -1e9}});
            }
            return s;
        };
        auto grow = [&](size_t s, const V3& p, double r) {
            for (size_t k = 0; k < 3; ++k) {
                bounds[s][0][k] = std::min(bounds[s][0][k], p[k] - r);
                bounds[s][1][k] = std::max(bounds[s][1][k], p[k] + r);
            }
        };
        for (const world::Pipe& pipe : ends[e].pipes) {
            const auto&  st = pipe.stations;
            const size_t n  = st.size();
            std::vector<V3> p(n);
            for (size_t i = 0; i < n; ++i) p[i] = {st[i].x, st[i].y, st[i].z};
            // Its top is carried along without twisting.
            V3 up{pipe.top[0], pipe.top[1], pipe.top[2]};
            const auto base = static_cast<uint32_t>(verts.size());
            for (size_t i = 0; i < n; ++i) {
                const V3 t = unit((i + 1 < n ? unit(p[i + 1] - p[i]) : V3{}) + (i ? unit(p[i] - p[i - 1]) : V3{}));
                up = unit(up - t * dot(up, t));
                const V3 side = cross(t, up);
                for (uint32_t k = 0; k <= k_sides; ++k) {
                    const double a = 2.0 * std::numbers::pi * k / k_sides;
                    verts.push_back(vertex(p[i], up * std::cos(a) + side * std::sin(a), t, st[i].r,
                                           static_cast<double>(k) / k_sides, st[i].along, pipe.kind));
                }
                if (!i) continue;
                const size_t s = section((p[i] + p[i - 1]) * 0.5);
                grow(s, p[i], st[i].r);
                grow(s, p[i - 1], st[i - 1].r);
                const uint32_t b = base + static_cast<uint32_t>(i) * (k_sides + 1), a = b - (k_sides + 1);
                for (size_t l = 0; l < k_lods; ++l)
                    for (uint32_t k = 0; k < k_sides; k += k_step[l]) {
                        const uint32_t j = k + k_step[l];
                        for (uint32_t v : {a + k, a + j, b + k, b + k, a + j, b + j}) idx[s][l].push_back(v);
                    }
            }
        }
        for (const world::PipeSupport& sup : ends[e].supports) {
            std::array<V3, 4> v;    // the middle, then the half axes
            for (size_t k = 0; k < 4; ++k) v[k] = {sup.box[3 * k], sup.box[3 * k + 1], sup.box[3 * k + 2]};
            if (dot(cross(v[1], v[2]), v[3]) < 0) v[1] = v[1] * -1.0;
            const size_t s = section(v[0]);
            grow(s, v[0], std::sqrt(dot(v[1], v[1]) + dot(v[2], v[2]) + dot(v[3], v[3])));
            for (size_t axis = 0; axis < 3; ++axis)
                for (double sign : {-1.0, 1.0}) {
                    const V3 n = v[1 + axis] * sign, a = v[1 + (axis + 1) % 3], b = v[1 + (axis + 2) % 3] * sign;
                    const auto base = static_cast<uint32_t>(verts.size());
                    for (const auto& [sa, sb] : {std::pair{-1.0, -1.0}, {1.0, -1.0}, {1.0, 1.0}, {-1.0, 1.0}})
                        verts.push_back(vertex(v[0] + n + a * sa + b * sb, unit(n), unit(v[1]), 0.0, 0.0, 0.0, sup.kind));
                    for (uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) idx[s][k_lods].push_back(base + k);
                }
        }

        End end;
        end.frame = {m.radius, m.hubs->ends[e].apex_y, m.hubs->ends[e].inward};
        end.sections.resize(idx.size());
        std::vector<uint32_t> all;
        // Each LOD's sections one after another, so a run of them is one draw.
        for (size_t l = 0; l <= k_lods; ++l)
            for (size_t s = 0; s < idx.size(); ++s) {
                end.sections[s].start[l] = static_cast<uint32_t>(all.size());
                end.sections[s].count[l] = static_cast<uint32_t>(idx[s][l].size());
                all.insert(all.end(), idx[s][l].begin(), idx[s][l].end());
            }
        for (size_t s = 0; s < idx.size(); ++s) {
            if (bounds[s][0][0] > bounds[s][1][0]) continue;
            const V3 c = (bounds[s][0] + bounds[s][1]) * 0.5, d = (bounds[s][1] - bounds[s][0]) * 0.5;
            for (size_t k = 0; k < 3; ++k) end.sections[s].c[k] = static_cast<float>(c[k]);
            end.sections[s].radius = static_cast<float>(std::sqrt(dot(d, d)));
        }
        end.vb = bgfx::createVertexBuffer(bgfx::copy(verts.data(), static_cast<uint32_t>(verts.size() * sizeof(Vertex))), layout);
        end.ib = bgfx::createIndexBuffer(bgfx::copy(all.data(), static_cast<uint32_t>(all.size() * sizeof(uint32_t))),
                                         BGFX_BUFFER_INDEX32);
        m_ends.push_back(std::move(end));
    }
    return true;
}

void PipeRenderer::destroy()
{
    for (End& end : m_ends) {
        destroy_handle(end.vb);
        destroy_handle(end.ib);
    }
    m_ends.clear();
    m_colors.clear();
    destroy_handle(m_prog);
    for (bgfx::UniformHandle* h : {&u_cylinder, &u_fog, &u_fog_color, &u_light_color, &u_pipe, &u_pipe_light})
        destroy_handle(*h);
}

void PipeRenderer::submit(bgfx::ViewId view, const CameraPos& cam_in, const float view_proj[16], bool reversed_z,
                          const FogParams& fog, const LightParams& light)
{
    m_stats = {};
    if (!ready()) return;
    CameraPos cam = cam_in;
    cam.x = world::wrap_x(cam.x);
    float planes[4][4];
    frustum_planes(view_proj, planes);

    const float cylinder[4] = {static_cast<float>(m_radius), static_cast<float>(cam.alt), 0.0f, 0.0f};
    float fog_u[8], fog_color[4], light_color[4];
    haze_uniform(fog, light, m_radius, fog_u);
    haze_color(fog, light, fog_color);
    light.color(light_color);
    // As the hubs: a hub's frame isn't mirrored on its way to render space.
    const uint64_t near_state = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_MSAA | BGFX_STATE_WRITE_Z
                              | BGFX_STATE_CULL_CCW
                              | (reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS);
    // Far off a pipe is thinner than it is drawn: blended, and not hiding its neighbours.
    const uint64_t far_state = (near_state & ~(BGFX_STATE_WRITE_Z | BGFX_STATE_WRITE_A)) | BGFX_STATE_BLEND_ALPHA;

    for (const End& end : m_ends) {
        const world::HubBasis b = world::hub_basis(end.frame, cam.x, cam.y, cam.alt);
        for (int turn = 0; turn < m_bundles; ++turn) {
            const double phi = 2.0 * std::numbers::pi * turn / m_bundles, cp = std::cos(phi), sp = std::sin(phi);
            float mtx[16];
            for (int k = 0; k < 3; ++k) {
                mtx[k]      = static_cast<float>(cp * b.x[k] + sp * b.y[k]);
                mtx[4 + k]  = static_cast<float>(-sp * b.x[k] + cp * b.y[k]);
                mtx[8 + k]  = static_cast<float>(b.z[k]);
                mtx[12 + k] = static_cast<float>(b.origin[k]);
                mtx[3 + 4 * k] = 0.0f;
            }
            mtx[15] = 1.0f;
            auto draw = [&](uint32_t start, uint32_t count, uint64_t state) {
                if (!count) return;
                bgfx::setTransform(mtx);
                bgfx::setUniform(u_cylinder, cylinder);
                bgfx::setUniform(u_fog, fog_u, 2);
                bgfx::setUniform(u_fog_color, fog_color);
                bgfx::setUniform(u_light_color, light_color);
                bgfx::setUniform(u_pipe, m_colors.data(), world::k_pipe_kinds);
                const float shape[4] = {m_light[0], m_light[1], m_light[2], k_pixel};
                bgfx::setUniform(u_pipe_light, shape);
                bgfx::setVertexBuffer(0, end.vb);
                bgfx::setIndexBuffer(end.ib, start, count);
                bgfx::setState(state);
                bgfx::submit(view, m_prog);
                m_stats.triangles += count / 3;
                ++m_stats.draws;
            };
            // Runs of neighbouring sections at one LOD go together.
            size_t   run_lod = k_lods;
            uint32_t run_start = 0, run_count = 0;
            auto flush = [&] {
                if (run_count) draw(run_start, run_count, run_lod + 1 < k_lods ? near_state : far_state);
                run_count = 0;
            };
            for (const Section& s : end.sections) {
                float c[3];
                for (int k = 0; k < 3; ++k) c[k] = mtx[k] * s.c[0] + mtx[4 + k] * s.c[1] + mtx[8 + k] * s.c[2] + mtx[12 + k];
                if (s.radius <= 0 || !sphere_visible(planes, c, s.radius + 1.0f)) {
                    flush();
                    continue;
                }
                const float  dist = std::max(0.0f, std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]) - s.radius);
                const size_t lod  = dist < k_bands[0] ? 0 : dist < k_bands[1] ? 1 : 2;
                if (lod != run_lod) flush();
                if (!run_count) run_start = s.start[lod];
                run_lod = lod;
                run_count += s.count[lod];
                if (dist < k_supports_to) draw(s.start[k_lods], s.count[k_lods], near_state);
            }
            flush();
        }
    }
}

} // namespace render
