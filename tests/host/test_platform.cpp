// Host tests for getting onto and off a platform (src/world/platformmath.hh),
// compiled natively. A 6 x 6 m floor with a 3 x 3 m block, 0.8 m high, beside
// it: the floor's region ends at z 400 and the block's runs from 500 to 700, a
// radius of 50 inside their real edges (450 on both sides).

#include <stdint.h>

#include "world/movingplatform.hh"
#include "world/platformmath.hh"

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
    uint8_t walkoffEdgeMask;  // edges: 0 low z, 1 high x, 2 high z, 3 low x
};

constexpr uint8_t PLATFORM = 1;
constexpr int32_t TOP = -80, RADIUS = 50, HEIGHT = 180, FRAME = 4096;

const Region kRegions[] = {
    {{0, 600, 600, 0}, {0, 0, 400, 400}, 4, 0, 0, 0},
    {{100, 300, 300, 100}, {500, 500, 700, 700}, 4, PLATFORM, TOP, 15},
    {{0, 600, 600, 0}, {800, 800, 900, 900}, 4, 0, 0, 0},  // the floor behind the block
};

template <int N>
Gap on(const Region (&r)[N], Step& s) {
    return cross(s, r, uint16_t(N), PLATFORM, [&r](uint16_t i, int32_t, int32_t) { return r[i].y; });
}

Gap at(Step& s) { return on(kRegions, s); }

Region box(int32_t x0, int32_t z0, int32_t x1, int32_t z1, int32_t y, uint8_t flags = 0, int walkoff = -1) {
    return {{x0, x1, x1, x0}, {z0, z0, z1, z1}, 4, flags, y, uint8_t(walkoff >= 0 ? walkoff : flags ? 15 : 0)};
}

Step step(int32_t z, int32_t oldZ, int32_t feet, int32_t oldFeet, bool grounded = false, uint16_t region = 0) {
    return {200, z, 200, oldZ, oldFeet, feet, RADIUS, HEIGHT, FRAME, grounded, region, 0};
}

}  // namespace

TEST(a_moving_platform_takes_its_portals_along) {
    struct R {
        int32_t vertsX[8], vertsZ[8], planeA, planeB, planeD;
        uint16_t portalStart;
        uint8_t portalCount, vertCount;
    };
    struct P {
        int32_t ax, az, bx, bz;
    };
    R r[] = {{{1, 2, 3, 4}, {5, 6, 7, 8}, 0, 0, 100, 0, 1, 4},
             {{0, 10, 10, 0}, {0, 0, 10, 10}, 4096, 2048, -80, 1, 1, 4}};
    P p[] = {{1, 2, 3, 4}, {10, 0, 10, 10}};
    shift(r + 1, 1, p, 0, 0, 100, -7, 20);
    CHECK_EQ(r[1].vertsX[1], 110);
    CHECK_EQ(r[1].vertsZ[2], 30);
    // y = x + z / 2 - 80 before: 7 higher at the same place of the slope.
    CHECK_EQ(r[1].planeD, -80 - 7 - 100 - 10);
    CHECK_EQ(p[1].ax, 110);
    CHECK_EQ(p[1].bz, 30);
    CHECK(r[0].vertsX[0] == 1 && r[0].planeD == 100 && p[0].ax == 1);
    // Back where it started, a thousand times and in steps that don't divide.
    r[1].planeA = 721;
    r[1].planeB = -333;
    const int32_t start = r[1].planeD;
    int32_t x = 100;
    for (int i = 0; i < 2000; i++) {
        const int32_t dx = i % 2 ? -7 : 7;
        shift(r + 1, 1, p, x, 20, dx, 0, 0);
        x += dx;
    }
    CHECK_EQ(r[1].planeD, start);
}

