#include "render/outside.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include "render/shader.h"
#include "render/sky_window.h"
#include "render/surface_textures.h"

namespace render {

namespace {

constexpr float k_pi = std::numbers::pi_v<float>;

// To the Sun in the frame that doesn't turn (x the sky's east, y its south, z to the Moon): tools/sky.py's, 120 degrees west of
// the Moon, so it lights the Moon that the Heat Works' window shows and these hulls from the same side.
constexpr double k_sun[3] = {-0.8660, 0.0392, -0.4985};

// What a face is, for fs_outside.
enum Kind { Hull = 0, Radiator = 1, Metal = 2, Lamp = 3, Band = 4, Lattice = 5 };

struct Vertex { float p[3], n[3], uv[2]; };

struct Builder
{
    std::vector<Vertex>   v;
    std::vector<uint32_t> i;

    // Turned about z: (r, z) from one point to the next, smooth where `round`, else each stretch flat.
    void lathe(const std::vector<std::pair<float, float>>& profile, int sectors, Kind kind, bool round, float middle0 = 0, float middle1 = 0)
    {
        for (size_t k = 0; k + 1 < profile.size(); ++k) {
            const uint32_t first = static_cast<uint32_t>(v.size());
            const auto [r0, z0] = profile[k];
            const auto [r1, z1] = profile[k + 1];
            const float along = std::hypot(r1 - r0, z1 - z0);
            for (int s = 0; s <= sectors; ++s) {
                const float a = 2 * k_pi * static_cast<float>(s) / static_cast<float>(sectors), c = std::cos(a), sn = std::sin(a);
                for (const auto& [r, z] : {profile[k], profile[k + 1]}) {
                    float nr = (z1 - z0) / along, nz = -(r1 - r0) / along;
                    if (round) {
                        // Off the nearest point of the axis between the two caps' middles.
                        const float dz = z - std::clamp(z, middle0, middle1), l = std::hypot(r, dz);
                        nr = r / l, nz = dz / l;
                    }
                    v.push_back({{r * c, r * sn, z}, {nr * c, nr * sn, nz}, {static_cast<float>(kind), 0}});
                }
            }
            for (int s = 0; s < sectors; ++s) {
                const uint32_t a = first + 2 * static_cast<uint32_t>(s);
                for (const uint32_t q : {a, a + 1, a + 2, a + 1, a + 3, a + 2}) i.push_back(q);
            }
        }
    }
    // A box of half sizes h about c, turned by `a` about z round the origin.
    void box(const float c[3], const float h[3], Kind kind, float a = 0, float extra = 0)
    {
        const float ca = std::cos(a), sa = std::sin(a);
        const auto turn = [&](float x, float y, float z, float out[3]) { out[0] = ca * x - sa * y, out[1] = sa * x + ca * y, out[2] = z; };
        for (int axis = 0; axis < 3; ++axis)
            for (const float side : {-1.0f, 1.0f}) {
                const uint32_t first = static_cast<uint32_t>(v.size());
                const int      u = (axis + 1) % 3, w = (axis + 2) % 3;
                for (int k = 0; k < 4; ++k) {
                    float p[3], n[3] = {0, 0, 0};
                    p[axis] = c[axis] + side * h[axis];
                    p[u]    = c[u] + (k & 1 ? h[u] : -h[u]);
                    p[w]    = c[w] + (k & 2 ? h[w] : -h[w]);
                    n[axis] = side;
                    Vertex q{{}, {}, {static_cast<float>(kind), extra}};
                    turn(p[0], p[1], p[2], q.p);
                    turn(n[0], n[1], n[2], q.n);
                    v.push_back(q);
                }
                for (const uint32_t q : {first, first + 1, first + 2, first + 1, first + 3, first + 2}) i.push_back(q);
            }
    }
};

template <class T> void drop(T& h)
{
    if (bgfx::isValid(h)) bgfx::destroy(h);
    h = BGFX_INVALID_HANDLE;
}

} // namespace

bool Outside::create(const world::Manifest& m, const std::string& assets_dir)
{
    if (!m.hubs || m.hubs->ends.size() < 2) return false;
    m_radius = static_cast<float>(m.radius);
    m_length = static_cast<float>(std::fabs(m.hubs->ends[0].apex_y - m.hubs->ends[1].apex_y));

    const std::string dir = assets_dir + "/textures/sky/";
    std::vector<float> stars;
    if (!load_stars(dir + "stars.bin", false, stars, m_moon) || !load_stars(dir + "stars_back.bin", true, stars, m_earth)) return false;
    m_hull = load_program("vs_outside.sc", "fs_outside.sc");
    m_dome = load_program("vs_dome.sc", "fs_dome.sc");
    m_star = load_program("vs_dome_star.sc", "fs_star.sc");
    if (!ready()) {
        destroy();
        return false;
    }

    // The hub's frame: z from the north pole of the inside, along the axis, to the south one.
    const float R = m_radius, out = R + 10.0f, south = m_length - R;        // the caps' middles are at z = R and there
    Builder b;
    std::vector<std::pair<float, float>> hull;
    constexpr int k_cap = 44, k_barrel = 16;
    for (int k = 0; k <= k_cap; ++k) {
        const float x = static_cast<float>(k) / k_cap, a = 0.5f * k_pi * x * (0.35f + 0.65f * x);     // closer together at the pole
        hull.push_back({out * std::sin(a), R - out * std::cos(a)});
    }
    for (int k = 1; k < k_barrel; ++k) hull.push_back({out, R + (south - R) * static_cast<float>(k) / k_barrel});
    for (int k = k_cap; k >= 0; --k) hull.push_back({hull[static_cast<size_t>(k)].first, m_length - hull[static_cast<size_t>(k)].second});
    b.lathe(hull, 192, Hull, true, R, south);
    // The radiators (docs/CLIMATE.md): two blades trailing from the south end, as wide as the cylinder, clear of the window
    // between them, 13 km beyond the pole.
    for (const float side : {-400.0f, 400.0f}) {
        const float c[3] = {0, side, south + 0.5f * (R + 13000.0f)}, h[3] = {R, 6.0f, 0.5f * (R + 13000.0f)};
        b.box(c, h, Radiator);
    }
    // Round the lock, which is the hub's own (tools/forma_hub.py): a collar, a kerb, and lights to come in by.
    b.lathe({{7.6f, -9.0f}, {7.6f, -20.0f}, {6.4f, -21.0f}, {6.0f, -21.0f}, {6.0f, -9.0f}}, 48, Metal, false);
    b.lathe({{40.0f, -9.0f}, {40.0f, -13.5f}, {43.0f, -13.5f}, {45.0f, -9.0f}}, 64, Metal, false);
    for (int k = 0; k < 12; ++k) {
        const float a = 2 * k_pi * static_cast<float>(k) / 12;
        const float c0[3] = {6.9f, 0, -21.05f}, h0[3] = {0.18f, 0.18f, 0.12f}, c1[3] = {41.5f, 0, -13.6f}, h1[3] = {0.7f, 0.7f, 0.3f};
        b.box(c0, h0, Lamp, a, 1.0f);
        b.box(c1, h1, Lamp, a + 0.13f, 2.0f);
        for (int j = 0; j < 6; ++j) {
            const float c2[3] = {12.0f + 5.0f * static_cast<float>(j), 0, -10.6f}, h2[3] = {0.35f, 0.35f, 0.3f};
            b.box(c2, h2, Lamp, a, 3.0f + static_cast<float>(j));      // running inward
        }
    }
    m_cylinder = {0, static_cast<uint32_t>(b.i.size())};
    // What stands still between the two, which turn against each other: a band round each at either end, and two lattice beams
    // from one to the other. It keeps their axes to the Moon, which neither would do alone.
    const float twin = 12000.0f;
    for (const float z : {R + 420.0f, south - 420.0f}) {
        for (const float y : {0.0f, twin}) {
            const size_t first = b.v.size();
            const float  r0 = R + 26.0f, r1 = R + 150.0f;
            b.lathe({{r0, z - 130}, {r1, z - 90}, {r1, z + 90}, {r0, z + 130}, {r0, z - 130}}, 160, Band, false);
            for (size_t k = first; k < b.v.size(); ++k) b.v[k].p[1] += y;
        }
        for (const float x : {-1500.0f, 1500.0f}) {
            const float c[3] = {x, 0.5f * twin, z}, h[3] = {55.0f, 0.5f * twin - 3850.0f, 55.0f};
            b.box(c, h, Lattice);
        }
    }
    m_frame = {m_cylinder.count, static_cast<uint32_t>(b.i.size()) - m_cylinder.count};

    bgfx::VertexLayout layout;
    layout.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).add(bgfx::Attrib::Normal, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float).end();
    m_vb = bgfx::createVertexBuffer(bgfx::copy(b.v.data(), static_cast<uint32_t>(b.v.size() * sizeof(Vertex))), layout);
    m_ib = bgfx::createIndexBuffer(bgfx::copy(b.i.data(), static_cast<uint32_t>(b.i.size() * sizeof(uint32_t))), BGFX_BUFFER_INDEX32);

