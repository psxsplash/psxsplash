// Host tests for the point-light math (src/math/lightmath.cpp), compiled natively.
//
// The renderer gets its dot products from the GTE (MVMVA with the shift factor
// off, which is exact integer arithmetic), so computing them here with plain
// integer multiplies feeds lightmath the same numbers the console does.

#include <math.h>
#include <stdlib.h>

#include <initializer_list>

#include "render/lightcache.hh"
#include "math/lightmath.hh"
#include "mesh/vertexnormal.hh"

#include "testing.hh"

using namespace psxsplash;
using namespace psxsplash::lightmath;

namespace {

const int32_t kIdentity[3][3] = {{4096, 0, 0}, {0, 4096, 0}, {0, 0, 4096}};

PointLight makeLight(int32_t x, int32_t y, int32_t z, int32_t radius) {
    PointLight l{};
    l.x = x;
    l.y = y;
    l.z = z;
    l.radius = radius;
    l.intensity = 4096;
    l.r = 255;
    l.g = 128;
    l.b = 0;
    l.enabled = 1;
    return l;
}

// The 4.12 term behind pointLightsAt() for one light, before the colour table.
int32_t termFor(const ObjectLights& ol, int i, const int16_t v[3], const int16_t n[3]) {
    const ObjectLight& l = ol.lights[i];
    const int32_t dx = lightDelta(ol, l.lx, v[0]), dy = lightDelta(ol, l.ly, v[1]), dz = lightDelta(ol, l.lz, v[2]);
    return shade(l, dx * dx + dy * dy + dz * dz, n[0] * dx + n[1] * dy + n[2] * dz);
}

// The model the integer path approximates, in floating point.
double reference(const PointLight& light, const int32_t pos[3], const int16_t v[3],
                 const int16_t n[3]) {
    double dx = (light.x - pos[0] - v[0]) / 4096.0;
    double dy = (light.y - pos[1] - v[1]) / 4096.0;
    double dz = (light.z - pos[2] - v[2]) / 4096.0;
    double d = sqrt(dx * dx + dy * dy + dz * dz);
    double r = light.radius / 4096.0;
    if (d >= r || d == 0.0) return 0.0;
    double nl = (n[0] * dx + n[1] * dy + n[2] * dz) / (4096.0 * d);
    if (nl <= 0.0) return 0.0;
    return 4096.0 * (1.0 - d / r) * nl;
}

const int32_t kOrigin[3] = {0, 0, 0};
const int32_t kBoxMin[3] = {-8 * 4096, -8 * 4096, -8 * 4096};
const int32_t kBoxMax[3] = {8 * 4096, 8 * 4096, 8 * 4096};

}  // namespace

TEST(sphere_aabb_inside_touching_and_outside) {
    const int32_t mn[3] = {0, 0, 0};
    const int32_t mx[3] = {4096, 4096, 4096};
    CHECK(sphereTouchesAABB(2048, 2048, 2048, 1, mn, mx));          // centre inside
    CHECK(sphereTouchesAABB(4096 + 100, 2048, 2048, 101, mn, mx));  // just reaches a face
    CHECK(!sphereTouchesAABB(4096 + 100, 2048, 2048, 100, mn, mx)); // stops at the face
    // Off a corner: per-axis distance 1000 each, true distance ~1732.
    CHECK(!sphereTouchesAABB(5096, 5096, 5096, 1700, mn, mx));
    CHECK(sphereTouchesAABB(5096, 5096, 5096, 1740, mn, mx));
    CHECK(!sphereTouchesAABB(2048, 2048, 2048, 0, mn, mx));         // zero radius is off
}

TEST(prepare_skips_disabled_and_out_of_range_and_caps_at_four) {
    PointLight lights[7];
    for (int i = 0; i < 7; i++) lights[i] = makeLight(i * 4096, 0, 0, 4 * 4096);
    lights[1].enabled = 0;
    lights[2].x = 100 * 4096;  // far outside the box
    ObjectLights ol;
    const int32_t mn[3] = {-4096, -4096, -4096};
    const int32_t mx[3] = {4 * 4096, 4096, 4096};
    CHECK_EQ(prepare(lights, 7, kOrigin, kIdentity, mn, mx, ol), MAX_LIGHTS_PER_MESH);
    // Kept in scene order: 0, 3, 4, 5. Light 6 is in range but over the cap.
    CHECK_EQ(ol.lights[0].lx, 0);
    CHECK_EQ(ol.lights[1].lx, shiftRound(3 * 4096, ol.shift));
    CHECK_EQ(ol.lights[3].lx, shiftRound(5 * 4096, ol.shift));
}

