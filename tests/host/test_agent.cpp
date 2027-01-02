// Host tests for an agent's walk and for onTargetReached on a followed actor
// (src/world/agentmath.hh), compiled natively.
//
// follow() runs the agent tick's follow step on one axis: track the separation,
// park and arrive within the stop distance, else step toward the actor. An agent
// that catches an actor must fire once, however long it then shadows it, and again
// only after the actor got away and was caught again.

#include <math.h>
#include <stdint.h>
#include <string.h>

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

// ---- firstCorner: the shortest way through the gates of a route ----

namespace {

struct Edge {
    int32_t fromX, fromZ, ax, az, bx, bz;
};

double length(double dx, double dz) { return sqrt(dx * dx + dz * dz); }

// Walks from corner to corner as the engine does: one it stands on is behind it.
double walk(const Edge* edges, int count, int32_t x, int32_t z, int32_t targetX, int32_t targetZ, int& corners) {
    auto gate = [&](int i) {
        const Edge& e = edges[i];
        return gateFrom(e.fromX, e.fromZ, e.ax, e.az, e.bx, e.bz);
    };
    double way = 0;
    corners = 0;
    for (int first = 0; corners <= count;) {
        int32_t toX = targetX, toZ = targetZ;
        const int at = firstCorner(x, z, first, count, gate, toX, toZ);
        way += length(toX - x, toZ - z);
        x = toX, z = toZ;
        if (at == count) return way;
        corners += 1;
        first = at + 1;
    }
    return 1e30;
}

// The same by trying: 129 points on each gate, the shortest way to each from those on the gate before.
double tried(const Edge* edges, int count, int32_t x, int32_t z, int32_t targetX, int32_t targetZ) {
    constexpr int kPoints = 129;
    double px[kPoints] = {double(x)}, pz[kPoints] = {double(z)}, best[kPoints] = {0};
    int had = 1;
    for (int i = 0; i < count; i++) {
        const Edge& e = edges[i];
        const Gate g = gateFrom(e.fromX, e.fromZ, e.ax, e.az, e.bx, e.bz);
        double nx[kPoints], nz[kPoints], nb[kPoints];
        for (int k = 0; k < kPoints; k++) {
            const double t = double(k) / (kPoints - 1);
            nx[k] = g.leftX + (g.rightX - g.leftX) * t, nz[k] = g.leftZ + (g.rightZ - g.leftZ) * t, nb[k] = 1e30;
            for (int j = 0; j < had; j++) nb[k] = fmin(nb[k], best[j] + length(nx[k] - px[j], nz[k] - pz[j]));
        }
        memcpy(px, nx, sizeof px), memcpy(pz, nz, sizeof pz), memcpy(best, nb, sizeof best);
        had = kPoints;
    }
    double out = 1e30;
    for (int j = 0; j < had; j++) out = fmin(out, best[j] + length(targetX - px[j], targetZ - pz[j]));
    return out;
}

}  // namespace

TEST(StraightWayHasNoCorner) {
    // Rooms 4096 wide in a row, doors over their whole side: centres would be a detour for a way along a wall.
    Edge edges[4];
    for (int i = 0; i < 4; i++) edges[i] = {i * 4096 + 2048, 2048, (i + 1) * 4096, 0, (i + 1) * 4096, 4096};
    int corners;
    CHECK(walk(edges, 4, 100, 400, 20000, 400, corners) == 19900);
    CHECK_EQ(corners, 0);
}

TEST(WayAroundACorner) {
    // An L: right, then up. Both gates end on the inner corner, a sixteenth in, and the way takes both.
    const Edge edges[2] = {{2048, 2048, 4096, 0, 4096, 4096}, {6144, 2048, 8192, 4096, 4096, 4096}};
    int32_t toX = 4500, toZ = 20000;
    auto gate = [&](int i) { return gateFrom(edges[i].fromX, edges[i].fromZ, edges[i].ax, edges[i].az, edges[i].bx, edges[i].bz); };
    CHECK_EQ(firstCorner(200, 2048, 0, 2, gate, toX, toZ), 0);
    CHECK_EQ(toX, 4096);
    CHECK_EQ(toZ, 4096 - 256);
    toX = 4500, toZ = 20000;
    CHECK_EQ(firstCorner(4096, 4096 - 256, 1, 2, gate, toX, toZ), 1);
    CHECK_EQ(toX, 4096 + 256);
    CHECK_EQ(toZ, 4096);
    toX = 4500, toZ = 20000;
    CHECK_EQ(firstCorner(4096 + 256, 4096, 2, 2, gate, toX, toZ), 2);
    CHECK_EQ(toX, 4500);
    CHECK_EQ(toZ, 20000);
}

TEST(ShortestWayThroughWindingCorridors) {
    uint32_t seed = 1;
    auto random = [&](int n) {
        seed = seed * 1103515245 + 12345;
        return int((seed >> 8) % uint32_t(n));
    };
    for (int run = 0; run < 2000; run++) {
        const int count = 1 + random(12);
        Edge edges[12];
        double x = 0, z = 0, way = random(628) / 100.0;
        const int32_t startX = random(400) - 200, startZ = random(400) - 200;
        double lastX = 0, lastZ = 0;
        for (int i = 0; i < count; i++) {
            way += (random(200) - 100) / 90.0;
            const double reach = 3000 + random(4000), half = 300 + random(1200);
            x += cos(way) * reach, z += sin(way) * reach;
            const int32_t ax = int32_t(x - sin(way) * half), az = int32_t(z + cos(way) * half);
            const int32_t bx = int32_t(x + sin(way) * half), bz = int32_t(z - cos(way) * half);
            // Which end is which is up to the exporter.
            edges[i] = random(2) ? Edge{int32_t(lastX), int32_t(lastZ), ax, az, bx, bz}
                                 : Edge{int32_t(lastX), int32_t(lastZ), bx, bz, ax, az};
            lastX = x, lastZ = z;
        }
        const int32_t targetX = int32_t(x + cos(way) * 2000), targetZ = int32_t(z + sin(way) * 2000);
        int corners;
        const double walked = walk(edges, count, startX, startZ, targetX, targetZ, corners);
        const double shortest = tried(edges, count, startX, startZ, targetX, targetZ);
        CHECK(walked <= shortest * 1.0005 + 4 && walked >= shortest * 0.995 - 4);
    }
}

int main() { return psxsplash::test::runAll(); }
