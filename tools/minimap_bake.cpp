// The tablet's map: the whole habitat seen from straight above, as a pyramid of PNG tiles.
//
//   ./build/minimap_bake [world dir] [out dir] [--jobs n]
//
// (default: the source tree's world/ and world/minimap/). Reads the exported world as the game
// does (world::load_world), so rerun it after any export that changes what is on the floor.
//
// North (+y, the end with the cargo hub) is at the top and x (spinward) runs to the right, so the
// plan isn't mirrored; x wraps, every level's width being the whole circumference. Level 0 is
// 1.96 m a pixel, a chunk column to a 256-pixel tile, enough to tell an 8 m street from the
// pavements either side; each level after halves it, down to the whole floor in one tile. Each
// tile is L<level>/<row>_<col>.png, row 0 at the north; the last column and row of a level can be
// narrower. minimap.json says where everything is.
//
// It is a map, not a photograph: the world's own colours, flat, from overhead, the highest
// surface winning. Ground as the chunks colour it, water blue, slopes (hills, mountains, the
// river's banks) shaded as though lit from the north-west; roofs in their facade's colour with a
// short shadow; tree crowns by species; the stonework of the bridges, the maglev's guideway, the
// stations as their collision boxes' tops; past the mountains, the end caps' plate
// to the poles. No trains, no clouds, no light column.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include <zlib.h>

#include "world/facades.h"
#include "world/world_loader.h"
#include "world/wrap.h"

namespace {

namespace fs = std::filesystem;

constexpr int    k_tile   = 256;   // pixels
constexpr int    k_ss     = 2;     // samples a pixel, each way
constexpr int    k_levels = 7;

// -- Colour ---------------------------------------------------------------------

using Rgb = std::array<float, 3>;   // linear

float to_linear(float s) { return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f); }
float to_srgb(float l) { return l <= 0.0031308f ? l * 12.92f : 1.055f * std::pow(l, 1.0f / 2.4f) - 0.055f; }

struct Lut
{
    float   lin[256];
    uint8_t srgb[4096];     // from linear in [0, 1]
    Lut()
    {
        for (int i = 0; i < 256; ++i) lin[i] = to_linear(i / 255.0f);
        for (int i = 0; i < 4096; ++i)
            srgb[i] = static_cast<uint8_t>(std::lround(std::clamp(to_srgb(i / 4095.0f), 0.0f, 1.0f) * 255.0f));
    }
    uint8_t encode(float l) const { return srgb[std::clamp(static_cast<int>(l * 4095.0f + 0.5f), 0, 4095)]; }
};
const Lut g_lut;

// A display colour (as the world's palette gives them) to linear, clamped: the facades' are
// multipliers that may pass 1.
Rgb lin(float r, float g, float b) { return {to_linear(std::min(r, 0.95f)), to_linear(std::min(g, 0.95f)), to_linear(std::min(b, 0.95f))}; }
Rgb scale(Rgb c, float k) { return {c[0] * k, c[1] * k, c[2] * k}; }
uint32_t pack(const Rgb& c) { return g_lut.encode(c[0]) | g_lut.encode(c[1]) << 8 | g_lut.encode(c[2]) << 16; }

// Light from the north-west, 55° up: a slope facing it is lighter, one facing away darker, the
// flat as it is. Any lower and the north end's mountains, whose fronts face south, are one dark band.
constexpr float k_light[3] = {-0.40558f, 0.40558f, 0.81915f};
float relief(const float n[3], float strength)
{
    const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (!(len > 0)) return 1.0f;
    const float d = (n[0] * k_light[0] + n[1] * k_light[1] + n[2] * k_light[2]) / len;
    return std::clamp(1.0f + strength * (d - k_light[2]), 0.45f, 1.4f);
}

// The map's own colours where the world's aren't a map's.
const Rgb k_water   = lin(0.36f, 0.56f, 0.74f);
const Rgb k_cap     = lin(0.80f, 0.80f, 0.78f);    // the end caps' plate
const Rgb k_outside = lin(0.10f, 0.11f, 0.13f);    // past the poles
const Rgb k_stone   = lin(0.88f, 0.83f, 0.72f);    // the bridges
const Rgb k_guide   = lin(0.86f, 0.86f, 0.84f);    // the maglev's guideway
const Rgb k_station = lin(0.70f, 0.71f, 0.74f);
const Rgb k_church  = lin(0.93f, 0.90f, 0.82f);    // a cathedral's walls,
const Rgb k_quay    = lin(0.80f, 0.60f, 0.46f);    // the riverwalks' pavilions, the docks and boats
const Rgb k_boat    = lin(0.94f, 0.93f, 0.90f);
const Rgb k_leads   = lin(0.42f, 0.47f, 0.56f);    // and its roofs
constexpr float k_shadow = 0.70f;                  // light left in a building's shadow
// Crowns flat in their species' colour: shaded, the forests' speckle cost a fifth more bytes.
constexpr float k_crown_relief = 0.0f;