    // All round the eye: a cube does, since what is drawn on it goes by the direction.
    bgfx::VertexLayout position;
    position.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();
    std::vector<float> cube;
    for (int axis = 0; axis < 3; ++axis)
        for (const float side : {-1.0f, 1.0f})
            for (const int k : {0, 1, 2, 1, 3, 2}) {
                float p[3];
                p[axis] = side, p[(axis + 1) % 3] = k & 1 ? 1.0f : -1.0f, p[(axis + 2) % 3] = k & 2 ? 1.0f : -1.0f;
                cube.insert(cube.end(), p, p + 3);
            }
    m_ball = bgfx::createVertexBuffer(bgfx::copy(cube.data(), static_cast<uint32_t>(cube.size() * sizeof(float))), position);
    const float corners[6][3] = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, -1, 0}, {1, 1, 0}, {-1, 1, 0}};
    m_quad = bgfx::createVertexBuffer(bgfx::copy(corners, sizeof(corners)), position);
    bgfx::VertexLayout inst;
    inst.begin().add(bgfx::Attrib::TexCoord7, 4, bgfx::AttribType::Float).add(bgfx::Attrib::TexCoord6, 4, bgfx::AttribType::Float).end();
    m_star_count = static_cast<uint32_t>(stars.size() / 8);
    m_stars = bgfx::createVertexBuffer(bgfx::copy(stars.data(), static_cast<uint32_t>(stars.size() * sizeof(float))), inst);

    m_moon_tex  = load_detail_texture(dir + "moon.dds");
    m_milky_tex = load_detail_texture(dir + "milkyway.dds");
    m_back_tex  = load_detail_texture(dir + "milkyway_back.dds");
    s_moon   = bgfx::createUniform("s_moon",   bgfx::UniformType::Sampler);
    s_milky  = bgfx::createUniform("s_milky",  bgfx::UniformType::Sampler);
    s_back   = bgfx::createUniform("s_back",   bgfx::UniformType::Sampler);
    u_sun    = bgfx::createUniform("u_sun",    bgfx::UniformType::Vec4);
    u_hull   = bgfx::createUniform("u_hull",   bgfx::UniformType::Vec4);
    u_accent = bgfx::createUniform("u_accent", bgfx::UniformType::Vec4);
    return true;
}

