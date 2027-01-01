#include "../math/gtemath.hh"
#include "interactmath.hh"
#include "internal.hh"

#include <psyqo/atan2.hh>
#include <psyqo/soft-math.hh>

using namespace psyqo::trig_literals;
using namespace psyqo::fixed_point_literals;
using namespace psxsplash;

static psyqo::Angle s_fastAtan2(int32_t sinVal, int32_t cosVal) {
    psyqo::Angle result;
    if (cosVal == 0 && sinVal == 0) {
        result.value = 0;
        return result;
    }

    int32_t absS = sinVal < 0 ? -sinVal : sinVal;
    int32_t absC = cosVal < 0 ? -cosVal : cosVal;
    int32_t minV = absS < absC ? absS : absC;
    int32_t maxV = absS > absC ? absS : absC;
    int32_t angle = (minV * 256) / maxV;

    if (absS > absC) angle = 512 - angle;
    if (cosVal < 0) angle = 1024 - angle;
    if (sinVal < 0) angle = -angle;

    result.value = angle;
    return result;
}

void psxsplash::SceneManager::initializeAgentStates(const SplashpackSceneSetup& sceneSetup) {
    freeAgentStates();
    m_agentStates.resize(getActorCount(), nullptr);
    m_defaultAgentMoveSpeed16 = sceneSetup.moveSpeed16;
    m_defaultAgentStopDistance.value = 64;

    if (auto* playerAgent = ensureAgent(PLAYER_ACTOR_ID)) {
        playerAgent->flags = AGENT_FLAG_REGISTERED | AGENT_FLAG_ENABLED;
        playerAgent->moveSpeed16 = sceneSetup.moveSpeed16;
    }

    // Walk through agents and their trailing waypoints together
    const int32_t* waypointCursor = sceneSetup.agentWaypointData;

    for (auto* cfg : sceneSetup.agents) {
        if (!cfg) continue;
        uint16_t actorId = static_cast<uint16_t>(cfg->gameObjectIndex + 1);
        if (actorId >= m_agentStates.size()) {
            // Still advance waypoint cursor even if agent is out of range
            if (waypointCursor) waypointCursor += cfg->waypointCount * 3;
            continue;
        }

        auto& agent = *ensureAgent(actorId);
        agent.flags |= AGENT_FLAG_REGISTERED;
        if (cfg->flags & 0x01) agent.flags |= AGENT_FLAG_ENABLED;
        if (cfg->flags & 0x02) agent.flags |= AGENT_FLAG_HAS_VISION;
        if (cfg->flags & 0x04) agent.flags |= AGENT_FLAG_HAS_HEARING;
        if (cfg->flags & 0x08) agent.flags |= AGENT_FLAG_HAS_PATROL;

        agent.moveSpeed16        = movemath::speed16(cfg->moveSpeed, cfg->moveSpeed16);
        if (agent.moveSpeed16 == 0) agent.moveSpeed16 = m_defaultAgentMoveSpeed16;
        agent.stopDistance.value = cfg->stopDistance != 0 ? cfg->stopDistance : m_defaultAgentStopDistance.value;
        agent.visionRange.value  = cfg->visionRange;
        agent.visionCosAngle     = cfg->visionCosAngle;
        agent.hearingRange.value = cfg->hearingRange;
        agent.alertTimeoutFrames = cfg->alertTimeout;
        agent.visionRegionDepth  = cfg->visionRegionDepth;

        for (int s = 0; s < AGENT_STATE_COUNT; ++s)
            agent.stateAnimClip[s] = cfg->stateAnimClip[s];

        // Copy patrol waypoints from splashpack data
        agent.waypointCount = cfg->waypointCount < 8 ? cfg->waypointCount : 8;
        if (waypointCursor) {
            for (uint8_t w = 0; w < agent.waypointCount; ++w) {
                agent.waypoints[w].x.value = waypointCursor[w * 3 + 0];
                agent.waypoints[w].y.value = waypointCursor[w * 3 + 1];
                agent.waypoints[w].z.value = waypointCursor[w * 3 + 2];
            }
            waypointCursor += cfg->waypointCount * 3;
        }
    }
}

