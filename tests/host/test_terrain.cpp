// Host tests for heightmap terrain (src/mesh/terrain.cpp): the ground height is on
// the triangles drawn at full detail, and whatever patches a camera position
// picks, their triangles cover the map once and meet edge to edge.

#include "mesh/terrain.hh"

#include <math.h>
#include <stdlib.h>

#include <algorithm>
#include <map>
#include <string.h>
#include <utility>
#include <vector>

#include "testing.hh"

using namespace psxsplash;

namespace {

uint32_t g_seed = 1;
int rnd(int n) {
    g_seed = g_seed * 1103515245u + 12345u;
    return (int)((g_seed >> 8) % (uint32_t)n);
}

// A pack holding one terrain of chunksX x chunksZ chunks with random heights.
struct Pack {
    std::vector<uint32_t> words;
    Terrain t;
    uint8_t* bytes() { return reinterpret_cast<uint8_t*>(words.data()); }
    uint32_t size() const { return (uint32_t)words.size() * 4; }
    TerrainRecord& rec() { return *reinterpret_cast<TerrainRecord*>(bytes() + sizeof(TerrainTable)); }
};

Pack makePack(int chunksX, int chunksZ, int rootStep, int lodCells = 12, int32_t cell = (int32_t)(40.96 * 65536), int32_t cellZ = 0) {
    Pack p;
    const uint32_t n = (uint32_t)(chunksX * chunksZ);
    const uint32_t layersAt = sizeof(TerrainTable) + sizeof(TerrainRecord), coloursAt = layersAt + sizeof(TerrainLayer);
    const uint32_t tableAt = coloursAt + 1024, dataAt = tableAt + n * 4;
    p.words.assign((dataAt + n * sizeof(TerrainChunk)) / 4, 0);
    uint8_t* b = p.bytes();
    reinterpret_cast<TerrainTable*>(b)->count = 1;
    TerrainRecord& r = p.rec();
    r.chunksX = (uint8_t)chunksX;
    r.chunksZ = (uint8_t)chunksZ;
    r.cellX = cell;
    r.cellZ = cellZ ? cellZ : cell;
    r.rootStep = (uint8_t)rootStep;
    r.tileShift = 2;
    r.layerCount = 1;
    r.lodCells = (uint8_t)lodCells;
    r.quadBudget = 1024;
    r.layersOffset = layersAt;
    r.chunksOffset = tableAt;
    r.minY = -500;
    r.maxY = 500;
    reinterpret_cast<TerrainLayer*>(b + layersAt)->coloursOffset = coloursAt;
    std::vector<int16_t> h((size_t)((chunksX * 16 + 1) * (chunksZ * 16 + 1)));
    for (int16_t& v : h) v = (int16_t)(rnd(1001) - 500);
    for (uint32_t k = 0; k < n; k++) {
        const uint32_t at = dataAt + k * sizeof(TerrainChunk);
        memcpy(b + tableAt + k * 4, &at, 4);
        auto* c = reinterpret_cast<TerrainChunk*>(b + at);
        for (int z = 0; z < 17; z++)
            for (int x = 0; x < 17; x++)
                c->height[z * 17 + x] = h[(size_t)(((int)k / chunksX * 16 + z) * (chunksX * 16 + 1) + (int)k % chunksX * 16 + x)];
    }
    return p;
}

using Point = std::pair<int, int>;
struct Tally {
    std::map<std::pair<Point, Point>, int> edges;
    int64_t area2 = 0;
    int triangles = 0;
    bool flipped = false;
    void add(Point a, Point b, Point c) {
        const int64_t s = (int64_t)(b.first - a.first) * (c.second - a.second) - (int64_t)(c.first - a.first) * (b.second - a.second);
        if (s == 0) return;  // folded onto a coarse edge
        if (s < 0) flipped = true;
        area2 += s;
        triangles++;
        for (auto e : {std::make_pair(a, b), std::make_pair(b, c), std::make_pair(c, a)}) edges[e]++;
    }
};

// The plan of every patch's triangles, corners through the alias table.
Tally tally(const Terrain& t, const TerrainLod& lod, std::vector<TerrainPatch>* out = nullptr) {
    Tally r;
    lod.walk([](int, int, int) { return true; },
             [&](const TerrainPatch& p) {
                 if (out) out->push_back(p);
                 uint8_t alias[25];
                 terrainAliases(p.coarse, alias);
                 const int s = 1 << p.level;
                 auto at = [&](int i) { return Point{p.x + alias[i] % 5 * s, p.z + alias[i] / 5 * s}; };
                 auto h = [&](int i) { return t.height(at(i).first, at(i).second); };
                 for (int qz = 0; qz < 4; qz++) {
                     for (int qx = 0; qx < 4; qx++) {
                         const int a = qz * 5 + qx, b = a + 1, c = a + 5, d = a + 6;
                         if (terrainFoldedCorner(alias, a) ||
                             terrain::splitsAD(h(a), h(b), h(c), h(d), (p.x >> p.level) + qx, (p.z >> p.level) + qz)) {
                             r.add(at(a), at(b), at(d));
                             r.add(at(a), at(d), at(c));
                         } else {
                             r.add(at(a), at(b), at(c));
                             r.add(at(b), at(d), at(c));
                         }
                     }
                 }
                 return true;
             });
    return r;
}

void checkWatertight(const Terrain& t, const TerrainLod& lod) {
    const Tally r = tally(t, lod);
    const int w = t.cellsX(), d = t.cellsZ();
    CHECK_EQ(r.area2, (int64_t)2 * w * d);
    CHECK(!r.flipped);
    int open = 0, twice = 0;
    for (const auto& [e, n] : r.edges) {
        if (n > 1) twice++;
        if (r.edges.count({e.second, e.first})) continue;
        const bool border = (e.first.first == e.second.first && (e.first.first == 0 || e.first.first == w)) ||
                            (e.first.second == e.second.second && (e.first.second == 0 || e.first.second == d));
        if (!border) open++;
    }
    CHECK_EQ(open, 0);
    CHECK_EQ(twice, 0);
}

}  // namespace

