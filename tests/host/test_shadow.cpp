// Host tests for blob shadows: the v28..v30 header size mapping
// (src/scene/splashpackversion.hh) and the shadow table and fade math
// (src/effects/shadowmath.hh), compiled natively.

#include <math.h>

#include <initializer_list>

#include "effects/flatclip.hh"
#include "effects/shadowmath.hh"
#include "scene/splashpackversion.hh"

#include "testing.hh"

using namespace psxsplash;
using namespace psxsplash::shadowmath;

TEST(header_size_per_version) {
    CHECK_EQ(splashpackHeaderSize(20), 120);
    CHECK_EQ(splashpackHeaderSize(21), 128);
    CHECK_EQ(splashpackHeaderSize(22), 144);
    CHECK_EQ(splashpackHeaderSize(23), 144);
    CHECK_EQ(splashpackHeaderSize(24), 148);
    CHECK_EQ(splashpackHeaderSize(25), 156);
    CHECK_EQ(splashpackHeaderSize(26), 156);
    CHECK_EQ(splashpackHeaderSize(27), 156);
    CHECK_EQ(splashpackHeaderSize(28), 160);
    CHECK_EQ(splashpackHeaderSize(29), 164);
    CHECK_EQ(splashpackHeaderSize(30), 168);
    CHECK_EQ(splashpackHeaderSize(31), 168);
    // v28 appends exactly one u32, the shadow table offset; v29 one more, the
    // background table offset.
    CHECK_EQ(kSplashpackHeaderSizeV28 - kSplashpackHeaderSizeV25, 4);
    CHECK_EQ(kSplashpackHeaderSizeV29 - kSplashpackHeaderSizeV28, 4);
    // v30: one more, the shine table offset.
    CHECK_EQ(kSplashpackHeaderSizeV30 - kSplashpackHeaderSizeV29, 4);
}

TEST(version_gate) {
    CHECK(!splashpackVersionSupported(19));
    CHECK(splashpackVersionSupported(20));
    // Every format the loader has a reader for: v30 shine, v31 (skins with
    // more than 16 clips, the v30 header), v32 particles, v33 player
    // controls, v34 blended triangles, v35 spawn pools, v36 terrain, v37
    // compact meshes, v38 levels of detail and v39 the sounds a scene starts
    // with, the newest.
    CHECK(splashpackVersionSupported(30));
    CHECK(splashpackVersionSupported(31));
    CHECK(splashpackVersionSupported(32));
    CHECK(splashpackVersionSupported(33));
    CHECK(splashpackVersionSupported(34));
    CHECK(splashpackVersionSupported(35));
    CHECK(splashpackVersionSupported(36));
    CHECK(splashpackVersionSupported(37));
    CHECK(splashpackVersionSupported(38));
    CHECK(splashpackVersionSupported(39));
    CHECK_EQ(kSplashpackNewestVersion, 40);
    CHECK_EQ(PSXSPLASH_SPLASHPACK_NEWEST, kSplashpackNewestVersion);
    // A pack from a newer editor is refused, not parsed with this header.
    CHECK(!splashpackVersionSupported(kSplashpackNewestVersion + 1));
    CHECK(!splashpackVersionSupported(0xFFFF));
    CHECK_EQ(splashpackHeaderSize(34), kSplashpackHeaderSizeV33);
    CHECK_EQ(splashpackHeaderSize(37), kSplashpackHeaderSizeV36);
    CHECK_EQ(splashpackHeaderSize(kSplashpackNewestVersion), kSplashpackHeaderSizeV40);
    CHECK_EQ(splashpackHeaderSize(39), kSplashpackHeaderSizeV39);
    CHECK_EQ(kSplashpackHeaderSizeV40 - kSplashpackHeaderSizeV39, 4);
    CHECK_EQ(splashpackHeaderSize(38), kSplashpackHeaderSizeV38);
    CHECK_EQ(kSplashpackHeaderSizeV39 - kSplashpackHeaderSizeV38, 4);
    CHECK_EQ(kSplashpackHeaderSizeV38 - kSplashpackHeaderSizeV36, 4);
    CHECK_EQ(kSplashpackHeaderSizeV35 - kSplashpackHeaderSizeV33, 4);
    CHECK_EQ(kSplashpackHeaderSizeV36 - kSplashpackHeaderSizeV35, 4);
    CHECK_EQ(kSplashpackHeaderSizeV33 - kSplashpackHeaderSizeV32, 4);
}