void psxsplash::SceneManager::tickAgents() {
    if (!m_navRegions.isLoaded() || m_agentStates.empty()) return;

    for (uint16_t actorId = 0; actorId < m_agentStates.size(); ++actorId) {
        auto* agentPtr = m_agentStates[actorId];
        if (!agentPtr) continue;
        auto& agent = *agentPtr;
        if ((agent.flags & (AGENT_FLAG_REGISTERED | AGENT_FLAG_ENABLED)) !=
            (AGENT_FLAG_REGISTERED | AGENT_FLAG_ENABLED)) {
            continue;
        }
        if (!isValidActor(actorId)) continue;
        // Don't run agent AI on the player while any controller drives it.
        if (actorId == PLAYER_ACTOR_ID && playerDrivenByController()) continue;

        // Tick state timer
        if (agent.stateTimer < 0xFFFF) ++agent.stateTimer;

        // Vision + hearing checks (throttled)
        tickAgentVisionHearing(actorId, agent);

        // State machine: may update movement target or flags
        tickAgentStateMachine(actorId, agent);

        // ----- Movement update (only when MOVING flag set) -----
        if ((agent.flags & AGENT_FLAG_MOVING) == 0) continue;

        if (agent.flags & AGENT_FLAG_TARGET_ACTOR) {
            if (!isValidActor(agent.targetActorId) || !getActorPosition(agent.targetActorId, agent.targetPosition)) {
                stopActor(actorId);
                continue;
            }
            if (agent.repathCounter == 0) {
                if (!rebuildAgentPath(actorId, agent)) {
                    stopActor(actorId);
                    continue;
                }
                agent.repathCounter = AGENT_REPATH_INTERVAL;
            } else {
                --agent.repathCounter;
            }
        } else if (agent.path.stepCount <= 0 && !rebuildAgentPath(actorId, agent)) {
            stopActor(actorId);
            continue;
        }

        psyqo::Vec3 actorPosition;
        psyqo::Vec3 waypoint;
        if (!getActorPosition(actorId, actorPosition) || !getAgentWaypoint(actorId, agent, waypoint)) {
            stopActor(actorId);
            continue;
        }

        int32_t dx = waypoint.x.value - actorPosition.x.value;
        int32_t dz = waypoint.z.value - actorPosition.z.value;
        int32_t adx = dx < 0 ? -dx : dx;
        int32_t adz = dz < 0 ? -dz : dz;
        int32_t distance = adx > adz ? adx : adz;
        int32_t stopDistance = agent.stopDistance.value;

        if (agent.flags & AGENT_FLAG_TARGET_ACTOR) {
            agentmath::trackSeparation(
                agent.targetArrived,
                agentmath::xzDistance(agent.targetPosition.x.value - actorPosition.x.value,
                                      agent.targetPosition.z.value - actorPosition.z.value),
                stopDistance);
        }

        if (distance <= stopDistance) {
            if (agent.currentPathIndex > 0 && agent.currentPathIndex < agent.path.stepCount - 1) {
                ++agent.currentPathIndex;
            } else if (agent.flags & AGENT_FLAG_TARGET_ACTOR) {
                // Parked at the actor it follows: it keeps following, and
                // onTargetReached fires once per arrival (agentmath.hh).
                if (agent.currentState != AGENT_STATE_FLEE && agentmath::arrive(agent.targetArrived)) {
                    GameObject* go = getActorGameObject(actorId);
                    if (go) L.OnAgentTargetReached(go);
                }
            } else {
                // Reached final position
                if (agent.currentState == AGENT_STATE_PATROL) {
                    // Advance patrol
                    uint8_t prevWp = agent.waypointIndex;
                    agent.waypointIndex = static_cast<uint8_t>((agent.waypointIndex + 1) % agent.waypointCount);
                    GameObject* go = getActorGameObject(actorId);
                    if (go) L.OnAgentPatrolPoint(go, prevWp);
                    // Start moving to next waypoint
                    if (agent.waypointCount > 0) {
                        agent.targetPosition = agent.waypoints[agent.waypointIndex];
                        agent.path.stepCount = 0;
                        agent.currentPathIndex = 0;
                        agent.repathCounter = 0;
                    }
                } else if (agent.currentState != AGENT_STATE_FLEE) {
                    // Every position goal but a patrol point (onPatrolPoint):
                    // Agent.MoveTo in any state, Seek, Wander and Investigate.
                    // Stop first so a callback that sets a new goal keeps it.
                    stopActor(actorId);
                    GameObject* go = getActorGameObject(actorId);
                    if (go) L.OnAgentTargetReached(go);
                } else {
                    stopActor(actorId);
                }
            }
            continue;
        }

        // FLEE: invert movement direction
        if (agent.currentState == AGENT_STATE_FLEE) {
            dx = -dx;
            dz = -dz;
        }

        int32_t moveX;
        int32_t moveZ;
        agentmath::step(dx, dz, agent.moveSpeed16, m_dt12, agent.carryX, agent.carryZ, moveX, moveZ);

        int32_t newX = actorPosition.x.value + moveX;
        int32_t newZ = actorPosition.z.value + moveZ;
        int32_t newY = actorPosition.y.value;

        uint16_t currentRegion = getActorNavRegion(actorId);
        uint16_t nextRegion = m_navRegions.findRegionClosest(newX, actorPosition.y.value, newZ);
        if (nextRegion == NAV_NO_REGION) {
            if (currentRegion != NAV_NO_REGION) {
                m_navRegions.clampToRegion(newX, newZ, currentRegion);
                nextRegion = currentRegion;
            }
        }

        if (nextRegion != NAV_NO_REGION) {
            int32_t floorY = m_navRegions.getFloorY(newX, newZ, nextRegion);
            newY = (actorId == PLAYER_ACTOR_ID) ? (floorY - m_playerHeight.raw()) : floorY;
        }

        psyqo::Vec3 newPosition;
        newPosition.x.value = newX;
        newPosition.y.value = newY;
        newPosition.z.value = newZ;
        setActorPosition(actorId, newPosition);

        psyqo::Vec3 newRotation;
        if (getActorRotation(actorId, newRotation)) {
            psyqo::Angle facing = s_fastAtan2(dx, dz);
            newRotation.y = static_cast<psyqo::FixedPoint<12>>(facing);
            setActorRotation(actorId, newRotation);
        }

        if (actorId == PLAYER_ACTOR_ID) {
            jumpmath::stop(m_vertical);
            m_isGrounded = true;
        }
    }
}