Rgb tree_colour(const std::string& species)
{
    if (species.find("cherry") != std::string::npos) return lin(0.84f, 0.62f, 0.70f);
    if (species.find("japanese") != std::string::npos) return lin(0.62f, 0.27f, 0.20f);
    if (species.find("birch") != std::string::npos) return lin(0.47f, 0.60f, 0.28f);
    if (species.find("maple") != std::string::npos) return lin(0.30f, 0.47f, 0.20f);
    return lin(0.23f, 0.39f, 0.17f);   // oak, and anything else
}

// -- The frame ----------------------------------------------------------------------

struct Frame
{
    double map_w = 0, map_h = 0, radius = 0;
    double px = 0;          // metres a level-0 pixel
    double y_top = 0;       // map y at the top edge
    int    width = 0;       // level-0 pixels around
    int    rows = 0;        // level-0 tile rows, the bands: the floor and both caps to the poles
    double h() const { return px / k_ss; }                 // metres a sample
    double band_y0(int b) const { return y_top - (b + 1) * k_tile * px; }   // its southern edge
    double band_y1(int b) const { return y_top - b * k_tile * px; }
    // The bands [b0, b1] that map y in [y0, y1] touches.
    void bands(double y0, double y1, int& b0, int& b1) const
    {
        b0 = std::clamp(static_cast<int>(std::floor((y_top - y1) / (k_tile * px))), 0, rows - 1);
        b1 = std::clamp(static_cast<int>(std::floor((y_top - y0) / (k_tile * px))), 0, rows - 1);
    }
};

// A vertex in map metres, with its colour already shaded.
struct P
{
    double x, y;
    float  z;
    Rgb    c;
};

// One band of samples: a tile row at level 0.
struct Band
{
    const Frame&          f;
    int                   b = 0;
    int                   w = 0, h = 0;   // samples
    std::vector<float>    depth;
    std::vector<uint32_t> color;          // sRGB8
    std::vector<uint8_t>  shade;          // in a building's shadow

    explicit Band(const Frame& frame) : f(frame)
    {
        w = f.width * k_ss;
        h = k_tile * k_ss;
        depth.resize(static_cast<size_t>(w) * h);
        color.resize(depth.size());
        shade.resize(depth.size());
    }

    void clear(int band)
    {
        b = band;
        for (int j = 0; j < h; ++j) {
            const double y  = f.y_top - (b * k_tile * k_ss + j + 0.5) * f.h();
            const double u  = y < 0 ? -y : y - f.map_h;
            const Rgb    bg = u > f.radius ? k_outside : k_cap;      // beyond an end, the cap to the pole
            std::fill_n(color.begin() + static_cast<size_t>(j) * w, w, pack(bg));
        }
        std::fill(depth.begin(), depth.end(), -1e9f);
        std::fill(shade.begin(), shade.end(), uint8_t{0});
    }

    // Map metres to samples: x across from 0, y down from the band's top.
    double sx(double x) const { return x / f.h(); }
    double sy(double y) const { return (f.y_top - y) / f.h() - static_cast<double>(b) * k_tile * k_ss; }

    template <class Fn>
    void each_wrap(double xmin, double xmax, Fn&& fn) const
    {
        // Shift so the leftmost point is on the map, then again if it runs off its right edge.
        const double W     = f.map_w;
        const double shift = -W * std::floor(xmin / W);
        fn(shift);
        if (xmax + shift > W) fn(shift - W);
    }

    void tri(const P& a, const P& b, const P& c) { raster(a, b, c, false); }
    void shadow_tri(const P& a, const P& b, const P& c) { raster(a, b, c, true); }

