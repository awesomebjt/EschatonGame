// Headless checks for the player capsule against the real exported world: no
// window, no GPU. Loads world/, builds collision, runs scripted scenarios through
// the same ECS player code the game uses, and prints PASS/FAIL per scenario.
//
//   ./build/physics_check [world dir] [part]
//
// (default: the source tree's world/, and every part: "world", "trains", "hubs", "float", "craft", "ferry", "suit", "life", "signs", "talk", "cellar", "save" or "audio"; they can
// run side by side)

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numbers>
#include <cstdio>
#include <string>
#include <vector>

#include "sim.h"
#include "world/air.h"
#include "world/wrap.h"

namespace {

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

    char buf[512];

    const std::string part = argc > 2 ? argv[2] : "";

    // -- The sounds (audio_check.cpp) -------------------------------------------------
    if (part.empty() || part == "audio") {
        check_audio(*w, cw, world_dir);
        if (!part.empty()) {
            std::printf("%s\n", g_failures ? "FAILED" : "all passed");
            return g_failures ? 1 : 0;
        }
    }

    // -- The wingsuit and the hurts (suit_check.cpp) -------------------------------------
    if (part.empty() || part == "suit") {
        check_suit(m, cw);
        if (!part.empty()) {
            std::printf("%s\n", g_failures ? "FAILED" : "all passed");
            return g_failures ? 1 : 0;
        }
    }

    // -- The river and the lakes (water_check.cpp) -------------------------------------------
    if (w->water && (part.empty() || part == "water")) {
        check_water(m, cw);
        if (!part.empty()) {
            std::printf("%s\n", g_failures ? "FAILED" : "all passed");
            return g_failures ? 1 : 0;
        }
    }

    // -- The riverwalks and marinas (river_check.cpp) ----------------------------------------
    if (part.empty() || part == "river") {
        game::StreetLife life;
        life.load(world_dir, m);
        check_river(m, cw, *w, life);
        if (!part.empty()) {
            std::printf("%s\n", g_failures ? "FAILED" : "all passed");
            return g_failures ? 1 : 0;
        }
    }

    // -- Thrown and floating things (thrown_check.cpp) ------------------------------------
    if (part.empty() || part == "thrown") {
        check_thrown(m, cw);
        if (!part.empty()) {
            std::printf("%s\n", g_failures ? "FAILED" : "all passed");
            return g_failures ? 1 : 0;
        }
    }

    // -- Playing catch (catch_check.cpp) ----------------------------------------------------
    if (part.empty() || part == "catch") {
        check_catch(m, cw);
        if (!part.empty()) {
            std::printf("%s\n", g_failures ? "FAILED" : "all passed");
            return g_failures ? 1 : 0;
        }
    }

    // -- The people, cars and pigeons (life_check.cpp) -----------------------------------
    if (part.empty() || part == "life") {
        check_life(m, cw, world_dir);
        if (!part.empty()) {
            std::printf("%s\n", g_failures ? "FAILED" : "all passed");
            return g_failures ? 1 : 0;
        }
    }

    // -- The boards at the stations and hubs (signs_check.cpp) ----------------------------
    if (part.empty() || part == "signs") {
        check_signs(*w);
        if (!part.empty()) {
            std::printf("%s\n", g_failures ? "FAILED" : "all passed");
            return g_failures ? 1 : 0;
        }
    }

    // -- The ferry between the cylinders (ferry_check.cpp) -------------------------------
    if (part.empty() || part == "ferry") {
        check_ferry(m, cw);
        if (!part.empty()) {
            std::printf("%s\n", g_failures ? "FAILED" : "all passed");
            return g_failures ? 1 : 0;
        }
    }

    // -- The passenger craft (craft_check.cpp) ------------------------------------------
    if (part.empty() || part == "craft") {
        check_craft(m, cw, world_dir);
        if (!part.empty()) {
            std::printf("%s\n", g_failures ? "FAILED" : "all passed");
            return g_failures ? 1 : 0;
        }
    }