// ============================================================================
// AGENT STATE MACHINE
// ============================================================================

#if PSXSPLASH_FEATURE_SKIN
static int findSkinAnimByObjectIndex(const psxsplash::SkinAnimSet* sets, int count, uint16_t goIndex) {
    for (int i = 0; i < count; i++) {
        if (sets[i].gameObjectIndex == goIndex) return i;
    }
    return -1;
}
#endif

void psxsplash::SceneManager::walkToLastKnown(AgentRuntimeState& agent) {
    if (!agent.lastKnownValid) return;
    agent.targetPosition = agent.lastKnownPos;
    agent.flags &= ~AGENT_FLAG_TARGET_ACTOR;
    agent.flags |= AGENT_FLAG_MOVING;
    agent.path.stepCount = 0;
    agent.repathCounter  = 0;
}

void psxsplash::SceneManager::setActorAgentState(uint16_t actorId, AgentState newState) {
    auto* agentPtr = ensureAgent(actorId);
    if (!agentPtr) return;
    auto& agent = *agentPtr;
    AgentState oldState = agent.currentState;
    if (oldState == newState) return;

    GameObject* go = getActorGameObject(actorId);

    // Fire exit on old state
    if (go) L.OnAgentStateExit(go, static_cast<int>(oldState));

    agent.previousState = oldState;
    agent.currentState  = newState;
    agent.stateTimer    = 0;
    if (newState == AGENT_STATE_INVESTIGATE) walkToLastKnown(agent);

    // Apply animation for new state
    applyAgentStateAnimation(actorId, agent, newState);

    // Fire enter on new state
    if (go) L.OnAgentStateEnter(go, static_cast<int>(newState), static_cast<int>(oldState));
}

