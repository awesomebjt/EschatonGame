#include "world/formats.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/json.h"
#include "world/wrap.h"

namespace world {

namespace {

std::optional<std::vector<uint8_t>> read_file(const std::string& path)
{
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        std::fprintf(stderr, "world: cannot open %s\n", path.c_str());
        return std::nullopt;
    }
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> data(size > 0 ? static_cast<size_t>(size) : 0);
    const size_t got = data.empty() ? 0 : std::fread(data.data(), 1, data.size(), f);
    std::fclose(f);
    if (got != data.size()) {
        std::fprintf(stderr, "world: short read on %s\n", path.c_str());
        return std::nullopt;
    }
    return data;
}

// Bounds-checked sequential reader over a file image.
struct Reader
{
    const std::vector<uint8_t>& data;
    size_t                      pos = 0;

    template <typename T>
    bool read(T& out)
    {
        if (data.size() - pos < sizeof(T)) return false;
        std::memcpy(&out, data.data() + pos, sizeof(T));
        pos += sizeof(T);
        return true;
    }

    template <typename T>
    bool read_array(std::vector<T>& out, size_t count)
    {
        if (count > (data.size() - pos) / sizeof(T)) return false;
        out.resize(count);
        if (count) std::memcpy(out.data(), data.data() + pos, count * sizeof(T));
        pos += count * sizeof(T);
        return true;
    }
};

// The manifest's bridges block or one of its like, if there is one. False if it is malformed.
bool parse_modules(const json::Value& block, const char* what, std::optional<BridgeManifest>& out)
{
    if (!block.is_object()) return true;
    BridgeManifest b;
    b.file  = block["file"].as_string();
    b.width = static_cast<float>(block["width"].as_double());
    const json::Value& types = block["types"];
    for (size_t k = 0; k < types.size(); ++k) {
        BridgeType t;
        t.name = types[k]["name"].as_string();
        const json::Value& boxes = types[k]["collision"];
        for (size_t n = 0; n < boxes.size(); ++n) {
            std::array<float, 6> box{};
            for (size_t c = 0; c < 6 && boxes[n].size() == 6; ++c)
                box[c] = static_cast<float>(boxes[n][c].as_double());
            t.boxes.push_back(box);
        }
        const json::Value& tris = types[k]["triangles"];
        for (size_t n = 0; n < tris.size(); ++n) {
            if (tris[n].size() != 9) return false;
            std::array<float, 9> tri{};
            for (size_t c = 0; c < 9; ++c) tri[c] = static_cast<float>(tris[n][c].as_double());
            t.tris.push_back(tri);
        }
        const json::Value& shade = types[k]["shade"];
        for (size_t n = 0; n < shade.size(); ++n) {
            if (shade[n].size() != 6) return false;
            std::array<float, 6> r{};
            for (size_t c = 0; c < 6; ++c) r[c] = static_cast<float>(shade[n][c].as_double());
            t.shade.push_back(r);
        }
        const json::Value& screens = types[k]["screens"];
        for (size_t n = 0; n < screens.size(); ++n) {
            const json::Value& q = screens[n];
            if (q.size() != 6) return false;
            const auto at = [&](size_t c) { return static_cast<float>(q[c].as_double()); };
            t.screens.push_back({at(0), at(1), at(2), at(3), at(4), at(5)});
        }
        const json::Value& seats = types[k]["seats"];
        for (size_t n = 0; n < seats.size(); ++n) {
            if (seats[n].size() != 4) return false;
            std::array<float, 4> q{};
            for (size_t c = 0; c < 4; ++c) q[c] = static_cast<float>(seats[n][c].as_double());
            t.seats.push_back(q);
        }
        const json::Value& room = types[k]["room"];
        for (size_t c = 0; c < 6 && room.size() == 6; ++c) t.room[c] = static_cast<float>(room[c].as_double());
        const json::Value& points = types[k]["points"];
        for (size_t n = 0; n < points.keys.size(); ++n) {
            const json::Value& at = points.items[n];
            if (at.size() != 4) return false;
            std::array<float, 4> q{};
            for (size_t c = 0; c < 4; ++c) q[c] = static_cast<float>(at[c].as_double());
            t.points.emplace_back(points.keys[n], q);
        }
        const json::Value& spin = types[k]["spin"];
        if (spin.is_object()) {
            t.spin   = static_cast<float>(spin["rate"].as_double());
            t.axle   = spin["axis"].as_string() == "x";
            t.axle_z = static_cast<float>(spin["z"].as_double());
            t.orbit  = static_cast<float>(spin["orbit"].as_double());
        }
        const json::Value& glow = types[k]["glow"];
        if (glow.size() == 3) {
            for (size_t c = 0; c < 3; ++c) t.glow[c] = static_cast<float>(glow[c].as_double());
            t.reach = static_cast<float>(types[k]["reach"].as_double());
            t.power = static_cast<float>(types[k]["power"].as_double());
        }
        b.types.push_back(std::move(t));
    }
    if (b.file.empty() || b.types.empty()) {
        std::fprintf(stderr, "world: manifest %s block is incomplete\n", what);
        return false;
    }
    out = std::move(b);
    return true;
}

} // namespace