namespace {
void putRecord(uint8_t* p, uint16_t obj, uint8_t mode, uint8_t dark, uint16_t size, uint16_t fade) {
    p[0] = obj & 0xFF; p[1] = obj >> 8;
    p[2] = mode; p[3] = dark;
    p[4] = size & 0xFF; p[5] = size >> 8;
    p[6] = fade & 0xFF; p[7] = fade >> 8;
}
}  // namespace

TEST(table_parse_keeps_blobs_and_silhouettes) {
    uint8_t t[4 + 4 * 8] = {4, 0, 0, 0};
    putRecord(t + 4, 3, SHADOW_BLOB, 153, 20, 102);
    putRecord(t + 12, 4, 7, 200, 20, 102);                  // unknown mode: off
    putRecord(t + 20, 900, SHADOW_BLOB, 10, 20, 102);       // past the objects
    putRecord(t + 28, 0x0102, SHADOW_BLOB, 255, 0x1234, 0xBEEF);
    ShadowRecord out[4];
    CHECK_EQ(parseTable(t, 500, out, 4), 2);
    CHECK_EQ(out[0].gameObjectIndex, 3);
    CHECK_EQ(out[0].mode, SHADOW_BLOB);
    CHECK_EQ(out[0].darkness, 153);
    CHECK_EQ(out[0].size, 20);
    CHECK_EQ(out[0].fadeHeight, 102);
    CHECK_EQ(out[1].gameObjectIndex, 0x0102);
    CHECK_EQ(out[1].size, 0x1234);
    CHECK_EQ(out[1].fadeHeight, 0xBEEF);
    // A silhouette record is kept with its mode.
    putRecord(t + 12, 4, SHADOW_SILHOUETTE, 200, 20, 102);
    CHECK_EQ(parseTable(t, 500, out, 4), 3);
    CHECK_EQ(out[1].gameObjectIndex, 4);
    CHECK_EQ(out[1].mode, SHADOW_SILHOUETTE);
    CHECK_EQ(out[1].darkness, 200);
    putRecord(t + 12, 4, SHADOW_SILHOUETTE_CLOSED, 200, 20, 102);
    CHECK_EQ(parseTable(t, 500, out, 4), 3);
    CHECK_EQ(out[1].mode, SHADOW_SILHOUETTE_CLOSED);
    putRecord(t + 12, 4, SHADOW_SILHOUETTE_CLOSED + 1, 200, 20, 102);
    CHECK_EQ(parseTable(t, 500, out, 4), 2);
    // The cap.
    CHECK_EQ(parseTable(t, 500, out, 1), 1);
    // Empty table.
    uint8_t empty[4] = {0, 0, 0, 0};
    CHECK_EQ(parseTable(empty, 500, out, 4), 0);
}

TEST(height_fade) {
    CHECK_EQ(heightFade(0, 100), 4096);
    CHECK_EQ(heightFade(-5, 100), 4096);  // sunk into the floor
    CHECK_EQ(heightFade(50, 100), 2048);
    CHECK_EQ(heightFade(25, 100), 3072);
    CHECK_EQ(heightFade(100, 100), 0);
    CHECK_EQ(heightFade(150, 100), 0);
    CHECK_EQ(heightFade(1, 0), 0);
}

TEST(edge_fade) {
    CHECK_EQ(edgeFade(0x7FFFFFFF, 20), 4096);  // no edge
    CHECK_EQ(edgeFade(20, 20), 4096);
    CHECK_EQ(edgeFade(10, 20), 2048);
    CHECK_EQ(edgeFade(0, 20), 0);
    CHECK_EQ(edgeFade(5, 0), 4096);
}

TEST(darkness_and_radius) {
    CHECK_EQ(blobDarkness(200, 4096, 4096, 4096), 200);
    CHECK_EQ(blobDarkness(200, 2048, 4096, 4096), 100);
    CHECK_EQ(blobDarkness(200, 2048, 2048, 4096), 50);
    CHECK_EQ(blobDarkness(200, 4096, 4096, 0), 0);
    CHECK_EQ(blobDarkness(255, 4096, 4096, 4096), 255);
    CHECK_EQ(blobRadius(20, 4096), 20);
    CHECK_EQ(blobRadius(20, 2048), 10);
    CHECK_EQ(blobRadius(65535, 4096), 65535);
}

