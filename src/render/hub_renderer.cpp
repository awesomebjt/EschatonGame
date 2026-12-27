#include "render/hub_renderer.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "game/craft.h"
#include "physics/rotating_frame.h"
#include "render/culling.h"
#include "render/shader.h"
#include "world/hub_interior.h"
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

bool HubRenderer::create(const world::Manifest& m, world::HubModels models, const world::HubInterior* interior)
{
    if (!m.hubs || m.hubs->ends.empty()) return false;
    m_prog = load_program("vs_hub.sc", "fs_hub.sc");
    if (!bgfx::isValid(m_prog)) return false;
    u_cylinder    = bgfx::createUniform("u_cylinder",   bgfx::UniformType::Vec4);
    u_fog         = bgfx::createUniform("u_fog",        bgfx::UniformType::Vec4, 2);
    u_fog_color   = bgfx::createUniform("u_fogColor",   bgfx::UniformType::Vec4);
    u_light_color = bgfx::createUniform("u_lightColor", bgfx::UniformType::Vec4);
    u_hub         = bgfx::createUniform("u_hub",        bgfx::UniformType::Vec4, world::k_hub_materials);
    u_hub_light   = bgfx::createUniform("u_hubLight",   bgfx::UniformType::Vec4);
    u_hub_shape   = bgfx::createUniform("u_hubShape",   bgfx::UniformType::Vec4, 2);
    u_hub_end     = bgfx::createUniform("u_hubEnd",     bgfx::UniformType::Vec4);

    const world::HubManifest& h = *m.hubs;
    m_radius  = m.radius;
    m_omega   = physics::RotatingFrame::for_radius(m.radius, m.spin).rate();
    m_spin    = h.spin;
    m_shell_r = h.shell_radius;
    m_length  = h.drum_z1;          // the hub's whole length: the hangar turns past the shell's end
    m_bands   = models.bands;
    m_hangar  = h.hangar;

    // The spar's extent, from its finest mesh: it runs from the shell's inner end to past the column's
    // end, where its cap closes over the light.
    m_spar_z[0] = 1e9f;
    m_spar_z[1] = -1e9f;
    for (const world::BuildVertex& v : models.spar[0].mesh.vertices) {
        m_spar_z[0] = std::min(m_spar_z[0], v.pos[2]);
        m_spar_z[1] = std::max(m_spar_z[1], v.pos[2]);
        m_spar_r    = std::max(m_spar_r, std::hypot(v.pos[0], v.pos[1]));
    }

    // The column's light is normalised to the floor's (lighting in fs_hub); it shines from the cap's
    // far end on. Inside means within the hull and short of the hangar's glass; past the shell's end,
    // where the hangar turns in the open, within the drum's floor.
    m_light[0] = static_cast<float>(2.0 * m.radius / std::numbers::pi);
    m_light[1] = m_spar_z[1] > m_spar_z[0] ? m_spar_z[1] : static_cast<float>(m.column_gap);
    m_light[2] = m.column_radius;
    m_light[3] = static_cast<float>(m.radius);
    m_shape[0] = h.shell_radius - h.shell_thickness * 0.5f;
    m_shape[1] = h.drum_z1 - 0.01f;
    m_shape[2] = h.bulkhead;
    m_shape[3] = h.bay;
    m_shape[4] = 0.5f * (h.floor_radius + h.drum_radius);
    m_shape[5] = h.shell_length;
    for (int k = 0; k < 4; ++k) m_rooms[k] = h.works.gallery[k];
    for (int k = 0; k < 2; ++k) m_rooms[4 + k] = h.works.garden[k];
    for (const auto& c : models.colors) m_colors.insert(m_colors.end(), {c[0], c[1], c[2], 0.0f});

    bgfx::VertexLayout layout;   // world::BuildVertex
    layout.begin()
        .add(bgfx::Attrib::Position,  3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal,    3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Tangent,   4, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .end();
    auto upload = [&](const world::HubMesh& src, Mesh& dst) {
        dst.vb    = bgfx::createVertexBuffer(copy_vector(src.mesh.vertices), layout);
        dst.ib    = bgfx::createIndexBuffer(copy_vector(src.mesh.indices), BGFX_BUFFER_INDEX32);
        dst.solid = src.solid;
        dst.glass = static_cast<uint32_t>(src.mesh.indices.size()) - src.solid;
    };
    for (size_t e = 0; e < h.ends.size(); ++e) {
        const world::HubEnd& he = h.ends[e];
        End end;
        end.frame = {m.radius, he.apex_y, he.inward};
        end.hatch = {he.hatch_rgb[0], he.hatch_rgb[1], he.hatch_rgb[2], 0.0f};
        end.works = he.works;
        if (!he.works && interior && e < interior->ends.size()) {
            end.lamps = interior->ends[e].lit ? 1.0f : 0.04f;
            if (auto mesh = world::bake_hub_interior(models, *interior, e, he.inward)) upload(*mesh, end.interior);
        }
        m_ends.push_back(end);
    }
    for (auto [from, to] : {std::pair{&models.shell, &m_shell}, std::pair{&models.drum, &m_drum},
                            std::pair{&models.spar, &m_spar}, std::pair{&models.works, &m_works}})
        for (size_t l = 0; l < from->size(); ++l) upload((*from)[l], (*to)[l]);
    for (size_t b = 0; b < m_bay.size(); ++b)
        for (size_t l = 0; l < world::k_bay_lods; ++l)
            if (!models.bay[b][l].mesh.indices.empty()) upload(models.bay[b][l], m_bay[b][l]);
    return true;
}

void HubRenderer::destroy()
{
    auto drop = [](Mesh& mesh) {
        destroy_handle(mesh.vb);
        destroy_handle(mesh.ib);
    };
    for (auto* set : {&m_shell, &m_drum, &m_spar, &m_works})
        for (Mesh& mesh : *set) drop(mesh);
    for (auto& part : m_bay)
        for (Mesh& mesh : part) drop(mesh);
    for (End& end : m_ends) drop(end.interior);
    m_ends.clear();
    m_colors.clear();
    destroy_handle(m_prog);
    for (bgfx::UniformHandle* h : {&u_cylinder, &u_fog, &u_fog_color, &u_light_color, &u_hub, &u_hub_light, &u_hub_shape,
                                   &u_hub_end})
        destroy_handle(*h);
}

void HubRenderer::draw(bgfx::ViewId view, const Mesh& mesh, const float mtx[16], const float* colors, const float end[4],
                       uint64_t solid, uint64_t glass)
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
        bgfx::setUniform(u_hub, colors, world::k_hub_materials);
        bgfx::setUniform(u_hub_light, m_light);
        bgfx::setUniform(u_hub_shape, end[1] > 0.5f ? m_rooms : m_shape, 2);
        bgfx::setUniform(u_hub_end, end);
        bgfx::setVertexBuffer(0, mesh.vb);
        bgfx::setIndexBuffer(mesh.ib, pass ? mesh.solid : 0, count);
        bgfx::setState(pass ? glass : solid);
        bgfx::submit(view, m_prog);
        m_stats.triangles += count / 3;
        ++m_stats.draws;
    }
}

