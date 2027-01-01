#include "luaapi.hh"
#include "../scene/scenemanager.hh"
#include "helpers.hh"

namespace psxsplash {

void LuaAPI::RegisterAgent(psyqo::Lua& L) {
    // ========================================================================
    // AGENT API
    // ========================================================================
    L.newTable();

    static const Function kFunctions[] = {
        {"IsAgent", Agent_IsAgent},
        {"SetEnabled", Agent_SetEnabled},
        {"IsEnabled", Agent_IsEnabled},
        {"MoveTo", Agent_MoveTo},
        {"SetTarget", Agent_SetTarget},
        {"Stop", Agent_Stop},
        {"IsMoving", Agent_IsMoving},
        {"GetTarget", Agent_GetTarget},
        {"SetSpeed", Agent_SetSpeed},
        {"GetSpeed", Agent_GetSpeed},
        // State machine
        {"GetState", Agent_GetState},
        {"SetState", Agent_SetState},
        // Vision / hearing
        {"CanSee", Agent_CanSee},
        {"CanHear", Agent_CanHear},
        {"SetVisionRange", Agent_SetVisionRange},
        {"GetVisionRange", Agent_GetVisionRange},
        {"SetVisionAngle", Agent_SetVisionAngle},
        {"SetHearingRange", Agent_SetHearingRange},
        {"GetHearingRange", Agent_GetHearingRange},
        {"SetAlertTimeout", Agent_SetAlertTimeout},
        {"GetLastKnownPos", Agent_GetLastKnownPos},
        // Patrol waypoints
        {"AddWaypoint", Agent_AddWaypoint},
        {"ClearWaypoints", Agent_ClearWaypoints},
        {"SetPatrolEnabled", Agent_SetPatrolEnabled},
    };
    Add(L, kFunctions);

    // State numbers for GetState / SetState and the onStateEnter / onStateExit
    // arguments, from SceneManager::AgentState.
    {
        using SM = psxsplash::SceneManager;
        static const struct { const char* name; SM::AgentState state; } kStates[] = {
            {"IDLE", SM::AGENT_STATE_IDLE},     {"PATROL", SM::AGENT_STATE_PATROL},
            {"SEEK", SM::AGENT_STATE_SEEK},     {"FLEE", SM::AGENT_STATE_FLEE},
            {"ATTACK", SM::AGENT_STATE_ATTACK}, {"WANDER", SM::AGENT_STATE_WANDER},
            {"INVESTIGATE", SM::AGENT_STATE_INVESTIGATE}, {"CUSTOM", SM::AGENT_STATE_CUSTOM},
        };
        for (const auto& s : kStates) {
            L.pushNumber(static_cast<lua_Number>(s.state));
            L.setField(-2, s.name);
        }
    }
    L.setGlobal("Agent");
}

// ============================================================================
// AGENT API IMPLEMENTATION
// ============================================================================

int LuaAPI::Agent_IsAgent(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) {
        lua.push(false);
        return 1;
    }

    uint16_t actorId = ReadActorId(lua, 1);
    lua.push(s_sceneManager->isActorAgent(actorId));
    return 1;
}

int LuaAPI::Agent_SetEnabled(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1) || !lua.isBoolean(2)) return 0;

    uint16_t actorId = ReadActorId(lua, 1);
    s_sceneManager->setActorAgentEnabled(actorId, lua.toBoolean(2));
    return 0;
}

int LuaAPI::Agent_IsEnabled(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) {
        lua.push(false);
        return 1;
    }

    uint16_t actorId = ReadActorId(lua, 1);
    lua.push(s_sceneManager->isActorAgentEnabled(actorId));
    return 1;
}

int LuaAPI::Agent_MoveTo(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1) || lua.isNoneOrNil(2)) return 0;

    uint16_t actorId = ReadActorId(lua, 1);
    if (lua.isTable(2)) {
        uint16_t targetActorId = ReadActorId(lua, 2);
        if (targetActorId != 0xFFFF) {
            s_sceneManager->moveActorToActor(actorId, targetActorId);
            return 0;
        }

        psyqo::FixedPoint<12> x, y, z;
        ReadVec3(lua, 2, x, y, z);
        s_sceneManager->moveActorToPosition(actorId, psyqo::Vec3{x, y, z});
    }
    return 0;
}

int LuaAPI::Agent_SetTarget(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1) || !lua.isTable(2)) return 0;

    uint16_t actorId = ReadActorId(lua, 1);
    uint16_t targetActorId = ReadActorId(lua, 2);
    if (targetActorId != 0xFFFF) {
        s_sceneManager->moveActorToActor(actorId, targetActorId);
    }
    return 0;
}

int LuaAPI::Agent_Stop(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1)) return 0;

    s_sceneManager->stopActor(ReadActorId(lua, 1));
    return 0;
}

int LuaAPI::Agent_IsMoving(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) {
        lua.push(false);
        return 1;
    }

    lua.push(s_sceneManager->isActorMoving(ReadActorId(lua, 1)));
    return 1;
}

int LuaAPI::Agent_GetTarget(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) {
        lua.push();
        return 1;
    }

    uint16_t targetActor = 0xFFFF;
    if (!s_sceneManager->getActorTarget(ReadActorId(lua, 1), targetActor)) {
        lua.push();
        return 1;
    }

    PushActor(lua, targetActor);
    return 1;
}

int LuaAPI::Agent_SetSpeed(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1)) return 0;

    s_sceneManager->setActorMoveSpeed(ReadActorId(lua, 1), readFP(lua, 2));
    return 0;
}