TEST(prepare_no_lights_returns_zero) {
    ObjectLights ol;
    CHECK_EQ(prepare(nullptr, 0, kOrigin, kIdentity, kBoxMin, kBoxMax, ol), 0);
    CHECK_EQ(ol.count, 0);
}

TEST(prepare_moves_light_into_object_space) {
    // Object at (10,0,0) rotated 90 degrees about Y: local +X maps to world -Z.
    // rows of rot: world = rot * local.
    const int32_t rot[3][3] = {{0, 0, 4096}, {0, 4096, 0}, {-4096, 0, 0}};
    const int32_t pos[3] = {10 * 4096, 0, 0};
    const int32_t mn[3] = {8 * 4096, -4096, -4096};
    const int32_t mx[3] = {12 * 4096, 4096, 4096};
    // Light one unit along world -Z from the object: local +X.
    PointLight l = makeLight(10 * 4096, 0, -4096, 4 * 4096);
    ObjectLights ol;
    CHECK_EQ(prepare(&l, 1, pos, rot, mn, mx, ol), 1);
    CHECK_EQ(ol.lights[0].lx, shiftRound(4096, ol.shift));
    CHECK_EQ(ol.lights[0].ly, 0);
    CHECK_EQ(ol.lights[0].lz, 0);
}

TEST(prepare_scales_a_small_room_up) {
    // A 6 m room at the default scale of 100: 123 units from the middle to a
    // wall. Every vertex on it, lit from anywhere in it, against the float model.
    srand(100);
    const int32_t mn[3] = {-123, -123, -123}, mx[3] = {123, 0, 123};
    double worst = 0.0;
    int lit = 0;
    for (int trial = 0; trial < 20000; trial++) {
        PointLight l = makeLight(rand() % 200 - 100, -(rand() % 110) - 6, rand() % 200 - 100, 60 + rand() % 300);
        ObjectLights ol;
        if (prepare(&l, 1, kOrigin, kIdentity, mn, mx, ol) != 1) continue;
        CHECK(ol.shift < 0);
        const int16_t v[3] = {(int16_t)(rand() % 247 - 123), (int16_t)-(rand() % 124), -123};
        const int16_t n[3] = {0, 0, 4096};
        const double ref = reference(l, kOrigin, v, n), err = fabs(termFor(ol, 0, v, n) - ref);
        if (ref > 0) lit++;
        if (err > worst) worst = err;
    }
    printf("    small room: %d lit, worst %.1f/4096\n", lit, worst);
    CHECK(lit > 5000);
    CHECK(worst < 4096 * 0.02);
}

TEST(prepare_keeps_every_operand_in_range) {
    // A corner of a turned box is further out than its light: the scale has to
    // leave room for the vertices too.
    PointLight l = makeLight(100, 0, 0, 200);
    ObjectLights ol;
    const int32_t mn[3] = {-20000, -20000, -20000}, mx[3] = {20000, 20000, 20000};
    CHECK_EQ(prepare(&l, 1, kOrigin, kIdentity, mn, mx, ol), 1);
    CHECK(shiftRound(32767, ol.shift) <= kOperandMax + 1);
    // Lua can ask for any radius, up to the largest there is.
    const int32_t small[3] = {-123, -123, -123}, big[3] = {123, 123, 123};
    const int16_t v[3] = {0, 100, 0}, up[3] = {0, -4096, 0};
    for (int bit = 12; bit < 31; bit++)
        for (int32_t radius : {(int32_t)(1u << bit), (int32_t)((2u << bit) - 1)}) {
            PointLight far = makeLight(0, -100, 0, radius);
            CHECK_EQ(prepare(&far, 1, kOrigin, kIdentity, small, big, ol), 1);
            CHECK(fabs(ldexp(ol.lights[0].radius, ol.shift) / radius - 1.0) < 0.001);
        }
    PointLight l2 = makeLight(0, -100, 0, 1 << 20);
    CHECK_EQ(prepare(&l2, 1, kOrigin, kIdentity, small, big, ol), 1);
    CHECK(termFor(ol, 0, v, up) > 3900);
}

