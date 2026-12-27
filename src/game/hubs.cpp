#include "game/hubs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>

#include "world/formats.h"
#include "world/hub_interior.h"
#include "world/hub_models.h"
#include "world/pipes.h"

namespace game {

bool HubSystem::create(const world::Manifest& m, const world::HubInterior& interior)
{
    m_hubs.clear();
    m_axis.clear();
    m_people.clear();
    if (!m.hubs || m.hubs->ends.size() != interior.ends.size()) return false;
    const world::HubManifest& h = *m.hubs;
    if (std::fabs(interior.floor_radius - h.floor_radius) > 1e-3) {
        std::fprintf(stderr, "hubs: interior.json is for a floor %.2f m out, the manifest's is %.2f; "
                             "regenerate with tools/forma_hub.py\n", interior.floor_radius, double{h.floor_radius});
        return false;
    }
    const double omega = physics::RotatingFrame::for_radius(m.radius, m.spin).rate();
    for (size_t e = 0; e < h.ends.size(); ++e) {
        if (h.ends[e].works) break;     // no drum: such ends come last, so a hub's index is its end's
        const world::HubEndInterior& in = interior.ends[e];
        Hub hub;
        hub.frame_in_habitat = {m.radius, h.ends[e].apex_y, h.ends[e].inward};
        hub.map              = {interior.floor_radius, h.ends[e].inward};
        hub.spin             = h.spin;
        hub.omega            = omega;
        hub.frame            = {std::fabs(hub.spin), interior.floor_radius, double(m.spin)};   // it spins as the habitat does
        hub.depth[0]         = interior.depth[0];
        hub.depth[1]         = interior.depth[1];
        hub.ceiling          = interior.ceiling;
        hub.end              = h.drum_z1;
        hub.radius           = h.drum_radius;
        hub.bulkhead         = h.bulkhead;
        hub.bulkhead_glass   = h.bulkhead_glass;
        hub.door[0]          = h.door[0];
        hub.door[1]          = h.door[1];
        hub.hangar           = h.hangar;
        hub.lit              = in.lit;
        hub.has_spawn        = in.has_spawn;
        for (int k = 0; k < 3; ++k) hub.spawn[k] = in.spawn[k];
        hub.walls.build(interior, in);
        for (const world::HubPerson& p : in.people)
            m_people.push_back({p.name, p.look, p.seed, p.sits, {static_cast<int>(e), p.x, p.y, p.z}, p.yaw});
        m_hubs.push_back(std::move(hub));
    }
    return true;
}

namespace {

// A pipe as a twelve-sided tube, its cross-section carried along without twisting.
void add_pipe(physics::AxisWorld& to, const world::Pipe& pipe, double turn)
{
    constexpr int k_sides = 12;
    const double c = std::cos(turn), s = std::sin(turn);
    std::vector<float> ring[2], tris;
    double across[3] = {pipe.top[0], pipe.top[1], pipe.top[2]};
    const size_t n = pipe.stations.size();
    for (size_t k = 0; k < n; ++k) {
        const world::PipeStation& p = pipe.stations[k];
        const world::PipeStation &a = pipe.stations[k ? k - 1 : 0], &b = pipe.stations[std::min(k + 1, n - 1)];
        double t[3] = {double{b.x} - a.x, double{b.y} - a.y, double{b.z} - a.z};
        const double len = std::hypot(t[0], t[1], t[2]);
        if (len < 1e-9) continue;
        for (double& v : t) v /= len;
        const double lean = across[0] * t[0] + across[1] * t[1] + across[2] * t[2];
        for (int i = 0; i < 3; ++i) across[i] -= lean * t[i];
        const double al = std::hypot(across[0], across[1], across[2]);
        if (al < 1e-6) return;
        for (double& v : across) v /= al;
        const double side[3] = {t[1] * across[2] - t[2] * across[1], t[2] * across[0] - t[0] * across[2],
                                t[0] * across[1] - t[1] * across[0]};
        ring[1].clear();
        for (int i = 0; i < k_sides; ++i) {
            const double q = 2.0 * std::numbers::pi * i / k_sides, cq = p.r * std::cos(q), sq = p.r * std::sin(q);
            const double x = p.x + across[0] * cq + side[0] * sq, y = p.y + across[1] * cq + side[1] * sq;
            const double z = p.z + across[2] * cq + side[2] * sq;
            for (const double v : {c * x - s * y, s * x + c * y, z}) ring[1].push_back(static_cast<float>(v));
        }
        if (!ring[0].empty())
            for (int i = 0; i < k_sides; ++i) {
                const float *a0 = &ring[0][static_cast<size_t>(i) * 3], *a1 = &ring[0][static_cast<size_t>((i + 1) % k_sides) * 3];
                const float *b0 = &ring[1][static_cast<size_t>(i) * 3], *b1 = &ring[1][static_cast<size_t>((i + 1) % k_sides) * 3];
                for (const float* v : {a0, a1, b1, a0, b1, b0}) tris.insert(tris.end(), v, v + 3);
            }
        std::swap(ring[0], ring[1]);
    }
    to.add(tris.data(), tris.size() / 9);
}

void add_mesh(physics::AxisWorld& to, const world::PrototypeMesh& mesh)
{
    std::vector<float> tris;
    tris.reserve(mesh.indices.size() * 3);
    for (const uint32_t i : mesh.indices) tris.insert(tris.end(), mesh.vertices[i].pos, mesh.vertices[i].pos + 3);
    to.add(tris.data(), tris.size() / 9);
}

} // namespace

void HubSystem::gather_people(int hub, double x, double y, double alt, float reach, std::vector<physics::Tri>& out) const
{
    // As the people in the street, a box each; of those who sit, the bench is solid already, and their knees are in front of it.
    static const int k_faces[6][4] = {{0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 2, 3, 1}, {4, 5, 7, 6}};
    for (size_t k = 0; k < m_people.size(); ++k) {
        const Person& p = m_people[k];
        if (!(present >> k & 1) || p.at.hub != hub) continue;
        const double R = map(hub).floor_radius, kx = std::max(1.0, R - alt) / R, W = wrap(hub);
        double dx = p.at.x - x;
        dx = (dx - W * std::round(dx / W)) * kx;
        const double dy = p.at.y - y;
        if (std::fabs(dx) > reach + 1.0 || std::fabs(dy) > reach + 1.0) continue;
        const double fx = std::sin(p.yaw), fy = std::cos(p.yaw), w = 0.24;
        const double back = p.sits ? -0.1 : -0.18, front = p.sits ? 0.6 : 0.18, high = p.sits ? 1.3 : 1.75;
        float c[8][3];
        for (int i = 0; i < 8; ++i) {
            const double r = i & 1 ? w : -w, f = i & 2 ? front : back;
            c[i][0] = static_cast<float>(dx + fy * r + fx * f);
            c[i][1] = static_cast<float>(dy - fx * r + fy * f);
            c[i][2] = static_cast<float>((i & 4 ? high : 0.0) - alt);
        }
        for (const auto& f : k_faces)
            for (const auto& t : {std::array{f[0], f[1], f[2]}, std::array{f[0], f[2], f[3]}}) {
                physics::Tri tri;
                float* to[3] = {tri.a, tri.b, tri.c};
                for (size_t i = 0; i < 3; ++i) std::copy(c[t[i]], c[t[i]] + 3, to[i]);
                out.push_back(tri);
            }
    }
}

int HubSystem::person_in_view(const DrumPlace& eye, const double dir[3], double reach) const
{
    int    best   = -1;
    double best_t = reach;
    for (size_t k = 0; k < m_people.size(); ++k) {
        const Person& p = m_people[k];
        if (!(present >> k & 1) || p.at.hub != eye.hub) continue;
        const double W = wrap(eye.hub);
        double dx = p.at.x - eye.x;
        dx -= W * std::round(dx / W);
        const double dy = p.at.y - eye.y;
        // Anywhere from the knees to the crown will do: how near the look passes to the upright through them.
        const double low = p.sits ? 0.0 : 0.5, high = p.sits ? 0.9 : 1.8;
        const double flat = dir[0] * dir[0] + dir[1] * dir[1];
        if (flat < 1e-4) continue;
        const double t = (dx * dir[0] + dy * dir[1]) / flat, z = eye.alt + t * dir[2] - p.at.alt;
        if (t < 0.2 || t > best_t || std::hypot(dx - t * dir[0], dy - t * dir[1]) > 0.35 || z < low || z > high) continue;
        best   = static_cast<int>(k);
        best_t = t;
    }
    return best;
}

void HubSystem::add_solids(const world::Manifest& m, const world::HubModels& models,
                           const std::vector<world::PipeBundle>* pipes)
{
    m_axis.clear();
    if (!m.hubs || m.hubs->ends.size() != 2) return;
    m_map_h = m.map_h;
    m_axis.resize(2);
    for (size_t e = 0; e < 2; ++e) {
        const world::HubEnd& end = m.hubs->ends[e];
        m_axis_frames[e] = {m.radius, end.apex_y, end.inward};
        if (end.inward < 0) m_far_end = static_cast<int>(e);
        physics::AxisWorld& to = m_axis[e];
        to.begin(m.radius, m.column_radius, m.column_gap);
        // As drawn close to. The drum turns, and isn't in it.
        add_mesh(to, (end.works ? models.works : models.shell)[0].mesh);
        add_mesh(to, models.spar[0].mesh);
        if (pipes && e < pipes->size() && m.hubs->pipes.bundles > 0)
            for (int b = 0; b < m.hubs->pipes.bundles; ++b)
                for (const world::Pipe& p : (*pipes)[e].pipes)
                    add_pipe(to, p, 2.0 * std::numbers::pi * b / m.hubs->pipes.bundles);
        to.finish();
    }
}

double HubSystem::angle(int hub, double t) const
{
    const Hub& h = m_hubs[static_cast<size_t>(hub)];
    return world::drum_angle(h.spin, h.omega, h.map.inward, t);
}

void HubSystem::to_map(const DrumPlace& p, double& x, double& y, double& alt) const
{
    const Hub& h = m_hubs[static_cast<size_t>(p.hub)];
    const world::HubPoint q = world::turn_about_z(h.map.to_drum(p.x, p.y, p.alt), angle(p.hub, clock));
    h.frame_in_habitat.to_map(q, x, y, alt);
}

void HubSystem::ways_out(const DrumPlace& from, uint32_t open_bays, WaysOut& out) const
{
    out.first.clear();
    out.last.clear();
    const Hub& h = m_hubs[static_cast<size_t>(from.hub)];
    const auto disc = [](double radius, double z) {
        constexpr int k_round = 48;
        const double  over    = (radius + 0.1) / std::cos(std::numbers::pi / k_round);      // none of the circle is cut off
        std::vector<world::HubPoint> p;
        for (int k = 0; k < k_round; ++k) {
            const double a = 2.0 * std::numbers::pi * k / k_round;
            p.push_back({over * std::cos(a), over * std::sin(a), z});
        }
        return p;
    };
    const world::HubHangar& g     = h.hangar;
    const double            floor = h.map.floor_radius;
    // The middle of a bay, and of the doorway to it: out along its radius, and across that.
    const auto at = [&](int bay, double rho, double across, double z) {
        const double a = h.map.inward * 2.0 * std::numbers::pi * bay / g.bays + angle(from.hub, clock);
        return world::HubPoint{rho * std::cos(a) - across * std::sin(a), rho * std::sin(a) + across * std::cos(a), z};
    };
    if (h.door[0] > 0 && h.map.inward * from.y < h.bulkhead - 0.5) {
        out.first.push_back(disc(h.bulkhead_glass, h.bulkhead));
        const double half = 0.5 * h.door[0] + 0.1, top = floor - h.door[1] - 0.1;
        for (int k = 0; k < g.bays; ++k)
            out.first.push_back({at(k, floor, -half, h.bulkhead), at(k, floor, half, h.bulkhead), at(k, top, half, h.bulkhead), at(k, top, -half, h.bulkhead)});
    }
    out.last.push_back(disc(h.radius, h.end));
    // A trap door bends with the floor: the flat piece over its four edges, and that under its middle as wide.
    const double half = g.trap_half / floor, across = floor * std::sin(half);
    for (int k = 0; k < g.bays; ++k)
        if (open_bays >> k & 1)
            for (const double rho : {floor * std::cos(half), floor})
                out.last.push_back({at(k, rho, -across, g.trap_z[0]), at(k, rho, across, g.trap_z[0]), at(k, rho, across, g.trap_z[1]), at(k, rho, -across, g.trap_z[1])});
}

std::optional<DrumPlace> HubSystem::find(double x, double y, double alt) const
{
    for (size_t k = 0; k < m_hubs.size(); ++k) {
        const Hub& h = m_hubs[k];
        const world::HubPoint q = world::turn_about_z(h.frame_in_habitat.from_map(x, y, alt), -angle(static_cast<int>(k), clock));
        DrumPlace p{static_cast<int>(k), 0, 0, 0};
        h.map.from_drum(q, p.x, p.y, p.alt);
        const double depth = h.map.inward * p.y;
        if (depth > h.depth[0] && depth < h.depth[1] && p.alt > -0.5 && p.alt < h.ceiling) return p;
    }
    return std::nullopt;
}

bool HubSystem::within(int hub, double y) const
{
    const Hub&   h     = m_hubs[static_cast<size_t>(hub)];
    const double depth = h.map.inward * y;
    return depth > h.depth[0] - 1.0 && depth < h.depth[1] + 1.0;
}

void HubSystem::velocity_to_map(const DrumPlace& p, const float v[3], float out[3]) const
{
    const Hub& h = m_hubs[static_cast<size_t>(p.hub)];
    out[0] = v[0] + static_cast<float>((h.spin - h.omega) * (h.map.floor_radius - p.alt));
    out[1] = v[1];
    out[2] = v[2];
}

std::optional<HubSystem::Spawn> HubSystem::spawn() const
{
    for (size_t k = 0; k < m_hubs.size(); ++k)
        if (m_hubs[k].lit && m_hubs[k].has_spawn)
            return Spawn{{static_cast<int>(k), m_hubs[k].spawn[0], m_hubs[k].spawn[1], 0.0}, m_hubs[k].spawn[2]};
    return std::nullopt;
}

} // namespace game