std::optional<Manifest> load_manifest(const std::string& path)
{
    const auto bytes = read_file(path);
    if (!bytes) return std::nullopt;

    const auto doc = json::parse({reinterpret_cast<const char*>(bytes->data()), bytes->size()});
    if (!doc) {
        std::fprintf(stderr, "world: %s is not valid JSON\n", path.c_str());
        return std::nullopt;
    }

    const json::Value& map = (*doc)["map"];
    Manifest m;
    m.map_w   = map["width"].as_double();
    m.map_h   = map["height"].as_double();
    m.chunk_x = map["chunk_x"].as_double();
    m.chunk_y = map["chunk_y"].as_double();
    m.radius  = map["cylinder_radius"].as_double();
    m.spin    = map["spin"].as_int() < 0 ? -1 : 1;      // older worlds don't say, and are the first
    m.cylinder = (*doc)["cylinder"]["name"].as_string();
    m.title    = (*doc)["cylinder"]["title"].as_string();
    m.seed     = (*doc)["cylinder"]["settings"]["cylinder.seed"].as_int();
    if (const json::Value& t = (*doc)["cylinder"]["twin"]; t.size() > 0) {
        m.twin       = t["name"].as_string();
        m.twin_title = t["title"].as_string();
        m.twin_seed  = t["seed"].as_int();
    }
    m.columns = map["columns"].as_int();
    m.rows    = map["rows"].as_int();
    m.end_rows = map["end_rows"].as_int(0);

    if (m.map_w != kMapW) {
        std::fprintf(stderr, "world: manifest map width %.3f != compiled wrap width %.3f\n",
                     m.map_w, kMapW);
        return std::nullopt;
    }
    if (m.columns <= 0 || m.rows <= 0 || m.chunk_x <= 0 || m.chunk_y <= 0 || m.radius <= 0
        || m.end_rows < 0
        || std::abs(m.columns * m.chunk_x - m.map_w) > 1e-6) {
        std::fprintf(stderr, "world: manifest map block is incomplete or inconsistent\n");
        return std::nullopt;
    }

    const json::Value& types = (*doc)["building_types"];
    for (size_t i = 0; i < types.size(); ++i) {
        BuildingType t;
        t.name      = types[i]["name"].as_string();
        t.height    = static_cast<float>(types[i]["height"].as_double());
        t.courtyard = types[i]["courtyard"].as_bool();
        t.tower     = types[i]["tower"].as_bool();
        t.light     = types[i]["light"].as_bool();
        t.factory   = types[i]["factory"].as_bool();
        const json::Value& plot = types[i]["footprint"];
        for (size_t k = 0; k < 4 && plot.size() == 4; ++k)
            for (size_t c = 0; c < 2; ++c) t.plot[k][c] = static_cast<float>(plot[k][c].as_double());
        m.building_types.push_back(std::move(t));
    }

    // Material 7 is the generator's MAT_BUILDING; the prototypes carry no colour.
    const json::Value& rgb = (*doc)["materials"]["7"];
    if (rgb.size() != 3) {
        std::fprintf(stderr, "world: manifest has no building material\n");
        return std::nullopt;
    }
    for (size_t k = 0; k < 3; ++k) m.building_rgb[k] = static_cast<float>(rgb[k].as_double());

    // Park and water as the exporter wrote them into the vertices (MAT_PARK, MAT_WATER).
    const json::Value& park  = (*doc)["materials"]["1"];
    const json::Value& water = (*doc)["materials"]["4"];
    for (size_t k = 0; k < 3 && park.size() == 3 && water.size() == 3; ++k) {
        m.park_rgb[k]  = static_cast<uint8_t>(park[k].as_double() * 255.0 + 0.5);
        m.water_rgb[k] = static_cast<uint8_t>(water[k].as_double() * 255.0 + 0.5);
    }
    // Likewise the pavements and the roads (MAT_GROUND, MAT_ROAD).
    const auto palette_rgb = [&](const char* id) -> std::optional<std::array<uint8_t, 3>> {
        const json::Value& c = (*doc)["materials"][id];
        if (c.size() != 3) return std::nullopt;
        std::array<uint8_t, 3> rgb8;
        for (size_t k = 0; k < 3; ++k) rgb8[k] = static_cast<uint8_t>(c[k].as_double() * 255.0 + 0.5);
        return rgb8;
    };
    m.ground_rgb = palette_rgb("0");
    m.road_rgb   = palette_rgb("2");
    const json::Value& marinas = (*doc)["marina"]["places"];
    for (size_t k = 0; k < marinas.size(); ++k)
        m.marinas.push_back({marinas[k]["at"][0].as_double(), marinas[k]["at"][1].as_double()});
    const json::Value& bank = (*doc)["materials"]["10"];   // MAT_BANK
    for (size_t k = 0; k < 3 && bank.size() == 3; ++k)
        m.bank_rgb[k] = static_cast<float>(bank[k].as_double());
    m.water_z = static_cast<float>((*doc)["river"]["water_z"].as_double(0));
    m.water_cell = (*doc)["water"]["cell"].as_double(0);

    const json::Value& facades = (*doc)["facades"];
    for (size_t i = 0; i < facades.size() && i < k_max_facades; ++i) {
        const json::Value& e = facades[i];
        Facade f;
        f.name  = e["name"].as_string();
        f.share = static_cast<float>(e["share"].as_double());
        const std::string finish = e["finish"].as_string();
        f.finish = finish == "plaster" ? k_finish_plaster
                 : finish == "concrete" ? k_finish_concrete
                 : finish == "brick" ? k_finish_brick
                 : finish == "steel" ? k_finish_steel : k_finish_regolith;
        const std::string use = e["use"].as_string();
        f.use = use == "factory" ? k_use_factory : use == "tower" ? k_use_tower : k_use_city;
        if (e["color"].size() != 3 || e["trim"].size() != 3 || !(f.share >= 0)) {
            std::fprintf(stderr, "world: manifest facade %zu is malformed\n", i);
            return std::nullopt;
        }
        for (size_t k = 0; k < 3; ++k) {
            f.rgb[k]  = static_cast<float>(e["color"][k].as_double());
            f.trim[k] = static_cast<float>(e["trim"][k].as_double());
        }
        m.facades.push_back(std::move(f));
    }

    const json::Value& chunks = (*doc)["chunks"];
    m.chunks.reserve(chunks.size());
    for (size_t k = 0; k < chunks.size(); ++k) {
        ChunkEntry c;
        c.i    = chunks[k]["i"].as_int(-1);
        c.j    = chunks[k]["j"].as_int(-1);
        c.file = chunks[k]["file"].as_string();
        if (c.i < 0 || c.i >= m.columns || c.j < -m.end_rows || c.j >= m.rows + m.end_rows
            || c.file.empty()) {
            std::fprintf(stderr, "world: manifest chunk entry %zu is malformed\n", k);
            return std::nullopt;
        }
        m.chunks.push_back(std::move(c));
    }

    const json::Value& mon = (*doc)["monuments"];
    if (mon.is_object()) {
        const double platform = mon["platform_height"].as_double();
        m.monument_top[0] = static_cast<float>(platform + mon["S"]["height"].as_double());
        m.monument_top[1] = static_cast<float>(platform + mon["M"]["height"].as_double());
        m.monument_top[2] = static_cast<float>(platform + mon["L"]["drum_height"].as_double()
                                               + mon["L"]["dome_radius"].as_double());
    }

    if (!parse_modules((*doc)["bridges"], "bridges", m.bridges)
        || !parse_modules((*doc)["maglev"], "maglev", m.maglev)
        || !parse_modules((*doc)["stations"], "stations", m.platforms)
        || !parse_modules((*doc)["props"], "props", m.props)
        || !parse_modules((*doc)["diners"], "diners", m.diners)
        || !parse_modules((*doc)["shops"], "shops", m.shops)
        || !parse_modules((*doc)["eateries"], "eateries", m.eateries)
        || !parse_modules((*doc)["lobbies"], "lobbies", m.lobbies)
        || !parse_modules((*doc)["fronts"], "fronts", m.fronts)
        || !parse_modules((*doc)["cellars"], "cellars", m.cellars)
        || !parse_modules((*doc)["cathedrals"], "cathedrals", m.cathedrals)
        || !parse_modules((*doc)["riverwalk"], "riverwalk", m.riverwalk)
        || !parse_modules((*doc)["marina"], "marina", m.marina)
        || !parse_modules((*doc)["landmarks"], "landmarks", m.landmarks)
        || !parse_modules((*doc)["features"], "features", m.features)
        || !parse_modules((*doc)["lamps"], "lamps", m.lamps)
        || !parse_modules((*doc)["street_signs"], "street_signs", m.street_signs))
        return std::nullopt;
    const json::Value& sites = (*doc)["features"]["sites"];
    for (size_t k = 0; k < sites.size(); ++k)
        if (const json::Value& r = sites[k]["rect"]; r.size() == 4)
            m.sites.push_back({sites[k]["kind"].as_string(), r[0].as_double(), r[1].as_double(), r[2].as_double(), r[3].as_double()});
    const json::Value& sign_names = (*doc)["street_signs"]["names"];
    for (size_t k = 0; k < sign_names.size(); ++k) m.sign_names.push_back(sign_names[k].as_string());
    const json::Value& lines = (*doc)["maglev"]["lines"];
    for (size_t k = 0; k < lines.size(); ++k) {
        const json::Value& a = lines[k]["start"];
        const json::Value& b = lines[k]["end"];
        if (a.size() != 2 || b.size() != 2) {
            std::fprintf(stderr, "world: manifest maglev line %zu is malformed\n", k);
            return std::nullopt;
        }
        MaglevLine l{lines[k]["kind"].as_string() == "axis", a[0].as_double(), a[1].as_double(),
                     b[0].as_double(), b[1].as_double(), lines[k]["z"].as_double(), {}};
        const json::Value& tracks = lines[k]["tracks"];
        for (size_t t = 0; t < tracks.size(); ++t) {
            const std::string& who = tracks[t]["service"].as_string();
            l.tracks.push_back({tracks[t]["offset"].as_double(), who == "express" ? TrackService::Express
                                                                 : who == "local" ? TrackService::Local
                                                                                  : TrackService::Loop});
        }
        m.lines.push_back(std::move(l));
    }
    if (const json::Value& h = (*doc)["hubs"]; h.is_object()) {
        const auto f = [](const json::Value& v) { return static_cast<float>(v.as_double()); };
        HubManifest hub;
        m.column_radius     = f(h["column"]["radius"]);
        m.column_gap        = f(h["column"]["gap"]);
        hub.hatch_radius    = f(h["hatch_radius"]);
        hub.shell_radius    = f(h["shell"]["radius"]);
        hub.shell_length    = f(h["shell"]["length"]);
        hub.shell_thickness = f(h["shell"]["thickness"]);
        hub.bay             = f(h["bay"]);
        hub.wall            = f(h["wall"]);
        hub.drum_radius     = f(h["drum"]["radius"]);
        hub.floor_radius    = f(h["drum"]["floor"]);
        hub.spin            = f(h["drum"]["spin"]) * static_cast<float>(m.spin);     // the manifest's has no sign
        if (const json::Value& y = h["ferry"]; y["z"].size() == 3 && y["gate"].size() == 5) {
            HubFerry g;
            g.middle = f(y["middle"]), g.rest = f(y["rest"]), g.lock = f(y["lock"]), g.hatch_slide = f(y["hatch_slide"]);
            g.sector = static_cast<int>(y["sector"].as_int()), g.sectors = std::max(1, static_cast<int>(y["sectors"].as_int()));
            for (size_t k = 0; k < 3; ++k) g.z[k] = f(y["z"][k]);
            for (size_t k = 0; k < 5; ++k) g.gate[k] = f(y["gate"][k]);
            hub.ferry = g;
        }
        hub.drum_z0         = f(h["drum"]["z"][0]);
        hub.drum_z1         = f(h["drum"]["z"][1]);
        hub.bulkhead        = f(h["drum"]["bulkhead"]);
        if (h["drum"]["door"].is_array()) {
            hub.bulkhead_glass = f(h["drum"]["bulkhead_glass"]);
            for (int k = 0; k < 2; ++k) hub.door[k] = f(h["drum"]["door"][k]);
        }
        hub.opening         = f(h["opening"]);
        hub.axis_clear      = f(h["axis_clear"]);
        hub.container_radius = f(h["container"]["radius"]);
        hub.container_length = f(h["container"]["length"]);
        if (const json::Value& t = h["trusses"]; t.is_object()) {
            hub.trusses.count = t["count"].as_int();
            hub.trusses.at    = f(t["at"]);
            for (int k = 0; k < 2; ++k) {
                hub.trusses.foot[k] = f(t["foot"][static_cast<size_t>(k)]);
                hub.trusses.head[k] = f(t["head"][static_cast<size_t>(k)]);
            }
            hub.trusses.reach = f(t["reach"]);
            hub.cap_radius    = f(h["cap"]["radius"]);
            hub.cap_z[0]      = f(h["cap"]["z"][0]);
            hub.cap_z[1]      = f(h["cap"]["z"][1]);
        }
        if (const json::Value& g = h["hangar"]; g.is_object()) {
            HubHangar& a = hub.hangar;
            a.bays       = g["bays"].as_int();
            a.middle     = f(g["middle"]);
            a.trap_half  = f(g["trapdoor"]["half"]);
            a.leaf_slide = f(g["trapdoor"]["slide"]);
            for (size_t k = 0; k < 2; ++k) {
                a.trap_z[k] = f(g["trapdoor"]["z"][k]);
                a.leaf[k]   = f(g["trapdoor"]["leaf"][k]);
                a.beam[k]   = f(g["beam"][k]);
                a.travel[k] = f(g["travel"][k]);
            }
            a.gate_z    = f(g["gate"]["z"]);
            a.gate_w    = f(g["gate"]["width"]);
            a.gate_h    = f(g["gate"]["height"]);
            a.gate_leaf = f(g["gate"]["leaf"]);
            a.end       = f(g["end"]);
            a.harness   = f(g["harness"]);
            for (size_t k = 0; k < 3; ++k) a.craft[k] = f(g["craft"][k]);
            a.lugs = f(g["lugs"]);
            a.rest = f(g["rest"]);
        }
        if (const json::Value& w = h["works"]; w.is_object()) {
            for (size_t k = 0; k < 4; ++k) hub.works.gallery[k] = f(w["gallery"][k]);
            for (size_t k = 0; k < 2; ++k) hub.works.garden[k] = f(w["garden"][k]);
            if (const json::Value& o = w["window"]; o.size() == 2)      // an older export has none: a dark window
                for (size_t k = 0; k < 2; ++k) hub.works.window[k] = f(o[k]);
            if (const json::Value& b = w["berths"]; b.is_object()) {
                for (size_t k = 0; k < b["at"].size(); ++k) hub.works.berth_at.push_back(f(b["at"][k]));
                hub.works.berth_rest   = f(b["rest"]);
                hub.works.berth_middle = f(b["middle"]);
                hub.works.berth_half   = f(b["half"]);
                hub.works.berth_top    = f(b["top"]);
                hub.works.berth_hood   = f(b["hood"]);
                hub.works.berth_leaf   = f(b["leaf"]);
                for (size_t k = 0; k < 4 && b["sign"].size() == 4; ++k) hub.works.berth_sign[k] = f(b["sign"][k]);
            }
        }
        if (const json::Value& p = h["pipes"]; p.is_object()) {
            hub.pipes.bundles      = p["bundles"].as_int();
            hub.pipes.saddle_every = f(p["saddle_every"]);
            for (size_t k = 0; k < p["kinds"].size(); ++k) {
                const json::Value& c = p["kinds"][k]["color"];
                hub.pipes.colors.push_back({f(c[0]), f(c[1]), f(c[2])});
            }
        }
        if (const json::Value& fl = h["flights"]; fl.is_object()) {
            HubFlights out;
            out.pad_phi = fl["pad_phi"].as_double();
            out.drop    = fl["drop"].as_double();
            out.lift    = fl["lift"].as_double();
            out.release = fl["release"].as_double();
            out.queue   = fl["queue"].as_double();
            const auto route = [](const json::Value& v, std::vector<CraftKnot>& to) {
                for (size_t k = 0; k < v.size(); ++k) {
                    if (v[k].size() != 10) return false;
                    CraftKnot n;
                    n.t = v[k][0].as_double();
                    for (size_t c = 0; c < 3; ++c) {
                        n.p[c] = v[k][1 + c].as_double();
                        n.v[c] = v[k][4 + c].as_double();
                        n.a[c] = v[k][7 + c].as_double();
                    }
                    to.push_back(n);
                }
                return to.size() >= 2;
            };
            if (!route(fl["out"], out.out) || !route(fl["back"], out.back) || !route(fl["axis"], out.axis)) {
                std::fprintf(stderr, "world: manifest hubs.flights is malformed\n");
                return std::nullopt;
            }
            if (const json::Value& g = fl["gallery"]; g.is_object()) {
                out.gallery_bay = g["bay"].as_int();
                out.gallery_pad = g["pad"].as_int();
                if (!route(g["direct"]["out"], out.direct_out) || !route(g["direct"]["back"], out.direct_back)
                    || !route(g["shuttle"]["out"], out.shuttle_out) || !route(g["shuttle"]["back"], out.shuttle_back)) {
                    std::fprintf(stderr, "world: manifest hubs.flights.gallery is malformed\n");
                    return std::nullopt;
                }
            }
            hub.flights = std::move(out);
        }
        const json::Value& ends = h["ends"];
        for (size_t k = 0; k < ends.size(); ++k) {
            HubEnd e;
            e.name   = ends[k]["name"].as_string();
            e.inward = ends[k]["inward"].as_int() < 0 ? -1 : 1;
            e.apex_y = ends[k]["apex_y"].as_double();
            for (size_t c = 0; c < 3; ++c) e.hatch_rgb[c] = f(ends[k]["hatch"][c]);
            e.cargo = ends[k]["cargo"].as_bool();
            e.works = ends[k]["works"].as_bool();
            hub.ends.push_back(std::move(e));
        }
        if (!(m.column_radius > 0) || !(hub.shell_radius > 0) || !(hub.floor_radius > 0) || hub.ends.empty()) {
            std::fprintf(stderr, "world: manifest hubs block is malformed\n");
            return std::nullopt;
        }
        m.hubs = std::move(hub);
    }
    const json::Value& tables = (*doc)["maglev"]["tables"];
    for (size_t k = 0; k < tables.size(); ++k)
        m.tables.push_back({tables[k]["x"].as_double(), tables[k]["to_x"].as_double(), tables[k]["y"].as_double(),
                            static_cast<float>(tables[k]["length"].as_double()), tables[k]["end"].as_int(1)});
    const json::Value& pads = (*doc)["maglev"]["pads"];
    for (size_t k = 0; k < pads.size(); ++k)
        m.pads.push_back({pads[k]["x"].as_double(), pads[k]["y"].as_double(),
                          static_cast<float>(pads[k]["alt"].as_double()),
                          static_cast<float>(pads[k]["radius"].as_double()), pads[k]["end"].as_int(1)});
    const json::Value& strips = (*doc)["strips"];
    for (size_t k = 0; k < strips.size(); ++k) {
        const json::Value& r = strips[k]["rect"];
        if (r.size() == 4) m.strips.push_back({r[0].as_double(), r[1].as_double(), r[2].as_double(), r[3].as_double()});
        const json::Value& avenues = strips[k]["avenues"];
        const json::Value& across  = strips[k]["streets"];
        if (avenues.size() == 0 || !across.is_object()) continue;
        StreetGrid g;
        g.name  = strips[k]["name"].as_string();
        g.theme = strips[k]["theme"].as_string();
        for (size_t a = 0; a < avenues.size(); ++a) g.avenues.push_back({avenues[a]["x"].as_double(), avenues[a]["name"].as_string()});
        g.street_y = across["y"].as_double();
        g.pitch    = across["pitch"].as_double();
        g.first    = across["first"].as_int(1);
        g.streets  = across["count"].as_int(0);
        if (g.pitch != 0) m.grids.push_back(std::move(g));
    }
    const json::Value& works = (*doc)["works"];
    for (size_t k = 0; k < works.size(); ++k) {
        const json::Value& r = works[k]["rect"];
        if (r.size() == 4) m.works.push_back({r[0].as_double(), r[1].as_double(), r[2].as_double(), r[3].as_double()});
    }
    const json::Value& stations = (*doc)["maglev"]["stations"];
    for (size_t k = 0; k < stations.size(); ++k)
        m.stations.push_back({stations[k]["x"].as_double(), stations[k]["y"].as_double(),
                              static_cast<float>(stations[k]["half_x"].as_double()),
                              static_cast<float>(stations[k]["half_y"].as_double()),
                              stations[k]["zone"].as_int(), stations[k]["index"].as_int()});

    const json::Value& trees = (*doc)["trees"];
    if (trees.is_object()) {
        TreeManifest t;
        t.file     = trees["file"].as_string();
        t.island_z = static_cast<float>(trees["island_z"].as_double(0.15));
        const json::Value& sp = trees["species"];
        for (size_t k = 0; k < sp.size(); ++k) {
            const json::Value& e = sp[k];
            TreeSpecies s;
            s.name             = e["name"].as_string();
            s.height           = static_cast<float>(e["height"].as_double());
            s.crown_radius     = static_cast<float>(e["crown_radius"].as_double());
            s.crown_base       = static_cast<float>(e["crown_base"].as_double());
            s.trunk_radius     = static_cast<float>(e["trunk_radius"].as_double());
            s.collision_height = static_cast<float>(e["collision_height"].as_double());
            s.shadow           = static_cast<float>(e["shadow"].as_double());
            if (s.name.empty() || s.height <= 0 || s.crown_radius <= 0 || s.trunk_radius <= 0) {
                std::fprintf(stderr, "world: manifest tree species %zu is malformed\n", k);
                return std::nullopt;
            }
            t.species.push_back(std::move(s));
        }
        if (t.file.empty() || t.species.empty() || t.species.size() > 127) {
            std::fprintf(stderr, "world: manifest trees block is incomplete\n");
            return std::nullopt;
        }
        m.trees = std::move(t);
    }
    return m;
}