TEST(term_full_strength_at_light_and_zero_at_radius) {
    PointLight l = makeLight(0, -2 * 4096, 0, 4 * 4096);  // two units "up" (y is down)
    ObjectLights ol;
    CHECK_EQ(prepare(&l, 1, kOrigin, kIdentity, kBoxMin, kBoxMax, ol), 1);
    const int16_t up[3] = {0, -4096, 0};
    const int16_t atLight[3] = {0, -2 * 4096, 0};
    const int16_t pastRadius[3] = {0, 3 * 4096, 0};  // 5 units away
    CHECK_EQ(termFor(ol, 0, atLight, up), 4096);
    CHECK_EQ(termFor(ol, 0, pastRadius, up), 0);
}

TEST(term_zero_when_facing_away) {
    PointLight l = makeLight(0, -2 * 4096, 0, 4 * 4096);
    ObjectLights ol;
    prepare(&l, 1, kOrigin, kIdentity, kBoxMin, kBoxMax, ol);
    const int16_t down[3] = {0, 4096, 0};
    const int16_t v[3] = {0, 0, 0};
    CHECK_EQ(termFor(ol, 0, v, down), 0);
}

TEST(term_tracks_float_reference) {
    // Random lights and vertices across the int16 vertex range and radii from
    // half a unit to sixty-four units. Reports the worst error so a regression
    // in precision shows up as a number, not just a pass.
    srand(12345);
    double worst = 0.0, sum = 0.0;
    int samples = 0, lit = 0, nearBin = 0;
    for (int trial = 0; trial < 20000; trial++) {
        int32_t radius = 2048 + rand() % (64 * 4096);
        PointLight l = makeLight((rand() % 65536) - 32768, (rand() % 65536) - 32768,
                                 (rand() % 65536) - 32768, radius);
        ObjectLights ol;
        if (prepare(&l, 1, kOrigin, kIdentity, kBoxMin, kBoxMax, ol) != 1) continue;
        int16_t v[3] = {(int16_t)((rand() % 65536) - 32768), (int16_t)((rand() % 65536) - 32768),
                        (int16_t)((rand() % 65536) - 32768)};
        // Unit normal from a random direction.
        double nx = rand() - RAND_MAX / 2.0, ny = rand() - RAND_MAX / 2.0, nz = rand() - RAND_MAX / 2.0;
        double nlen = sqrt(nx * nx + ny * ny + nz * nz);
        int16_t n[3] = {(int16_t)lround(4096 * nx / nlen), (int16_t)lround(4096 * ny / nlen),
                        (int16_t)lround(4096 * nz / nlen)};
        double ref = reference(l, kOrigin, v, n);
        int32_t got = termFor(ol, 0, v, n);
        samples++;
        if (ref > 0.0 || got > 0) lit++;
        double dx = l.x - v[0], dy = l.y - v[1], dz = l.z - v[2];
        if (sqrt(dx * dx + dy * dy + dz * dz) < radius / 4.0) nearBin++;
        double err = fabs(got - ref);
        sum += err;
        if (err > worst) worst = err;
    }
    printf("    light term vs float: %d samples, %d lit, %d inside r/4 (exact path), "
           "worst %.1f/4096, mean %.2f/4096\n",
           samples, lit, nearBin, worst, sum / samples);
    CHECK(lit > 1000);
    CHECK(worst < 4096 * 0.02);
}

