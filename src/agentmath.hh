#pragma once

#include <stdint.h>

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

}  // namespace agentmath
}  // namespace psxsplash