void psxsplash::SceneManager::applyAgentStateAnimation(uint16_t actorId, AgentRuntimeState& agent, AgentState newState) {
#if !PSXSPLASH_FEATURE_SKIN
    (void)actorId; (void)agent; (void)newState;
#else
    if (actorId == PLAYER_ACTOR_ID || actorId == 0xFFFF) return;
    uint8_t clipIndex = agent.stateAnimClip[static_cast<int>(newState)];
    if (clipIndex == 0xFF) return;
    uint16_t goIndex = static_cast<uint16_t>(actorId - 1);
    int si = findSkinAnimByObjectIndex(m_skinAnimSets, m_skinnedMeshCount, goIndex);
    if (si < 0) return;
    auto& state = m_skinAnimStates[si];
    auto& set   = m_skinAnimSets[si];
    if (clipIndex >= set.clipCount) return;
    state.currentClip   = clipIndex;
    state.currentFrame  = 0;
    state.subFrame      = 0;
    state.playing       = true;
    state.paused        = false;
    state.loop          = (set.clips[clipIndex].flags & 0x01) != 0;
#endif
}

bool psxsplash::SceneManager::canActorSeeActor(uint16_t observerActorId, uint16_t targetActorId) const {
    const auto* agPtr = findAgent(observerActorId);
    if (!agPtr) return false;
    const auto& ag = *agPtr;
    if ((ag.flags & AGENT_FLAG_HAS_VISION) == 0 || ag.visionRange.value == 0) return false;
    if (!isValidActor(targetActorId)) return false;

    psyqo::Vec3 observerPos, targetPos;
    if (!getActorPosition(observerActorId, observerPos)) return false;
    if (!getActorPosition(targetActorId, targetPos)) return false;

    int32_t dx = targetPos.x.value - observerPos.x.value;
    int32_t dz = targetPos.z.value - observerPos.z.value;
    int32_t adx = dx < 0 ? -dx : dx;
    int32_t adz = dz < 0 ? -dz : dz;
    int32_t dist = adx > adz ? adx : adz;  // Chebyshev

    if (dist > ag.visionRange.value) return false;

    // FOV check. visionCosAngle is the fp12 cosine of the half-FOV, as the
    // splashpack stores it; -4096 (180 degrees) sees all around. The target is in
    // view when cos(angle to target) >= visionCosAngle, i.e. when
    // dot(forward, d) >= visionCosAngle * |d|. Forward is (sin(yaw), cos(yaw)),
    // the same convention the agent's own facing is written with.
    if (ag.visionCosAngle > -4096) {
        psyqo::Vec3 rotation;
        if (!getActorRotation(observerActorId, rotation)) return false;

        psyqo::Angle facing = static_cast<psyqo::Angle>(rotation.y);
        int32_t fx = s_interactTrig.sin(facing).raw();
        int32_t fz = s_interactTrig.cos(facing).raw();
        // dist <= visionRange (uint16), so dx and dz fit in 17 bits and neither
        // product below can overflow.
        int32_t dot = fx * dx + fz * dz;
        psyqo::FixedPoint<12> fdx, fdz;
        fdx.value = dx;
        fdz.value = dz;
        int32_t len = psyqo::SoftMath::squareRoot(fdx * fdx + fdz * fdz).raw();
        if (dot < ag.visionCosAngle * len) return false;
    }

    // Optional: nav region BFS depth check (0 = same/adjacent region only)
    if (ag.visionRegionDepth > 0 && m_navRegions.isLoaded()) {
        NavPath checkPath;
        if (findActorPathToPosition(observerActorId, targetPos, checkPath)) {
            // stepCount == 1 means same region, 2 means one hop, etc.
            if (checkPath.stepCount > static_cast<int>(ag.visionRegionDepth) + 1) return false;
        }
    }

    return true;
}