    // -- Conversations, and the story's opening (talk_check.cpp) ------------------------------
    if (part.empty() || part == "talk") {
        check_talk(m, cw);
        if (!part.empty()) {
            std::printf("%s\n", g_failures ? "FAILED" : "all passed");
            return g_failures ? 1 : 0;
        }
    }

    // -- The cellars, the lifts to them, the first work order and the notebook (cellar_check.cpp) ----
    if (part.empty() || part == "cellar") {
        check_cellars(*w, cw);
        if (!part.empty()) {
            std::printf("%s\n", g_failures ? "FAILED" : "all passed");
            return g_failures ? 1 : 0;
        }
    }

    // -- Saved games (save_check.cpp) --------------------------------------------------------
    if (part.empty() || part == "save") {
        check_saves(*w, cw);
        if (!part.empty()) {
            std::printf("%s\n", g_failures ? "FAILED" : "all passed");
            return g_failures ? 1 : 0;
        }
    }

    // -- Weightless beside the axis (float_check.cpp) -------------------------------------
    if (part.empty() || part == "float") {
        check_float(m, cw, world_dir);
        if (!part.empty()) {
            std::printf("%s\n", g_failures ? "FAILED" : "all passed");
            return g_failures ? 1 : 0;
        }
    }

    // -- The hubs' frame (hub_check.cpp) ------------------------------------------------
    if (part.empty() || part == "hubs") {
        check_hubs(m);
        check_hub_walk(m, cw);
        if (!part.empty()) {
            std::printf("%s\n", g_failures ? "FAILED" : "all passed");
            return g_failures ? 1 : 0;
        }
    }

    // -- The maglev's trains (maglev_check.cpp) ---------------------------------------
    if (part != "world") {
        const std::string dir = std::string(ASSETS_DIR) + "/models/";
        game::TrainSystem ts;
        auto shape = world::load_train_shape(dir + "trains");
        if (shape && ts.create(m, std::move(*shape))) {
            check_trains(m, cw, ts);
        } else {
            check(m.lines.empty(), "the trains' shape loads", "assets/models/trains/index.json");
        }
        if (!part.empty()) {
            std::printf("%s\n", g_failures ? "FAILED" : "all passed");
            return g_failures ? 1 : 0;
        }
    }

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

