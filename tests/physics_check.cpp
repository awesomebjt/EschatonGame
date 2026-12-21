// Headless checks for the player capsule against the real exported world: no
// window, no GPU. Loads world/, builds collision, runs scripted scenarios through
// the same ECS player code the game uses, and prints PASS/FAIL per scenario.
//
//   ./build/physics_check [world dir]      (default: the source tree's world/)

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numbers>
#include <cstdio>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "game/player.h"
#include "game/trains.h"
#include "physics/character.h"
#include "physics/collision_world.h"
#include "physics/rotating_frame.h"
#include "world/world_loader.h"
#include "world/wrap.h"

namespace {

int g_failures = 0;

void check(bool ok, const char* name, const char* detail)
{
    std::printf("%s  %-34s %s\n", ok ? "PASS" : "FAIL", name, detail);
    if (!ok) ++g_failures;
}

struct Sim
{
    entt::registry                 reg;
    entt::entity                   player = entt::null;
    const physics::CollisionWorld& world;
    physics::RotatingFrame         frame;
    double                         map_h;
    float                          worst_penetration = 0;
    double                         min_clearance     = 1e9;   // feet above the ground under them
    game::TrainSystem*             trains = nullptr;          // run() advances their clock

    Sim(const physics::CollisionWorld& w, const world::Manifest& m)
        : world(w), frame(physics::RotatingFrame::for_radius(m.radius)), map_h(m.map_h)
    {
        player = game::spawn_player(reg, m.radius, 0, 0, 0);
    }

    game::PlayerView view() const { return game::player_view(reg, player, frame.radius); }

    void place(double x, double y, double alt) { game::place_player(reg, player, frame.radius, x, y, alt); }

    // Runs `secs` of 120 Hz steps, sampling penetration after each frame-sized slice.
    void run(double secs, float forward = 0, float right = 0, float yaw = 0, bool jump = false,
             bool sprint = false)
    {
        game::PlayerInput in;
        in.forward = forward;
        in.right   = right;
        in.yaw     = yaw;
        in.sprint  = sprint;
        if (jump) game::queue_jump(reg, player);
        std::vector<physics::Tri> tris;
        for (double t = 0; t < secs - 1e-9; t += 1.0 / 60.0) {
            const double dt = std::min(1.0 / 60.0, secs - t);
            if (trains) trains->clock += dt;
            game::update_player(reg, player, in, world, frame, map_h, dt, trains);
            const game::PlayerView v = view();
            tris.clear();
            world.gather(v.x, v.y, v.alt, 1.0f, tris);
            worst_penetration = std::max(worst_penetration, physics::capsule_penetration(tris, {}));
            if (auto g = world.raycast_down(v.x, v.y, v.alt + 0.5))
                min_clearance = std::min(min_clearance, v.alt - g->alt);
        }
    }
};

// A building instance's local point in map coordinates.
void building_to_map(const world::Manifest& m, const world::BuildingInstance& b, double lx, double ly,
                     double& x, double& y)
{
    const double c = std::cos(b.rot), s = std::sin(b.rot);
    x = world::wrap_x((b.col + 0.5) * m.chunk_x + b.x + c * lx - s * ly);
    y = (b.row + 0.5) * m.chunk_y + b.y + s * lx + c * ly;
}

void map_to_building(const world::Manifest& m, const world::BuildingInstance& b, double x, double y,
                     double& lx, double& ly)
{
    const double dx = world::wrap_dx(x - ((b.col + 0.5) * m.chunk_x + b.x));
    const double dy = y - ((b.row + 0.5) * m.chunk_y + b.y);
    const double c = std::cos(b.rot), s = std::sin(b.rot);
    lx = c * dx + s * dy;
    ly = -s * dx + c * dy;
}

} // namespace

