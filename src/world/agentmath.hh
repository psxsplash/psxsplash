#pragma once

#include <stdint.h>

#include "movemath.hh"

// Agent arrival bookkeeping free of psyqo, so that tests/host/test_agent.cpp can
// compile this exact code natively. Distances are 20.12 world units, measured in
// XZ as the larger of |dx| and |dz|, the same metric the agent tick steps by.

namespace psxsplash {
namespace agentmath {

inline int32_t xzDistance(int32_t dx, int32_t dz) {
    int32_t adx = dx < 0 ? -dx : dx;
    int32_t adz = dz < 0 ? -dz : dz;
    return adx > adz ? adx : adz;
}

/// How far a followed actor has to get from the agent before the next arrival
/// counts again. The agent parks within stopDistance and closes the gap again
/// one step after the actor moves, so a re-arm at stopDistance itself would fire
/// onTargetReached every other tick behind an actor walking away.
inline int32_t rearmDistance(int32_t stopDistance) { return stopDistance * 2; }

/// Called every tick an agent follows an actor, with its distance to that actor.
/// Clears the arrival once the actor is past rearmDistance.
inline void trackSeparation(bool& arrived, int32_t distance, int32_t stopDistance) {
    if (distance > rearmDistance(stopDistance)) arrived = false;
}

/// Called on a tick the agent parks at the actor it follows. True on the first
/// such tick since the follow began or the actor last got away: that is the tick
/// onTargetReached fires.
inline bool arrive(bool& arrived) {
    if (arrived) return false;
    arrived = true;
    return true;
}

/// One tick of walking (dx, dz) toward a waypoint: `speed16` sixteenths of a raw
/// unit per 30 fps frame along the larger axis, the other in proportion. An agent's step is only
/// a few units long, so what is left below one unit is kept in the carries (in
/// 1/4096 unit) for the next tick: without them the speed depends on the frame
/// rate, and the smaller axis stands still until the end of the way.
inline void step(int32_t dx, int32_t dz, int32_t speed16, int32_t dt12, uint16_t& carryX, uint16_t& carryZ,
                 int32_t& moveX, int32_t& moveZ) {
    int32_t distance = xzDistance(dx, dz);
    int64_t reach = ((int64_t)speed16 * dt12) >> movemath::SPEED_SHIFT;
    if (((int64_t)distance << 12) <= reach) {
        moveX = dx;
        moveZ = dz;
        carryX = carryZ = 0;
        return;
    }
    while (distance >= 1 << 19) {  // keeps the shift below in 32 bits: the console has no 64-bit division
        distance >>= 1;
        dx /= 2;
        dz /= 2;
    }
    auto axis = [&](int32_t d, uint16_t& carry) {
        int64_t part = ((reach * ((d * 4096) / distance)) >> 12) + carry;
        carry = part & 4095;
        return static_cast<int32_t>(part >> 12);
    };
    moveX = axis(dx, carryX);
    moveZ = axis(dz, carryZ);
}

/// An edge the way goes through, seen from the region before it.
struct Gate {
    int32_t leftX, leftZ, rightX, rightZ;
};

/// The gate between `a` and `b`, looked at from a point of the region before it. Its ends come in by a
/// sixteenth, so that a way around a corner stays off the edge of the walkable area.
inline Gate gateFrom(int32_t fromX, int32_t fromZ, int32_t ax, int32_t az, int32_t bx, int32_t bz) {
    const int32_t inX = (bx - ax) / 16, inZ = (bz - az) / 16;
    ax += inX, az += inZ, bx -= inX, bz -= inZ;
    const int64_t turn = (int64_t)(ax - fromX) * (bz - fromZ) - (int64_t)(az - fromZ) * (bx - fromX);
    return turn > 0 ? Gate{bx, bz, ax, az} : Gate{ax, az, bx, bz};
}

/// Where to walk from (x, z) for the shortest way through gates [first, count) to (outX, outZ), which is
/// the target on entry: the first corner on it, or still the target when the way there is straight. Returns
/// the gate the corner belongs to, or `count`. `gate(i)` gives gate i. Only as many are asked for as it
/// takes to know.
template <typename GateAt>
int firstCorner(int32_t x, int32_t z, int first, int count, GateAt gate, int32_t& outX, int32_t& outZ) {
    // Positive when b is to the left of a, seen from (x, z).
    auto turn = [x, z](int32_t ax, int32_t az, int32_t bx, int32_t bz) {
        return (int64_t)(ax - x) * (bz - z) - (int64_t)(az - z) * (bx - x);
    };
    if (first >= count) return count;
    Gate open = gate(first);  // what can be seen through all gates so far
    int left = first, right = first;
    for (int i = first + 1; i <= count; i++) {
        const Gate g = i < count ? gate(i) : Gate{outX, outZ, outX, outZ};
        if (turn(open.rightX, open.rightZ, g.rightX, g.rightZ) >= 0) {
            if (turn(open.leftX, open.leftZ, g.rightX, g.rightZ) > 0) {
                outX = open.leftX, outZ = open.leftZ;
                return left;
            }
            open.rightX = g.rightX, open.rightZ = g.rightZ;
            right = i;
        }
        if (turn(open.leftX, open.leftZ, g.leftX, g.leftZ) <= 0) {
            if (turn(open.rightX, open.rightZ, g.leftX, g.leftZ) < 0 && right != i) {
                outX = open.rightX, outZ = open.rightZ;
                return right;
            }
            open.leftX = g.leftX, open.leftZ = g.leftZ;
            left = i;
        }
    }
    if (left == count) return count;
    // Behind the gate: back to it.
    outX = open.leftX, outZ = open.leftZ;
    return left;
}

}  // namespace agentmath
}  // namespace psxsplash