std::optional<ChunkData> load_chunk(const std::string& path)
{
    const auto bytes = read_file(path);
    if (!bytes) return std::nullopt;

    Reader    r{*bytes};
    ChunkData c;
    if (!r.read(c.header) || std::memcmp(c.header.magic, "CHNK", 4) != 0 || c.header.version != 1) {
        std::fprintf(stderr, "world: %s is not a version-1 chunk\n", path.c_str());
        return std::nullopt;
    }
    const ChunkHeader& h = c.header;
    if (!r.read_array(c.vertices, h.vertex_count) || !r.read_array(c.indices, h.index_count)
        || !r.read_array(c.buildings, h.building_count)
        || !r.read_array(c.monuments, h.monument_count)) {
        std::fprintf(stderr, "world: %s is truncated\n", path.c_str());
        return std::nullopt;
    }
    for (const uint32_t idx : c.indices) {
        if (idx >= h.vertex_count) {
            std::fprintf(stderr, "world: %s has an out-of-range index\n", path.c_str());
            return std::nullopt;
        }
    }
    return c;
}

std::optional<PrototypeIndex> load_prototype_index(const std::string& path)
{
    const auto bytes = read_file(path);
    if (!bytes) return std::nullopt;

    const auto doc = json::parse({reinterpret_cast<const char*>(bytes->data()), bytes->size()});
    if (!doc || (*doc)["version"].as_int() != 2
        || (*doc)["vertex_stride"].as_int() != static_cast<int>(sizeof(BuildVertex))) {
        std::fprintf(stderr, "world: %s is not a version-2 prototype index\n", path.c_str());
        return std::nullopt;
    }

    PrototypeIndex x;
    const json::Value& bands = (*doc)["lod_bands"];
    for (size_t k = 0; k < bands.size(); ++k) {
        if (bands[k]["lod"].as_int(-1) != static_cast<int>(k)) {
            std::fprintf(stderr, "world: %s lists LOD bands out of order\n", path.c_str());
            return std::nullopt;
        }
        x.lod_bands.push_back({static_cast<float>(bands[k]["max_distance"].as_double()),
                               bands[k]["openings"].as_bool()});
    }
    x.interior_max_distance = static_cast<float>((*doc)["interior_max_distance"].as_double());
    const json::Value& tile = (*doc)["facade_tile"];
    x.bay         = static_cast<float>(tile["size"].as_double());
    x.window_w    = static_cast<float>(tile["window"]["width"].as_double());
    x.window_h    = static_cast<float>(tile["window"]["height"].as_double());
    x.window_sill = static_cast<float>(tile["window"]["sill"].as_double());
    x.recess      = static_cast<float>(tile["recess"].as_double());
    const json::Value& tower = (*doc)["tower_facade"];
    if (tower.is_object()) {
        constexpr const char* k_keys[9] = {"bay",       "pier",      "floor", "ground", "sill", "head",
                                           "shop_sill", "shop_head", "relief"};
        for (size_t k = 0; k < 9; ++k) x.tower[k] = static_cast<float>(tower[k_keys[k]].as_double());
    }
    const json::Value& files = (*doc)["files"];
    x.shell_file     = files["shell"].as_string();
    x.interior_file  = files["interior"].as_string();
    x.collision_file = files["collision"].as_string();
    if (x.lod_bands.empty() || x.bay <= 0 || x.window_w <= 0 || x.window_h <= 0
        || x.shell_file.empty() || x.interior_file.empty() || x.collision_file.empty()) {
        std::fprintf(stderr, "world: %s is incomplete\n", path.c_str());
        return std::nullopt;
    }
    return x;
}