TEST(patches_meet_edge_to_edge) {
    const int maps[][3] = {{1, 1, 4}, {2, 2, 8}, {4, 4, 16}, {8, 8, 16}, {4, 12, 16}, {3, 2, 4}, {16, 16, 16}};
    for (const auto& m : maps) {
        Pack p = makePack(m[0], m[1], m[2], 12 + rnd(20));
        CHECK(terrain::validateTable(p.bytes(), 0, p.size(), 1) == nullptr);
        terrain::load(p.bytes(), 0, &p.t);
        const int32_t w = p.t.lineX(p.t.cellsX()), d = p.t.lineZ(p.t.cellsZ());
        for (int k = 0; k < (m[0] == 16 ? 4 : 24); k++) {
            TerrainLod lod;
            const int32_t y = k % 4 ? 0 : -rnd(4000);
            lod.begin(p.t, rnd(w + 2000) - 1000, y, rnd(d + 2000) - 1000);
            checkWatertight(p.t, lod);
            while (lod.coarsen()) {}
            checkWatertight(p.t, lod);
        }
    }
}

TEST(oblong_cells_meet_edge_to_edge) {
    const int32_t metre = (int32_t)(40.96 * 65536);
    const int32_t cells[][2] = {{metre, metre / 4}, {metre / 3, metre}, {metre / 16, metre}, {metre * 2, metre * 2 - 7}};
    for (const auto& c : cells) {
        Pack p = makePack(8, 8, 16, 12 + rnd(8), c[0], c[1]);
        CHECK(terrain::validateTable(p.bytes(), 0, p.size(), 1) == nullptr);
        terrain::load(p.bytes(), 0, &p.t);
        const int32_t w = p.t.lineX(p.t.cellsX()), d = p.t.lineZ(p.t.cellsZ());
        for (int k = 0; k < 24; k++) {
            TerrainLod lod;
            lod.begin(p.t, rnd(w + 400) - 200, 0, rnd(d + 400) - 200);
            checkWatertight(p.t, lod);
        }
    }
}