TEST(term_near_the_light_tracks_float_reference) {
    // The exact path (d < r/4), sampled densely: random scatter above lands
    // there about one time in sixty-four.
    srand(777);
    double worst = 0.0;
    int samples = 0, skipped = 0;
    for (int trial = 0; trial < 20000; trial++) {
        int32_t radius = 4096 + rand() % (32 * 4096);
        PointLight l = makeLight(0, 0, 0, radius);
        ObjectLights ol;
        if (prepare(&l, 1, kOrigin, kIdentity, kBoxMin, kBoxMax, ol) != 1) continue;
        double ux = rand() - RAND_MAX / 2.0, uy = rand() - RAND_MAX / 2.0, uz = rand() - RAND_MAX / 2.0;
        double ulen = sqrt(ux * ux + uy * uy + uz * uz);
        double d = (rand() / (double)RAND_MAX) * radius / 4.0;
        if (d > 32767) d = 32767;
        int16_t v[3] = {(int16_t)lround(ux / ulen * d), (int16_t)lround(uy / ulen * d),
                        (int16_t)lround(uz / ulen * d)};
        double nx = rand() - RAND_MAX / 2.0, ny = rand() - RAND_MAX / 2.0, nz = rand() - RAND_MAX / 2.0;
        double nlen = sqrt(nx * nx + ny * ny + nz * nz);
        int16_t n[3] = {(int16_t)lround(4096 * nx / nlen), (int16_t)lround(4096 * ny / nlen),
                        (int16_t)lround(4096 * nz / nlen)};
        double err = fabs(termFor(ol, 0, v, n) - reference(l, kOrigin, v, n));
        // Positions are quantised to 1 << shift, so within a few dozen of those
        // steps of the light the direction to it is coarse: 3% at 32 steps, the
        // GTE's shift rounding light - vertex down. Grade outside that and count
        // what was skipped.
        if (d < ldexp(32.0, ol.shift)) {
            skipped++;
            continue;
        }
        samples++;
        if (err > worst) worst = err;
    }
    printf("    near light: %d samples, %d within 32 steps skipped, worst %.1f/4096\n", samples,
           skipped, worst);
    CHECK(samples > 10000);
    CHECK(worst < 4096 * 0.04);
}

TEST(point_lights_at_tracks_float_reference) {
    // One term scaled by the light colour through the 129-step table.
    srand(9001);
    double worst = 0.0;
    int lit = 0;
    for (int trial = 0; trial < 20000; trial++) {
        PointLight l = makeLight((rand() % 40000) - 20000, (rand() % 40000) - 20000,
                                 (rand() % 40000) - 20000, 4096 + rand() % (16 * 4096));
        l.r = 255;
        ObjectLights ol;
        if (prepare(&l, 1, kOrigin, kIdentity, kBoxMin, kBoxMax, ol) != 1) continue;
        int16_t c[3] = {(int16_t)((rand() % 50000) - 25000), (int16_t)((rand() % 50000) - 25000),
                        (int16_t)((rand() % 50000) - 25000)};
        double nx = rand() - RAND_MAX / 2.0, ny = rand() - RAND_MAX / 2.0, nz = rand() - RAND_MAX / 2.0;
        double nlen = sqrt(nx * nx + ny * ny + nz * nz);
        int16_t n[3] = {(int16_t)lround(4096 * nx / nlen), (int16_t)lround(4096 * ny / nlen),
                        (int16_t)lround(4096 * nz / nlen)};
        double dx = l.x - c[0], dy = l.y - c[1], dz = l.z - c[2];
        // Same quantisation caveat as the per-vertex test.
        if (sqrt(dx * dx + dy * dy + dz * dz) < ldexp(32.0, ol.shift)) continue;
        double ref = reference(l, kOrigin, c, n) * 255 / 4096.0;
        int32_t r = (int32_t)(pointLightsAt(ol, c, n) & 0xFF);
        if (ref > 0 || r > 0) lit++;
        double err = fabs(r - ref);
        if (err > worst) worst = err;
    }
    printf("    one point: %d lit, worst %.2f of 255\n", lit, worst);
    CHECK(lit > 1000);
    CHECK(worst < 255 * 0.02);
}

TEST(add_clamp_packed_matches_per_byte) {
    srand(31337);
    int bad = 0;
    for (int i = 0; i < 200000; i++) {
        uint32_t c = ((uint32_t)rand() << 16) ^ (uint32_t)rand();
        uint32_t p = (uint32_t)(rand() & 0xFF) | ((uint32_t)(rand() & 0xFF) << 8) | ((uint32_t)(rand() & 0xFF) << 16);
        if (i < 256) p = (uint32_t)i * 0x010101;  // the full range of one byte
        uint32_t want = c & 0xFF000000;
        for (int k = 0; k < 3; k++) want |= (uint32_t)addClamp((c >> (8 * k)) & 0xFF, (p >> (8 * k)) & 0xFF) << (8 * k);
        if (addClampPacked(c, p) != want) bad++;
    }
    CHECK_EQ(bad, 0);
}

