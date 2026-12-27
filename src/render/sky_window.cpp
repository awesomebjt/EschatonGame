#include "render/sky_window.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <numbers>

#include "physics/rotating_frame.h"
#include "render/shader.h"
#include "render/surface_textures.h"

namespace render {

namespace {

constexpr double k_far = 1500.0;    // m from the window: beyond, it is a few pixels, and the dark disc behind will do

// A star's colour from its B-V, blue-white to orange, paler than the truth's extremes as eyes see them.
void star_color(float bv, float rgb[3])
{
    const float t = std::clamp((bv + 0.3f) / 1.9f, 0.0f, 1.0f);
    rgb[0] = std::min(1.0f, 0.72f + 0.70f * t);
    rgb[1] = t < 0.4f ? 0.82f + 0.40f * t : 0.98f - 0.42f * (t - 0.4f);
    rgb[2] = std::min(1.0f, 1.25f - 0.85f * t);
}

} // namespace

bool load_stars(const std::string& path, bool back, std::vector<float>& out, float& disc)
{
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    uint32_t version = 0, count = 0;
    if (data.size() >= 16) {
        std::memcpy(&version, data.data() + 4, 4);
        std::memcpy(&count, data.data() + 8, 4);
        std::memcpy(&disc, data.data() + 12, 4);
    }
    if (data.size() < 16 || std::memcmp(data.data(), "ESKY", 4) != 0 || version != 1 || data.size() != 16 + 8ull * count) {
        fprintf(stderr, "sky: no stars in %s\n", path.c_str());
        return false;
    }
    // Two of a star's three coordinates give the third: they are all on one side.
    out.reserve(out.size() + 8ull * count);
    for (uint32_t k = 0; k < count; ++k) {
        int16_t s[4];
        std::memcpy(s, data.data() + 16 + 8ull * k, 8);
        float rgb[3];
        star_color(s[3] / 1000.0f, rgb);
        out.insert(out.end(), {s[0] / 32767.0f, s[1] / 32767.0f, s[2] / 1000.0f, back ? 1.0f : 0.0f, rgb[0], rgb[1], rgb[2], 0.0f});
    }
    return true;
}

bool SkyWindow::create(const world::Manifest& m, const std::string& assets_dir)
{
    if (!m.hubs || m.hubs->works.window[0] <= 0) return false;
    const auto end = std::find_if(m.hubs->ends.begin(), m.hubs->ends.end(), [](const world::HubEnd& e) { return e.works; });
    if (end == m.hubs->ends.end()) return false;
    m_frame    = {m.radius, end->apex_y, end->inward};
    m_omega    = physics::RotatingFrame::for_radius(m.radius, m.spin).rate();
    m_window_r = m.hubs->works.window[0];
    m_window_z = m.hubs->works.window[1];

    const std::string dir = assets_dir + "/textures/sky/";
    std::vector<float> stars;
    if (!load_stars(dir + "stars.bin", false, stars, m_moon)) {
        fprintf(stderr, "sky: the Heat Works' window is dark\n");
        return false;
    }
    m_sky  = load_program("vs_sky.sc", "fs_sky.sc");
    m_star = load_program("vs_star.sc", "fs_star.sc");
    if (!ready()) {
        destroy();
        return false;
    }

    for (size_t k = 0; k < stars.size(); k += 8) m_sines.push_back(std::hypot(stars[k], stars[k + 1]));
    bgfx::VertexLayout inst;
    inst.begin().add(bgfx::Attrib::TexCoord7, 4, bgfx::AttribType::Float).add(bgfx::Attrib::TexCoord6, 4, bgfx::AttribType::Float).end();
    m_stars = bgfx::createVertexBuffer(bgfx::copy(stars.data(), static_cast<uint32_t>(stars.size() * sizeof(float))), inst);

    bgfx::VertexLayout layout;
    layout.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();
    const float corners[6][3] = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, -1, 0}, {1, 1, 0}, {-1, 1, 0}};
    m_quad = bgfx::createVertexBuffer(bgfx::copy(corners, sizeof(corners)), layout);
    constexpr int k_sides = 48;
    std::vector<float> disc;
    for (int k = 0; k < k_sides; ++k)
        for (int j : {-1, k, k + 1}) {
            const double a = 2.0 * std::numbers::pi * j / k_sides, r = j < 0 ? 0.0 : m_window_r + 0.05;
            disc.insert(disc.end(), {static_cast<float>(r * std::cos(a)), static_cast<float>(r * std::sin(a)), m_window_z});
        }
    m_disc = bgfx::createVertexBuffer(bgfx::copy(disc.data(), static_cast<uint32_t>(disc.size() * sizeof(float))), layout);

    m_moon_tex  = load_detail_texture(dir + "moon.dds");
    m_milky_tex = load_detail_texture(dir + "milkyway.dds");
    s_moon  = bgfx::createUniform("s_moon",  bgfx::UniformType::Sampler);
    s_milky = bgfx::createUniform("s_milky", bgfx::UniformType::Sampler);
    u_eye   = bgfx::createUniform("u_eye",   bgfx::UniformType::Vec4);
    u_turn  = bgfx::createUniform("u_turn",  bgfx::UniformType::Vec4);
    return true;
}