TEST(onto_a_lift_level_with_the_floor) {
    // In its shaft, 5 cm above the floor around it.
    const Region r[] = {box(0, 0, 600, 400, 0), box(100, 500, 300, 700, -5, PLATFORM)};
    Step s = step(410, 398, 0, 0, true, 0);
    CHECK(on(r, s) == Gap::Stand);
    CHECK_EQ(s.region, 0);
    CHECK_EQ(s.z, 410);
    s = step(455, 445, 0, 0, true, 0);
    CHECK(on(r, s) == Gap::Stand);
    CHECK_EQ(s.region, 1);
    CHECK_EQ(s.floorY, -5);
    // And off it again.
    s = step(445, 455, -5, -5, true, 1);
    CHECK(on(r, s) == Gap::Beside);
    CHECK_EQ(s.region, 0);
    // Beside the shaft's corner the floor's edge is a wall, and so it is when the lift is gone.
    s = step(470, 460, 0, 0, true, 0);
    s.x = s.oldX = 20;
    CHECK(on(r, s) != Gap::Stand);
    s = step(410, 398, 0, 0, true, 0);
    CHECK(at(s) == Gap::None);
}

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
    // Under its top already: past the edge or not, it is a wall.
    s = step(470, 460, TOP + 30, TOP + 20);
    CHECK(at(s) == Gap::Beside);
}

TEST(on_top_past_its_region_on_foot) {
    // Uphill of the last step, as on a slope: still on it.
    Step s = step(720, 710, TOP - 2, TOP - 1, true, 1);
    CHECK(at(s) == Gap::Stand);
    CHECK_EQ(s.region, 1);
}

TEST(on_foot_a_higher_floor_ends_where_it_ends) {
    // A balcony above the yard the block stands in.
    const Region r[] = {box(0, 0, 600, 400, -300), box(100, 500, 300, 700, TOP, PLATFORM), box(0, 800, 600, 900, 0)};
    Step s = step(410, 398, -299, -300, true, 0);
    CHECK(on(r, s) == Gap::None);
    // Jumping from it is another matter.
    s = step(410, 398, -320, -300, false, 0);
    CHECK(on(r, s) == Gap::Air);
}

TEST(only_the_way_to_it_is_open) {
    // The block's side is flush with the floor's: a jump past that side.
    const Region r[] = {box(0, 0, 350, 400, 0), box(100, 500, 300, 700, TOP, PLATFORM)};
    Step s = step(520, 520, TOP - 20, TOP - 20);
    s.oldX = 352;
    s.x = 363;
    CHECK(on(r, s) == Gap::Beside);
    CHECK(s.x <= 352);
    CHECK(s.x >= 351);  // held, not pulled: it may still get there
    s.x = 345;  // back to it
    s.oldX = 352;
    s.oldZ = s.z = 600;
    CHECK(on(r, s) == Gap::Air);
}

TEST(along_an_edge_that_faces_elsewhere) {
    // Up against the floor's far edge, nearing a block at its side.
    const Region r[] = {box(0, 0, 600, 400, 0), box(650, 250, 850, 380, TOP, PLATFORM)};
    Step s = step(405, 399, TOP - 20, TOP - 20);
    s.oldX = 560;
    s.x = 570;
    CHECK(on(r, s) == Gap::None);
}

TEST(past_its_corner) {
    // Floor before and beside the block, no region at the corner between them.
    const Region r[] = {box(0, 0, 400, 400, 0), box(100, 500, 300, 700, TOP, PLATFORM), box(400, 500, 600, 900, 0)};
    Step s = {398, 406, 399, 401, TOP - 40, TOP - 45, RADIUS, HEIGHT, FRAME, false, 0, 0};
    CHECK(on(r, s) == Gap::Air);  // the floors' corner is 141 from the block's
    s = {355, 440, 350, 437, TOP - 45, TOP - 40, RADIUS, HEIGHT, FRAME, false, 0, 0};
    CHECK(on(r, s) == Gap::Beside);
    CHECK_EQ(s.region, 2);  // on, not back
    CHECK(s.x >= 355);
}

TEST(a_higher_platform_behind_it) {
    const Region r[] = {box(0, 0, 600, 400, 0), box(100, 500, 300, 700, TOP, PLATFORM), box(100, 495, 300, 700, -400, PLATFORM)};
    Step s = step(410, 400, TOP - 20, TOP - 40);
    CHECK(on(r, s) == Gap::Air);
    s = step(470, 460, TOP + 5, TOP - 10);
    CHECK(on(r, s) == Gap::Stand);
    CHECK_EQ(s.region, 1);
}