TEST(vertex_normal_unpacks_every_component) {
    // Each field on its own and with the others all ones: no bleed, and the
    // full range lands on 4.12 without passing 1.
    for (int i = -63; i <= 63; i++) {
        const uint32_t others = 0xFFFFFFFFu;
        CHECK_EQ(vertexnormal::x((uint32_t)(i & 0x7F)), i * 65);
        CHECK_EQ(vertexnormal::x((others << 7) | (uint32_t)(i & 0x7F)), i * 65);
        CHECK_EQ(vertexnormal::y((others << 14) | ((uint32_t)(i & 0x7F) << 7) | 0x7F), i * 65);
    }
    for (int i = -31; i <= 31; i++)
        CHECK_EQ(vertexnormal::z((0xFFFu << 20) | ((uint32_t)(i & 0x3F) << 14) | 0x3FFF), i * 132);
}

TEST(light_cache_reads_back_only_what_still_stands) {
    PointLight lights[3] = {makeLight(0, -4096, 0, 8192), makeLight(4096, 0, 0, 8192), makeLight(900000, 0, 0, 4096)};
    int32_t pos[3] = {10, 20, 30}, rot[9] = {4096, 0, 0, 0, 4096, 0, 0, 0, 4096};
    int32_t mn[3] = {-4096, -4096, -4096}, mx[3] = {4096, 4096, 4096};
    const void* triangles = lights;
    lightcache::Lit lit[2] = {};
    lightcache::Entry e{};
    e.triangles = lit;
    e.triCount = 2;
    e.generation = 1;
    uint32_t frame = 1;
    auto draw = [&] { lightcache::begin(e, frame++, lights, 3, pos, rot, mn, mx, triangles); };
    auto fresh = [&] { return e.reached && e.ready && lightcache::find(e, 1) != nullptr; };
    draw();
    CHECK(e.reached && !e.ready);  // new: not worth keeping until it has stood for a frame
    draw();
    CHECK(e.ready && !lightcache::find(e, 0) && !lightcache::find(e, 1));
    lightcache::store(e, 1, 0xAB010203, 0x040506, 0x070809);
    const lightcache::Lit* l = lightcache::find(e, 1);
    CHECK(l && (l->c[0] & 0xFFFFFF) == 0x010203 && l->c[1] == 0x040506 && l->c[2] == 0x070809);
    CHECK(!lightcache::find(e, 0));

    // Each input on its own, there and back: never fresh again until stored again.
    int stale = 0;
    auto change = [&](auto& what, int by) {
        const auto was = what;
        what += by;
        draw();
        CHECK(!fresh());
        draw();
        CHECK(!fresh());
        what = was;
        draw();
        CHECK(!fresh());
        draw();
        CHECK(!fresh() && e.ready);
        lightcache::store(e, 1, 1, 2, 3);
        draw();
        CHECK(fresh());
        stale++;
    };
    for (int i = 0; i < 2; i++) {
        PointLight& p = lights[i];
        change(p.x, 1), change(p.y, -1), change(p.z, 1), change(p.radius, 1), change(p.intensity, 1);
        change(p.r, -1), change(p.g, 1), change(p.b, 1), change(p.enabled, -1);
    }
    for (int i = 0; i < 9; i++) change(rot[i], 1);
    for (int i = 0; i < 3; i++) change(pos[i], 1), change(mn[i], -1), change(mx[i], 1);
    triangles = pos;
    draw();
    CHECK(!fresh());
    draw();
    lightcache::store(e, 1, 1, 2, 3);
    CHECK_EQ(stale, 36);

    // A light out of reach does not spend them, nor all of them going off and on.
    lights[2].intensity -= 100;
    draw();
    CHECK(fresh());
    lights[0].enabled = lights[1].enabled = 0;
    draw();
    CHECK(!e.reached);
    lights[0].enabled = lights[1].enabled = 1;
    draw();
    CHECK(fresh());

    // However many changes follow, past the 255 generations.
    for (int k = 0; k < 600; k++) {
        lights[0].x++;
        draw();
        CHECK(!e.ready && !lightcache::find(e, 1) && !lightcache::find(e, 0));
    }
}

TEST(add_clamp_saturates) {
    CHECK_EQ(addClamp(200, 30), 230);
    CHECK_EQ(addClamp(200, 100), 255);
    CHECK_EQ(addClamp(0, 0), 0);
}

int main() { return psxsplash::test::runAll(); }