TEST(fog_amount_matches_renderer) {
    // processTriangle: 0 up to far/8, 4096 from far, linear between.
    CHECK_EQ(fogAmount(100, 0), 0);
    CHECK_EQ(fogAmount(100, 800), 0);
    CHECK_EQ(fogAmount(800, 800), 4096);
    CHECK_EQ(fogAmount(450, 800), ((450 - 100) * 4096) / 700);
}

TEST(rim_is_a_circle) {
    for (int i = 0; i < kRimVerts; i++) {
        double a = i * M_PI / 4;
        CHECK(fabs(kRimCos[i] - 4096 * cos(a)) < 1);
        CHECK(fabs(kRimSin[i] - 4096 * sin(a)) < 1);
    }
}

// A flattened point lies on the floor plane and moved along the light.
static void checkFlatten(int32_t sx, int32_t sz, int32_t a, int32_t b) {
    int16_t m[9] = {};
    flattenMatrix(sx, sz, a, b, m);
    const int32_t pts[4][3] = {{0, -40960, 0}, {8192, -20480, -4096}, {-12288, -4096, 16384}, {3000, 0, -7000}};
    for (const auto& p : pts) {
        int32_t x, y, z;
        apply(m, p[0], p[1], p[2], x, y, z);
        // On the plane y = (a x + b z) / 4096.
        const int64_t onPlane = ((int64_t)a * x + (int64_t)b * z) >> 12;
        CHECK(llabs(y - onPlane) <= 24);
        // Moved along (sx, 4096, sz): dx * 4096 == sx * dy (and z).
        const int64_t dy = y - p[1];
        CHECK(llabs((int64_t)(x - p[0]) * 4096 - (int64_t)sx * dy) <= 4096LL * 24);
        CHECK(llabs((int64_t)(z - p[2]) * 4096 - (int64_t)sz * dy) <= 4096LL * 24);
    }
}

TEST(silhouette_flatten) {
    // Straight down onto flat ground: x and z kept, y to 0.
    int16_t m[9] = {};
    flattenMatrix(0, 0, 0, 0, m);
    CHECK_EQ(m[0], 4096); CHECK_EQ(m[1], 0); CHECK_EQ(m[2], 0);
    CHECK_EQ(m[3], 0); CHECK_EQ(m[4], 0); CHECK_EQ(m[5], 0);
    CHECK_EQ(m[6], 0); CHECK_EQ(m[7], 0); CHECK_EQ(m[8], 4096);
    checkFlatten(0, 0, 0, 0);
    checkFlatten(2048, -1024, 0, 0);
    checkFlatten(4096, 4096, 0, 0);
    checkFlatten(0, 0, 1024, -512);
    checkFlatten(-3000, 1500, 800, 400);
    // A light grazing a floor that faces away from it is turned upright until
    // k is a half, and every entry stays inside the GTE's 8.0 with room to
    // rotate.
    for (int32_t a = -4096; a <= 4096; a += 512)
        for (int32_t b = -4096; b <= 4096; b += 512) {
            flattenMatrix(kMaxLightSlope, kMaxLightSlope, a, b, m);
            for (int i = 0; i < 9; i++) CHECK(m[i] > -6 * 4096 && m[i] < 6 * 4096);
            int32_t x, y, z;
            apply(m, 1000, -8000, -3000, x, y, z);
            CHECK(llabs(y - (((int64_t)a * x + (int64_t)b * z) >> 12)) <= 40);
        }
}

TEST(silhouette_sun) {
    int32_t sx = 1, sz = 1;
    const uint8_t old[4] = {3, 0, 0, 0};  // a table from before silhouettes
    sunSlopes(old, sx, sz);
    CHECK_EQ(sx, 0); CHECK_EQ(sz, 0);
    const uint8_t t[4] = {3, 0, 32, 0x81};
    sunSlopes(t, sx, sz);
    CHECK_EQ(sx, 2048); CHECK_EQ(sz, -127 * 64);
}

static void mixOne(int32_t dx, int32_t dy, int32_t dz, int32_t radius, uint16_t intensity, int32_t& sx, int32_t& sz) {
    LightMix m;
    m.add(dx, dy, dz, radius, intensity);
    m.finish(sx, sz);
}