    void raster(const P& a, const P& b, const P& c, bool shadow)
    {
        const double ymax = std::max({a.y, b.y, c.y}), ymin = std::min({a.y, b.y, c.y});
        if (sy(ymax) >= h || sy(ymin) < 0) return;
        const double xmin = std::min({a.x, b.x, c.x}), xmax = std::max({a.x, b.x, c.x});
        each_wrap(xmin, xmax, [&](double shift) {
            const double x0 = sx(a.x + shift), y0 = sy(a.y), x1 = sx(b.x + shift), y1 = sy(b.y), x2 = sx(c.x + shift), y2 = sy(c.y);
            const double area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
            if (std::fabs(area) < 1e-12) return;
            const int i0 = std::max(0, static_cast<int>(std::floor(std::min({x0, x1, x2}) - 0.5)) + 1);
            const int i1 = std::min(w - 1, static_cast<int>(std::floor(std::max({x0, x1, x2}) - 0.5)));
            const int j0 = std::max(0, static_cast<int>(std::floor(std::min({y0, y1, y2}) - 0.5)) + 1);
            const int j1 = std::min(h - 1, static_cast<int>(std::floor(std::max({y0, y1, y2}) - 0.5)));
            const double inv = 1.0 / area;
            for (int j = j0; j <= j1; ++j) {
                const double py = j + 0.5;
                for (int i = i0; i <= i1; ++i) {
                    const double qx = i + 0.5;
                    const double w0 = ((x1 - qx) * (y2 - py) - (x2 - qx) * (y1 - py)) * inv;
                    const double w1 = ((x2 - qx) * (y0 - py) - (x0 - qx) * (y2 - py)) * inv;
                    const double w2 = 1.0 - w0 - w1;
                    if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                    const size_t k = static_cast<size_t>(j) * w + i;
                    const float  z = static_cast<float>(w0 * a.z + w1 * b.z + w2 * c.z);
                    if (shadow) {
                        if (depth[k] < z) shade[k] = 1;
                        continue;
                    }
                    if (z < depth[k]) continue;
                    depth[k] = z;
                    const Rgb col{static_cast<float>(w0 * a.c[0] + w1 * b.c[0] + w2 * c.c[0]),
                                  static_cast<float>(w0 * a.c[1] + w1 * b.c[1] + w2 * c.c[1]),
                                  static_cast<float>(w0 * a.c[2] + w1 * b.c[2] + w2 * c.c[2])};
                    color[k] = pack(col);
                }
            }
        });
    }

    // A tree's crown from above: a disc, domed so that neighbours meet where they would.
    void crown(double x, double y, double r, float top, const Rgb& c)
    {
        each_wrap(x - r, x + r, [&](double shift) {
            const double cx = sx(x + shift), cy = sy(y), rr = r / f.h();
            const int i0 = std::max(0, static_cast<int>(std::ceil(cx - rr - 0.5)));
            const int i1 = std::min(w - 1, static_cast<int>(std::floor(cx + rr - 0.5)));
            const int j0 = std::max(0, static_cast<int>(std::ceil(cy - rr - 0.5)));
            const int j1 = std::min(h - 1, static_cast<int>(std::floor(cy + rr - 0.5)));
            for (int j = j0; j <= j1; ++j)
                for (int i = i0; i <= i1; ++i) {
                    const double dx = (i + 0.5 - cx) / rr, dy = (j + 0.5 - cy) / rr, d2 = dx * dx + dy * dy;
                    if (d2 > 1.0) continue;
                    const size_t k  = static_cast<size_t>(j) * w + i;
                    const double nz = std::sqrt(1.0 - d2);
                    const float  z  = top - static_cast<float>((1.0 - nz) * 0.5 * r);
                    if (z < depth[k]) continue;
                    depth[k] = z;
                    // Lit a little from the north-west: samples are y down, so north is −dy.
                    const float n[3] = {static_cast<float>(dx), static_cast<float>(-dy), static_cast<float>(nz)};
                    color[k] = pack(scale(c, relief(n, k_crown_relief)));
                }
        });
    }
};

// -- What there is to draw, by band ---------------------------------------------------------------

struct Item { uint32_t a, b; };     // what it is depends on the list

struct Lists
{
    std::vector<std::vector<uint32_t>> groups;     // terrain groups
    std::vector<std::vector<Item>>     buildings;  // (type, index)
    std::vector<std::vector<uint32_t>> trees;
    std::vector<std::vector<Item>>     modules;    // (set << 16 | type, index)
};

struct Scene
{
    const world::WorldData& w;
    const Frame&            f;
    // Per building type: its LOD3 exterior, and how far it reaches from its origin.
    std::vector<const world::PrototypeMesh*> mesh;
    std::vector<float>                       reach;
    std::vector<Rgb>                         facade;
    std::vector<Rgb>                         crown;
    std::vector<uint8_t>                     species;   // of each tree
    struct Set
    {
        const world::BridgeManifest*                      manifest = nullptr;
        const std::vector<std::vector<world::BridgeInstance>>* modules = nullptr;
        Rgb                                               color;
        std::vector<float>                                reach;   // per type, before stretching
    };
    std::vector<Set> sets;
    Lists            lists;

    Scene(const world::WorldData& world, const Frame& frame) : w(world), f(frame) {}

    double cx(float col) const { return (col + 0.5) * w.manifest.chunk_x; }
    double cy(float row) const { return (row + 0.5) * w.manifest.chunk_y; }