std::optional<std::vector<PrototypeMesh>> load_prototypes(const std::string& path)
{
    const auto bytes = read_file(path);
    if (!bytes) return std::nullopt;

    Reader   r{*bytes};
    char     magic[4];
    uint32_t version = 0, count = 0;
    if (!r.read(magic) || std::memcmp(magic, "PROT", 4) != 0 || !r.read(version) || version != 2
        || !r.read(count)) {
        std::fprintf(stderr, "world: %s is not a version-2 prototype file\n", path.c_str());
        return std::nullopt;
    }

    // The 14-byte mesh header leaves everything after it unaligned; Reader copies
    // field by field, so that is fine.
    std::vector<PrototypeMesh> meshes(count);
    for (PrototypeMesh& m : meshes) {
        uint32_t nv = 0, ni = 0;
        if (!r.read(m.type) || !r.read(m.lod) || !r.read(m.part) || !r.read(nv) || !r.read(ni)
            || !r.read_array(m.vertices, nv) || !r.read_array(m.indices, ni)) {
            std::fprintf(stderr, "world: %s is truncated\n", path.c_str());
            return std::nullopt;
        }
        for (const uint32_t idx : m.indices) {
            if (idx >= nv) {
                std::fprintf(stderr, "world: %s has an out-of-range index\n", path.c_str());
                return std::nullopt;
            }
        }
    }
    return meshes;
}

