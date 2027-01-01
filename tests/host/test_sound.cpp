// Host tests for the volume of a sound with a place in the scene
// (src/audio/soundmath.hh), compiled natively and checked against doubles.

#include <math.h>
#include <stdint.h>
#include <stdlib.h>

#include <initializer_list>

#include "audio/soundmath.hh"

#include "testing.hh"

using namespace psxsplash::soundmath;

namespace {

struct Ears {
    int32_t left, right;
    bool heard;
};

// The camera at the origin looks along +Z, right is +X.
Ears hear(int32_t x, int32_t y, int32_t z, const Range& range, bool squared = false, bool pan = true) {
    const int32_t source[3] = {x, y, z};
    Ears e;
    e.heard = gains(source, {{0, 0, 0}, {4096, 0, 0}}, range, squared, pan, e.left, e.right);
    return e;
}

bool near(int32_t got, double want, double by) { return fabs(got - want * ONE) <= by * ONE; }

uint32_t seed = 1;
int32_t random(int32_t low, int32_t high) {
    seed = seed * 1664525 + 1013904223;
    return int32_t(low + int64_t((uint64_t(seed) * uint64_t(int64_t(high) - low + 1)) >> 32));
}

}  // namespace

TEST(range_has_15_bits) {
    for (int32_t far : {-5, 0, 1, 2, 492, 16384, 32767, 32768, 1 << 20, INT32_MAX}) {
        Range r = makeRange(far / 2, far);
        CHECK(r.outer >= 16384 && r.outer <= 32767);
        CHECK(r.inner <= r.outer);
        CHECK(r.outerRaw >= 1);
    }
    CHECK_EQ(makeRange(900, 492).inner, makeRange(0, 492).outer);  // near past far
    CHECK_EQ(makeRange(-3, 492).inner, 0);
}

TEST(the_two_spheres) {
    const Range r = makeRange(82, 492);
    CHECK_EQ(hear(0, 0, 0, r).left, ONE);
    CHECK_EQ(hear(0, 0, 82, r).left, ONE);
    CHECK(hear(0, 0, 83, r).left < ONE);
    CHECK_EQ(hear(0, 0, 287, r).left, ONE / 2);
    CHECK_EQ(hear(0, 0, 287, r, true).left, ONE / 4);
    CHECK(hear(0, 0, 491, r).heard);
    CHECK(!hear(0, 0, 492, r).heard);
    CHECK(!hear(300, 300, 300, r).heard);  // 519: outside, though each axis is inside
    CHECK_EQ(hear(0, 0, 492, r).left, 0);
    // One radius for both: all or nothing.
    CHECK_EQ(hear(0, 0, 491, makeRange(492, 492)).left, ONE);
    CHECK(!hear(0, 0, 492, makeRange(492, 492)).heard);
}

TEST(far_apart_does_not_wrap) {
    const Range all = makeRange(1 << 20, INT32_MAX), r = makeRange(82, 492);
    int32_t left, right;
    for (int i = 0; i < 3; i++) {
        int32_t low[3] = {0, 0, 0}, high[3] = {0, 0, 0};
        low[i] = INT32_MIN, high[i] = INT32_MAX;  // 1 apart when it wraps
        const Listener atLow = {{low[0], low[1], low[2]}, {4096, 0, 0}}, atHigh = {{high[0], high[1], high[2]}, {4096, 0, 0}};
        CHECK(!gains(high, atLow, r, false, true, left, right));
        CHECK(!gains(low, atHigh, r, false, true, left, right));
        CHECK(!gains(low, atHigh, all, false, true, left, right));
    }
    CHECK(!hear(INT32_MAX, INT32_MAX, INT32_MAX, all).heard);
}

TEST(left_and_right) {
    const Range r = makeRange(82, 492);
    Ears e = hear(200, 0, 0, r);
    CHECK_EQ(e.left, 0);
    CHECK(e.right > 0);
    e = hear(-200, 0, 0, r);
    CHECK_EQ(e.right, 0);
    CHECK(e.left > 0);
    for (int32_t z : {-200, 200}) {  // ahead and behind
        e = hear(0, 0, z, r);
        CHECK_EQ(e.left, e.right);
    }
    e = hear(200, 0, 0, r, false, false);
    CHECK_EQ(e.left, e.right);
    // Past the camera from side to side: no jump, without an inner sphere either.
    for (int32_t inner : {0, 82}) {
        const Range by = makeRange(inner, 492);
        for (int32_t x = -82; x < 82; x++) {
            Ears a = hear(x, 0, 0, by), b = hear(x + 1, 0, 0, by);
            CHECK(abs(a.left - b.left) < ONE / 15 && abs(a.right - b.right) < ONE / 15);
        }
    }
    CHECK(near(hear(CENTER_RAW / 2, 0, 0, makeRange(0, 492)).left, 0.49, 0.01));
    // Without an inner sphere there is still an answer at the camera.
    e = hear(0, 0, 0, makeRange(0, 492));
    CHECK_EQ(e.left, ONE);
    CHECK_EQ(e.right, ONE);
}

TEST(against_doubles) {
    double worst = 0;
    for (int i = 0; i < 200000; i++) {
        const int32_t farRaw = random(100, 1 << random(8, 30)), nearRaw = random(0, farRaw - 1);
        const Range r = makeRange(nearRaw, farRaw);
        int32_t source[3];
        Listener camera;
        double d[3];
        for (int k = 0; k < 3; k++) {
            camera.at[k] = random(-(1 << 29), 1 << 29);
            source[k] = camera.at[k] + random(-farRaw / 2, farRaw / 2) + (random(0, 9) ? 0 : random(-farRaw / 2, farRaw / 2));
            d[k] = double(source[k]) - camera.at[k];
        }
        const double a = random(0, 6283) / 1000.0, b = random(0, 6283) / 1000.0;
        const double axis[3] = {cos(a) * cos(b), sin(b), sin(a) * cos(b)};
        for (int k = 0; k < 3; k++) camera.right[k] = int16_t(lround(axis[k] * 4096));
        const double distance = sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        const double gain = distance >= farRaw ? 0 : distance <= nearRaw ? 1 : (farRaw - distance) / (double(farRaw) - nearRaw);
        const double side = (d[0] * axis[0] + d[1] * axis[1] + d[2] * axis[2]) / fmax(fmax(distance, nearRaw), CENTER_RAW);
        int32_t left, right;
        const bool heard = gains(source, camera, r, false, true, left, right);
        CHECK(heard || (left == 0 && right == 0));
        // The scaled radii are whole numbers: a thin ring between them is steep.
        const double by = 0.004 + 3.0 * farRaw / 16384 / (farRaw - nearRaw);
        CHECK(near(left, gain * fmin(1, 1 - side), by));
        CHECK(near(right, gain * fmin(1, 1 + side), by));
        if (nearRaw < farRaw / 2) worst = fmax(worst, fabs(double(left) / ONE - gain * fmin(1, 1 - side)));
    }
    printf("  worst error with near under half of far: %.5f\n", worst);
}

int main() { return psxsplash::test::runAll(); }