TEST(the_last_quad_folds_where_both_its_sides_are_coarse) {
    for (int coarse = 0; coarse < 16; coarse++) {
        // Both sides of one axis cannot be coarse.
        if ((coarse & 3) == 3 || (coarse & 12) == 12) continue;
        uint8_t alias[25];
        terrainAliases((uint8_t)coarse, alias);
        for (int quad = 0; quad < 16; quad++) {
            const int a = quad / 4 * 5 + quad % 4;
            const int c[4] = {alias[a], alias[a + 1], alias[a + 5], alias[a + 6]};
            // Of the two triangles left when b and c move, one has an area.
            const bool folds = c[1] != a + 1 && c[2] != a + 5;
            const bool area = c[0] != c[1] && c[0] != c[2];
            CHECK_EQ(folds && area, quad == terrainFoldedQuad((uint8_t)coarse));
        }
    }
}

// The most patches a view of 90 degrees and more takes, over camera positions
// and directions. splashedit-ng writes quad budgets of these sizes.
TEST(views_fit_the_budget) {
    const int32_t metre = (int32_t)(40.96 * 65536);
    const int maps[][3] = {{1, 1, 4}, {2, 2, 8}, {4, 4, 16}, {6, 6, 8}, {8, 8, 16}, {10, 10, 8}, {12, 12, 16}, {14, 14, 8}, {16, 16, 16}};
    for (const auto& m : maps) {
        for (int stretch : {1, 4, 16}) {
            const int budget = m[0] <= 8 || (m[2] == 16 && stretch == 1) ? 62 : 96;
            int most = 0;
            Pack p = makePack(m[0], m[1], m[2], 12, metre * 2, metre * 2 / stretch);
            p.rec().quadBudget = (uint16_t)(budget * 16);
            terrain::load(p.bytes(), 0, &p.t);
            const int32_t w = p.t.lineX(p.t.cellsX()), d = p.t.lineZ(p.t.cellsZ());
            for (int k = 0; k < 600; k++) {
                const int32_t cx = rnd(w), cz = rnd(d);
                // Two directions, 2 x 45 to 2 x 53 degrees apart, bound the view.
                const double yaw = rnd(6283) / 1000.0, half = 0.7854 + rnd(150) / 1000.0;
                const double nx[2] = {cos(yaw - half), -cos(yaw + half)}, nz[2] = {-sin(yaw - half), sin(yaw + half)};
                auto visible = [&](int x, int z, int cells) {
                    for (int i = 0; i < 2; i++) {
                        const double fx = p.t.lineX(nx[i] > 0 ? x + cells : x) - cx, fz = p.t.lineZ(nz[i] > 0 ? z + cells : z) - cz;
                        if (nx[i] * fx + nz[i] * fz < 0) return false;
                    }
                    return true;
                };
                TerrainLod lod;
                lod.begin(p.t, cx, 0, cz);
                int patches = 0;
                do {
                    patches = 0;
                    lod.walk(visible, [&](const TerrainPatch&) { patches++; return true; });
                } while (patches * 16 > p.rec().quadBudget && lod.coarsen());
                most = std::max(most, patches);
            }
            CHECK(most <= budget + 1);  // one over is drawn all the same
            CHECK(m[0] < 4 || most > budget / 2);
        }
    }
}

