// Host tests for getting onto and off a platform (src/platformmath.hh),
// compiled natively. A 6 x 6 m floor with a 3 x 3 m block, 0.8 m high, beside
// it: the floor's region ends at z 400 and the block's runs from 500 to 700, a
// radius of 50 inside their real edges (450 on both sides).

#include <stdint.h>

#include "platformmath.hh"

#include "testing.hh"

using namespace psxsplash;
using namespace psxsplash::platformmath;

namespace {

struct Region {
    int32_t vertsX[8];
    int32_t vertsZ[8];
    uint8_t vertCount;
    uint8_t flags;
    int32_t y;
};

constexpr uint8_t PLATFORM = 1;
constexpr int32_t TOP = -80, RADIUS = 50, FRAME = 4096;

const Region kRegions[] = {
    {{0, 600, 600, 0}, {0, 0, 400, 400}, 4, 0, 0},
    {{100, 300, 300, 100}, {500, 500, 700, 700}, 4, PLATFORM, TOP},
    {{0, 600, 600, 0}, {800, 800, 900, 900}, 4, 0, 0},  // the floor behind the block
};

Gap at(Step& s, int count = 3) {
    return cross(s, kRegions, uint16_t(count), PLATFORM, [](uint16_t i, int32_t, int32_t) { return kRegions[i].y; });
}

Step step(int32_t z, int32_t oldZ, int32_t feet, int32_t oldFeet, bool grounded = false, uint16_t region = 0) {
    return {200, z, 200, oldZ, oldFeet, feet, RADIUS, FRAME, grounded, region, 0};
}

}  // namespace

TEST(above_it_the_way_is_free) {
    Step s = step(410, 398, TOP - 20, TOP - 40);
    CHECK(at(s) == Gap::Air);
    CHECK_EQ(s.z, 410);
    CHECK_EQ(s.region, 0);
}

TEST(landing_on_its_edge) {
    // Over the block's real top (450 on), feet through its floor.
    Step s = step(470, 460, TOP + 5, TOP - 10);
    CHECK(at(s) == Gap::Stand);
    CHECK_EQ(s.region, 1);
    CHECK_EQ(s.floorY, TOP);
    CHECK_EQ(s.z, 470);
    // Before the block: no floor there.
    s = step(440, 430, TOP + 5, TOP - 10);
    CHECK(at(s) == Gap::Beside);
}

TEST(jumping_into_its_side_goes_nowhere) {
    Step s = step(415, 400, -30, -20);
    s.x = 210;  // sliding along it is fine
    CHECK(at(s) == Gap::Beside);
    CHECK_EQ(s.region, 0);
    CHECK_EQ(s.z, 400);
    CHECK_EQ(s.x, 210);
}

TEST(a_jump_that_falls_short_slides_back) {
    int32_t z = 430, feet = TOP + 5;
    for (int i = 0; i < 40 && z > 400; i++) {
        Step s = step(z + 10, z, feet + 10, feet);  // still held forward
        const Gap g = at(s);
        CHECK(g == Gap::Beside);
        CHECK(s.z < z);
        CHECK(z - s.z <= RADIUS / 2 + 1);  // not in one frame
        z = s.z;
        feet += 5;
    }
    CHECK_EQ(z, 400);
}

TEST(walking_off_it) {
    // On the block's top past its region, still on the block.
    Step s = step(720, 710, TOP + 1, TOP, true, 1);
    CHECK(at(s) == Gap::Stand);
    CHECK_EQ(s.region, 1);
    // Past its real edge: falling, and out over the floor behind it.
    s = step(755, 745, TOP + 1, TOP, true, 1);
    CHECK(at(s) == Gap::Beside);
    CHECK_EQ(s.region, 2);
    CHECK_EQ(s.floorY, 0);
    CHECK(s.z > 755);
    CHECK(s.z <= 800);
}

TEST(on_the_floor_beside_it_the_edge_is_a_wall) {
    Step s = step(410, 398, 1, 0, true, 0);
    CHECK(at(s) == Gap::None);
    // Come down in the gap: out of it on foot too.
    s = step(430, 430, 1, 0, true, 0);
    CHECK(at(s) == Gap::Beside);
    CHECK_EQ(s.z, 405);
}

TEST(far_from_any_platform) {
    Step s = step(200, 200, -30, -20);
    s.x = s.oldX = 700;
    CHECK(at(s) == Gap::None);
    s = step(410, 398, TOP - 20, TOP - 40);
    CHECK(at(s, 1) == Gap::None);
    s.radius = 0;
    CHECK(at(s) == Gap::None);
}

TEST(over_a_pit) {
    // Off the side of the block with no floor in reach.
    Step s = step(600, 600, TOP + 10, TOP, false, 1);
    s.x = 360;
    s.oldX = 355;
    CHECK(at(s) == Gap::None);
}

int main() { return psxsplash::test::runAll(); }