void HubRenderer::submit(bgfx::ViewId view, const CameraPos& cam_in, const Sight& view_proj, bool reversed_z,
                         const FogParams& fog, const LightParams& light, double clock, const game::CraftSystem* craft)
{
    m_stats = {};
    if (!ready()) return;
    CameraPos cam = cam_in;
    cam.x = world::wrap_x(cam.x);

    m_cylinder[0] = static_cast<float>(m_radius);
    m_cylinder[1] = static_cast<float>(cam.alt);
    haze_uniform(fog, light, m_radius, m_fog);
    haze_color(fog, light, m_fog_color);
    light.color(m_light_color);
    const uint64_t depth = reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS;
    // A hub's frame maps to render space without a mirror, unlike map space's (x around, y along, z up),
    // so the cull is the other way from the buildings'.
    const uint64_t solid = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_MSAA
                         | BGFX_STATE_CULL_CCW | depth;
    // Both faces, without depth, so panes behind one another all show (as the trains' windows).
    const uint64_t glass = BGFX_STATE_WRITE_RGB | BGFX_STATE_MSAA | depth
                         | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA);
    const size_t edges = m_bands.size();
    auto pick = [&](uint8_t& lod, float dist) {
        while (lod > 0 && dist < m_bands[lod - 1u] * (1 - k_lod_hysteresis)) --lod;
        while (lod < edges && dist > m_bands[lod] * (1 + k_lod_hysteresis)) ++lod;
    };

    for (size_t e = 0; e < m_ends.size(); ++e) {
        End& end = m_ends[e];
        // The camera in the hub's frame, for the distance to the nearest point of its shell, and of
        // the spar beyond it.
        const world::HubPoint at = end.frame.from_map(cam.x, cam.y, cam.alt);
        const double rho  = std::hypot(at.x, at.y);
        const double out  = std::max(0.0, rho - m_shell_r);
        const double past = std::max({0.0, -at.z, at.z - m_length});
        pick(end.lod, static_cast<float>(std::hypot(out, past)));
        pick(end.spar_lod, static_cast<float>(std::hypot(std::max(0.0, rho - m_spar_r),
                                                         std::max({0.0, m_spar_z[0] - at.z, at.z - m_spar_z[1]}))));

        const world::HubBasis b = world::hub_basis(end.frame, cam.x, cam.y, cam.alt);
        const double (&ex)[3] = b.x, (&ey)[3] = b.y, (&ez)[3] = b.z, (&origin)[3] = b.origin;
        auto on_axis = [&](double z, float out3[3]) {
            for (int k = 0; k < 3; ++k) out3[k] = static_cast<float>(origin[k] + ez[k] * z);
        };
        std::vector<float> colors = m_colors;
        std::copy(end.hatch.begin(), end.hatch.end(), colors.begin() + 4 * world::k_hub_hatch);
        const float end_u[4] = {end.lamps, end.works ? 1.0f : 0.0f, static_cast<float>(std::fmod(clock, 3600.0)), 0.0f};
        // From the hub's frame to render space, turned by φ about the hub's z, and moved (dx, dy) along
        // the turned axes: the drum's, and a bay's parts in it.
        auto transform = [&](double phi, float mtx[16], double dx = 0.0, double dy = 0.0) {
            const double cp = std::cos(phi), sp = std::sin(phi);
            const double tx = cp * dx - sp * dy, ty = sp * dx + cp * dy;
            for (int k = 0; k < 3; ++k) {
                mtx[k]      = static_cast<float>(cp * ex[k] + sp * ey[k]);
                mtx[4 + k]  = static_cast<float>(-sp * ex[k] + cp * ey[k]);
                mtx[8 + k]  = static_cast<float>(ez[k]);
                mtx[12 + k] = static_cast<float>(origin[k] + tx * ex[k] + ty * ey[k]);
                mtx[3 + 4 * k] = 0.0f;
            }
            mtx[15] = 1.0f;
        };
        float fixed[16];
        transform(0.0, fixed);

        float mid[3];
        on_axis(0.5 * (m_spar_z[0] + m_spar_z[1]), mid);
        if (m_spar_z[1] > m_spar_z[0]
            && view_proj.sees(mid, std::hypot(m_spar_r, 0.5f * (m_spar_z[1] - m_spar_z[0])) + 1.0f)) {
            m_stats.spar[e] = end.spar_lod;
            draw(view, m_spar[end.spar_lod], fixed, colors.data(), end_u, solid, glass);
        }

        on_axis(0.5 * m_length, mid);
        if (!view_proj.sees(mid, std::hypot(m_shell_r, 0.5f * m_length) + 1.0f)) continue;
        m_stats.lod[e] = end.lod;
        if (end.works) {
            draw(view, m_works[end.lod], fixed, colors.data(), end_u, solid, glass);
            if (!craft || !craft->enabled() || end.lod >= 2) continue;
            // The berths' doorways, open while a craft stands there with its ramp down.
            for (int b = 0; b < craft->berths(); ++b) {
                const double slide = craft->works().berth_half * craft->berth_gate(b, clock);
                float mtx[16];
                transform(craft->berth_angle(b), mtx, 0.0, slide);
                draw(view, m_bay[world::k_berth_leaf_a][end.lod], mtx, colors.data(), end_u, solid, glass);
                transform(craft->berth_angle(b), mtx, 0.0, -slide);
                draw(view, m_bay[world::k_berth_leaf_b][end.lod], mtx, colors.data(), end_u, solid, glass);
            }
            continue;
        }
        float turning[16];
        const double drum = world::drum_angle(m_spin, m_omega, end.frame.inward, clock);
        transform(drum, turning);
        draw(view, m_shell[end.lod], fixed, colors.data(), end_u, solid, glass);
        draw(view, m_drum[end.lod], turning, colors.data(), end_u, solid, glass);
        if (end.lod == 0) draw(view, end.interior, turning, colors.data(), end_u, solid, glass);

        // The bays, at every LOD: the drum has the trap doors' holes at all of them. Bay k is craft k's,
        // k sixths of a turn round the drum the way its map runs. Without craft, shut, the harness up.
        const bool   flown = craft && craft->enabled() && static_cast<int>(e) == craft->hub();
        const size_t bl    = std::min<size_t>(end.lod, world::k_bay_lods - 1);
        for (int k = 0; k < m_hangar.bays; ++k) {
            game::BayState st;
            if (flown) st = craft->bay(k, clock);
            else st.beam = m_hangar.travel[0];
            const double a  = drum + end.frame.inward * 2.0 * std::numbers::pi * k / m_hangar.bays;
            const double da = m_hangar.leaf_slide * st.leaves / m_hangar.leaf[0];
            const double g  = 0.5 * m_hangar.gate_w * st.gate;
            float mtx[16];
            transform(a + da, mtx);
            draw(view, m_bay[world::k_bay_leaf_a][bl], mtx, colors.data(), end_u, solid, glass);
            transform(a - da, mtx);
            draw(view, m_bay[world::k_bay_leaf_b][bl], mtx, colors.data(), end_u, solid, glass);
            transform(a, mtx, st.beam, 0.0);
            draw(view, m_bay[world::k_bay_harness][bl], mtx, colors.data(), end_u, solid, glass);
            if (end.lod >= 2) continue;     // a doorway 2.4 m wide, 1.5 km off
            transform(a, mtx, 0.0, g);
            draw(view, m_bay[world::k_bay_gate_a][bl], mtx, colors.data(), end_u, solid, glass);
            transform(a, mtx, 0.0, -g);
            draw(view, m_bay[world::k_bay_gate_b][bl], mtx, colors.data(), end_u, solid, glass);
        }
        // The outer hatch, and the ferry's doorway. Neither is seen from outside.
        if (end.lod >= 2) continue;
        const bool ferry = flown && craft->ferry() >= 0;
        const double h = ferry ? craft->rails().hatch_slide * craft->hatch(clock) : 0.0;
        const double l = ferry ? 0.5 * craft->rails().gate[0] * craft->lobby_gate(clock) : 0.0;
        const double at_door = drum + (ferry ? end.frame.inward * 2.0 * std::numbers::pi * craft->rails().sector / craft->rails().sectors : 0.0);
        float mtx[16];
        transform(0.0, mtx, h, 0.0);
        draw(view, m_bay[world::k_hatch_leaf_a][end.lod], mtx, colors.data(), end_u, solid, glass);
        transform(0.0, mtx, -h, 0.0);
        draw(view, m_bay[world::k_hatch_leaf_b][end.lod], mtx, colors.data(), end_u, solid, glass);
        if (!ferry) continue;
        // The outer door, at the lock's far end, is a pair like it.
        const double o = craft->rails().hatch_slide * craft->outer_door(clock), back = -26.36;      // hub_shapes.LOCK_L
        for (const int side : {1, -1}) {
            transform(0.0, mtx, side * o, 0.0);
            for (int k = 0; k < 3; ++k) mtx[12 + k] += static_cast<float>(back * ez[k]);
            draw(view, m_bay[side > 0 ? world::k_hatch_leaf_a : world::k_hatch_leaf_b][end.lod], mtx, colors.data(), end_u, solid, glass);
        }
        transform(at_door, mtx, 0.0, l);
        draw(view, m_bay[world::k_lobby_leaf_a][end.lod], mtx, colors.data(), end_u, solid, glass);
        transform(at_door, mtx, 0.0, -l);
        draw(view, m_bay[world::k_lobby_leaf_b][end.lod], mtx, colors.data(), end_u, solid, glass);
    }
}

} // namespace render
