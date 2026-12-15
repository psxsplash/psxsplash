// Host tests for onTargetReached on a followed actor (src/agentmath.hh), compiled natively.
//
// follow() runs the agent tick's follow step on one axis: track the separation,
// park and arrive within the stop distance, else step toward the actor. An agent
// that catches an actor must fire once, however long it then shadows it, and again
// only after the actor got away and was caught again.

#include <stdint.h>

#include "agentmath.hh"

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

int main() { return psxsplash::test::runAll(); }