int main(int argc, char** argv)
{
    using clock = std::chrono::steady_clock;
    const char* world_dir = argc > 1 ? argv[1] : WORLD_DIR;
    const auto  t0        = clock::now();
    auto w = world::load_world(world_dir);
    if (!w) {
        std::fprintf(stderr, "could not load %s\n", world_dir);
        return 2;
    }
    physics::CollisionWorld cw;
    const auto t1 = clock::now();
    if (!cw.build(*w)) return 2;
    const auto t2 = clock::now();
    const world::Manifest& m = w->manifest;
    std::printf("world %.2f s, collision build %.2f s\n",
                std::chrono::duration<double>(t1 - t0).count(), std::chrono::duration<double>(t2 - t1).count());

    char buf[256];

    // -- Spawn and settle --------------------------------------------------------
    {
        Sim sim(cw, m);
        double x = 0.5 * m.map_w, y = 0.5 * m.map_h, alt = 0;
        const bool found = game::find_spawn(cw, x, y, alt);
        sim.place(x, y, alt);
        sim.run(2.0);
        const auto v = sim.view();
        std::snprintf(buf, sizeof buf, "at (%.1f, %.1f) alt %.3f, %s", v.x, v.y, v.alt,
                      v.grounded ? "grounded" : "airborne");
        check(found && v.grounded && std::fabs(v.alt - alt) < 0.3, "spawn settles on the street", buf);

        // Wander: sprint in eight directions for 15 s each from the spawn.
        float worst = 0;
        double lowest = 1e9;
        for (int k = 0; k < 8; ++k) {
            sim.place(x, y, alt);
            sim.worst_penetration = 0;
            sim.min_clearance = 1e9;
            sim.run(15.0, 1.0f, 0.3f, static_cast<float>(k * std::numbers::pi / 4));
            worst  = std::max(worst, sim.worst_penetration);
            lowest = std::min(lowest, sim.min_clearance);
        }
        std::snprintf(buf, sizeof buf, "worst penetration %.3f m, lowest clearance %.3f m", worst, lowest);
        check(worst < 0.03f && lowest > -0.05, "8 x 15 s wander stays out of walls", buf);
    }

    // -- Buildings: a solid wall, and a courtyard passage --------------------------
    {
        // Prototype extents per type, for the depth of the courtyard.
        std::vector<float> depth(w->prototypes.size(), 0);
        for (size_t t = 0; t < w->prototypes.size(); ++t)
            for (const auto& v : w->prototypes[t].collision.vertices) depth[t] = std::max(depth[t], v.pos[1]);

        auto pick_solid = [&]() -> std::pair<size_t, const world::BuildingInstance*> {
            for (size_t t = 0; t < w->buildings.size(); ++t)
                if (!m.building_types[t].courtyard && !w->buildings[t].empty())
                    return {t, &w->buildings[t][w->buildings[t].size() / 2]};
            return {0, nullptr};
        };

        // Facing a solid building's front from 3 m out, walk into it for 3 s. Aim at
        // the first window bay (2.5 m off centre): windows are glazed, so solid, while
        // the centre of the street wall is the door.
        if (auto [type, b] = pick_solid(); b) {
            Sim sim(cw, m);
            double x, y;
            building_to_map(m, *b, 2.5, -3, x, y);
            sim.place(x, y, 0.1);
            sim.run(0.5);
            sim.run(3.0, 1.0f, 0, -b->rot);
            const auto v = sim.view();
            double lx, ly;
            map_to_building(m, *b, v.x, v.y, lx, ly);
            std::snprintf(buf, sizeof buf, "%s: stopped at local y %.2f (wall at 0), penetration %.3f",
                          m.building_types[type].name.c_str(), ly, sim.worst_penetration);
            check(ly < -0.25 && ly > -0.5 && sim.worst_penetration < 0.03f, "wall stops the capsule", buf);
        }

        // The street door (1.6 m wide at x = 0): walk in and keep going for 3 s.
        if (auto [type, b] = pick_solid(); b) {
            Sim sim(cw, m);
            double x, y;
            building_to_map(m, *b, 0, -3, x, y);
            sim.place(x, y, 0.1);
            sim.run(0.5);
            sim.run(3.0, 1.0f, 0, -b->rot);
            const auto v = sim.view();
            double lx, ly;
            map_to_building(m, *b, v.x, v.y, lx, ly);
            std::snprintf(buf, sizeof buf, "%s: reached local y %.1f (depth %.0f), penetration %.3f",
                          m.building_types[type].name.c_str(), ly, depth[type],
                          sim.worst_penetration);
            check(ly > 2 && ly < depth[type] && sim.worst_penetration < 0.03f,
                  "walks in through a door", buf);
        }

        // Same toward every courtyard type's passage (2 m wide at x = 0): the arcade behind
        // it must not stand a pillar in the way.
        for (size_t type = 0; type < w->buildings.size(); ++type) {
            if (!m.building_types[type].courtyard || w->buildings[type].empty()) continue;
            const world::BuildingInstance* b = &w->buildings[type][w->buildings[type].size() / 2];
            Sim sim(cw, m);
            double x, y;
            building_to_map(m, *b, 0, -3, x, y);
            sim.place(x, y, 0.1);
            sim.run(0.5);
            sim.run(5.0, 1.0f, 0, -b->rot);
            const auto v = sim.view();
            double lx, ly;
            map_to_building(m, *b, v.x, v.y, lx, ly);
            std::snprintf(buf, sizeof buf, "%s: reached local y %.1f (courtyard 10..%.0f), penetration %.3f",
                          m.building_types[type].name.c_str(), ly, depth[type] - 10,
                          sim.worst_penetration);
            check(ly > 10 && ly < depth[type] - 10 && sim.worst_penetration < 0.03f,
                  "walks through a courtyard passage", buf);
        }
    }

    // -- Skyscrapers: into every type's lobby ------------------------------------------
    {
        int         types = 0, shut = 0;
        float       worst = 0;
        double      least = 1e9;
        const char* name  = "";
        for (size_t type = 0; type < w->buildings.size(); ++type) {
            if (!m.building_types[type].tower || w->buildings[type].empty()) continue;
            const world::BuildingInstance& b = w->buildings[type][w->buildings[type].size() / 2];
            ++types;
            // The doors are in the bays about the middle: one of them there, or either side of it.
            double in = -3;
            for (const double door : {0.0, 2.0}) {
                Sim sim(cw, m);
                double x, y, lx, ly;
                building_to_map(m, b, door, -3, x, y);
                sim.place(x, y, 0.1);
                sim.run(0.5);
                sim.run(3.0, 1.0f, 0, -b.rot);
                const auto v = sim.view();
                map_to_building(m, b, v.x, v.y, lx, ly);
                in    = std::max(in, ly);
                worst = std::max(worst, sim.worst_penetration);
            }
            least = std::min(least, in);
            if (in < 2) {
                ++shut;
                name = m.building_types[type].name.c_str();
            }
        }
        if (types) {
            std::snprintf(buf, sizeof buf, "%d types, %d shut %s, %.1f m in or more, penetration %.3f", types, shut, name,
                          least, worst);
            check(shut == 0 && worst < 0.03f, "walks into the skyscrapers' lobbies", buf);
        }
    }

    // -- Jump and fall: height, and Coriolis drift --------------------------------
    {
        Sim sim(cw, m);
        double x = 0.5 * m.map_w, y = 0.5 * m.map_h, alt = 0;
        game::find_spawn(cw, x, y, alt);
        sim.place(x, y, alt);
        sim.run(1.0);
        const double base = sim.view().alt;
        game::queue_jump(sim.reg, sim.player);
        double apex = base;
        for (int k = 0; k < 120; ++k) {
            sim.run(1.0 / 120.0);
            apex = std::max(apex, sim.view().alt);
        }
        sim.run(1.0);
        std::snprintf(buf, sizeof buf, "apex %.2f m, %s after", apex - base,
                      sim.view().grounded ? "grounded" : "airborne");
        check(apex - base > 1.1 && apex - base < 1.5 && sim.view().grounded, "jump height ~1.3 m", buf);

        // Drop from 100 m. A falling body keeps the slower tangential speed of its
        // starting radius, so the floor overtakes it: it lands anti-spinward (−x).
        // For h << R the classic estimate is (2/3)·ω·sqrt(2h³/g).
        const double h = 100.0;
        sim.place(x, y, base + h);
        double t = 0;
        while (!sim.view().grounded && t < 20) {
            sim.run(1.0 / 120.0);
            t += 1.0 / 120.0;
        }
        const auto   v        = sim.view();
        const double drift    = world::wrap_dx(v.x - x);
        // It may drift onto a roof, so judge against the height actually fallen.
        const double fallen   = base + h - v.alt;
        const double estimate = -2.0 / 3.0 * sim.frame.omega * std::sqrt(2.0 * fallen * fallen * fallen / 9.81);
        std::snprintf(buf, sizeof buf, "fell %.1f s to alt %.1f, drift %+.2f m (estimate %+.2f), axial %+.3f m",
                      t, v.alt, drift, estimate, v.y - y);
        check(drift < 0.8 * estimate && drift > 1.2 * estimate && std::fabs(v.y - y) < 0.01,
              "100 m drop drifts anti-spinward", buf);
    }

    // -- Trees: a park tree's trunk stops the capsule ----------------------------------
    if (!w->trees.empty()) {
        const world::TreeSet& ts = w->trees;
        // A lone tree: in a chunk with few trees (a park, not a forest), tall enough to
        // walk into, standing on flat ground with nothing in the 3 m before it.
        bool tested = false;
        for (int j = ts.rows / 2; j < ts.rows && !tested; ++j) {
            for (int i = 0; i < ts.columns && !tested; ++i) {
                uint32_t n = 0;
                for (size_t s = 0; s < ts.species_count(); ++s) n += ts.count(i, j, s);
                if (n == 0 || n > 60) continue;
                for (size_t s = 0; s < ts.species_count() && !tested; ++s) {
                    const world::TreeSpecies& sp = ts.species[s];
                    for (uint32_t k = ts.first(i, j, s); k < ts.end(i, j, s) && !tested; ++k) {
                        const world::TreeInstance& t = ts.instances[k];
                        if (sp.collision_height * t.scale < 2.5f || t.z > 0.01f) continue;
                        const double tx = world::wrap_x((i + 0.5) * m.chunk_x + t.x);
                        const double ty = (j + 0.5) * m.chunk_y + t.y;
                        bool clear = true;
                        for (double d = 0.5; d <= 3.0 && clear; d += 0.5) {
                            const auto g = cw.raycast_down(tx - d, ty, 2.0);
                            clear = g && std::fabs(g->alt) < 0.05 && !g->building;
                        }
                        if (!clear) continue;
                        tested = true;
                        Sim sim(cw, m);
                        sim.place(tx - 3.0, ty, 0.0);
                        sim.run(0.5);
                        sim.worst_penetration = 0;
                        sim.run(3.0, 1.0f, 0, static_cast<float>(std::numbers::pi / 2));   // toward +x
                        const auto   v = sim.view();
                        const double d = std::hypot(world::wrap_dx(v.x - tx), v.y - ty);
                        const double r = sp.trunk_radius * t.scale;   // modelled; it collides ~15% wider
                        std::snprintf(buf, sizeof buf, "%s, trunk r %.2f m: stopped %.2f m from its axis, "
                                      "penetration %.3f", sp.name.c_str(), r, d, sim.worst_penetration);
                        check(d > r + 0.25 && d < 1.3 * r + 0.4 && v.x < tx && sim.worst_penetration < 0.03f,
                              "a tree trunk stops the capsule", buf);
                    }
                }
            }
        }
        if (!tested) check(false, "a tree trunk stops the capsule", "no lone park tree found");
    }

    // -- Trees: the capsule fits between any two trunks ----------------------------------
    // Touching two trunks at once, the capsule can wedge between them and a straight run
    // stops dead. tools/place_trees.py keeps 0.8 m of air between trunk colliders so it
    // never can; check every pair, then walk through the tightest one.
    if (!w->trees.empty()) {
        const world::TreeSet& ts      = w->trees;
        const float           capsule = 2.0f * physics::CapsuleShape{}.radius;
        struct Trunk { double x, y; float r, h; uint32_t species; };
        std::vector<Trunk> trunks;
        trunks.reserve(ts.instances.size());
        float rmax = 0;
        for (int j = 0; j < ts.rows; ++j)
            for (int i = 0; i < ts.columns; ++i)
                for (size_t s = 0; s < ts.species_count(); ++s)
                    for (uint32_t k = ts.first(i, j, s); k < ts.end(i, j, s); ++k) {
                        const world::TreeInstance& t  = ts.instances[k];
                        const world::TreeSpecies&  sp = ts.species[s];
                        trunks.push_back({world::wrap_x((i + 0.5) * m.chunk_x + t.x), (j + 0.5) * m.chunk_y + t.y,
                                          sp.trunk_radius * physics::k_trunk_margin * t.scale,
                                          sp.collision_height * t.scale, static_cast<uint32_t>(s)});
                        rmax = std::max(rmax, trunks.back().r);
                    }
        // Cells at least as wide as two trunks and a metre, so close pairs are neighbours.
        const double reach = 2.0 * rmax + 1.0;
        const int    ncx   = static_cast<int>(m.map_w / reach);
        const double cell_w = m.map_w / ncx;
        auto cell_of = [&](double x, double y, int dx, int dy) {
            const int64_t cx = ((static_cast<int64_t>(std::floor(x / cell_w)) + dx) % ncx + ncx) % ncx;
            return (static_cast<int64_t>(std::floor(y / reach)) + dy) * ncx + cx;
        };
        std::vector<std::pair<int64_t, uint32_t>> keyed(trunks.size());
        for (uint32_t n = 0; n < trunks.size(); ++n) keyed[n] = {cell_of(trunks[n].x, trunks[n].y, 0, 0), n};
        std::sort(keyed.begin(), keyed.end());
        auto in_cell = [&](int64_t key, auto&& fn) {
            for (auto it = std::lower_bound(keyed.begin(), keyed.end(), std::pair<int64_t, uint32_t>{key, 0});
                 it != keyed.end() && it->first == key; ++it)
                fn(it->second);
        };
        auto gap_between = [&](const Trunk& a, const Trunk& b) {
            return std::hypot(world::wrap_dx(b.x - a.x), b.y - a.y) - a.r - b.r;
        };

        struct Pair { double gap; uint32_t a, b; };
        std::vector<Pair> tight;   // under a metre of air
        size_t too_close = 0;
        double narrowest = 1e9;
        static constexpr int k_ahead[5][2] = {{0, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};   // each pair once
        for (uint32_t n = 0; n < trunks.size(); ++n)
            for (const auto& o : k_ahead)
                in_cell(cell_of(trunks[n].x, trunks[n].y, o[0], o[1]), [&](uint32_t q) {
                    if (o[0] == 0 && o[1] == 0 && q <= n) return;
                    const double g = gap_between(trunks[n], trunks[q]);
                    narrowest = std::min(narrowest, g);
                    if (g < capsule) ++too_close;
                    if (g < 1.0) tight.push_back({g, n, q});
                });
        std::snprintf(buf, sizeof buf, "%zu trunks: narrowest gap %.2f m, %zu pairs under the %.1f m capsule",
                      trunks.size(), narrowest, too_close, capsule);
        check(too_close == 0, "the capsule fits between any two trunks", buf);

        // The tightest pair with flat ground and no other trunk near the way through.
        std::sort(tight.begin(), tight.end(), [](const Pair& a, const Pair& b) { return a.gap < b.gap; });
        bool walked = false;
        for (const Pair& p : tight) {
            const Trunk& A = trunks[p.a];
            const Trunk& B = trunks[p.b];
            if (std::min(A.h, B.h) < 2.0f) continue;
            const double ax = world::wrap_dx(B.x - A.x), ay = B.y - A.y, len = std::hypot(ax, ay);
            const double dx = -ay / len, dy = ax / len;              // the way through
            const double mx = world::wrap_x(A.x + 0.5 * ax), my = A.y + 0.5 * ay;
            bool clear = true;
            for (double s = -3.0; s <= 3.0 && clear; s += 0.5) {
                const auto g = cw.raycast_down(world::wrap_x(mx + s * dx), my + s * dy, 2.0);
                clear = g && std::fabs(g->alt) < 0.05 && !g->building;
            }
            for (int ox = -2; ox <= 2 && clear; ++ox)
                for (int oy = -2; oy <= 2 && clear; ++oy)
                    in_cell(cell_of(mx, my, ox, oy), [&](uint32_t q) {
                        if (q == p.a || q == p.b) return;
                        const double qx = world::wrap_dx(trunks[q].x - mx), qy = trunks[q].y - my;
                        const double along = std::clamp(qx * dx + qy * dy, -3.0, 3.0);
                        if (std::hypot(qx - along * dx, qy - along * dy) < trunks[q].r + capsule)
                            clear = false;
                    });
            if (!clear) continue;
            walked = true;
            Sim sim(cw, m);
            sim.place(world::wrap_x(mx - 2.5 * dx), my - 2.5 * dy, 0.0);
            sim.run(0.5);
            sim.worst_penetration = 0;
            // Where it crosses the line through both trunks: between them, or around?
            // (Sliding around the pair also ends up past it.)
            double along = -2.5, crossed = 1e9;
            for (int k = 0; k < 100; ++k) {
                sim.run(0.05, 1.0f, 0, static_cast<float>(std::atan2(dx, dy)));
                const auto   v   = sim.view();
                const double rx  = world::wrap_dx(v.x - mx), ry = v.y - my;
                const double now = rx * dx + ry * dy;
                if (along < 0 && now >= 0 && crossed > 1e8) crossed = (rx * ax + ry * ay) / len;
                along = now;
            }
            const bool between = crossed > -0.5 * len + A.r && crossed < 0.5 * len - B.r;
            char where[48];
            if (crossed > 1e8) std::snprintf(where, sizeof where, "never crossed between them");
            else std::snprintf(where, sizeof where, "crossed %.2f m off centre", crossed);
            std::snprintf(buf, sizeof buf, "%.2f m between a %s and a %s: %s, ended %.2f m past, penetration %.3f",
                          p.gap, ts.species[A.species].name.c_str(), ts.species[B.species].name.c_str(), where,
                          along, sim.worst_penetration);
            check(between && along > 1.0 && sim.worst_penetration < 0.03f, "walks between the tightest trunks", buf);
            break;
        }
        if (!walked) check(false, "walks between the tightest trunks", "no tight pair with a clear way through");
    }

    // -- Hills: the trees stand on them, and they can be walked over ----------------------
    // tools/hills.py raises the large green expanses as smooth relief; place_trees.py
    // stands each tree on the hills' field, which has to agree with the meshed terrain.
    if (!w->trees.empty()) {
        const world::TreeSet& ts = w->trees;
        const size_t          S  = ts.species_count();
        size_t n = 0, seen = 0;
        double worst = 0, worst_x = 0, worst_y = 0;
        double walk_x = 0, walk_y = 0, walk_z = 0;   // a raised tree in a sparse park, to walk from
        for (int j = 0; j < ts.rows; ++j) {
            for (int i = 0; i < ts.columns; ++i) {
                const uint32_t b = ts.first(i, j, 0), e = ts.end(i, j, S - 1);
                for (uint32_t k = b; k < e; ++k) {
                    const world::TreeInstance& t = ts.instances[k];
                    if (t.z < 0.2f) continue;
                    const double tx = world::wrap_x((i + 0.5) * m.chunk_x + t.x);
                    const double ty = (j + 0.5) * m.chunk_y + t.y;
                    if (e - b <= 60 && t.z > walk_z) {
                        walk_x = tx;
                        walk_y = ty;
                        walk_z = t.z;
                    }
                    if (seen++ % 41) continue;
                    ++n;
                    const auto   g   = cw.raycast_down(tx, ty, t.z + 1.0);
                    const double err = g ? std::fabs(g->alt - t.z) : 1e9;
                    if (err > worst) {
                        worst   = err;
                        worst_x = tx;
                        worst_y = ty;
                    }
                }
            }
        }
        if (seen == 0) {
            std::printf("SKIP  trees stand on the hills         no tree above 0.2 m: a world without hills\n");
        } else {
            std::snprintf(buf, sizeof buf, "%zu of %zu raised trees: foot off the terrain by %.3f m at most "
                          "(at %.0f, %.0f)", n, seen, worst, worst_x, worst_y);
            check(worst < 0.03, "trees stand on the hills", buf);
        }
        // Across a hill in a park, from beside its highest tree: up or down its slopes
        // for 20 s without catching, sinking in or leaving the ground for long.
        if (walk_z > 0) {
            Sim sim(cw, m);
            const auto start = cw.raycast_down(walk_x, walk_y + 2.0, walk_z + 5.0);
            sim.place(walk_x, walk_y + 2.0, start ? start->alt : walk_z);
            sim.run(0.5);
            sim.worst_penetration = 0;
            sim.min_clearance     = 1e9;
            double lo = 1e9, hi = -1e9;
            int    grounded = 0, frames = 0;
            for (int s = 0; s < 80; ++s) {
                sim.run(0.25, 1.0f, 0, static_cast<float>(std::numbers::pi / 2));   // toward +x
                const auto v = sim.view();
                lo = std::min(lo, v.alt);
                hi = std::max(hi, v.alt);
                grounded += v.grounded;
                ++frames;
            }
            const auto   v    = sim.view();
            const double went = world::wrap_dx(v.x - walk_x);
            std::snprintf(buf, sizeof buf, "from (%.0f, %.0f) alt %.1f: %.0f m, alt %.1f .. %.1f, grounded %d/%d, "
                          "clearance >= %.3f, penetration %.3f", walk_x, walk_y + 2.0, walk_z, went, lo, hi,
                          grounded, frames, sim.min_clearance, sim.worst_penetration);
            check(went > 60.0 && hi - lo > 0.5 && grounded >= frames * 9 / 10 && sim.min_clearance > -0.03
                      && sim.worst_penetration < 0.03f,
                  "walks over a hill", buf);
        }
    }

    // -- The river: down its concrete bank and up again ---------------------------------
    if (m.water_z < 0) {
        // Look around the circumference for places where level ground gives way to water;
        // the run between them, square to the bank, comes from the slope itself.
        int    tried = 0, stuck = 0;
        double low = 1e9, back = 1e9, worst = 0;
        for (double y = 5250; y < m.map_h && tried < 24; y += 1130) {
            for (double x = 0; x < m.map_w; x += 3.0) {
                auto on = [&](double px, double py) {
                    auto g = cw.raycast_down(px, py, 2.0);
                    return g && !g->building ? g->alt : 1e9;
                };
                const double z = on(x, y);
                if (z > -1.2 || z < -1.8) continue;      // the middle of the slope
                const double dx = on(x + 0.3, y) - on(x - 0.3, y), dy = on(x, y + 0.3) - on(x, y - 0.3);
                const double grade = std::hypot(dx, dy);
                if (std::fabs(grade / 0.6 - 0.5) > 0.03) continue;
                const double ux = dx / grade, uy = dy / grade;
                if (std::fabs(on(x + 4.5 * ux, y + 4.5 * uy)) > 0.01
                    || std::fabs(on(x - 5 * ux, y - 5 * uy) - m.water_z) > 0.01) continue;
                Sim sim(cw, m);
                sim.place(x + 4.5 * ux, y + 4.5 * uy, 0);
                sim.run(0.5);
                sim.worst_penetration = 0;
                const float up = static_cast<float>(std::atan2(ux, uy));
                sim.run(2.5, 1.0f, 0, up + static_cast<float>(std::numbers::pi));
                low = std::min(low, sim.view().alt);
                const bool wet = std::fabs(sim.view().alt - m.water_z) < 0.05 && sim.view().grounded;
                sim.run(3.0, 1.0f, 0, up);
                back = std::min(back, sim.view().alt);
                worst = std::max(worst, static_cast<double>(sim.worst_penetration));
                ++tried;
                if (!wet || sim.view().alt < -0.2) ++stuck;
                break;
            }
        }
        std::snprintf(buf, sizeof buf, "%d banks, %d stuck: down to %.2f, back up to %.2f or more, penetration %.3f",
                      tried, stuck, low, back, worst);
        check(tried > 0 && stuck == 0 && worst < 0.03, "walks down to the river and back", buf);
    }

    // -- Bridges: along every one's roadway, and into the stone ---------------------------
    if (m.bridges) {
        auto module = [&](const char* name) -> const std::vector<world::BridgeInstance>* {
            for (size_t t = 0; t < m.bridges->types.size(); ++t)
                if (m.bridges->types[t].name == name) return &w->bridges[t];
            return nullptr;
        };
        const auto* abutments = module("abutment");
        const auto* spans     = module("span");
        const auto* piers     = module("pier");
        auto place = [&](const world::BridgeInstance& b, double lx, double ly) {
            const double c = std::cos(b.rot), s = std::sin(b.rot);
            return std::array<double, 2>{(b.col + 0.5) * m.chunk_x + b.x + c * lx - s * ly,
                                         (b.row + 0.5) * m.chunk_y + b.y + s * lx + c * ly};
        };
        // Whether the chunk under a bridge was exported with it (partial worlds aren't).
        auto roadway = [&](const world::BridgeInstance& b) {
            const auto p = place(b, 0, 0);
            auto g = cw.raycast_down(p[0], p[1], b.z + 1.0);
            return g && std::fabs(g->alt - b.z) < 0.15;
        };
        if (abutments && spans && piers) {
            // From before one abutment, over the arches: +x of an abutment points there.
            int    walked = 0, blocked = 0;
            double worst = 0, bx = 0, by = 0;
            for (const auto& b : *abutments) {
                if (!roadway(b)) continue;
                const auto p = place(b, -5, 0);
                auto g = cw.raycast_down(p[0], p[1], b.z + 2.0);
                if (!g) continue;
                Sim sim(cw, m);
                sim.place(p[0], p[1], g->alt);
                const float yaw = static_cast<float>(0.5 * std::numbers::pi - b.rot);
                sim.run(6.0, 1.0f, 0, yaw, false, true);
                const auto v = sim.view();
                const double went = std::hypot(world::wrap_dx(v.x - p[0]), v.y - p[1]);
                worst = std::max(worst, static_cast<double>(sim.worst_penetration));
                ++walked;
                if (went < 25 || v.alt < b.z - 0.5) {
                    ++blocked;
                    bx = p[0];
                    by = p[1];
                }
            }
            if (blocked)
                std::snprintf(buf, sizeof buf, "%d of %d ramps blocked, the last at (%.0f, %.0f), penetration %.3f",
                              blocked, walked, bx, by, worst);
            else
                std::snprintf(buf, sizeof buf, "%d ramps, none blocked, penetration %.3f", walked, worst);
            check(walked > 0 && blocked == 0 && worst < 0.03, "walks up onto the bridges", buf);

            // Into the parapet of a level span, from its middle.
            for (const auto& b : *spans) {
                if (std::fabs(b.slope) > 1e-4 || !roadway(b)) continue;
                Sim sim(cw, m);
                const auto p = place(b, 1.5, 6);
                sim.place(p[0], p[1], b.z);
                sim.run(5.0, 1.0f, 0, static_cast<float>(-b.rot), false, true);   // toward local +y
                const auto   v  = sim.view();
                const double dx = world::wrap_dx(v.x - p[0]), dy = v.y - p[1];
                const double ly = 6 - std::sin(b.rot) * dx + std::cos(b.rot) * dy;
                std::snprintf(buf, sizeof buf, "stopped %.2f m from the middle of the road, %.2f m above it, "
                              "penetration %.3f", ly, v.alt - b.z, sim.worst_penetration);
                check(ly > 13.5 && ly < 0.5 * m.bridges->width && v.alt - b.z > 0.1 && v.alt - b.z < 0.2
                      && sim.worst_penetration < 0.03f, "a bridge's parapet stops the capsule", buf);
                break;
            }
            // Over the water toward an outer pillar.
            bool met = false;
            for (const auto& b : *piers) {
                const auto p = place(b, 7, 13.5);
                auto g = cw.raycast_down(p[0], p[1], 0.0);
                if (!roadway(b) || !g || std::fabs(g->alt - m.water_z) > 0.01) continue;
                Sim sim(cw, m);
                sim.place(p[0], p[1], g->alt);
                sim.run(4.0, 1.0f, 0, static_cast<float>(1.5 * std::numbers::pi - b.rot));   // toward local -x
                const auto   v  = sim.view();
                const double lx = 7 + std::cos(b.rot) * world::wrap_dx(v.x - p[0]) + std::sin(b.rot) * (v.y - p[1]);
                std::snprintf(buf, sizeof buf, "stopped %.2f m from its axis at alt %.2f, penetration %.3f", lx, v.alt,
                              sim.worst_penetration);
                // Where a pillar's base stands less than a step (0.35 m) out of the water, it climbs that.
                check(lx > 1.4 && lx < 2.4 && v.alt < m.water_z + 0.36 && sim.worst_penetration < 0.03f,
                      "a bridge's pillar stops the capsule", buf);
                met = true;
                break;
            }
            if (!met) check(false, "a bridge's pillar stops the capsule", "no pillar standing in the water");
        }
    }

    // -- The maglev: the stations' plots, the pillars, the guideway -----------------------
    if (m.maglev) {
        // Bare level ground, but for the lines' pillars: seen from under the lower line's deck.
        int plots = 0, bad = 0;
        double bx = 0, by = 0;
        for (const world::StationPlot& p : m.stations) {
            if (!cw.raycast_down(p.x, p.y + 20, 13.0)) continue;   // not exported
            ++plots;
            for (double u = -p.half_x + 1; u < p.half_x; u += 4.7) {
                for (double v = -p.half_y + 1; v < p.half_y; v += 4.7) {
                    if (std::min(std::fabs(u), std::fabs(v)) < 3.0) continue;
                    const auto g = cw.raycast_down(p.x + u, p.y + v, 13.0);
                    if (g && std::fabs(g->alt) < 0.01 && !g->building) continue;
                    ++bad;
                    bx = p.x + u;
                    by = p.y + v;
                }
            }
        }
        std::snprintf(buf, sizeof buf, "%d plots, %d points not bare ground (last at %.0f, %.0f)", plots, bad, bx, by);
        check(plots > 0 && bad == 0, "the stations' plots are clear", buf);

        for (size_t t = 0; t < m.maglev->types.size(); ++t) {
            const std::string& name = m.maglev->types[t].name;
            const bool         pillar = name == "pillar" || name == "tall";
            if (!pillar && name != "span") continue;
            for (const auto& b : w->maglev[t]) {
                const double c = std::cos(b.rot), s = std::sin(b.rot);
                const double x0 = (b.col + 0.5) * m.chunk_x + b.x, y0 = (b.row + 0.5) * m.chunk_y + b.y;
                const float  yaw = static_cast<float>(0.5 * std::numbers::pi - b.rot);   // along the line
                Sim sim(cw, m);
                if (pillar) {
                    // From 7 m along the line toward it, over level ground.
                    bool clear = true;
                    for (double d = 3; d <= 7 && clear; d += 1) {
                        const auto g = cw.raycast_down(x0 - d * c, y0 - d * s, 3.0);
                        clear = g && std::fabs(g->alt) < 0.13;
                    }
                    if (!clear) continue;
                    sim.place(x0 - 7 * c, y0 - 7 * s, 0.1);
                    sim.run(0.5);
                    sim.run(4.0, 1.0f, 0, yaw);
                    const auto   v = sim.view();
                    const double d = std::hypot(world::wrap_dx(v.x - x0), v.y - y0);
                    std::snprintf(buf, sizeof buf, "'%s' stopped it %.2f m from the axis, penetration %.3f", name.c_str(),
                                  d, sim.worst_penetration);
                    check(d > 1.8 && d < 1.95 && sim.worst_penetration < 0.03f, "a maglev pillar stops the capsule",
                          buf);
                } else {
                    // Along a guide beam at a sprint: over the joints between spans.
                    if (!cw.raycast_down(x0, y0, 5.0)) continue;
                    sim.place(x0 - s * 2.35, y0 + c * 2.35, b.z + 0.05);
                    sim.run(0.5);
                    sim.min_clearance = 1e9;
                    sim.run(15.0, 1.0f, 0, yaw, false, true);
                    const auto   v = sim.view();
                    const double d = std::hypot(world::wrap_dx(v.x - x0), v.y - y0);
                    std::snprintf(buf, sizeof buf, "ran %.0f m along the line at alt %.1f, ended %+.2f m from its level, "
                                  "penetration %.3f", d, v.alt, v.alt - b.z, sim.worst_penetration);
                    check(d > 80 && std::fabs(v.alt - b.z) < 0.02 && sim.worst_penetration < 0.03f,
                          "the maglev's guideway carries it", buf);
                }
                break;
            }
        }
    }

    // -- Factories: in at one end of the hall and out at the other ------------------------
    {
        int types = 0, halls = 0, through = 0;
        float worst = 0;
        double depth = 0;
        for (size_t t = 0; t < w->buildings.size(); ++t) {
            const world::BuildingType& bt = m.building_types[t];
            if (!bt.factory || w->buildings[t].empty()) continue;
            ++types;
            const auto& b = w->buildings[t][w->buildings[t].size() / 2];
            // The middle of an open door: a gap in the shell's front wall, at head height.
            const auto& col = w->prototypes[t].collision;
            const float d1  = bt.plot[2][1];
            double      door = 1e9;
            for (double x = bt.plot[0][0] + 3; x < bt.plot[1][0] - 3 && door > 1e8; x += 0.5) {
                bool open = true;
                for (size_t k = 0; k + 2 < col.indices.size() && open; k += 3) {
                    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
                    for (size_t i = 0; i < 3; ++i)
                        for (int c = 0; c < 3; ++c) {
                            lo[c] = std::min(lo[c], col.vertices[col.indices[k + i]].pos[c]);
                            hi[c] = std::max(hi[c], col.vertices[col.indices[k + i]].pos[c]);
                        }
                    open = !(lo[1] < 0.5f && hi[1] < 0.5f && lo[2] < 1.5f && hi[2] > 1.5f && lo[0] < x + 2.2 && hi[0] > x - 2.2);
                }
                if (open) door = x;
            }
            if (door > 1e8) continue;
            ++halls;
            double x, y;
            building_to_map(m, b, door, -6.0, x, y);
            Sim sim(cw, m);
            sim.place(x, y, 0.1);
            sim.run(0.5);
            sim.run((d1 + 12.0) / 8.0 + 0.5, 1.0f, 0, static_cast<float>(-b.rot), false, true);
            const auto v = sim.view();
            double lx, ly;
            map_to_building(m, b, v.x, v.y, lx, ly);
            if (ly > d1 + 1.0) ++through;
            depth = std::max(depth, ly);
            worst = std::max(worst, sim.worst_penetration);
        }
        if (types) {
            std::snprintf(buf, sizeof buf, "%d of %d types, up to %.0f m, penetration %.3f", through, types, depth, worst);
            check(halls == types && through == types && worst < 0.03f, "runs through the factories' halls", buf);
        }
    }

    // -- Trains ------------------------------------------------------------------------------
    if (auto shape = world::load_train_shape(std::string(ASSETS_DIR) + "/models/trains"); shape && !m.lines.empty()) {
        game::TrainSystem ts;
        const bool made = ts.create(m, *shape);
        const game::TrainService& sv = ts.service();
        const int n = static_cast<int>(ts.count());
        const double omega = physics::RotatingFrame::for_radius(m.radius).omega, g = omega * omega * m.radius;

        // The timetable, over two whole cycles of a train of each kind and direction: speed is the
        // rate of change of place, acceleration of speed, neither ever jumps, every stop is
        // 10 s at a station's crossing, and trains round the cylinder never turn back.
        int fast[2] = {-1, -1}, slow_way = -1;      // the kinds: [axial], and against the spin
        for (int k = 0; k < n; ++k) {
            const auto s = ts.state(k, 0);
            if (s.axial) fast[1] = k;
            else (s.heading > 0 ? fast[0] : slow_way) = k;
        }
        for (int k : {fast[0], slow_way, fast[1]}) {
            if (k < 0) {
                check(false, "a train of every kind", "one is missing");
                continue;
            }
            const double cycle = ts.cycle(k), dt = 0.01;
            double top = 0, worst_a = 0, worst_jerk = 0, slip = 0, weigh[2] = {1e9, 0}, off = 0, shortest = 1e9;
            double coast = 0, best_coast = 1e9, dwell = 0, worst_dwell = 0;
            int    stops = 0, turns = 0;
            auto   p = ts.state(k, 0);
            for (double t = dt; t < 2 * cycle; t += dt) {
                const auto s = ts.state(k, t);
                const double r = m.radius - s.alt, scale = s.axial ? 1.0 : m.radius / r;
                const double moved = s.axial ? s.y - p.y : world::wrap_dx(s.x - p.x);
                slip       = std::max(slip, std::fabs(moved / scale - 0.5 * (s.v + p.v) * dt));
                worst_a    = std::max(worst_a, std::max(std::fabs(s.a), std::fabs(s.v - p.v) / dt));
                worst_jerk = std::max(worst_jerk, std::fabs(s.a - p.a) / dt);
                top        = std::max(top, std::fabs(s.v));
                const double spin = omega * r + (s.axial ? 0.0 : s.v);
                weigh[0] = std::min(weigh[0], spin * spin / r / g);
                weigh[1] = std::max(weigh[1], spin * spin / r / g);
                if (s.stopped) {
                    dwell += dt;
                    double gap = 1e9;
                    for (const auto& st : m.stations)
                        gap = std::min(gap, std::hypot(world::wrap_dx(st.x - s.x), st.y - s.y));
                    off = std::max(off, std::fabs(gap - shape->track));
                } else if (p.stopped) {
                    ++stops;
                    if (stops > 1) worst_dwell = std::max(worst_dwell, std::fabs(dwell - sv.dwell));
                    dwell = 0;
                }
                if (!s.stopped && s.a == 0) coast += dt;
                else if (coast > 0) {
                    best_coast = std::min(best_coast, coast);
                    coast = 0;
                }
                if (s.heading != p.heading) ++turns;
                shortest = std::min(shortest, s.left);
                p = s;
            }
            const auto end = ts.state(k, 2 * cycle), start = ts.state(k, 0);
            const double back = std::hypot(world::wrap_dx(end.x - start.x), end.y - start.y);
            const char* kind = k == fast[1] ? "along the axis" : k == fast[0] ? "round, spinward" : "round, anti-spinward";
            std::snprintf(buf, sizeof buf, "%s: %.1f m/s (%.0f km/h), %.2f m/s2, %.2f m/s3, coasts %.0f s, %.2f-%.2f g, %d stops, "
                          "%d turns in %.0f s", kind, top, top * 3.6, worst_a, worst_jerk, best_coast, weigh[0], weigh[1], stops,
                          turns, 2 * cycle);
            const int legs = 2 * static_cast<int>(k == fast[1] ? 2 * (ts.stops(k) - 1) : ts.stops(k));
            check(made && slip < 2e-4 && worst_a < sv.accel + 1e-3 && worst_jerk < sv.jerk + 0.01 && weigh[0] > sv.weight_min - 1e-3
                      && weigh[1] < sv.weight_max + 1e-3 && off < 0.01 && worst_dwell < 0.03 && best_coast > sv.coast - 0.1
                      && std::abs(stops - legs) <= 1 && turns == (k == fast[1] ? 4 : 0) && back < 0.01 && shortest > -1e-6,
                  "a train keeps its timetable", buf);
        }

        // No two trains on a track ever come near each other; and nothing the world holds
        // stands in a train's way: the guide beam's top is the first thing under its middle, and
        // over the skirts' paths there is only the deck.
        {
            double closest = 1e9;
            for (double t = 0; t < 1500; t += 1.0) {
                std::vector<game::TrainState> all;
                for (int k = 0; k < n; ++k) all.push_back(ts.state(k, t));
                for (int a = 0; a < n; ++a)
                    for (int b = 0; b < a; ++b) {
                        const auto l = game::TrainSystem::to_local(all[a], all[b].x, all[b].y, all[b].alt);
                        if (all[a].axial == all[b].axial && std::fabs(l.t) < 1 && std::fabs(l.z) < 1)
                            closest = std::min(closest, std::fabs(l.s));
                    }
            }
            std::snprintf(buf, sizeof buf, "%d trains of %.0f m, never closer than %.0f m on a track", n, shape->length, closest);
            check(closest > 3 * shape->length, "the trains keep apart", buf);

            int points = 0, blocked = 0;
            double bx = 0, by = 0;
            const double half = shape->half_width, top = shape->roof + 0.1;
            for (const auto& l : m.lines) {
                const double len = l.axial ? l.y1 - l.y0 : l.x1 - l.x0;
                for (double u = 1; u < len; u += 3.0) {
                    for (double side : {-1.0, 1.0}) {
                        for (double off : {-half - 0.05, -1.3, 0.0, 1.3, half + 0.05}) {
                            const double across = side * shape->track + off;
                            const double x = l.axial ? l.x0 + across : l.x0 + u, y = l.axial ? l.y0 + u : l.y0 + across;
                            const auto   hit = cw.raycast_down(x, y, l.z + top);
                            // No deck at all: that stretch wasn't exported.
                            if (!hit || hit->alt < l.z - 1.5) continue;
                            ++points;
                            if (hit->alt < l.z + (std::fabs(off) < 1 ? 0.02 : shape->underside - 0.05)) continue;
                            ++blocked;
                            bx = x;
                            by = y;
                        }
                    }
                }
            }
            std::snprintf(buf, sizeof buf, "%d points along the tracks, %d in a train's way (last at %.1f, %.1f)", points,
                          blocked, bx, by);
            check(points > 1000 && blocked == 0, "the tracks are clear", buf);
        }

        // Riding. For each kind of train: in by a door while it stands at a station, stand still to
        // the next one, walk the length of the train, and out again.
        for (int k : {fast[0], slow_way, fast[1]}) {
            if (k < 0) continue;
            const char* kind = k == fast[1] ? "along the axis" : k == fast[0] ? "spinward" : "anti-spinward";
            Sim sim(cw, m);
            sim.trains = &ts;
            // 3 s after it stops somewhere that has a deck to stand on.
            double t0 = -1;
            for (double t = 0; t < ts.cycle(k) && t0 < 0; t += 0.5) {
                const auto s = ts.state(k, t);
                if (!s.stopped || s.left > 7.2 || s.left < 6.5) continue;
                const auto deck = cw.raycast_down(s.x, s.y, s.alt + 1.0);
                if (deck && deck->alt > s.alt - 1.5) t0 = t;
            }
            if (t0 < 0) continue;       // not exported here
            ts.clock     = t0;
            auto       s = ts.state(k, t0);
            const auto door_of = [&](double from) {
                // The door nearest to s = from on the side that opens.
                const int side = s.open[0] > s.open[1] ? 1 : -1;
                game::TrainSystem::Local best{1e9, 0, 0};
                for (const auto& place : shape->train)
                    for (const auto& d : shape->cars[static_cast<size_t>(place.car)].doors) {
                        const double ds = place.x + (place.turned ? -d.x : d.x), dy = place.turned ? -d.y : d.y;
                        if (dy * side > 0 && std::fabs(ds - from) < std::fabs(best.s - from)) best = {ds, dy, d.z0};
                    }
                return best;
            };
            // Facing along +t is yaw 0 on the lateral lines (+y), and −x, yaw −90°, on the others.
            const auto toward = [&](double ds, double dt) {
                return static_cast<float>(s.axial ? std::atan2(-dt, ds) : std::atan2(ds, dt));
            };
            auto       door = door_of(0);
            const double side = door.t < 0 ? -1 : 1;
            // From the guideway's kerb up the steps under the door: there are no platforms yet.
            double x, y, alt;
            game::TrainSystem::to_map(s, {door.s, side * (4.425 - shape->track), -0.33}, x, y, alt);
            sim.place(x, y, alt);
            sim.run(0.3);
            sim.run(0.4, 1.0f, 0, toward(0, -side));
            sim.run(0.5);
            auto ride  = game::player_ride(sim.reg, sim.player);
            auto local = [&] {
                const auto v = sim.view();
                return game::TrainSystem::to_local(ts.state(k, ts.clock), v.x, v.y, v.alt);
            };
            auto in = local();
            std::snprintf(buf, sizeof buf, "%s: through a door 1.32 m wide, standing %.2f m from the middle, %.2f m up", kind,
                          std::fabs(in.t), in.z);
            const bool boarded = ride.train == k && std::fabs(in.t) < 1.2 && std::fabs(in.z - shape->floor) < 0.03;
            check(boarded, "boards by a door", buf);
            if (!boarded) continue;

            // To the next stop: not a millimetre, whatever the train does.
            const double until = s.left + ts.cycle(k) / (k == fast[1] ? 2.0 * (ts.stops(k) - 1) : ts.stops(k));
            const int    here  = s.stop;
            in = local();
            double creep = 0, top = 0;
            sim.worst_penetration = 0;
            while (ts.clock < t0 + until - 6.0) {
                sim.run(0.25);
                const auto q = local();
                creep = std::max({creep, std::fabs(q.s - in.s), std::fabs(q.t - in.t), std::fabs(q.z - in.z)});
                top   = std::max(top, std::fabs(ts.state(k, ts.clock).v));
            }
            s = ts.state(k, ts.clock);
            std::snprintf(buf, sizeof buf, "%s: from stop %d to %d at up to %.0f km/h, moved %.1f mm in the car", kind, here, s.stop,
                          top * 3.6, creep * 1000);
            check(s.stopped && s.stop != here && creep < 0.002 && top > 40 && sim.view().grounded, "stands still in a moving train", buf);

            // Out by the same door, onto the deck.
            // (stopping there: the deck's edge is half a metre on).
            for (int n_step = 0; n_step < 90 && std::fabs(local().t) < 1.8; ++n_step) sim.run(1.0 / 60.0, 1.0f, 0, toward(0, side));
            sim.run(1.2);
            ride           = game::player_ride(sim.reg, sim.player);
            const auto out = local();
            const auto v   = sim.view();
            std::snprintf(buf, sizeof buf, "%s: %.2f m from the middle of the car, %.2f m under its floor", kind, std::fabs(out.t),
                          shape->floor - out.z);
            check(ride.train < 0 && std::fabs(out.t) > shape->half_width && out.z < -0.04 && out.z > -1.1 && v.grounded,
                  "gets off again", buf);

            // The length of the train, through the gangways, at full speed.
            ts.clock = t0 + s.left + 40;
            while (std::fabs(ts.state(k, ts.clock).a) > 0 || ts.state(k, ts.clock).stopped) ts.clock += 1;
            s = ts.state(k, ts.clock);
            game::board_train(sim.reg, sim.player, m.radius, ts, k);
            sim.run(9.0, 1.0f, 0, toward(-1, 0), false, true);
            const double from = local().s;
            sim.run(14.0, 1.0f, 0, toward(1, 0), false, true);
            const double to = local().s;
            ride = game::player_ride(sim.reg, sim.player);
            std::snprintf(buf, sizeof buf, "%s: %.0f m of %.0f, from lounge to lounge at %.0f km/h", kind, to - from, shape->length,
                          std::fabs(s.v) * 3.6);
            check(ride.train == k && to - from > shape->length - 10 && std::fabs(local().z - shape->floor) < 0.03,
                  "runs the length of the train", buf);
        }

        // In the way: standing on the track in front of one.
        {
            const int k = fast[0];
            Sim sim(cw, m);
            sim.trains = &ts;
            for (double t = 0; t < ts.cycle(k); t += 1.0) {
                const auto s = ts.state(k, t);
                if (s.stopped || s.a != 0) continue;
                game::TrainSystem::Local ahead{0.5 * shape->length + 60.0, 0.3, 0.05};
                double x, y, alt;
                game::TrainSystem::to_map(s, ahead, x, y, alt);
                const auto deck = cw.raycast_down(x, y, alt + 1.0);
                if (!deck || deck->alt < s.alt - 0.1) continue;
                ts.clock = t;
                sim.place(x, y, alt);
                sim.run(6.0);
                const auto v = sim.view();
                const auto q = game::TrainSystem::to_local(s, v.x, v.y, v.alt);
                std::snprintf(buf, sizeof buf, "thrown %.1f m along and %.1f m aside, not dragged", q.s - ahead.s, q.t - ahead.t);
                check(game::player_ride(sim.reg, sim.player).train < 0 && std::fabs(q.t) > shape->half_width && q.s - ahead.s < 60
                          && std::isfinite(v.x), "a train throws the player off its track", buf);
                break;
            }
        }
    } else {
        check(m.lines.empty(), "the trains' shape loads", "assets/models/trains/index.json");
    }

    // -- The ends: into the mountains, and the cap as a wall --------------------------
    if (m.end_rows > 0) {
        const double R = m.radius;
        // How far outside the hull (y, alt) is, metres; negative inside.
        auto hull_excess = [&](double y, double alt) {
            const double u = y < 0 ? -y : y - m.map_h;
            return u > 0 ? std::hypot(u, R - alt) - R : -1.0;
        };
        // Bare ground at the foot of the range, just beyond the green strip: the strip
        // is forest now, and its trunks would stop a straight sprint long before the
        // mountains.
        constexpr double k_foot = 497.0;
        double x = 0, ground = 1e9;
        for (double cx = 0; cx < m.map_w; cx += 97.0) {
            if (auto g = cw.raycast_down(cx, k_foot, 50.0); g && std::fabs(g->alt) < 0.3) {
                x      = cx;
                ground = g->alt;
                break;
            }
        }
        // Sprint at the near end for a minute: up the foothills until the slope or a
        // crest stops it, never into the rock.
        {
            Sim sim(cw, m);
            sim.place(x, k_foot, ground);
            sim.run(1.0);
            sim.worst_penetration = 0;
            double worst_hull = -1e9;
            for (int k = 0; k < 60; ++k) {
                sim.run(1.0, 1.0f, 0, static_cast<float>(std::numbers::pi), false, true);
                const auto v = sim.view();
                worst_hull = std::max(worst_hull, hull_excess(v.y, v.alt));
            }
            const auto v = sim.view();
            std::snprintf(buf, sizeof buf, "from y %.0f to y %.0f alt %.0f, penetration %.3f",
                          k_foot, v.y, v.alt, sim.worst_penetration);
            check(v.y < 400 && v.alt > 5 && sim.worst_penetration < 0.03f && worst_hull < 0,
                  "climbs into the end mountains", buf);
        }
        // Dropped into the cap's bowl 3 km beyond the end, above whatever is there,
        // then sprinting outward: the mountains or the cap stop it, nothing lets it out.
        {
            Sim sim(cw, m);
            double alt = 2600.0;
            if (auto g = cw.raycast_down(x, -3000.0, R - 50.0)) alt = std::max(alt, g->alt + 50.0);
            sim.place(x, -3000.0, alt);
            sim.worst_penetration = 0;
            double worst_hull = -1e9;
            for (int k = 0; k < 40; ++k) {
                sim.run(1.0, k < 15 ? 0.0f : 1.0f, 0, static_cast<float>(std::numbers::pi), false, true);
                const auto v = sim.view();
                worst_hull = std::max(worst_hull, hull_excess(v.y, v.alt));
            }
            const auto v = sim.view();
            std::snprintf(buf, sizeof buf, "ended at y %.0f alt %.0f, %.2f m inside the cap, penetration %.3f",
                          v.y, v.alt, -hull_excess(v.y, v.alt), sim.worst_penetration);
            check(worst_hull <= 0.01 && sim.worst_penetration < 0.03f, "the end cap holds", buf);
        }
    }

    // -- Cost -------------------------------------------------------------------------
    {
        Sim sim(cw, m);
        double x = 0.5 * m.map_w, y = 0.5 * m.map_h, alt = 0;
        game::find_spawn(cw, x, y, alt);
        sim.place(x, y, alt);
        const auto s0 = clock::now();
        game::PlayerInput in;
        in.forward = 1;
        in.sprint  = true;
        for (int k = 0; k < 1200; ++k)
            game::update_player(sim.reg, sim.player, in, cw, sim.frame, sim.map_h, 1.0 / 120.0);
        const double us = std::chrono::duration<double, std::micro>(clock::now() - s0).count() / 1200;
        std::snprintf(buf, sizeof buf, "%.1f us per 120 Hz step", us);
        check(us < 500, "step cost", buf);
    }

    std::printf("%s\n", g_failures ? "FAILED" : "all passed");
    return g_failures ? 1 : 0;
}