    void build()
    {
        const world::Manifest& m = w.manifest;
        lists.groups.resize(f.rows);
        lists.buildings.resize(f.rows);
        lists.trees.resize(f.rows);
        lists.modules.resize(f.rows);
        int b0, b1;

        for (size_t g = 0; g < w.groups.size(); ++g) {
            const world::TerrainGroup& tg = w.groups[g];
            double y0 = 1e30, y1 = -1e30;
            for (const world::Vertex& v : tg.vertices) {
                y0 = std::min(y0, tg.centre_y + v.pos[1]);
                y1 = std::max(y1, tg.centre_y + v.pos[1]);
            }
            if (y0 > y1) continue;
            f.bands(y0, y1, b0, b1);
            for (int b = b0; b <= b1; ++b) lists.groups[b].push_back(static_cast<uint32_t>(g));
        }

        mesh.assign(w.prototypes.size(), nullptr);
        reach.assign(w.prototypes.size(), 0.0f);
        for (size_t t = 0; t < w.prototypes.size(); ++t) {
            const auto& lods = w.prototypes[t].lods;
            for (auto it = lods.rbegin(); it != lods.rend() && !mesh[t]; ++it)
                if (!(*it)[world::k_part_exterior].empty()) mesh[t] = &(*it)[world::k_part_exterior];
            if (!mesh[t]) continue;
            for (const world::BuildVertex& v : mesh[t]->vertices)
                reach[t] = std::max(reach[t], std::hypot(v.pos[0], v.pos[1]));
        }
        for (const world::Facade& fc : m.facades) facade.push_back(lin(fc.rgb[0], fc.rgb[1], fc.rgb[2]));
        if (facade.empty()) facade.push_back(lin(m.building_rgb[0], m.building_rgb[1], m.building_rgb[2]));
        for (size_t t = 0; t < w.buildings.size() && t < mesh.size(); ++t)
            for (size_t k = 0; k < w.buildings[t].size(); ++k) {
                const world::BuildingInstance& bi = w.buildings[t][k];
                const double y = cy(bi.row) + bi.y, r = reach[t] + 10.0;
                f.bands(y - r, y + r, b0, b1);
                for (int b = b0; b <= b1; ++b) lists.buildings[b].push_back({static_cast<uint32_t>(t), static_cast<uint32_t>(k)});
            }

        for (const world::TreeSpecies& s : w.trees.species) {
            std::string name = s.name;
            for (char& ch : name) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            crown.push_back(tree_colour(name));
        }
        if (!w.trees.empty()) {
            species.assign(w.trees.instances.size(), 0);
            const int cols = w.trees.columns, rows = w.trees.rows;
            for (int j = 0; j < rows; ++j)
                for (int i = 0; i < cols; ++i)
                    for (size_t s = 0; s < w.trees.species_count(); ++s)
                        for (uint32_t k = w.trees.first(i, j, s); k < w.trees.end(i, j, s); ++k) {
                            const world::TreeInstance& t = w.trees.instances[k];
                            species[k] = static_cast<uint8_t>(s);
                            const double y = cy(t.row) + t.y, r = w.trees.species[s].crown_radius * t.scale + 1.0;
                            f.bands(y - r, y + r, b0, b1);
                            for (int b = b0; b <= b1; ++b) lists.trees[b].push_back(k);
                        }
        }

        const auto add_set = [&](const std::optional<world::BridgeManifest>& bm,
                                 const std::vector<std::vector<world::BridgeInstance>>& mods, const Rgb& c) {
            if (!bm) return;
            Set s{&*bm, &mods, c, {}};
            for (const world::BridgeType& t : bm->types) {
                float r = 0;
                for (const auto& bx : t.boxes)
                    for (float x : {bx[0], bx[3]})
                        for (float y : {bx[1], bx[4]}) r = std::max(r, std::hypot(x, y));
                for (const auto& tr : t.tris)
                    for (int v = 0; v < 3; ++v) r = std::max(r, std::hypot(tr[3 * v], tr[3 * v + 1]));
                s.reach.push_back(r);
            }
            const uint32_t set = static_cast<uint32_t>(sets.size());
            for (size_t t = 0; t < mods.size() && t < s.reach.size(); ++t)
                for (size_t k = 0; k < mods[t].size(); ++k) {
                    const world::BridgeInstance& bi = mods[t][k];
                    const double y = cy(bi.row) + bi.y, r = s.reach[t] * std::max(1.0f, bi.stretch) + 1.0;
                    f.bands(y - r, y + r, b0, b1);
                    for (int b = b0; b <= b1; ++b) lists.modules[b].push_back({set << 16 | static_cast<uint32_t>(t), static_cast<uint32_t>(k)});
                }
            sets.push_back(std::move(s));
        };
        add_set(m.bridges, w.bridges, k_stone);
        add_set(m.maglev, w.maglev, k_guide);
        add_set(m.platforms, w.platforms, k_station);
        add_set(m.cathedrals, w.cathedrals, k_church);
        add_set(m.riverwalk, w.riverwalk, k_quay);
        add_set(m.marina, w.marina, k_boat);
    }