TEST(silhouette_light_mix) {
    // No light in range: the sun's.
    int32_t sx = 1000, sz = -2000;
    LightMix().finish(sx, sz);
    CHECK_EQ(sx, 1000); CHECK_EQ(sz, -2000);
    mixOne(3000, 4000, 0, 5000, 4096, sx, sz);  // exactly at the range
    CHECK_EQ(sx, 1000); CHECK_EQ(sz, -2000);
    mixOne(0, -500, 0, 5000, 4096, sx, sz);  // below the caster
    CHECK_EQ(sx, 1000); CHECK_EQ(sz, -2000);
    // A strong light close by: its own direction, whatever the sun.
    mixOne(1000, 2000, -1000, 20000, 65535, sx, sz);
    CHECK(sx > 2040 && sx < 2056); CHECK(sz < -2040 && sz > -2056);
    // The same light far bigger than 16 bits of position.
    sx = sz = 0;
    mixOne(1000 << 10, 2000 << 10, -1000 << 10, 20000 << 10, 65535, sx, sz);
    CHECK(sx > 2040 && sx < 2056); CHECK(sz < -2040 && sz > -2056);
    // Two equal lights on both sides cancel out.
    LightMix two;
    two.add(1000, 2000, 0, 20000, 4096);
    two.add(-1000, 2000, 0, 20000, 4096);
    sx = sz = 0;
    two.finish(sx, sz);
    CHECK(sx >= -8 && sx <= 8);
    // Sixteen at full strength do not overflow.
    LightMix all;
    for (int i = 0; i < 16; i++) all.add(2000, 1000, 2000, 20000, 65535);
    sx = sz = 0;
    all.finish(sx, sz);
    CHECK(sx > kMaxLightSlope - 80 && sx <= kMaxLightSlope);
    CHECK(sz > kMaxLightSlope - 80 && sz <= kMaxLightSlope);
}

// Walking past a light, out of its range or under it, moves the shadow in
// small steps only.
TEST(silhouette_light_mix_is_continuous) {
    int32_t px = 0, pz = 0;
    for (int32_t x = -12000; x <= 12000; x += 20) {
        int32_t sx = -800, sz = 400;
        mixOne(x, 1500, 300, 10000, 4096, sx, sz);
        if (x > -12000) { CHECK(abs(sx - px) < 128); CHECK(abs(sz - pz) < 128); }
        px = sx; pz = sz;
    }
    CHECK_EQ(px, -800);
    for (int32_t y = 3000; y >= -200; y -= 2) {
        int32_t sx = -800, sz = 400;
        mixOne(1000, y, 300, 10000, 4096, sx, sz);
        if (y < 3000) { CHECK(abs(sx - px) < 128); CHECK(abs(sz - pz) < 128); }
        px = sx; pz = sz;
    }
    CHECK_EQ(px, -800);
    // One bobbing past the middle of the caster, over it or just beside it.
    for (int32_t x : {0, -20, 40})
        for (int32_t y = 1500; y >= -200; y--) {
            int32_t sx = 6000, sz = 0;
            mixOne(x, y, 0, 10000, 4096, sx, sz);
            if (y < 1500) CHECK(abs(sx - px) < 128);
            px = sx;
        }
}

// The buckets: in front of the nearest corner, whatever the depth, but for the
// strip by the caster's feet; the same step for the same bucket only.
TEST(silhouette_depth_buckets) {
    for (int32_t caster : {14, 60, 400, 3000}) {
        int32_t bucketOf[31];
        for (int32_t& b : bucketOf) b = -1;
        int32_t last = 0;
        for (int32_t z = 1; z < 9000; z++) {
            int step = -1;
            const int32_t b = depthBucket(caster, depthCut(caster, 0), z, 14, step);
            CHECK(step >= 0 && step < 31);
            if (step < 0 || step >= 31) return;
            CHECK(bucketOf[step] == -1 || bucketOf[step] == b);
            bucketOf[step] = b;
            CHECK(b >= 14 && b >= last);
            CHECK(b <= z - 8 || b == 14 || b == caster || caster - b >= 2048);
            CHECK(b != caster || b == 14 || z > caster + 8 - 16);
            last = b;
        }
        for (int i = 0; i < 31; i++)
            for (int j = 0; j < i; j++) CHECK(bucketOf[i] == -1 || bucketOf[i] != bucketOf[j]);
    }
}