// Every camera cell of a small map at the smallest radius, where the bound on
// neighbouring levels is exact.
TEST(smallest_radius_never_skips_a_level) {
    Pack p = makePack(8, 8, 16, 12, 65536);
    terrain::load(p.bytes(), 0, &p.t);
    for (int z = -4; z <= 132; z += 3) {
        for (int x = -4; x <= 132; x += 2) {
            TerrainLod lod;
            lod.begin(p.t, x, 0, z);
            std::vector<TerrainPatch> ps;
            tally(p.t, lod, &ps);
            uint8_t level[33][33];
            memset(level, 0xff, sizeof(level));
            for (const TerrainPatch& q : ps)
                for (int j = 0; j < 1 << q.level; j++)
                    for (int i = 0; i < 1 << q.level; i++) level[q.z / 4 + j][q.x / 4 + i] = q.level;
            int worst = 0;
            for (int j = 0; j < 32; j++)
                for (int i = 0; i < 32; i++) {
                    if (i < 31) worst = std::max(worst, abs(level[j][i] - level[j][i + 1]));
                    if (j < 31) worst = std::max(worst, abs(level[j][i] - level[j + 1][i]));
                }
            CHECK(worst <= 1);
        }
    }
}

TEST(detail_falls_with_distance_and_budget) {
    Pack p = makePack(16, 16, 16, 24);
    terrain::load(p.bytes(), 0, &p.t);
    const int32_t mid = p.t.lineX(128);
    TerrainLod lod;
    lod.begin(p.t, mid, 0, mid);
    std::vector<TerrainPatch> ps;
    int last = tally(p.t, lod, &ps).triangles;
    CHECK(last < 131072 / 8);  // of the full map's
    int finest = 0;
    for (const TerrainPatch& q : ps) finest += q.level == 0;
    CHECK(finest > 0);
    int steps = 0;
    while (lod.coarsen()) {
        const int n = tally(p.t, lod).triangles;
        CHECK(n <= last);
        last = n;
        steps++;
    }
    CHECK(steps >= 3);
    // High above it nothing is near.
    lod.begin(p.t, mid, -200000, mid);
    CHECK_EQ(tally(p.t, lod).triangles, 4 * 4 * 32);
}

TEST(walk_asks_parents_first_and_stops) {
    Pack p = makePack(4, 4, 16);
    terrain::load(p.bytes(), 0, &p.t);
    TerrainLod lod;
    lod.begin(p.t, 0, 0, 0);
    int asked = 0, drawn = 0;
    CHECK(lod.walk([&](int, int, int) { asked++; return false; }, [&](const TerrainPatch&) { drawn++; return true; }));
    CHECK_EQ(asked, 1);
    CHECK_EQ(drawn, 0);
    CHECK(!lod.walk([](int, int, int) { return true; }, [&](const TerrainPatch&) { return ++drawn < 3; }));
    CHECK_EQ(drawn, 3);
}

TEST(height_is_on_the_drawn_triangles) {
    Pack p = makePack(2, 3, 4);
    terrain::load(p.bytes(), 0, &p.t);
    int32_t y;
    // At the samples it is the sample.
    for (int z = 0; z < 48; z += 5)
        for (int x = 0; x < 32; x += 3) {
            CHECK(terrain::heightAt(p.t, p.t.lineX(x), p.t.lineZ(z), y));
            CHECK_EQ(y, p.t.height(x, z));
        }
    // Along each cell's middle it is on the diagonal the triangles share.
    for (int k = 0; k < 500; k++) {
        const int x = rnd(32), z = rnd(48);
        const int32_t a = p.t.height(x, z), b = p.t.height(x + 1, z), c = p.t.height(x, z + 1), d = p.t.height(x + 1, z + 1);
        const int32_t mx = (p.t.lineX(x) + p.t.lineX(x + 1)) / 2, mz = (p.t.lineZ(z) + p.t.lineZ(z + 1)) / 2;
        CHECK(terrain::heightAt(p.t, mx, mz, y));
        const int32_t want = terrain::splitsAD(a, b, c, d, x, z) ? (a + d) / 2 : (b + c) / 2;
        CHECK(abs(y - want) <= 26);  // half a unit of 41 off the middle, on a slope of up to 1000 a cell
    }
    // Continuous: a one unit step never jumps more than the steepest cell allows.
    int32_t last = 0;
    CHECK(terrain::heightAt(p.t, 0, 700, last));
    for (int32_t x = 1; x < p.t.lineX(32); x++) {
        CHECK(terrain::heightAt(p.t, x, 700, y));
        CHECK(abs(y - last) <= 2 * 1000 / 40 + 2);
        last = y;
    }
    CHECK(!terrain::heightAt(p.t, -1, 5, y));
    CHECK(!terrain::heightAt(p.t, p.t.lineX(32), 5, y));
    CHECK(!terrain::heightAt(p.t, 5, p.t.lineZ(48), y));
}

