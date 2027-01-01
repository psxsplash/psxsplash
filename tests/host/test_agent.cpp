// Host tests for an agent's walk and for onTargetReached on a followed actor
// (src/world/agentmath.hh), compiled natively.
//
// follow() runs the agent tick's follow step on one axis: track the separation,
// park and arrive within the stop distance, else step toward the actor. An agent
// that catches an actor must fire once, however long it then shadows it, and again
// only after the actor got away and was caught again.

#include <stdint.h>

#include <initializer_list>

#include "world/agentmath.hh"

#include "testing.hh"

using namespace psxsplash;
using namespace psxsplash::agentmath;

namespace {

constexpr int32_t kStop = 64;  // the engine's default stop distance, raw 20.12
constexpr int32_t kStep = 24;                // agent move per tick

struct Follow {
    int32_t agent = 0;
    bool arrived = false;
    int fired = 0;
};

// One agent tick against an actor at x = target.
void tick(Follow& f, int32_t target) {
    int32_t d = xzDistance(target - f.agent, 0);
    trackSeparation(f.arrived, d, kStop);
    if (d <= kStop) {
        if (arrive(f.arrived)) f.fired++;
        return;
    }
    int32_t step = d < kStep ? d : kStep;
    f.agent += target > f.agent ? step : -step;
}

}  // namespace

TEST(FiresOnceOnCatchingAStillActor) {
    Follow f;
    for (int i = 0; i < 200; i++) tick(f, 1000);
    CHECK_EQ(f.fired, 1);
}

TEST(FiresOnceShadowingAnActorWalkingAway) {
    // The actor walks slower than the agent: the agent parks, falls one step
    // past the stop distance, closes again, for as long as the walk lasts.
    Follow f;
    int32_t target = 1000;
    for (int i = 0; i < 400; i++) {
        target += 10;
        tick(f, target);
    }
    CHECK_EQ(f.fired, 1);
}

TEST(FiresAgainAfterTheActorGetsAway) {
    Follow f;
    for (int i = 0; i < 200; i++) tick(f, 1000);
    CHECK_EQ(f.fired, 1);
    // The actor runs off past twice the stop distance; the next catch fires again.
    for (int i = 0; i < 200; i++) tick(f, 3000);
    CHECK_EQ(f.fired, 2);
}

TEST(StaysQuietInsideTheRearmBand) {
    Follow f;
    for (int i = 0; i < 200; i++) tick(f, 1000);
    // The actor hops out to exactly twice the stop distance, never past it.
    int32_t base = f.agent;
    for (int i = 0; i < 50; i++) {
        tick(f, base + rearmDistance(kStop));
        base = f.agent;
    }
    CHECK_EQ(f.fired, 1);
}

TEST(RearmBoundary) {
    bool arrived = true;
    trackSeparation(arrived, rearmDistance(kStop), kStop);
    CHECK(arrived);
    trackSeparation(arrived, rearmDistance(kStop) + 1, kStop);
    CHECK(!arrived);
    CHECK(arrive(arrived));
    CHECK(!arrive(arrived));
}

TEST(DistanceIsTheLargerAxis) {
    CHECK_EQ(xzDistance(-30, 20), 30);
    CHECK_EQ(xzDistance(5, -70), 70);
    CHECK_EQ(xzDistance(0, 0), 0);
}

namespace {

// Walks toward a far waypoint for one second at `fps`, starting at the origin.
void second(int fps, int32_t dx, int32_t dz, int32_t speed16, int32_t& x, int32_t& z) {
    uint16_t cx = 0, cz = 0;
    x = z = 0;
    for (int i = 0; i < fps; i++) {
        int32_t mx, mz;
        step(dx - x, dz - z, speed16, 30 * 4096 / fps, cx, cz, mx, mz);
        x += mx;
        z += mz;
    }
}

}  // namespace

TEST(SpeedDoesNotDependOnTheFrameRate) {
    // 2 raw units per 30 fps frame: 60 a second
    for (int fps : {20, 29, 30, 38, 47, 53, 60}) {
        for (int sign : {1, -1}) {
            int32_t x, z;
            second(fps, sign * 100000, 0, 2 * 16, x, z);
            CHECK(sign * x >= 59 && sign * x <= 60);
            CHECK_EQ(z, 0);
            // 1.0 m/s at GTE scaling 100 is 22 sixteenths: 41.25 units, a metre, a second,
            // and the carry floors, so backward it is 42
            second(fps, sign * 100000, 0, 22, x, z);
            CHECK(sign * x >= 40 && sign * x <= 42);
        }
    }
}

TEST(TheSmallerAxisMovesAllAlong) {
    int32_t x, z;
    second(60, 40000, -10000, 8 * 16, x, z);
    CHECK(x >= 239 && x <= 240);
    CHECK(z >= -61 && z <= -58);
}

TEST(FarWaypoint) {
    uint16_t cx = 0, cz = 0;
    int32_t mx, mz;
    step(-2000000000, 1000000000, 64 * 16, 4096, cx, cz, mx, mz);
    CHECK_EQ(mx, -64);
    CHECK(mz >= 31 && mz <= 32);
}

TEST(StepEndsOnTheWaypoint) {
    for (int32_t dx = -40; dx <= 40; dx++) {
        for (int32_t dz = -40; dz <= 40; dz++) {
            uint16_t cx = 0, cz = 0;
            int32_t x = 0, z = 0;
            int ticks = 0;
            while ((x != dx || z != dz) && ticks < 100) {
                int32_t mx, mz;
                step(dx - x, dz - z, 3 * 16, 2500, cx, cz, mx, mz);
                CHECK(xzDistance(dx - x - mx, dz - z - mz) <= xzDistance(dx - x, dz - z));
                x += mx;
                z += mz;
                ticks++;
            }
            CHECK(ticks <= xzDistance(dx, dz) * 4096 / 7500 + 2);
        }
    }
}

int main() { return psxsplash::test::runAll(); }