// Clipping: against the GPU's own arithmetic for a triangle nothing cuts, and
// by area for one that reaches behind the camera.
// A triangle's part of a box in depth and across, projected.
struct Range {
    int32_t nearZ, farZ = 0x3FFFFFFF, minX = -0x3FFFFFFF, maxX = 0x3FFFFFFF;
};
static uint8_t cu[flatclip::kMaxCorners], cv[flatclip::kMaxCorners];  // the UVs of the last one
static int clip(const flatclip::Point v[3], const flatclip::Screen& s, const Range& r, int16_t* x, int16_t* y, bool edges = true) {
    using namespace flatclip;
    Poly p{{v[0], v[1], v[2]}, 3}, out, part;
    halves(p, &Point::x, r.minX, out, part);
    halves(part, &Point::x, r.maxX, p, out);
    halves(p, &Point::z, r.nearZ, out, part);
    halves(part, &Point::z, r.farZ, p, out);
    return project(p, s, 8, edges, x, y, cu, cv);
}

TEST(flat_clip) {
    using namespace flatclip;
    const Screen s = {120, 160, 120, 320, 240};
    int16_t x[kMaxCorners], y[kMaxCorners];
    const Point whole[3] = {{-100, 50, 300}, {200, 60, 400}, {0, -80, 200}};
    CHECK_EQ(::clip(whole, s, {8}, x, y), 3);
    // As the GTE rounds: down, from a quotient of 16 bits.
    CHECK_EQ(x[0], 160 - 40); CHECK_EQ(y[0], 120 + 19);
    CHECK_EQ(x[1], 160 + 60); CHECK_EQ(y[2], 120 - 49);
    const Point behind[3] = {{0, 0, -5}, {10, 0, 0}, {0, 10, 7}};
    CHECK_EQ(::clip(behind, s, {8}, x, y), 0);
    const Point right[3] = {{500, 0, 100}, {600, 0, 100}, {500, 50, 100}};
    CHECK_EQ(::clip(right, s, {8}, x, y), 0);
    // A floor strip 100 below the eye from behind the camera to far ahead:
    // the bottom of the screen up to near the horizon.
    const Point strip[3] = {{-100, 100, -500}, {100, 100, -500}, {0, 100, 20000}};
    const int n = ::clip(strip, s, {8}, x, y);
    CHECK(n >= 3 && n <= kMaxCorners);
    int lowest = 0, highest = 240;
    for (int i = 0; i < n; i++) {
        CHECK(x[i] >= -1 && x[i] <= 320 && y[i] >= -1 && y[i] <= 240);
        lowest = y[i] > lowest ? y[i] : lowest;
        highest = y[i] < highest ? y[i] : highest;
    }
    CHECK(lowest >= 239); CHECK(highest <= 121);
    // Cut in depth: the two pieces share the cut's corners.
    int16_t fx[kMaxCorners], fy[kMaxCorners];
    for (int32_t z = 210; z < 400; z += 7) {
        const int near = ::clip(whole, s, {8, z}, x, y), far = ::clip(whole, s, {z}, fx, fy);
        int shared = 0;
        for (int i = 0; i < near; i++)
            for (int j = 0; j < far; j++) shared += x[i] == fx[j] && y[i] == fy[j];
        CHECK(near >= 3 && far >= 3 && shared >= 2);
    }
    // And across.
    for (int32_t at = -90; at < 190; at += 7) {
        const int left = ::clip(whole, s, {8, 0x3FFFFFFF, -0x3FFFFFFF, at}, x, y);
        const int right = ::clip(whole, s, {8, 0x3FFFFFFF, at, 0x3FFFFFFF}, fx, fy);
        int shared = 0;
        for (int i = 0; i < left; i++)
            for (int j = 0; j < right; j++) shared += x[i] == fx[j] && y[i] == fy[j];
        CHECK(left >= 3 && right >= 3 && shared >= 2);
    }
    // The part beyond the cut stays in the caster's bucket.
    for (int32_t caster : {60, 400}) {
        for (int32_t reach : {0, 5, 30, 200}) {
            int step;
            const int32_t cut = depthCut(caster, reach);
            CHECK(cut <= caster + 9 - reach && cut <= caster + 8 - 15);
            CHECK_EQ(depthBucket(caster, cut, cut, 14, step), caster);
            CHECK(depthBucket(caster, cut, cut - 1, 14, step) < caster);
        }
    }
    // A cut corner has the UV of where it is: here u is x + 100 and v is z / 2.
    const Point card[3] = {{-100, 50, 100, 0, 50}, {100, 50, 100, 200, 50}, {0, 50, 500, 100, 250}};
    CHECK_EQ(::clip(card, s, {8}, x, y), 3);
    CHECK(cu[0] == 0 && cu[1] == 200 && cu[2] == 100 && cv[1] == 50 && cv[2] == 250);
    const int cut = ::clip(card, s, {200, 0x3FFFFFFF, -50, 20}, x, y);
    CHECK(cut >= 4);
    for (int i = 0; i < cut; i++) {
        // Back from the screen: y is 50 everywhere, so the depth is 120 * 50 / (y - 120).
        CHECK(y[i] > 120);
        const int32_t z = 6000 / (y[i] - 120), wx = (x[i] - 160) * (cv[i] * 2) / 120;
        CHECK(cv[i] >= 99 && abs(cv[i] * 2 - z) <= z / 10 + 2);
        CHECK(cu[i] >= 49 && cu[i] <= 121 && abs(wx - (cu[i] - 100)) <= 5);
    }
    // Every plane at once, in a big world: a full screen.
    const Point huge[3] = {{-30000000, 30000000, -1000}, {30000000, 30000000, 1000}, {0, -60000000, 2000000}};
    CHECK(::clip(huge, s, {8}, x, y) >= 0);
    const Point full[3] = {{-900000, -900000, 100}, {900000, -900000, 100}, {0, 1800000, 100}};
    const int f = ::clip(full, s, {8}, x, y);
    int32_t area = 0;
    for (int i = 0; i < f; i++) { const int j = (i + 1) % f; area += x[i] * y[j] - x[j] * y[i]; }
    CHECK(abs(area) / 2 >= 310 * 232);  // a corner may land a few pixels in from the edge
}