void SkyWindow::destroy()
{
    auto drop = [](auto&... h) { ((bgfx::isValid(h) ? bgfx::destroy(h) : void(), h = BGFX_INVALID_HANDLE), ...); };
    drop(m_disc, m_quad, m_stars, m_moon_tex, m_milky_tex, m_sky, m_star, s_moon, s_milky, u_eye, u_turn);
    m_sines.clear();
}

void SkyWindow::submit(bgfx::ViewId view, const CameraPos& cam, bool reversed_z, double clock)
{
    m_drawn = 0;
    if (!ready()) return;
    const world::HubPoint at = m_frame.from_map(cam.x, cam.y, cam.alt);
    const double in = at.z - m_window_z, rho = std::hypot(at.x, at.y);
    if (in <= 0.01 || std::hypot(in, rho) > k_far) return;

    const world::HubBasis b = world::hub_basis(m_frame, world::wrap_x(cam.x), cam.y, cam.alt);
    float mtx[16] = {};
    for (int k = 0; k < 3; ++k) {
        mtx[k]      = static_cast<float>(b.x[k]);
        mtx[4 + k]  = static_cast<float>(b.y[k]);
        mtx[8 + k]  = static_cast<float>(b.z[k]);
        mtx[12 + k] = static_cast<float>(b.origin[k]);
    }
    mtx[15] = 1.0f;
    // The habitat turns by +ω about the hub's z (its floor moves toward H's +x; ω is below 0 where it is the other way), so the sky, in its frame, by −ω.
    const double turns = m_omega * clock / (2.0 * std::numbers::pi);
    const double a     = -m_frame.inward * 2.0 * std::numbers::pi * (turns - std::floor(turns));
    const float eye[4]  = {static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z), m_window_r};
    const float turn[4] = {static_cast<float>(std::cos(a)), static_cast<float>(std::sin(a)), m_moon, m_window_z};
    const uint64_t depth = reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS;

    bgfx::setTransform(mtx);
    bgfx::setUniform(u_eye, eye);
    bgfx::setUniform(u_turn, turn);
    bgfx::setTexture(0, s_moon, m_moon_tex);
    bgfx::setTexture(1, s_milky, m_milky_tex);
    bgfx::setVertexBuffer(0, m_disc);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_MSAA | depth);
    bgfx::submit(view, m_sky);

    // The furthest from the axis that a ray through the window can lean: the stars come in that order.
    const double lean = (rho + m_window_r) / in;
    const float  sine = static_cast<float>(lean / std::sqrt(1.0 + lean * lean));
    m_drawn = static_cast<uint32_t>(std::upper_bound(m_sines.begin(), m_sines.end(), sine) - m_sines.begin());
    if (!m_drawn) return;
    bgfx::setTransform(mtx);
    bgfx::setUniform(u_eye, eye);
    bgfx::setUniform(u_turn, turn);
    bgfx::setVertexBuffer(0, m_quad);
    bgfx::setInstanceDataBuffer(m_stars, 0, m_drawn);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_BLEND_ADD | BGFX_STATE_MSAA | depth);
    bgfx::submit(view, m_star);
}

} // namespace render
