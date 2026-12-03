// Host tests for the cutscene CameraRotation blend (src/interpolation.cpp,
// lerpCameraRotationSub). Angles are raw psyqo::Angle units: 2048 = 360 deg,
// the way the exporter packs them (deg * 1024 / 180). A blend between two
// yaws must take the short way round: 325 deg -> 30 deg turns 65 deg through
// 0, not 295 deg through 180.

#include "interpolation.hh"

#include <stdlib.h>

#include "testing.hh"

using namespace psxsplash;

namespace {

constexpr int16_t deg(int d) { return (int16_t)((d * 1024 + (d >= 0 ? 90 : -90)) / 180); }

// An angle folded into (-1024, 1024]: signed degrees * 1024/180.
int32_t fold(int32_t a) {
    a = ((a % 2048) + 2048) % 2048;
    return a > 1024 ? a - 2048 : a;
}

CutsceneKeyframe key(uint16_t frame, int16_t x, int16_t y, int16_t z) {
    CutsceneKeyframe k{};
    k.frameAndInterp = (uint16_t)(frame & 0x1FFF);  // Linear
    k.values[0] = x;
    k.values[1] = y;
    k.values[2] = z;
    return k;
}

const int16_t kZero[3] = {0, 0, 0};

// Every sampled yaw lies on the arc from `from` to `to` that does not contain
// 180 deg, adjacent samples never jump, and the midpoint is the arc's middle.
void checkShortArc(int16_t from, int16_t to) {
    CutsceneKeyframe kf[2] = {key(0, 0, from, 0), key(30, 0, to, 0)};
    const int32_t lo = fold(from) < fold(to) ? fold(from) : fold(to);
    const int32_t hi = fold(from) < fold(to) ? fold(to) : fold(from);
    int32_t prev = fold(from);
    for (uint16_t f = 0; f <= 30; f++) {
        for (uint16_t sub = 0; sub < 4096; sub += 1024) {
            int16_t out[3];
            lerpCameraRotationSub(kf, 2, f, sub, kZero, out);
            const int32_t y = fold(out[1]);
            CHECK(y >= lo && y <= hi);
            CHECK(abs(y - prev) <= 16);  // 65 deg over 30 frames: ~13 raw per frame
            CHECK_EQ(out[0], 0);
            CHECK_EQ(out[2], 0);
            prev = y;
        }
    }
    int16_t mid[3];
    lerpCameraRotationSub(kf, 2, 15, 0, kZero, mid);
    CHECK(abs(fold(mid[1]) - (fold(from) + fold(to)) / 2) <= 2);
}

}  // namespace

TEST(camrot_325_to_30_goes_through_0) {
    checkShortArc(deg(325), deg(30));
}

TEST(camrot_30_to_325_goes_through_0) {
    checkShortArc(deg(30), deg(325));
}

TEST(camrot_wraps_every_axis) {
    // pitch 350 -> 10 and roll 5 -> 355 in the same keys.
    CutsceneKeyframe kf[2] = {key(0, deg(350), 0, deg(5)), key(20, deg(10), 0, deg(355))};
    for (uint16_t f = 0; f <= 20; f++) {
        int16_t out[3];
        lerpCameraRotationSub(kf, 2, f, 0, kZero, out);
        CHECK(abs(fold(out[0])) <= deg(10) + 1);
        CHECK(abs(fold(out[2])) <= deg(5) + 1);
    }
}

TEST(camrot_start_blend_from_camera_wraps) {
    // The camera sits at yaw 325 when play() captures it; the first key is 30
    // at frame 30. The pre-first-key blend must also take the short way.
    CutsceneKeyframe kf[1] = {key(30, 0, deg(30), 0)};
    const int16_t initial[3] = {0, deg(325), 0};
    for (uint16_t f = 0; f < 30; f++) {
        int16_t out[3];
        lerpCameraRotationSub(kf, 1, f, 0, initial, out);
        const int32_t y = fold(out[1]);
        CHECK(y >= fold(deg(325)) && y <= deg(30));
    }
    int16_t mid[3];
    lerpCameraRotationSub(kf, 1, 15, 0, initial, mid);
    CHECK(abs(fold(mid[1]) - (fold(deg(325)) + deg(30)) / 2) <= 2);
}

TEST(camrot_no_wrap_case_is_unchanged) {
    // 10 -> 80 never crosses 180: identical to the plain keyframe lerp, bit for bit.
    CutsceneKeyframe kf[2] = {key(0, deg(-20), deg(10), deg(45)), key(30, deg(20), deg(80), deg(90))};
    const int16_t initial[3] = {deg(5), deg(60), deg(30)};
    for (uint16_t f = 0; f <= 31; f++) {
        for (uint16_t sub = 0; sub < 4096; sub += 512) {
            int16_t a[3], b[3];
            lerpCameraRotationSub(kf, 2, f, sub, initial, a);
            lerpKeyframesSub(kf, 2, f, sub, initial, b);
            CHECK_MEM(a, b, sizeof(a));
        }
    }
    CutsceneKeyframe late[1] = {key(30, 0, deg(80), 0)};
    for (uint16_t f = 0; f <= 31; f++) {
        int16_t a[3], b[3];
        lerpCameraRotationSub(late, 1, f, 0, initial, a);
        lerpKeyframesSub(late, 1, f, 0, initial, b);
        CHECK_MEM(a, b, sizeof(a));
    }
}

int main() { return psxsplash::test::runAll(); }