bool psxsplash::SceneManager::canActorHearActor(uint16_t observerActorId, uint16_t targetActorId) const {
    const auto* agPtr = findAgent(observerActorId);
    if (!agPtr) return false;
    const auto& ag = *agPtr;
    if ((ag.flags & AGENT_FLAG_HAS_HEARING) == 0 || ag.hearingRange.value == 0) return false;
    if (!isValidActor(targetActorId)) return false;

    psyqo::Vec3 observerPos, targetPos;
    if (!getActorPosition(observerActorId, observerPos)) return false;
    if (!getActorPosition(targetActorId, targetPos)) return false;

    int32_t dx = targetPos.x.value - observerPos.x.value;
    int32_t dz = targetPos.z.value - observerPos.z.value;
    int32_t adx = dx < 0 ? -dx : dx;
    int32_t adz = dz < 0 ? -dz : dz;
    int32_t dist = adx > adz ? adx : adz;

    return dist <= ag.hearingRange.value;
}

void psxsplash::SceneManager::tickAgentVisionHearing(uint16_t actorId, AgentRuntimeState& agent) {
    if ((agent.flags & (AGENT_FLAG_HAS_VISION | AGENT_FLAG_HAS_HEARING)) == 0) return;

    // Throttle: check every 4th frame
    if (agent.visionCheckCounter > 0) {
        --agent.visionCheckCounter;
        return;
    }
    constexpr int kFramesPerCheck = 4;
    agent.visionCheckCounter = kFramesPerCheck - 1;

    // Determine which actor to sense (designated target, or player as default)
    uint16_t senseTarget = (agent.targetActorId != 0xFFFF && isValidActor(agent.targetActorId))
                           ? agent.targetActorId
                           : PLAYER_ACTOR_ID;

    // What it knew was about the target before.
    if (agent.sensedActorId != senseTarget) {
        agent.sensedActorId = senseTarget;
        agent.flags &= ~AGENT_FLAG_TARGET_SEEN;
        agent.alertCountdown = 0;
        agent.seenFired = false;
        agent.lastKnownValid = false;
    }

    bool canSee  = (agent.flags & AGENT_FLAG_HAS_VISION)  ? canActorSeeActor(actorId, senseTarget)  : false;
    bool canHear = (agent.flags & AGENT_FLAG_HAS_HEARING) ? canActorHearActor(actorId, senseTarget) : false;
    bool sensed  = canSee || canHear;

    bool wasSeen = (agent.flags & AGENT_FLAG_TARGET_SEEN) != 0;

    if (sensed) {
        // Record last known position
        psyqo::Vec3 targetPos;
        if (getActorPosition(senseTarget, targetPos)) {
            agent.lastKnownPos = targetPos;
            agent.lastKnownValid = true;
        }

        // Reset alert countdown
        agent.alertCountdown = agent.alertTimeoutFrames;

        agent.flags |= AGENT_FLAG_TARGET_SEEN;
        // Also when it was heard first and comes into sight later.
        if (canSee && !agent.seenFired) {
            agent.seenFired = true;
            GameObject* go = getActorGameObject(actorId);
            if (go) {
                GameObject* targetGo = (senseTarget == PLAYER_ACTOR_ID) ? nullptr : getActorGameObject(senseTarget);
                L.OnAgentTargetSeen(go, targetGo);
            }
        }
    } else {
        // The countdown runs from the check that sensed it last.
        agent.alertCountdown = agent.alertCountdown > kFramesPerCheck ? agent.alertCountdown - kFramesPerCheck : 0;
        if (agent.alertCountdown == 0 && wasSeen) {
            agent.flags &= ~AGENT_FLAG_TARGET_SEEN;
            agent.seenFired = false;
            GameObject* go = getActorGameObject(actorId);
            if (go) {
                GameObject* targetGo = (senseTarget == PLAYER_ACTOR_ID) ? nullptr : getActorGameObject(senseTarget);
                L.OnAgentTargetLost(go, targetGo);
            }
        }
    }
}

