// Host tests for meshes that face the camera (src/render/facing.hh): the heading
// taken out of an object's rotation, and the turns that put the camera's in
// its place, checked against the same matrices in doubles.

#include <cmath>
#include <cstdlib>
#include <initializer_list>

#include "render/facing.hh"

#include "testing.hh"

using namespace psxsplash;
using namespace psxsplash::facing;

namespace {

constexpr double kPi = 3.14159265358979323846;

struct M {
    double v[9];
};
M mul(const M& a, const M& b) {
    M o{};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            for (int k = 0; k < 3; k++) o.v[i * 3 + j] += a.v[i * 3 + k] * b.v[k * 3 + j];
    return o;
}
M ry(double d) {
    const double a = d * kPi / 180, s = std::sin(a), c = std::cos(a);
    return {{c, 0, s, 0, 1, 0, -s, 0, c}};
}
M rx(double d) {
    const double a = d * kPi / 180, s = std::sin(a), c = std::cos(a);
    return {{1, 0, 0, 0, c, -s, 0, s, c}};
}
M rz(double d) {
    const double a = d * kPi / 180, s = std::sin(a), c = std::cos(a);
    return {{c, -s, 0, s, c, 0, 0, 0, 1}};
}
M transpose(const M& a) { return {{a.v[0], a.v[3], a.v[6], a.v[1], a.v[4], a.v[7], a.v[2], a.v[5], a.v[8]}}; }
void fixed(const M& a, int32_t out[9]) {
    for (int i = 0; i < 9; i++) out[i] = (int32_t)std::lround(a.v[i] * 4096);
}
// The largest difference, in 1/4096.
int off(const int32_t a[9], const M& b) {
    int worst = 0;
    for (int i = 0; i < 9; i++) {
        const int d = std::abs(a[i] - (int32_t)std::lround(b.v[i] * 4096));
        if (d > worst) worst = d;
    }
    return worst;
}

}  // namespace

TEST(a_heading_alone_leaves_nothing) {
    for (int yaw = -180; yaw <= 180; yaw += 7) {
        int32_t r[9], out[9];
        fixed(ry(yaw), r);
        CHECK(!withoutHeading(r, out));
    }
}

TEST(tilt_and_roll_stay_whatever_the_heading) {
    int cases = 0;
    for (int yaw = -180; yaw < 180; yaw += 15)
        for (int tilt : {-80, -45, -10, 10, 45, 80})
            for (int roll : {-170, -30, 0, 30, 90}) {
                int32_t r[9], out[9];
                fixed(mul(mul(ry(yaw), rx(tilt)), rz(roll)), r);
                CHECK(withoutHeading(r, out));
                // At 80 degrees of tilt the heading is read off a sixth of the front's length.
                CHECK(off(out, mul(rx(tilt), rz(roll))) <= 16);
                cases++;
            }
    CHECK_EQ(cases, 24 * 6 * 5);
}

TEST(roll_alone_is_kept) {
    int32_t r[9], out[9];
    fixed(mul(ry(130), rz(40)), r);
    CHECK(withoutHeading(r, out));
    CHECK(off(out, rz(40)) <= 4);
}

// A plane modelled lying flat and stood up by an X turn of 90 degrees: its
// front points at the ground or the sky and has no heading, its top does.
TEST(a_front_straight_up_or_down_uses_the_top) {
    for (int yaw = -180; yaw < 180; yaw += 15)
        for (int tilt : {-90, 90}) {
            int32_t r[9], out[9];
            fixed(mul(ry(yaw), rx(tilt)), r);
            CHECK(withoutHeading(r, out));
            CHECK(off(out, rx(tilt)) <= 4);
        }
}

// The camera's world-to-view matrix, as Camera::SetRotation composes it: the
// inverse of its heading, then of its pitch, then of its roll.
static M view(double yaw, double pitch, double roll) {
    return mul(transpose(rz(roll)), mul(transpose(rx(pitch)), transpose(ry(yaw))));
}

TEST(upright_turns_the_front_against_the_look) {
    for (int yaw = -180; yaw < 180; yaw += 10) {
        int32_t t[9];
        const double a = yaw * kPi / 180;
        uprightTurn((int32_t)std::lround(std::sin(a) * 4096), (int32_t)std::lround(std::cos(a) * 4096), t);
        CHECK(off(t, ry(yaw + 180)) <= 1);
        // Seen by a level camera of that heading: x mirrored, y as it is, the front at the eye.
        int32_t seen[9];
        const M m{{t[0] / 4096., t[1] / 4096., t[2] / 4096., t[3] / 4096., t[4] / 4096., t[5] / 4096., t[6] / 4096., t[7] / 4096.,
                   t[8] / 4096.}};
        fixed(mul(view(yaw, 0, 0), m), seen);
        CHECK(off(seen, {{-1, 0, 0, 0, 1, 0, 0, 0, -1}}) <= 2);
    }
}

TEST(a_silhouette_is_cast_facing_the_light) {
    for (int fall = -180; fall < 180; fall += 15)
        for (double slope : {0.05, 1.0, 7.9}) {
            const double a = fall * kPi / 180;
            int32_t t[9];
            CHECK(lightTurn((int32_t)std::lround(std::sin(a) * slope * 4096), (int32_t)std::lround(std::cos(a) * slope * 4096), t));
            // The front looks back along the shadow, to within a rounded slope.
            CHECK(off(t, ry(fall + 180)) <= (slope < 0.1 ? 24 : 3));
        }
    int32_t t[9] = {7};
    CHECK(!lightTurn(0, 0, t) && !lightTurn(kMinLightSlope / 2, -kMinLightSlope / 2, t));
    CHECK_EQ(t[0], 7);
}

TEST(full_looks_the_same_from_everywhere) {
    int cases = 0;
    for (int yaw = -180; yaw < 180; yaw += 30)
        for (int pitch : {-90, -40, 0, 25, 90})
            for (int roll : {0, 20}) {
                int32_t v[9], t[9], seen[9];
                const M c = view(yaw, pitch, roll);
                fixed(c, v);
                fullTurn(v, t);
                M m;
                for (int i = 0; i < 9; i++) m.v[i] = t[i] / 4096.;
                fixed(mul(c, m), seen);
                CHECK(off(seen, {{-1, 0, 0, 0, 1, 0, 0, 0, -1}}) <= 3);
                cases++;
            }
    CHECK_EQ(cases, 12 * 5 * 2);
}

int main() { return psxsplash::test::runAll(); }