TEST(cells_and_holes) {
    Pack p = makePack(1, 1, 4);
    terrain::load(p.bytes(), 0, &p.t);
    auto& c = const_cast<TerrainChunk&>(p.t.chunk(0, 0));
    c.layers[(3 * 16 + 5) >> 1] = 0x20;                    // cell (5, 3)
    c.layers[(3 * 16 + 6) >> 1] |= 0x01 | kTerrainCellHole;  // cell (6, 3)
    c.layers[128 + 32 + 8 + 1] = 0x30;                     // the 8x8 block at (8, 8)
    CHECK_EQ(p.t.cell(5, 3, 0), 2);
    CHECK_EQ(p.t.cell(6, 3, 0), 9);
    CHECK_EQ(p.t.cell(8, 8, 3), 3);
    CHECK_EQ(p.t.cell(0, 8, 3), 0);
    int32_t y;
    CHECK(!terrain::heightAt(p.t, p.t.lineX(6) + 3, p.t.lineZ(3) + 3, y));
    CHECK(terrain::heightAt(p.t, p.t.lineX(5) + 3, p.t.lineZ(3) + 3, y));
}

TEST(texture_spans) {
    // A copy of 64 texels over 4 cells, starting at texel 32.
    TerrainSpan s = terrainSpan(32, 63, 5, 0, 2);
    CHECK_EQ(s.lo, 32 + 63 / 4); CHECK_EQ(s.hi, 32 + 63 * 2 / 4);
    s = terrainSpan(32, 63, 3, 1, 2);
    CHECK_EQ(s.lo, 32 + 63 / 2); CHECK_EQ(s.hi, 95);
    s = terrainSpan(32, 63, 3, 3, 2);  // the quad is wider than a copy
    CHECK_EQ(s.lo, 32); CHECK_EQ(s.hi, 95);
    s = terrainSpan(95, -63, 7, 0, 2);  // running down, and the last quad ends at the copy's edge
    CHECK_EQ(s.hi, 32);
}

TEST(bad_tables_are_refused) {
    Pack p = makePack(2, 2, 8);
    CHECK(terrain::validateTable(p.bytes(), 0, p.size(), 1) == nullptr);
    CHECK(terrain::validateTable(p.bytes(), 0, p.size(), 0) != nullptr);
    CHECK(terrain::validateTable(p.bytes(), 0, p.size() - 4, 1) != nullptr);
    CHECK(terrain::validateTable(p.bytes(), 2, p.size(), 1) != nullptr);
    auto broken = [&](auto change) {
        Pack q = makePack(2, 2, 8);
        change(q.rec());
        return terrain::validateTable(q.bytes(), 0, q.size(), 1) != nullptr;
    };
    CHECK(broken([](TerrainRecord& r) { r.rootStep = 16; }));  // 64 cells in a map of 32
    CHECK(broken([](TerrainRecord& r) { r.rootStep = 2; }));
    CHECK(broken([](TerrainRecord& r) { r.lodCells = 11; }));
    CHECK(broken([](TerrainRecord& r) { r.layerCount = 9; }));
    CHECK(broken([](TerrainRecord& r) { r.chunksX = 17; }));
    CHECK(broken([](TerrainRecord& r) { r.cellZ = 0; }));
    CHECK(broken([](TerrainRecord& r) { r.cellZ = r.cellX / 20; }));
    CHECK(broken([](TerrainRecord& r) { r.cellX = r.cellZ = 1100 * 65536; }));
    CHECK(broken([](TerrainRecord& r) { r.layersOffset = 0xfffffffc; }));
}

int main() { return psxsplash::test::runAll(); }