// Triangles that are whole on the screen skip the screen edges. The cut
// pieces are the same as with them, and together cover the triangle.
TEST(flat_clip_without_the_screen_edges) {
    using namespace flatclip;
    const Screen s = {120, 160, 120, 320, 240};
    uint32_t seed = 7;
    auto pick = [&seed](int32_t lo, int32_t hi) {
        seed = seed * 1664525 + 1013904223;
        return lo + (int32_t)((seed >> 8) % (uint32_t)(hi - lo));
    };
    auto area = [](const int16_t* x, const int16_t* y, int n) {
        int32_t a = 0;
        for (int i = 0; i < n; i++) a += x[i] * y[(i + 1) % n] - x[(i + 1) % n] * y[i];
        return a < 0 ? -a : a;
    };
    int cut = 0;
    for (int i = 0; i < 4000; i++) {
        Point v[3];
        for (Point& p : v) {
            p.z = pick(150, 900);
            p.x = pick(-150, 150) * p.z / s.h;
            p.y = pick(-110, 110) * p.z / s.h;
        }
        const int32_t z = pick(200, 800), at = pick(-300, 300);
        const ::Range parts[4] = {{z, 0x3FFFFFFF, -0x3FFFFFFF, at}, {z, 0x3FFFFFFF, at}, {8, z, -0x3FFFFFFF, at}, {8, z, at}};
        int16_t x[kMaxCorners], y[kMaxCorners], ex[kMaxCorners], ey[kMaxCorners];
        const int whole = area(x, y, ::clip(v, s, {8}, x, y, false));
        int32_t sum = 0, pieces = 0;
        for (const ::Range& r : parts) {
            const int n = ::clip(v, s, r, x, y, false);
            CHECK_EQ(::clip(v, s, r, ex, ey), n);
            for (int k = 0; k < n; k++) CHECK(x[k] == ex[k] && y[k] == ey[k]);
            pieces += n >= 3;
            sum += n >= 3 ? area(x, y, n) : 0;
        }
        cut += pieces > 1;
        // Corners are whole pixels: half a pixel along each side, twice over.
        CHECK(std::abs(sum - whole) <= 2 * 4 * (320 + 240) / 2);
    }
    CHECK(cut > 2000);
}

int main() { return psxsplash::test::runAll(); }