void psxsplash::SceneManager::tickAgentStateMachine(uint16_t actorId, AgentRuntimeState& agent) {
    switch (agent.currentState) {
        case AGENT_STATE_IDLE:
            // If patrol is enabled and waypoints are available, transition to patrol
            if ((agent.flags & AGENT_FLAG_HAS_PATROL) && agent.waypointCount > 0) {
                setActorAgentState(actorId, AGENT_STATE_PATROL);
            }
            break;

        case AGENT_STATE_PATROL:
            // Ensure movement is active toward current waypoint
            if ((agent.flags & AGENT_FLAG_MOVING) == 0 && agent.waypointCount > 0) {
                agent.targetPosition = agent.waypoints[agent.waypointIndex];
                agent.flags &= ~AGENT_FLAG_TARGET_ACTOR;
                agent.flags |= AGENT_FLAG_MOVING;
                agent.path.stepCount = 0;
                agent.repathCounter  = 0;
            }
            break;

        case AGENT_STATE_SEEK:
            // Ensure we track targetActorId if set
            if (agent.targetActorId != 0xFFFF && (agent.flags & AGENT_FLAG_MOVING) == 0) {
                agent.flags |= AGENT_FLAG_MOVING | AGENT_FLAG_TARGET_ACTOR;
                agent.repathCounter = 0;
            }
            break;

        case AGENT_STATE_FLEE:
            // Flee: move away from target - set target to opposite direction every N frames
            if (agent.targetActorId != 0xFFFF) {
                agent.flags |= AGENT_FLAG_MOVING | AGENT_FLAG_TARGET_ACTOR;
                agent.repathCounter = 0;
            }
            break;

        case AGENT_STATE_INVESTIGATE:
            // It set off when it entered the state. Again only when it saw or
            // heard its target somewhere else since.
            if ((agent.flags & AGENT_FLAG_MOVING) == 0 &&
                (agent.targetPosition.x != agent.lastKnownPos.x || agent.targetPosition.z != agent.lastKnownPos.z)) {
                walkToLastKnown(agent);
            }
            break;

        case AGENT_STATE_WANDER: {
            // Pick a random reachable region center every ~60 frames if not moving
            if (agent.stateTimer % 60 == 0 || (agent.flags & AGENT_FLAG_MOVING) == 0) {
                uint16_t agentRegion = getActorNavRegion(actorId);
                if (agentRegion != NAV_NO_REGION) {
                    // Wander to a random portal neighbor
                    psyqo::Vec3 wanderTarget;
                    if (getNavRegionCenter(agentRegion, wanderTarget)) {
                        // Offset by random small distance
                        wanderTarget.x.value += static_cast<int32_t>(m_random.rand() % 4096) - 2048;
                        wanderTarget.z.value += static_cast<int32_t>(m_random.rand() % 4096) - 2048;
                        agent.targetPosition = wanderTarget;
                        agent.flags &= ~AGENT_FLAG_TARGET_ACTOR;
                        agent.flags |= AGENT_FLAG_MOVING;
                        agent.path.stepCount = 0;
                        agent.repathCounter  = 0;
                    }
                }
            }
            break;
        }

        case AGENT_STATE_ATTACK:
        case AGENT_STATE_CUSTOM:
        default:
            // All Lua-driven; C++ does nothing automatic.
            break;
    }
}