    void draw(Band& band) const
    {
        const world::Manifest& m = w.manifest;
        const int b = band.b;

        // The ground.
        const Rgb bank = lin(m.bank_rgb[0], m.bank_rgb[1], m.bank_rgb[2]);
        for (uint32_t g : lists.groups[b]) {
            const world::TerrainGroup& tg = w.groups[g];
            const double y0 = f.band_y0(b) - 1.0, y1 = f.band_y1(b) + 1.0;
            for (size_t i = 0; i + 2 < tg.indices.size(); i += 3) {
                P p[3];
                bool below = true, above = true;
                for (int v = 0; v < 3; ++v) {
                    const world::Vertex& vx = tg.vertices[tg.indices[i + v]];
                    const double y = tg.centre_y + vx.pos[1];
                    below = below && y < y0;
                    above = above && y > y1;
                    Rgb c;
                    switch (vx.rgba[3]) {
                        case world::k_surface_water: c = k_water; break;
                        case world::k_surface_bank:  c = bank; break;
                        default: c = {g_lut.lin[vx.rgba[0]], g_lut.lin[vx.rgba[1]], g_lut.lin[vx.rgba[2]]};
                    }
                    p[v] = {tg.centre_x + vx.pos[0], y, vx.pos[2], scale(c, relief(vx.nrm, 1.4f))};
                }
                if (below || above) continue;
                band.tri(p[0], p[1], p[2]);
            }
        }

        // The modules: the tops of their boxes, and their triangles as they are.
        for (const Item& it : lists.modules[b]) {
            const Set&                   s  = sets[it.a >> 16];
            const world::BridgeType&     t  = s.manifest->types[it.a & 0xffff];
            const world::BridgeInstance& bi = (*s.modules)[it.a & 0xffff][it.b];
            const double ox = cx(bi.col) + bi.x, oy = cy(bi.row) + bi.y, c = std::cos(bi.rot), sn = std::sin(bi.rot);
            const auto at = [&](float lx, float ly, float lz) {
                const double x = lx * bi.stretch;
                return P{ox + c * x - sn * ly, oy + sn * x + c * ly, static_cast<float>(bi.z + lz + bi.slope * x), s.color};
            };
            for (const auto& bx : t.boxes) {
                const P q0 = at(bx[0], bx[1], bx[5]), q1 = at(bx[3], bx[1], bx[5]), q2 = at(bx[3], bx[4], bx[5]), q3 = at(bx[0], bx[4], bx[5]);
                band.tri(q0, q1, q2);
                band.tri(q0, q2, q3);
            }
            // A cathedral's boxes are what one walks into, so its roof is where it keeps the light off.
            if (m.cathedrals && s.manifest == &*m.cathedrals)
                for (const auto& r : t.shade) {
                    P q[4] = {at(r[0], r[1], r[5]), at(r[2], r[1], r[5]), at(r[2], r[3], r[5]), at(r[0], r[3], r[5])};
                    for (P& p : q) p.c = k_leads;
                    band.tri(q[0], q[1], q[2]);
                    band.tri(q[0], q[2], q[3]);
                }
            for (const auto& tr : t.tris) band.tri(at(tr[0], tr[1], tr[2]), at(tr[3], tr[4], tr[5]), at(tr[6], tr[7], tr[8]));
        }

        // The buildings, and their shadows to the south-east, as long as they are high but no more
        // than a few pixels.
        for (const Item& it : lists.buildings[b]) {
            const world::PrototypeMesh* pm = mesh[it.a];
            if (!pm) continue;
            const world::BuildingInstance& bi = w.buildings[it.a][it.b];
            const world::BuildingType*     bt = it.a < m.building_types.size() ? &m.building_types[it.a] : nullptr;
            const double ox = cx(bi.col) + bi.x, oy = cy(bi.row) + bi.y, c = std::cos(bi.rot), sn = std::sin(bi.rot);
            const size_t finish = std::min(static_cast<size_t>(bi.facade), facade.size() - 1);
            const Rgb    base   = scale(facade[finish], bt && bt->tower ? 0.62f : 0.72f);
            for (size_t i = 0; i + 2 < pm->indices.size(); i += 3) {
                P p[3];
                for (int v = 0; v < 3; ++v) {
                    const world::BuildVertex& vx = pm->vertices[pm->indices[i + v]];
                    const float n[3] = {static_cast<float>(c * vx.nrm[0] - sn * vx.nrm[1]),
                                        static_cast<float>(sn * vx.nrm[0] + c * vx.nrm[1]), vx.nrm[2]};
                    p[v] = {ox + c * vx.pos[0] - sn * vx.pos[1], oy + sn * vx.pos[0] + c * vx.pos[1], bi.z + vx.pos[2],
                            scale(base, relief(n, 0.9f))};
                }
                band.tri(p[0], p[1], p[2]);
            }
        }

        // The trees.
        for (uint32_t k : lists.trees[b]) {
            const world::TreeInstance& t  = w.trees.instances[k];
            const size_t               s  = species[k];
            const world::TreeSpecies&  sp = w.trees.species[s];
            band.crown(cx(t.col) + t.x, cy(t.row) + t.y, sp.crown_radius * t.scale, t.z + sp.height * t.scale, crown[s]);
        }

        // Last, so that they fall on whatever ends up on the ground: the buildings' shadows.
        for (const Item& it : lists.buildings[b]) {
            const world::PrototypeMesh* pm = mesh[it.a];
            if (!pm) continue;
            const world::BuildingInstance& bi = w.buildings[it.a][it.b];
            const world::BuildingType*     bt = it.a < m.building_types.size() ? &m.building_types[it.a] : nullptr;
            const double ox = cx(bi.col) + bi.x, oy = cy(bi.row) + bi.y, c = std::cos(bi.rot), sn = std::sin(bi.rot);
            const float  cast = std::min(bt ? bt->height : 20.0f, 24.0f) * 0.3f;
            for (size_t i = 0; i + 2 < pm->indices.size(); i += 3) {
                P q[3];
                for (int v = 0; v < 3; ++v) {
                    const world::BuildVertex& vx = pm->vertices[pm->indices[i + v]];
                    q[v] = {ox + c * vx.pos[0] - sn * vx.pos[1] + cast, oy + sn * vx.pos[0] + c * vx.pos[1] - cast, bi.z + 0.3f, {}};
                }
                band.shadow_tri(q[0], q[1], q[2]);
            }
        }
    }
};