        // Facing a solid building's side from 3 m out, walk into it for 3 s, 20 m back from the street (its front is
        // all doors and shop windows, below).
        if (auto [type, b] = pick_solid(); b) {
            Sim sim(cw, m);
            double x, y;
            // From inside it, out toward +x: nothing else can stand there.
            float side = 0;
            for (const auto& p : w->prototypes[type].collision.vertices) side = std::max(side, p.pos[0]);
            building_to_map(m, *b, side - 3, 20, x, y);
            sim.place(x, y, 0.1);
            sim.run(0.5);
            sim.run(3.0, 0, 1.0f, -b->rot);
            const auto v = sim.view();
            double lx, ly;
            map_to_building(m, *b, v.x, v.y, lx, ly);
            std::snprintf(buf, sizeof buf, "%s: stopped %.2f short of the wall's outside, penetration %.3f",
                          m.building_types[type].name.c_str(), side - lx, sim.worst_penetration);
            check(side - lx > 0.35 && side - lx < 0.6 && sim.worst_penetration < 0.03f, "wall stops the capsule", buf);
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

    // -- The corner diners (tools/diner_shapes.py) --------------------------------------
    // In through the open door to a stool at the counter, along the aisle between the stools and the
    // tables, and past the tables on the pavement in front.
    if (m.diners) {
        size_t type = 0;
        while (type < m.building_types.size() && m.building_types[type].name != "Court65Diner") ++type;
        const size_t count = type < w->buildings.size() ? w->buildings[type].size() : 0;
        bool each = count > 0;
        for (const auto& list : w->diners) each = each && list.size() == count;
        std::snprintf(buf, sizeof buf, "%zu, %zu modules of %zu kinds", count, 3 * count, w->diners.size());
        check(each, "every diner has its room and tables", buf);

        int   tried = 0, no_way_in = 0, no_aisle = 0, no_pavement = 0;
        float worst = 0;
        for (size_t k = 0; k < count; k += std::max<size_t>(1, count / 50)) {
            const world::BuildingInstance& b = w->buildings[type][k];
            const float in = -b.rot, along = -b.rot + static_cast<float>(std::numbers::pi / 2);
            // From one place in the building's axes toward another way; where it ends up.
            const auto walk = [&](double lx, double ly, float yaw, double secs) {
                Sim    sim(cw, m);
                double x, y;
                building_to_map(m, b, lx, ly, x, y);
                sim.place(x, y, b.z + 0.1);
                sim.run(0.3);
                sim.run(secs, 1.0f, 0, yaw);
                worst = std::max(worst, sim.worst_penetration);
                const auto v = sim.view();
                std::pair<double, double> out;
                map_to_building(m, b, v.x, v.y, out.first, out.second);
                return out;
            };
            ++tried;
            const auto stool = walk(-22.5, -1.8, in, 4.0);
            if (stool.second < 4.2 || stool.second > 5.2) ++no_way_in;
            if (walk(-22.5, 4.35, along, 5.0).first < -14.0) ++no_aisle;
            if (walk(-31.0, -1.65, along, 9.0).first < -11.0) ++no_pavement;
        }
        std::snprintf(buf, sizeof buf, "%d diners: %d with no way in, %d no aisle, %d no way past outside, penetration %.3f",
                      tried, no_way_in, no_aisle, no_pavement, worst);
        check(no_way_in + no_aisle + no_pavement == 0 && worst < 0.03f, "walks into the diners and past them", buf);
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

    // -- Their ground floors' modules (tools/ground_shapes.py) -------------------------
    // Into the lobbies, halls and restaurants of every kind through their doors, and against every kind of
    // shopfront, whose doors are shut. The old city's (tools/front_shapes.py) likewise: its halls and receptions are open.
    if (m.shops && m.eateries && m.lobbies && m.fronts) {
        struct Set { const world::BridgeManifest* block; const std::vector<std::vector<world::BridgeInstance>>* modules; int each; };
        int         tried = 0, kinds = 0, shut = 0, open_ = 0, through = 0;
        float       worst = 0;
        std::string bad;
        for (const Set& set : {Set{&*m.lobbies, &w->lobbies, 3}, Set{&*m.eateries, &w->eateries, 12}, Set{&*m.shops, &w->shops, 6}, Set{&*m.fronts, &w->fronts, 6}}) {
            for (size_t t = 0; t < set.modules->size(); ++t) {
                const auto& list = (*set.modules)[t];
                const std::string& name = set.block->types[t].name;
                float front = 1e9f, back = -1e9f;
                for (const auto& b : set.block->types[t].boxes) front = std::min(front, b[1]), back = std::max(back, b[4]);
                // The tables outside stand before a restaurant's front, which is at 0.
                if (set.block == &*m.eateries) front = 0;
                const bool shop = set.block == &*m.shops || (set.block == &*m.fronts && name != "hall" && name != "reception");
                ++kinds;
                if (list.empty()) {
                    bad += " no " + name;
                    ++shut;
                    continue;
                }
                for (int q = 0; q < set.each; ++q) {
                    const world::BridgeInstance& b = list[list.size() * (2 * q + 1) / (2 * set.each)];
                    const world::BuildingInstance at{b.x, b.y, b.z, b.rot, b.col, b.row, 0, 0};
                    double in = -9;
                    // A door is in the middle, or in the bays either side of it.
                    for (const double door : {0.0, -2.0}) {
                        Sim sim(cw, m);
                        double x, y, lx, ly;
                        building_to_map(m, at, door, front - 1.9, x, y);
                        sim.place(x, y, b.z + 0.1);
                        sim.run(0.3);
                        sim.run(4.0, 1.0f, 0, -b.rot);
                        const auto v = sim.view();
                        map_to_building(m, at, v.x, v.y, lx, ly);
                        in    = std::max(in, ly - front);
                        worst = std::max(worst, sim.worst_penetration);
                    }
                    ++tried;
                    const bool wrong = shop ? in > 0 : in < 3.0;
                    if (wrong) bad += " " + name;
                    if (shop && wrong) ++open_;
                    if (!shop && wrong) ++shut;
                    if (!shop && in > back - front) ++through;
                }
            }
        }
        std::snprintf(buf, sizeof buf, "%d of %d kinds: %d shut, %d shops open, %d walked out of the back, penetration %.3f%s", tried,
                      kinds, shut, open_, through, worst, bad.substr(0, 60).c_str());
        check(shut + open_ + through == 0 && worst < 0.03f, "their lobbies and restaurants are open, their shops shut", buf);
    }

    // -- The steps up to the roundabouts' platforms --------------------------------------
    if (m.landmarks) {
        int   tried = 0, up = 0;
        float worst = 0;
        for (size_t t = 0; t < w->landmarks.size(); ++t) {
            if (m.landmarks->types[t].name != "steps") continue;
            const auto& list = w->landmarks[t];
            for (size_t k = 0; k < list.size(); k += 23) {
                const world::BridgeInstance&  b = list[k];
                const world::BuildingInstance at{b.x, b.y, b.z, b.rot, b.col, b.row, 0, 0};
                Sim    sim(cw, m);
                double x, y;
                building_to_map(m, at, 0.8, -3.5, x, y);
                sim.place(x, y, 0.1);
                sim.run(0.3);
                sim.run(1.6, 1.0f, 0, -b.rot);
                worst = std::max(worst, sim.worst_penetration);
                ++tried;
                if (sim.view().alt > 1.45 && sim.view().alt < 1.6) ++up;
            }
        }
        std::snprintf(buf, sizeof buf, "%d of %d flights walked up, penetration %.3f", up, tried, worst);
        check(tried > 0 && up == tried && worst < 0.03f, "one walks up onto the roundabouts' platforms", buf);
    }

    // -- The cathedrals (tools/forma_cathedrals.py) ------------------------------------
    // In at every one's great door and up the middle, as far as its altar.
    if (m.cathedrals) {
        int         tried = 0, short_ = 0;
        double      least = 1e9;
        float       worst = 0;
        std::string bad;
        for (size_t t = 0; t < w->cathedrals.size(); ++t)
            for (const world::BridgeInstance& b : w->cathedrals[t]) {
                const world::BuildingInstance at{b.x, b.y, b.z, b.rot, b.col, b.row, 0, 0};
                Sim    sim(cw, m);
                double x, y, lx, ly;
                building_to_map(m, at, 0.0, -7.0, x, y);
                sim.place(x, y, b.z + 0.1);
                sim.run(0.3);
                sim.run(26.0, 1.0f, 0, -b.rot);
                const auto v = sim.view();
                map_to_building(m, at, v.x, v.y, lx, ly);
                least = std::min(least, ly);
                worst = std::max(worst, sim.worst_penetration);
                ++tried;
                // The octagon's altar is in its middle, 32 m in; the others' at the far end.
                if (ly < (m.cathedrals->types[t].name == "crown" ? 28.0 : 50.0) || std::fabs(lx) > 2.0) {
                    ++short_;
                    char where[96];
                    std::snprintf(where, sizeof where, " %s %.1f,%.1f", m.cathedrals->types[t].name.c_str(), lx, ly);
                    if (bad.size() < 200) bad += where;
                }
            }
        std::snprintf(buf, sizeof buf, "%d of them, at least %.0f m in, penetration %.3f; short: %d%s", tried, least, worst, short_, bad.c_str());
        check(tried > 0 && short_ == 0 && worst < 0.03f, "one walks up every cathedral to its altar", buf);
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
        // For h << R the classic estimate is (2/3)·ω·sqrt(2h³/g), a little more than what is left
        // of it in air.
        // Where no wall stands in the way of the drift: within 20 m anti-spinward, or a metre or two to the sides.
        const double h = 100.0;
        const auto   open = [&](double px, double py) {
            for (double d = -2.0; d <= 20.0; d += 1.0)
                for (const double s : {-2.0, 0.0, 2.0}) {
                    const auto g = cw.raycast_down(px - d, py + s, 150.0);
                    if (!g || g->building || std::fabs(g->alt - base) > 0.5) return false;
                }
            return true;
        };
        for (int k = 0; k < 4000 && !open(x, y); ++k) {
            const double a = 2.4 * k, r = 4.0 * std::sqrt(k);
            x = world::wrap_x(0.5 * m.map_w + r * std::cos(a));
            y = 0.5 * m.map_h + r * std::sin(a);
        }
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
        const double estimate = -2.0 / 3.0 * sim.frame.rate() * std::sqrt(2.0 * fallen * fallen * fallen / 9.81);
        std::snprintf(buf, sizeof buf, "fell %.1f s to alt %.1f, drift %+.2f m (estimate %+.2f), axial %+.3f m",
                      t, v.alt, drift, estimate, v.y - y);
        check(drift / estimate > 0.8 && drift / estimate < 1.2 && std::fabs(v.y - y) < 0.01,
              "100 m drop drifts anti-spinward", buf);
    }

    // -- Falling through the air, from beside the light column down ------------------------
    // The game's frame turns with the habitat, and has pseudoforces and all but still air. The same fall
    // from outside has neither: no force but the drag of air that goes round at ω r, and the wind. The two
    // must agree.
    {
        const double R = m.radius, omega = physics::RotatingFrame::for_radius(R, m.spin).rate(), y = 0.5 * m.map_h;
        const physics::CharacterParams params;
        const double x0 = 0.5 * m.map_w;
        double worst_r = 0, worst_turn = 0;
        std::string falls;
        for (double r0 : {101.0, 136.0, 1000.0}) {
            Sim sim(cw, m);
            sim.place(x0, y, R - r0);
            double p[2] = {r0, 0}, v[2] = {0, omega * r0};      // outside: x out through the start, y spinward
            double t = 0, turned = 0, last = x0, rise = 0, low = R, fastest = 0;
            const double dt = 1.0 / 2400.0;
            bool airborne = true;
            for (; t < 900 && airborne;) {
                sim.run(0.5);
                for (int k = 0; k < 1200; ++k) {
                    const double r = std::hypot(p[0], p[1]);
                    const double air  = omega + world::Air::wind(R - r, m.spin) / r;     // round at ω r, and the wind aloft
                    const double u[2] = {v[0] + air * p[1], v[1] - air * p[0]};
                    const double c = 0.5 * world::Air::density(R - r, R) * std::hypot(u[0], u[1])
                                   * 2 * 9.81 / (params.fall_speed * params.fall_speed * world::Air::k_atmosphere);
                    for (int i = 0; i < 2; ++i) v[i] -= c * u[i] * dt;
                    for (int i = 0; i < 2; ++i) p[i] += v[i] * dt;
                }
                t += 0.5;
                const auto s = sim.view();
                turned += world::wrap_dx(s.x - last);
                last     = s.x;
                airborne = !s.grounded && s.alt > 420;           // above every tower
                low      = std::min(low, s.alt);
                rise     = std::max(rise, s.alt - low);
                fastest  = std::max(fastest, std::hypot(double{s.v[0]}, double{s.v[1]}, double{s.v[2]}));
                const double phi = std::atan2(p[1], p[0]) - omega * t;
                worst_r    = std::max(worst_r, std::fabs(std::hypot(p[0], p[1]) - (R - s.alt)));
                worst_turn = std::max(worst_turn, std::fabs(std::remainder(phi - turned / R, 2 * std::numbers::pi)) * (R - s.alt));
            }
            std::snprintf(buf, sizeof buf, "%s%.0f m out: %.0f s, %.2f of a turn back, %.0f m/s at most%s", falls.empty() ? "" : "; ", r0, t,
                          -turned * m.spin / m.map_w, fastest, rise > 0.01 ? ", ROSE" : "");
            falls += buf;
            if (t > 330 || turned * m.spin < -0.8 * m.map_w || rise > 0.01) worst_r = 1e9;
        }
        std::snprintf(buf, sizeof buf, "%s; within %.1f m down and %.1f m round of the same fall seen from outside", falls.c_str(), worst_r,
                      worst_turn);
        check(worst_r < 8 && worst_turn < 8, "falls from the hub to the ground", buf);

        // Whatever keys are held on the way, at the top above all.
        double longest = 0, slowest = 1e9, rise = 0;
        for (int k = 0; k < 8; ++k) {
            Sim sim(cw, m);
            sim.place(x0, y, R - 136.0);
            const float yaw = static_cast<float>(k * std::numbers::pi / 4);
            double t = 0, low = R, minute = R - 136.0;
            while (t < 900 && !sim.view().grounded && sim.view().alt > 420) {
                sim.run(1.0, 1.0f, 0, yaw, false, true);
                t += 1.0;
                low  = std::min(low, sim.view().alt);
                rise = std::max(rise, sim.view().alt - low);
                if (std::fmod(t, 60.0) < 0.5) {
                    slowest = std::min(slowest, minute - sim.view().alt);
                    minute  = sim.view().alt;
                }
            }
            longest = std::max(longest, t);
        }
        std::snprintf(buf, sizeof buf, "sprinting eight ways from 136 m out: %.0f s at most, %.0f m or more every minute, %s", longest, slowest,
                      rise > 0.01 ? "ROSE" : "never up");
        check(longest < 420 && slowest > 60 && rise < 0.01, "can't steer to stay aloft", buf);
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
                        // Toward +x. Head on it stops; at a corner of the trunk's prism it slides off to the side.
                        // Either way it touches the trunk and never gets into it.
                        double nearest = 1e9;
                        for (int step = 0; step < 90; ++step) {
                            sim.run(1.0 / 30.0, 1.0f, 0, static_cast<float>(std::numbers::pi / 2));
                            const auto q = sim.view();
                            nearest = std::min(nearest, std::hypot(world::wrap_dx(q.x - tx), q.y - ty));
                        }
                        const double r = sp.trunk_radius * t.scale;   // modelled; it collides ~15% wider
                        std::snprintf(buf, sizeof buf, "%s at %.1f, %.1f, trunk r %.2f m: came to %.2f m from its axis, penetration %.3f",
                                      sp.name.c_str(), tx, ty, r, nearest, sim.worst_penetration);
                        check(nearest > r + 0.25 && nearest < 1.3 * r + 0.4 && sim.worst_penetration < 0.03f,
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
            check(went > 60.0 && hi - lo > std::min(0.5, 0.05 * walk_z) && grounded >= frames * 9 / 10 && sim.min_clearance > -0.03
                      && sim.worst_penetration < 0.03f,
                  "walks over a hill", buf);
        }
    }

    // -- The river: down its concrete bank and up again ---------------------------------
    if (m.water_z < 0) {
        // Look around the circumference for places where level ground gives way to water;
        // the run between them, square to the bank, comes from the slope itself.
        int    tried = 0, stuck = 0;
        double low = 1e9, back = 1e9, worst = 0, stuck_x = 0, stuck_y = 0;
        for (double y = 5250; y < m.map_h && tried < 24; y += 1130) {
            for (double x = 0; x < m.map_w; x += 3.0) {
                auto on = [&](double px, double py) {
                    auto g = cw.raycast_down(px, py, 2.0);
                    return g && !g->building ? g->alt : 1e9;
                };
                const double z = on(x, y);
                if (z > -1.2 || z < -1.8) continue;      // the middle of the slope
                // Not under a bridge, whose piers and abutments stand on the bank.
                const auto above = cw.raycast_down(x, y, 60.0);
                if (!above || std::fabs(above->alt - z) > 0.01) continue;
                const double dx = on(x + 0.3, y) - on(x - 0.3, y), dy = on(x, y + 0.3) - on(x, y - 0.3);
                const double grade = std::hypot(dx, dy);
                if (std::fabs(grade / 0.6 - 0.5) > 0.03) continue;
                const double ux = dx / grade, uy = dy / grade;
                if (std::fabs(on(x + 4.5 * ux, y + 4.5 * uy)) > 0.01
                    || !cw.water(x - 5 * ux, y - 5 * uy)) continue;
                Sim sim(cw, m);
                sim.place(x + 4.5 * ux, y + 4.5 * uy, 0);
                sim.run(0.5);
                sim.worst_penetration = 0;
                const float up = static_cast<float>(std::atan2(ux, uy));
                sim.run(2.5, 1.0f, 0, up + static_cast<float>(std::numbers::pi));
                low = std::min(low, sim.view().alt);
                const bool wet = sim.view().wet > 0.5f;
                sim.run(6.0, 1.0f, 0, up);
                back = std::min(back, sim.view().alt);
                worst = std::max(worst, static_cast<double>(sim.worst_penetration));
                ++tried;
                if (!wet || sim.view().alt < -0.2) ++stuck, stuck_x = x, stuck_y = y;
                break;
            }
        }
        std::snprintf(buf, sizeof buf, "%d banks, %d stuck (at %.0f, %.0f): down to %.2f, back up to %.2f or more, penetration %.3f",
                      tried, stuck, stuck_x, stuck_y, low, back, worst);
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
                if (!roadway(b) || !g || g->building || !cw.water(p[0], p[1])) continue;
                // Where the current doesn't carry one round it.
                if (const auto w = cw.water(p[0], p[1]); std::hypot(w->flow[0], w->flow[1]) > 0.35f) continue;
                Sim sim(cw, m);
                sim.place(p[0], p[1], m.water_z - 1.0);
                sim.run(6.0, 1.0f, 0, static_cast<float>(1.5 * std::numbers::pi - b.rot));   // toward local -x
                const auto   v  = sim.view();
                const double lx = 7 + std::cos(b.rot) * world::wrap_dx(v.x - p[0]) + std::sin(b.rot) * (v.y - p[1]);
                std::snprintf(buf, sizeof buf, "stopped %.2f m from its axis at alt %.2f, penetration %.3f", lx, v.alt,
                              sim.worst_penetration);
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
        // Open level ground, but for pillars and stairs: seen from under the lower line's deck.
        int plots = 0, bad = 0, seen = 0;
        double bx = 0, by = 0;
        for (const world::StationPlot& p : m.stations) {
            if (!cw.raycast_down(p.x, p.y + 20, 13.0)) continue;   // not exported
            ++plots;
            for (double u = -p.half_x + 1; u < p.half_x; u += 4.7) {
                for (double v = -p.half_y + 1; v < p.half_y; v += 4.7) {
                    if (std::min(std::fabs(u), std::fabs(v)) < 3.0) continue;
                    const auto g = cw.raycast_down(p.x + u, p.y + v, 13.0);
                    ++seen;
                    if (g && std::fabs(g->alt) < 0.01 && !g->building) continue;
                    ++bad;
                    bx = p.x + u;
                    by = p.y + v;
                }
            }
        }
        std::snprintf(buf, sizeof buf, "%d plots, %.1f%% of them pillars and stairs (last at %.0f, %.0f)", plots,
                      100.0 * bad / std::max(1, seen), bx, by);
        check(plots > 0 && bad < 0.04 * seen, "the ground under the stations is open", buf);

        for (size_t t = 0; t < m.maglev->types.size(); ++t) {
            const std::string& name = m.maglev->types[t].name;
            const bool         pillar = name == "pillar";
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