int LuaAPI::Agent_GetSpeed(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) {
        lua.pushNumber(0);
        return 1;
    }

    psyqo::FixedPoint<12> speed = s_sceneManager->getActorMoveSpeed(ReadActorId(lua, 1));
    lua.pushNumber(static_cast<lua_Number>(speed.value) / kFixedScale);
    return 1;
}

// ============================================================================
// AGENT STATE MACHINE IMPLEMENTATIONS
// ============================================================================

int LuaAPI::Agent_GetState(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) { lua.pushNumber(0); return 1; }

    uint16_t actorId = ReadActorId(lua, 1);
    lua.pushNumber(static_cast<int>(s_sceneManager->getActorAgentState(actorId)));
    return 1;
}

int LuaAPI::Agent_SetState(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1)) return 0;

    uint16_t actorId = ReadActorId(lua, 1);
    int stateInt = static_cast<int>(lua.toNumber(2));
    if (stateInt < 0 || stateInt >= static_cast<int>(psxsplash::SceneManager::AGENT_STATE_COUNT)) return 0;
    s_sceneManager->setActorAgentState(actorId, static_cast<psxsplash::SceneManager::AgentState>(stateInt));
    return 0;
}

int LuaAPI::Agent_CanSee(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) { lua.push(false); return 1; }

    uint16_t observerId = ReadActorId(lua, 1);
    uint16_t targetId   = ReadActorId(lua, 2);
    lua.push(s_sceneManager->canActorSeeActor(observerId, targetId));
    return 1;
}

int LuaAPI::Agent_CanHear(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) { lua.push(false); return 1; }

    uint16_t observerId = ReadActorId(lua, 1);
    uint16_t targetId   = ReadActorId(lua, 2);
    lua.push(s_sceneManager->canActorHearActor(observerId, targetId));
    return 1;
}

int LuaAPI::Agent_SetVisionRange(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1)) return 0;

    uint16_t actorId = ReadActorId(lua, 1);
    s_sceneManager->setActorVisionRange(actorId, readFP(lua, 2));
    return 0;
}

int LuaAPI::Agent_GetVisionRange(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) { lua.pushNumber(0); return 1; }

    psyqo::FixedPoint<12> r = s_sceneManager->getActorVisionRange(ReadActorId(lua, 1));
    lua.pushNumber(static_cast<lua_Number>(r.value) / kFixedScale);
    return 1;
}

int LuaAPI::Agent_SetVisionAngle(lua_State* L) {
    // Accepts half-angle in degrees (0-180) and stores its fp12 cosine, the same
    // unit the splashpack's visionCosAngle uses. 180 deg sees all around.
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1)) return 0;

    uint16_t actorId = ReadActorId(lua, 1);
    lua_Number halfAngleDeg = toWhole(lua, 2);
    if (halfAngleDeg < 0)   halfAngleDeg = 0;
    if (halfAngleDeg > 180) halfAngleDeg = 180;
    psyqo::Angle halfAngle;
    halfAngle.value = static_cast<int32_t>(halfAngleDeg * 1024 / 180);
    int16_t cosThreshold = static_cast<int16_t>(s_trig.cos(halfAngle).raw());
    s_sceneManager->setActorVisionAngleCos(actorId, cosThreshold);
    return 0;
}

int LuaAPI::Agent_SetHearingRange(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1)) return 0;

    uint16_t actorId = ReadActorId(lua, 1);
    s_sceneManager->setActorHearingRange(actorId, readFP(lua, 2));
    return 0;
}

int LuaAPI::Agent_GetHearingRange(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) { lua.pushNumber(0); return 1; }

    psyqo::FixedPoint<12> r = s_sceneManager->getActorHearingRange(ReadActorId(lua, 1));
    lua.pushNumber(static_cast<lua_Number>(r.value) / kFixedScale);
    return 1;
}

int LuaAPI::Agent_SetAlertTimeout(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1)) return 0;

    uint16_t actorId = ReadActorId(lua, 1);
    const lua_Number asked = toWhole(lua, 2);
    const uint16_t frames = asked < 0 ? 0 : asked > 0xFFFF ? 0xFFFF : static_cast<uint16_t>(asked);
    s_sceneManager->setActorAlertTimeout(actorId, frames);
    return 0;
}

int LuaAPI::Agent_GetLastKnownPos(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) { lua.push(); return 1; }

    uint16_t actorId = ReadActorId(lua, 1);
    psyqo::Vec3 pos;
    if (!s_sceneManager->getActorLastKnownPos(actorId, pos)) {
        lua.push();
        return 1;
    }
    PushVec3(lua, pos.x, pos.y, pos.z);
    return 1;
}

int LuaAPI::Agent_AddWaypoint(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1) || !lua.isTable(2)) return 0;

    uint16_t actorId = ReadActorId(lua, 1);
    psyqo::FixedPoint<12> x, y, z;
    ReadVec3(lua, 2, x, y, z);
    s_sceneManager->addActorWaypoint(actorId, psyqo::Vec3{x, y, z});
    return 0;
}

int LuaAPI::Agent_ClearWaypoints(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1)) return 0;

    s_sceneManager->clearActorWaypoints(ReadActorId(lua, 1));
    return 0;
}

int LuaAPI::Agent_SetPatrolEnabled(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1)) return 0;

    uint16_t actorId = ReadActorId(lua, 1);
    bool enabled     = lua.toBoolean(2);
    s_sceneManager->setActorPatrolEnabled(actorId, enabled);
    return 0;
}

}  // namespace psxsplash