// -- Images ---------------------------------------------------------------------------------

struct Image
{
    int                  w = 0, h = 0;
    std::vector<uint8_t> rgb;
    Image() = default;
    Image(int width, int height) : w(width), h(height), rgb(static_cast<size_t>(width) * height * 3) {}
    uint8_t* row(int j) { return rgb.data() + static_cast<size_t>(j) * w * 3; }
    const uint8_t* row(int j) const { return rgb.data() + static_cast<size_t>(j) * w * 3; }
};

// Half the size, averaged in linear light. Odd sizes round up, the last column or row alone.
Image half(const Image& in)
{
    Image out((in.w + 1) / 2, (in.h + 1) / 2);
    for (int j = 0; j < out.h; ++j)
        for (int i = 0; i < out.w; ++i)
            for (int ch = 0; ch < 3; ++ch) {
                float sum = 0;
                int   n   = 0;
                for (int dj = 0; dj < 2; ++dj)
                    for (int di = 0; di < 2; ++di) {
                        const int y = 2 * j + dj, x = 2 * i + di;
                        if (y >= in.h || x >= in.w) continue;
                        sum += g_lut.lin[in.row(y)[3 * x + ch]];
                        ++n;
                    }
                out.row(j)[3 * i + ch] = g_lut.encode(sum / n);
            }
    return out;
}

void put_u32(std::vector<uint8_t>& v, uint32_t x)
{
    for (int s = 24; s >= 0; s -= 8) v.push_back(static_cast<uint8_t>(x >> s));
}

void chunk(std::vector<uint8_t>& png, const char* type, const std::vector<uint8_t>& data)
{
    put_u32(png, static_cast<uint32_t>(data.size()));
    const size_t at = png.size();
    png.insert(png.end(), type, type + 4);
    png.insert(png.end(), data.begin(), data.end());
    put_u32(png, static_cast<uint32_t>(crc32(0, png.data() + at, static_cast<uInt>(png.size() - at))));
}