void Outside::destroy()
{
    drop(m_vb), drop(m_ib), drop(m_ball), drop(m_quad), drop(m_stars);
    drop(m_moon_tex), drop(m_milky_tex), drop(m_back_tex);
    drop(m_hull), drop(m_dome), drop(m_star);
    drop(s_moon), drop(s_milky), drop(s_back), drop(u_sun), drop(u_hull), drop(u_accent);
}

void Outside::submit(bgfx::ViewId view, const OutsideView& at, bool reversed_z)
{
    if (!ready()) return;
    // From an object whose axes are the hub's turned by `turn` about z, and its origin at o there, to render space. Without an
    // endless far plane all of it is drawn nearer and smaller, which looks the same.
    const auto place = [&](double turn, const double o[3], double scale, float mtx[16]) {
        const double c = std::cos(turn), s = std::sin(turn);
        const double d[3] = {o[0] - at.eye.x, o[1] - at.eye.y, o[2] - at.eye.z};
        for (int k = 0; k < 3; ++k) {
            mtx[k]      = static_cast<float>(scale * (c * at.axes.x[k] + s * at.axes.y[k]));
            mtx[4 + k]  = static_cast<float>(scale * (c * at.axes.y[k] - s * at.axes.x[k]));
            mtx[8 + k]  = static_cast<float>(scale * at.axes.z[k]);
            mtx[12 + k] = static_cast<float>(scale * (d[0] * at.axes.x[k] + d[1] * at.axes.y[k] + d[2] * at.axes.z[k]));
            mtx[3 + 4 * k] = 0.0f;
        }
        mtx[15] = 1.0f;
    };
    const uint64_t depth = reversed_z ? BGFX_STATE_DEPTH_TEST_GREATER : BGFX_STATE_DEPTH_TEST_LESS;
    const double   th = at.inertial, ct = std::cos(th), st = std::sin(th);
    float mtx[16];

    // The sky: east, north and away from the Moon, which in the frame that doesn't turn are x, −y and −z.
    const double far_off = reversed_z ? 1.0e6 : 2.2e4;
    const double sky[3][3] = {{ct, st, 0}, {st, -ct, 0}, {0, 0, -1}};
    for (int a = 0; a < 3; ++a) {
        for (int k = 0; k < 3; ++k)
            mtx[4 * a + k] = static_cast<float>(far_off * (sky[a][0] * at.axes.x[k] + sky[a][1] * at.axes.y[k] + sky[a][2] * at.axes.z[k]));
        mtx[4 * a + 3] = 0.0f;
        mtx[12 + a]    = 0.0f;
    }
    mtx[15] = 1.0f;
    const float sun_sky[4] = {static_cast<float>(k_sun[0]), static_cast<float>(-k_sun[1]), static_cast<float>(-k_sun[2]), 0.0f};
    const float discs[4]   = {m_moon, m_earth, 0.0f, 0.0f};
    bgfx::setTransform(mtx);
    bgfx::setUniform(u_sun, sun_sky);
    bgfx::setUniform(u_hull, discs);
    bgfx::setTexture(0, s_moon, m_moon_tex);
    bgfx::setTexture(1, s_milky, m_milky_tex);
    bgfx::setTexture(2, s_back, m_back_tex);
    bgfx::setVertexBuffer(0, m_ball);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_MSAA | depth);
    bgfx::submit(view, m_dome);
    bgfx::setTransform(mtx);
    bgfx::setVertexBuffer(0, m_quad);
    bgfx::setInstanceDataBuffer(m_stars, 0, m_star_count);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_BLEND_ADD | BGFX_STATE_MSAA | depth);
    bgfx::submit(view, m_star);

    // The one ahead, whose frame is the hub's; the other, which turns the other way; and what is between them.
    const double other[3] = {-st * at.twin_y, ct * at.twin_y, 0}, none[3] = {0, 0, 0};
    struct Draw { const Part* part; double turn; const double* o; double sun; float home; float rgb[3]; };
    const Draw draws[] = {{&m_cylinder, 0.0, none, th, 1.0f, {0.85f, 0.36f, 0.10f}}, {&m_cylinder, 2.0 * th, other, -th, 0.0f, {0.10f, 0.42f, 0.66f}},
                          {&m_frame, th, none, 0.0, 0.0f, {0.8f, 0.8f, 0.8f}}};
    const double scale = reversed_z ? 1.0 : 0.25;
    for (const Draw& d : draws) {
        place(d.turn, d.o, scale, mtx);
        const double c = std::cos(d.sun), s = std::sin(d.sun);
        const float sun[4]    = {static_cast<float>(c * k_sun[0] - s * k_sun[1]), static_cast<float>(s * k_sun[0] + c * k_sun[1]),
                                 static_cast<float>(k_sun[2]), static_cast<float>(std::fmod(at.clock, 600.0))};
        const float hull[4]   = {m_radius, m_length, d.home, static_cast<float>(at.pixel / scale)};
        const float accent[4] = {d.rgb[0], d.rgb[1], d.rgb[2], 0.0f};
        bgfx::setTransform(mtx);
        bgfx::setUniform(u_sun, sun);
        bgfx::setUniform(u_hull, hull);
        bgfx::setUniform(u_accent, accent);
        bgfx::setVertexBuffer(0, m_vb);
        bgfx::setIndexBuffer(m_ib, d.part->first, d.part->count);
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_MSAA | depth);
        bgfx::submit(view, m_hull);
    }
}

} // namespace render