TEST(two_platforms_passed_in_one_frame) {
    const Region r[] = {box(0, 0, 600, 400, 0), box(100, 500, 300, 700, TOP - 5, PLATFORM), box(100, 500, 300, 700, TOP, PLATFORM)};
    Step s = step(470, 460, TOP + 5, TOP - 10);
    CHECK(on(r, s) == Gap::Stand);
    CHECK_EQ(s.region, 1);
}

TEST(a_lower_storey_is_not_beside_it) {
    // On foot in the gap: out to the floor of this storey, not the near one below.
    const Region r[] = {box(0, 0, 600, 400, 0), box(100, 500, 300, 700, TOP, PLATFORM), box(0, 435, 600, 480, 300)};
    Step s = step(430, 430, 1, 0, true, 0);
    CHECK(on(r, s) == Gap::Beside);
    CHECK_EQ(s.region, 0);
    // Nor is a platform on it a way down.
    const Region b[] = {box(0, 0, 600, 400, 0), box(100, 500, 300, 700, 90, PLATFORM)};
    s = step(460, 460, 1, 0, true, 0);
    CHECK(on(b, s) == Gap::Beside);
    CHECK_EQ(s.region, 0);
}

TEST(the_storey_below_runs_on_under_the_gap) {
    const Region r[] = {box(0, 0, 600, 400, 0), box(100, 500, 300, 700, TOP, PLATFORM), box(-900, -900, 900, 1800, 300),
                        box(0, 800, 600, 900, 0)};
    // Off the block to the floor behind it, not down.
    Step s = step(755, 745, TOP + 1, TOP, true, 1);
    CHECK(on(r, s) == Gap::Beside);
    CHECK_EQ(s.region, 3);
    // Too short a jump: back to this storey's floor.
    s = step(440, 430, TOP + 30, TOP + 20);
    CHECK(on(r, s) == Gap::Beside);
    CHECK_EQ(s.region, 0);
    // Nothing of this storey beside it: down.
    const Region b[] = {box(100, 500, 300, 700, TOP, PLATFORM), box(-900, -900, 900, 1800, 300)};
    s = step(755, 745, TOP + 1, TOP, true, 0);
    CHECK(on(b, s) == Gap::Beside);
    CHECK_EQ(s.region, 1);
    CHECK_EQ(s.z, 755);
}

TEST(off_a_tall_platform_to_its_own_floor) {
    // Higher than the player, so both floors are far down: not to the lower one,
    // which is right under the gap.
    const Region r[] = {box(100, 500, 300, 700, -200, PLATFORM), box(-900, -900, 900, 1800, 300), box(0, 800, 290, 900, 0),
                        box(150, 800, 600, 900, 0)};
    Step s = step(755, 745, -199, -200, true, 0);
    CHECK(on(r, s) == Gap::Beside);
    CHECK_EQ(s.region, 2);
    CHECK_EQ(s.floorY, 0);
}

TEST(a_floor_over_its_head_is_no_way_out) {
    const Region r[] = {box(0, 0, 600, 400, 0), box(100, 500, 300, 700, TOP, PLATFORM), box(0, 435, 90, 480, -200)};
    Step s = step(430, 430, 1, 0, false, 0);
    s.x = s.oldX = 80;
    CHECK(on(r, s) == Gap::Beside);
    CHECK_EQ(s.region, 0);
}

TEST(a_walkoff_edge_leads_down_with_a_platform_far_away) {
    // A balcony over the yard, a block at the other end of it.
    const Region r[] = {box(0, 0, 600, 400, -300, 0, 4), box(0, 480, 9000, 900, 0), box(8000, 500, 8200, 700, TOP, PLATFORM)};
    Step s = step(410, 398, -299, -300, true, 0);
    CHECK(on(r, s) == Gap::None);
    s = step(422, 410, -299, -300, false, 0);
    CHECK(on(r, s) == Gap::None);
    CHECK_EQ(s.z, 422);
    // The same past its closed side.
    s = step(300, 300, -299, -300, false, 0);
    s.x = 620;
    s.oldX = 610;
    CHECK(on(r, s) == Gap::Beside);
}