uint8_t paeth(int a, int b, int c)
{
    const int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    return static_cast<uint8_t>(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}

// An RGB PNG of the w × h pixels at (x0, y0), each row's filter the one that leaves least to say.
bool write_png(const fs::path& path, const Image& img, int x0, int y0, int w, int h)
{
    const size_t stride = static_cast<size_t>(w) * 3;
    std::vector<uint8_t> raw;
    raw.reserve((stride + 1) * h);
    std::vector<uint8_t> zero(stride, 0), trial[4];
    for (auto& t : trial) t.resize(stride);
    for (int j = 0; j < h; ++j) {
        const uint8_t* cur  = img.row(y0 + j) + static_cast<size_t>(x0) * 3;
        const uint8_t* prev = j ? img.row(y0 + j - 1) + static_cast<size_t>(x0) * 3 : zero.data();
        long best_sum = -1;
        int  best     = 0;
        for (int f = 0; f < 4; ++f) {
            long sum = 0;
            for (size_t i = 0; i < stride; ++i) {
                const int a = i >= 3 ? cur[i - 3] : 0, b = prev[i], c = i >= 3 ? prev[i - 3] : 0;
                const uint8_t pred = f == 0 ? 0 : f == 1 ? static_cast<uint8_t>(a) : f == 2 ? static_cast<uint8_t>(b) : paeth(a, b, c);
                const uint8_t d    = static_cast<uint8_t>(cur[i] - pred);
                trial[f][i] = d;
                sum += d < 128 ? d : 256 - d;
            }
            if (best_sum < 0 || sum < best_sum) best_sum = sum, best = f;
        }
        raw.push_back(static_cast<uint8_t>(best == 3 ? 4 : best));     // PNG's Paeth is filter 4
        raw.insert(raw.end(), trial[best].begin(), trial[best].end());
    }
    uLongf               size = compressBound(static_cast<uLong>(raw.size()));
    std::vector<uint8_t> z(size);
    if (compress2(z.data(), &size, raw.data(), static_cast<uLong>(raw.size()), 9) != Z_OK) return false;
    z.resize(size);

    std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    std::vector<uint8_t> ihdr;
    put_u32(ihdr, static_cast<uint32_t>(w));
    put_u32(ihdr, static_cast<uint32_t>(h));
    ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});      // 8 bits, RGB
    chunk(png, "IHDR", ihdr);
    chunk(png, "sRGB", {0});
    chunk(png, "IDAT", z);
    chunk(png, "IEND", {});
    std::FILE* out = std::fopen(path.string().c_str(), "wb");
    if (!out) return false;
    const bool ok = std::fwrite(png.data(), 1, png.size(), out) == png.size();
    return std::fclose(out) == 0 && ok;
}

fs::path tile_path(const fs::path& root, int level, int row, int col)
{
    char name[32];
    std::snprintf(name, sizeof name, "L%d/%03d_%03d.png", level, row, col);
    return root / name;
}

// Every tile of a level image whose top row is tile row `row0`, `rows` of them.
bool write_tiles(const fs::path& root, int level, const Image& img, int row0, int rows)
{
    bool ok = true;
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c * k_tile < img.w; ++c) {
            const int y = r * k_tile, x = c * k_tile;
            if (y >= img.h) break;
            ok = write_png(tile_path(root, level, row0 + r, c), img, x, y, std::min(k_tile, img.w - x), std::min(k_tile, img.h - y)) && ok;
        }
    return ok;
}

} // namespace

