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

}  // namespace agentmath
}  // namespace psxsplash