TEST(over_a_floor_from_high_up_it_moves_freely) {
    // In a region, but too far above it for the engine to say so.
    Step s = step(870, 858, -400, -400, false, 1);
    CHECK(at(s) == Gap::Beside);
    CHECK_EQ(s.region, 2);
    CHECK_EQ(s.z, 870);
}

TEST(a_platform_against_a_wall) {
    // The bake says there is no way off its back.
    const Region r[] = {box(0, 0, 600, 400, 0), box(100, 500, 300, 700, TOP, PLATFORM, 15 - 4)};
    Step s = step(712, 698, TOP + 1, TOP, true, 1);
    CHECK(on(r, s) == Gap::Stand);
    CHECK_EQ(s.z, 700);
    CHECK_EQ(s.x, 200);
    s = step(712, 698, TOP - 60, TOP - 50, false, 1);
    CHECK(on(r, s) == Gap::Air);
    CHECK_EQ(s.z, 700);
    // Its side is open.
    s = step(600, 600, TOP + 1, TOP, true, 1);
    s.x = 320;
    CHECK(on(r, s) == Gap::Stand);
    CHECK_EQ(s.x, 320);
}

TEST(between_two_blocks_it_does_not_fit) {
    // 80 between the blocks, less than the player's 100.
    const Region r[] = {box(0, 0, 600, 400, 0), box(100, 500, 300, 700, TOP, PLATFORM), box(100, 880, 300, 900, TOP, PLATFORM)};
    Step s = step(752, 745, TOP + 1, TOP, true, 1);
    CHECK(on(r, s) == Gap::Beside);
    CHECK_EQ(s.region, 2);
    CHECK_EQ(s.floorY, TOP);
    s.oldZ = 700;
    s.z = 712;
    s.region = 1;
    CHECK(on(r, s) == Gap::Stand);
}

TEST(a_platform_of_two_regions) {
    // Edges between them are no walk-offs, and no walls either.
    const Region r[] = {box(0, 0, 600, 400, 0), box(100, 500, 200, 700, TOP, PLATFORM, 15 - 2), box(200, 500, 300, 700, TOP, PLATFORM, 15 - 8)};
    Step s = step(712, 698, TOP + 1, TOP, true, 1);
    s.oldX = 196;
    s.x = 204;
    CHECK(on(r, s) == Gap::Stand);
    CHECK_EQ(s.z, 712);
    s.x = 200;
    CHECK(on(r, s) == Gap::Stand);
    CHECK_EQ(s.z, 712);
}

TEST(slides_by_the_frame) {
    for (int dt = 1; dt <= 4; dt *= 2) {
        Step s = step(700, 700, 1, 0, true, 0);
        s.x = s.oldX = 200;
        s.z = s.oldZ = 480;
        s.dt12 = FRAME / dt;
        CHECK(at(s) == Gap::Beside);
        CHECK(480 - s.z >= 25 / dt && 480 - s.z <= 25 / dt + 1);
    }
}

TEST(jumping_into_its_side_goes_nowhere) {
    // From inside the floor's region, its edge.
    Step s = step(415, 400, -30, -20);
    CHECK(at(s) == Gap::None);
    // From the gap: back, but along the side it keeps its way.
    s = step(415, 410, -30, -20);
    s.x = 210;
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
    s.x = 610;
    s.oldX = 598;
    CHECK(at(s) == Gap::None);
    s = step(410, 398, TOP - 20, TOP - 40);
    s.region = 0xFFFF;
    CHECK(at(s) == Gap::None);
    s.region = 0;
    s.radius = 0;
    CHECK(at(s) == Gap::None);
}

TEST(over_a_pit) {
    // Off the side of the block with no floor in reach: down, not on its height.
    const Region r[] = {box(0, 0, 600, 300, 0), box(100, 500, 300, 700, TOP, PLATFORM)};
    Step s = step(600, 600, TOP + 1, TOP, true, 1);
    s.x = 360;
    s.oldX = 345;
    CHECK(on(r, s) == Gap::Fall);
}

int main() { return psxsplash::test::runAll(); }