int main(int argc, char** argv)
{
    std::string world_dir = WORLD_DIR, out_dir;
    int jobs = std::max(1, static_cast<int>(std::thread::hardware_concurrency()) / 4);
    std::vector<std::string> pos;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--jobs") && i + 1 < argc) jobs = std::atoi(argv[++i]);
        else pos.push_back(argv[i]);
    }
    // Half the machine at most (CLAUDE.md: sustained load on every core has crashed it).
    jobs = std::clamp(jobs, 1, std::max(1, static_cast<int>(std::thread::hardware_concurrency()) / 2));
    if (!pos.empty()) world_dir = pos[0];
    out_dir = pos.size() > 1 ? pos[1] : world_dir + "/minimap";

    auto world = world::load_world(world_dir);
    if (!world) {
        std::fprintf(stderr, "minimap_bake: no world in %s\n", world_dir.c_str());
        return 1;
    }
    world::assign_facades(*world);
    const world::Manifest& m = world->manifest;

    Frame f;
    f.map_w  = m.map_w;
    f.map_h  = m.map_h;
    f.radius = m.radius;
    f.width  = m.columns * k_tile;                  // a chunk column to a tile
    f.px     = m.map_w / f.width;
    // Pole to pole (the caps are hemispheres of radius R), in whole tiles, centred on the floor:
    // 80 rows of 502 m on the default world.
    f.rows   = static_cast<int>(std::ceil((m.map_h + 2.0 * m.radius) / (k_tile * f.px)));
    f.y_top  = 0.5 * m.map_h + 0.5 * f.rows * k_tile * f.px;

    Scene scene(*world, f);
    scene.build();

    const fs::path root(out_dir);
    std::error_code ec;
    for (int l = 0; l < k_levels; ++l) fs::create_directories(root / ("L" + std::to_string(l)), ec);
    if (ec) {
        std::fprintf(stderr, "minimap_bake: cannot make %s: %s\n", out_dir.c_str(), ec.message().c_str());
        return 1;
    }

    // Level 0 band by band, each written as it is done and kept halved for the levels after.
    Image level1(f.width / 2, f.rows * k_tile / 2);
    std::atomic<int>  next{0}, done{0};
    std::atomic<bool> ok{true};
    const auto work = [&] {
        Band  band(f);
        Image px(f.width, k_tile);
        for (int b; (b = next++) < f.rows;) {
            band.clear(b);
            scene.draw(band);
            for (int j = 0; j < k_tile; ++j)
                for (int i = 0; i < f.width; ++i) {
                    float sum[3] = {0, 0, 0};
                    for (int dj = 0; dj < k_ss; ++dj)
                        for (int di = 0; di < k_ss; ++di) {
                            const size_t   k = static_cast<size_t>(j * k_ss + dj) * band.w + i * k_ss + di;
                            const uint32_t c = band.color[k];
                            const float    s = band.shade[k] ? k_shadow : 1.0f;
                            for (int ch = 0; ch < 3; ++ch) sum[ch] += g_lut.lin[(c >> (8 * ch)) & 0xff] * s;
                        }
                    for (int ch = 0; ch < 3; ++ch) px.row(j)[3 * i + ch] = g_lut.encode(sum[ch] / (k_ss * k_ss));
                }
            if (!write_tiles(root, 0, px, b, 1)) ok = false;
            const Image h1 = half(px);
            for (int j = 0; j < h1.h; ++j) std::memcpy(level1.row(b * h1.h + j), h1.row(j), static_cast<size_t>(h1.w) * 3);
            const int n = ++done;
            if (n % 10 == 0) std::printf("level 0: %d of %d tile rows\n", n, f.rows);
        }
    };
    std::vector<std::thread> pool;
    for (int t = 0; t < jobs; ++t) pool.emplace_back(work);
    for (auto& t : pool) t.join();

    // The rest, each from the one before; their tiles a row at a time, side by side.
    std::vector<Image> levels{Image{}, std::move(level1)};
    for (int l = 2; l < k_levels; ++l) levels.push_back(half(levels.back()));
    for (int l = 1; l < k_levels; ++l) {
        const Image& img  = levels[l];
        const int    rows = (img.h + k_tile - 1) / k_tile;
        std::atomic<int> r{0};
        std::vector<std::thread> tp;
        for (int t = 0; t < jobs; ++t)
            tp.emplace_back([&] {
                for (int k; (k = r++) < rows;) {
                    Image strip(img.w, std::min(k_tile, img.h - k * k_tile));
                    for (int j = 0; j < strip.h; ++j) std::memcpy(strip.row(j), img.row(k * k_tile + j), static_cast<size_t>(img.w) * 3);
                    if (!write_tiles(root, l, strip, k, 1)) ok = false;
                }
            });
        for (auto& t : tp) t.join();
    }
    const int overview = 4;
    ok = write_png(root / "overview.png", levels[overview], 0, 0, levels[overview].w, levels[overview].h) && ok;

    // Where everything is.
    std::FILE* js = std::fopen((root / "minimap.json").string().c_str(), "w");
    if (!js) return 1;
    std::fprintf(js, "{\n \"version\": 1,\n \"tool\": \"tools/minimap_bake.cpp\",\n");
    std::fprintf(js, " \"tile\": %d,\n \"north\": \"+y at the top; x (spinward) to the right, wrapping at map_w\",\n", k_tile);
    std::fprintf(js, " \"map_w\": %.1f,\n \"map_h\": %.1f,\n \"y_top\": %.4f,\n \"y_bottom\": %.4f,\n", m.map_w, m.map_h, f.y_top,
                 f.y_top - f.rows * k_tile * f.px);
    std::fprintf(js, " \"tiles\": \"L{level}/{row:03}_{col:03}.png, row 0 at the north\",\n");
    std::fprintf(js, " \"overview\": {\"file\": \"overview.png\", \"level\": %d},\n \"levels\": [\n", overview);
    for (int l = 0; l < k_levels; ++l) {
        const int w = l ? levels[l].w : f.width, h = l ? levels[l].h : f.rows * k_tile;
        std::fprintf(js, "  {\"level\": %d, \"metres_per_pixel\": %.7f, \"width\": %d, \"height\": %d, \"columns\": %d, \"rows\": %d}%s\n", l,
                     f.px * (1 << l), w, h, (w + k_tile - 1) / k_tile, (h + k_tile - 1) / k_tile, l + 1 < k_levels ? "," : "");
    }
    std::fprintf(js, " ]\n}\n");
    std::fclose(js);
    std::printf("%s: %d levels, %.3f m a pixel at level 0 (%d x %d)\n", ok ? "done" : "FAILED to write some tiles", k_levels, f.px,
                f.width, f.rows * k_tile);
    return ok ? 0 : 1;
}
