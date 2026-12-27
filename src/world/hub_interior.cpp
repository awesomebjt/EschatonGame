#include "world/hub_interior.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <numbers>
#include <sstream>

#include "core/json.h"

namespace world {

int HubInterior::prop_index(const std::string& name) const
{
    for (size_t k = 0; k < props.size(); ++k)
        if (props[k].name == name) return static_cast<int>(k);
    return -1;
}

namespace {

bool read_box(const json::Value& v, HubBox& b)
{
    if (v.size() != 6) return false;
    for (size_t k = 0; k < 6; ++k) b[k] = static_cast<float>(v[k].as_double());
    return b[0] <= b[1] && b[2] <= b[3] && b[4] <= b[5];
}

} // namespace

std::optional<HubInterior> load_hub_interior(const std::string& dir, const std::vector<std::string>& ends)
{
    const std::string path = dir + "/interior.json";
    std::ifstream     in(path, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "hubs: no %s; nothing in the hubs collides (tools/forma_hub.py)\n", path.c_str());
        return std::nullopt;
    }
    std::ostringstream text;
    text << in.rdbuf();
    const auto doc = json::parse(text.str());
    auto bad = [&](const char* what) {
        std::fprintf(stderr, "hubs: %s: %s; regenerate with tools/forma_hub.py\n", path.c_str(), what);
        return std::nullopt;
    };
    if (!doc || (*doc)["version"].as_int() != 1) return bad("not a version-1 interior");

    HubInterior out;
    out.floor_radius = (*doc)["floor_radius"].as_double();
    out.wrap         = (*doc)["wrap"].as_double();
    out.ceiling      = (*doc)["ceiling"].as_double();
    out.light_from   = (*doc)["light_from"].as_double();
    out.depth[0]     = (*doc)["depth"][0].as_double();
    out.depth[1]     = (*doc)["depth"][1].as_double();
    if (out.floor_radius <= 0 || std::fabs(out.wrap - 2.0 * std::numbers::pi * out.floor_radius) > 1e-3 || out.ceiling <= 0
        || out.depth[1] <= out.depth[0])
        return bad("bad dimensions");

    const json::Value& props = (*doc)["props"];
    for (size_t k = 0; k < props.size(); ++k) {
        HubProp p;
        p.name  = props[k]["name"].as_string();
        p.curve = props[k]["curve"].as_bool();
        const json::Value& boxes = props[k]["boxes"];
        p.boxes.resize(boxes.size());
        for (size_t b = 0; b < boxes.size(); ++b)
            if (!read_box(boxes[b], p.boxes[b])) return bad("a prop's box is malformed");
        const json::Value& screens = props[k]["screens"];
        for (size_t n = 0; n < screens.size(); ++n) {
            const json::Value& q = screens[n];
            if (q.size() != 6) return bad("a prop's screen is malformed");
            const auto at = [&](size_t c) { return static_cast<float>(q[c].as_double()); };
            p.screens.push_back({at(0), at(1), at(2), at(3), at(4), at(5)});
        }
        out.props.push_back(std::move(p));
    }

    const json::Value& list = (*doc)["ends"];
    if (list.size() != ends.size()) return bad("not the manifest's hubs");
    for (size_t e = 0; e < list.size(); ++e) {
        const json::Value& src = list[e];
        HubEndInterior     end;
        end.name = src["name"].as_string();
        if (end.name != ends[e]) return bad("not the manifest's hubs");
        end.lit = src["lit"].as_bool();
        const json::Value& walls = src["walls"];
        end.walls.resize(walls.size());
        for (size_t b = 0; b < walls.size(); ++b)
            if (!read_box(walls[b], end.walls[b])) return bad("a wall's box is malformed");
        const json::Value& placed = src["props"];
        for (size_t k = 0; k < placed.size(); ++k) {
            const int prop = out.prop_index(placed[k][0].as_string());
            if (prop < 0) return bad("a placed prop isn't in the list");
            end.props.push_back({prop, placed[k][1].as_double(), placed[k][2].as_double(), placed[k][3].as_double()});
        }
        const json::Value& people = src["people"];
        for (size_t k = 0; k < people.size(); ++k) {
            const json::Value& q = people[k];
            if (q.size() != 8) return bad("a person is malformed");
            end.people.push_back({q[0].as_string(), q[1].as_string(), static_cast<uint8_t>(q[2].as_int()), q[3].as_bool(), q[4].as_double(),
                                  q[5].as_double(), q[6].as_double(), q[7].as_double()});
        }
        if (src["spawn"].size() == 3) {
            end.has_spawn = true;
            for (int k = 0; k < 3; ++k) end.spawn[k] = src["spawn"][k].as_double();
        }
        out.ends.push_back(std::move(end));
    }
    return out;
}

void placed_box_corners(const HubPlaced& p, const HubBox& b, double out[8][3])
{
    const double c = std::cos(p.heading), s = std::sin(p.heading);
    for (int k = 0; k < 8; ++k) {
        const double lx = b[k & 1], ly = b[2 + ((k >> 1) & 1)], lz = b[4 + (k >> 2)];
        out[k][0] = p.x + c * lx - s * ly;
        out[k][1] = p.y + s * lx + c * ly;
        out[k][2] = lz;
    }
}

} // namespace world