std::optional<TreeFile> load_tree_file(const std::string& path)
{
    const auto bytes = read_file(path);
    if (!bytes) return std::nullopt;

    Reader   r{*bytes};
    char     magic[4];
    uint32_t version = 0, count = 0;
    TreeFile t;
    if (!r.read(magic) || std::memcmp(magic, "TREE", 4) != 0 || !r.read(version) || version < 1
        || version > 2 || !r.read(t.species) || !r.read(t.columns) || !r.read(t.rows) || !r.read(count)) {
        std::fprintf(stderr, "world: %s is not a version-1 or -2 tree file\n", path.c_str());
        return std::nullopt;
    }
    t.version = version;
    const size_t chunks = static_cast<size_t>(t.columns) * t.rows;
    bool ok = r.read_array(t.offsets, chunks + 1);
    if (ok && version == 1) {
        std::vector<TreeRecordV1> old;
        ok = r.read_array(old, count);
        t.trees.resize(old.size());
        for (size_t k = 0; k < old.size(); ++k)
            t.trees[k] = {old[k].x, old[k].y, old[k].kind, old[k].scale, old[k].rot, 0};
    } else if (ok) {
        ok = r.read_array(t.trees, count);
    }
    if (!ok) {
        std::fprintf(stderr, "world: %s is truncated\n", path.c_str());
        return std::nullopt;
    }
    for (size_t c = 0; c < chunks; ++c) {
        if (t.offsets[c] > t.offsets[c + 1]) {
            std::fprintf(stderr, "world: %s has a malformed chunk table\n", path.c_str());
            return std::nullopt;
        }
    }
    if (t.offsets[0] != 0 || t.offsets[chunks] != count) {
        std::fprintf(stderr, "world: %s chunk table doesn't cover its trees\n", path.c_str());
        return std::nullopt;
    }
    for (const TreeRecord& rec : t.trees) {
        if ((rec.kind & 0x7f) >= t.species) {
            std::fprintf(stderr, "world: %s has a tree of unknown species\n", path.c_str());
            return std::nullopt;
        }
    }
    return t;
}

std::optional<std::vector<BridgeRecord>> load_bridge_file(const std::string& path)
{
    const auto bytes = read_file(path);
    if (!bytes) return std::nullopt;

    Reader                    r{*bytes};
    char                      magic[4];
    uint32_t                  version = 0, count = 0;
    std::vector<BridgeRecord> out;
    if (!r.read(magic) || std::memcmp(magic, "BRDG", 4) != 0 || !r.read(version) || version != 1
        || !r.read(count) || !r.read_array(out, count)) {
        std::fprintf(stderr, "world: %s is not a version-1 bridge file, or is truncated\n", path.c_str());
        return std::nullopt;
    }
    return out;
}

} // namespace world
