#include "../luaapi.hh"
#include "../scenemanager.hh"
#include "helpers.hh"

namespace psxsplash {

void LuaAPI::RegisterActor(psyqo::Lua& L) {
    // ========================================================================
    // ACTOR API
    // ========================================================================
    L.newTable();  // Actor table

    L.push(Actor_GetPlayer);
    L.setField(-2, "GetPlayer");

    L.push(Actor_Find);
    L.setField(-2, "Find");

    L.push(Actor_FindByIndex);
    L.setField(-2, "FindByIndex");

    L.push(Actor_GetCount);
    L.setField(-2, "GetCount");

    L.push(Actor_IsPlayer);
    L.setField(-2, "IsPlayer");

    L.push(Actor_GetName);
    L.setField(-2, "GetName");

    L.push(Actor_GetPosition);
    L.setField(-2, "GetPosition");

    L.push(Actor_GetPositionXZ);
    L.setField(-2, "GetPositionXZ");

    L.push(Actor_SetPosition);
    L.setField(-2, "SetPosition");

    L.push(Actor_GetRotation);
    L.setField(-2, "GetRotation");

    L.push(Actor_SetRotation);
    L.setField(-2, "SetRotation");

    L.push(Actor_GetEntity);
    L.setField(-2, "GetEntity");

    L.push(Actor_GetNavRegion);
    L.setField(-2, "GetNavRegion");

    L.push(Actor_FindPath);
    L.setField(-2, "FindPath");

    L.setGlobal("Actor");
}

void LuaAPI::PushActor(psyqo::Lua& L, uint16_t actorId) {
    L.createTable(0, 1);
    L.pushNumber(actorId);
    L.setField(-2, "__actor_id");
}

uint16_t LuaAPI::ReadActorId(psyqo::Lua& L, int idx) {
    if (!L.isTable(idx)) return 0xFFFF;
    L.getField(idx, "__actor_id");
    if (!L.isNumber(-1)) {
        L.pop();
        return 0xFFFF;
    }
    uint16_t actorId = static_cast<uint16_t>(L.toNumber(-1));
    L.pop();
    return actorId;
}

// ============================================================================
// ACTOR API IMPLEMENTATION
// ============================================================================

int LuaAPI::Actor_GetPlayer(lua_State* L) {
    psyqo::Lua lua(L);
    PushActor(lua, SceneManager::PLAYER_ACTOR_ID);
    return 1;
}

int LuaAPI::Actor_Find(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) {
        lua.push();
        return 1;
    }

    uint16_t actorId = 0xFFFF;
    if (lua.isNumber(1)) {
        actorId = static_cast<uint16_t>(lua.toNumber(1));
        if (!s_sceneManager->isValidActor(actorId)) actorId = 0xFFFF;
    } else if (lua.isString(1)) {
        actorId = s_sceneManager->findActorByName(lua.toString(1));
    }

    if (actorId == 0xFFFF) {
        lua.push();
        return 1;
    }

    PushActor(lua, actorId);
    return 1;
}

int LuaAPI::Actor_FindByIndex(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isNumber(1)) {
        lua.push();
        return 1;
    }

    uint16_t actorId = static_cast<uint16_t>(lua.toNumber(1));
    if (!s_sceneManager->isValidActor(actorId)) {
        lua.push();
        return 1;
    }

    PushActor(lua, actorId);
    return 1;
}

int LuaAPI::Actor_GetCount(lua_State* L) {
    psyqo::Lua lua(L);
    lua.pushNumber(s_sceneManager ? static_cast<lua_Number>(s_sceneManager->getActorCount()) : 0);
    return 1;
}

int LuaAPI::Actor_IsPlayer(lua_State* L) {
    psyqo::Lua lua(L);
    uint16_t actorId = ReadActorId(lua, 1);
    lua.push(actorId == SceneManager::PLAYER_ACTOR_ID);
    return 1;
}

int LuaAPI::Actor_GetName(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) {
        lua.push();
        return 1;
    }

    uint16_t actorId = ReadActorId(lua, 1);
    const char* name = s_sceneManager->getActorName(actorId);
    if (name) lua.push(eastl::string_view(name));
    else lua.push();
    return 1;
}

/// Actor.GetPositionXZ(actor) -> x, z as plain integer PIXELS (or nil).
///
/// The allocation-free alternative to Actor.GetPosition, for the 2D case.
///
/// GetPosition costs FOUR Lua tables and three Lua calls every time: one for the
/// vector plus one metatable-carrying FixedPoint per component (psyqo-lua's
/// push(FixedPoint) runs the FixedPoint constructor). A 2D game reading ten
/// avatars' positions each frame was generating well over a thousand tables a
/// second purely to throw them away - and psyqo-lua's collector runs on a 33MHz
/// R3000 with no tuning.
///
/// Every 2D caller then immediately did the same dance on the way out, reading
/// `._raw` and shifting down 12 by hand. This returns what they actually wanted
/// in the first place: two numbers, no garbage.
int LuaAPI::Actor_GetPositionXZ(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) {
        lua.push();
        return 1;
    }

    uint16_t actorId = ReadActorId(lua, 1);
    psyqo::Vec3 position;
    if (!s_sceneManager->getActorPosition(actorId, position)) {
        lua.push();
        return 1;
    }

    // .integer() truncates toward zero; the Lua helpers this replaces floored.
    // For the screen-plane coordinates this serves, positions are >= 0 in
    // practice and both agree, but do the arithmetic shift explicitly so a map
    // authored across the origin does not shift by a pixel.
    lua.pushNumber(static_cast<lua_Number>(position.x.value >> 12));
    lua.pushNumber(static_cast<lua_Number>(position.z.value >> 12));
    return 2;
}

int LuaAPI::Actor_GetPosition(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) {
        lua.push();
        return 1;
    }

    uint16_t actorId = ReadActorId(lua, 1);
    psyqo::Vec3 position;
    if (!s_sceneManager->getActorPosition(actorId, position)) {
        lua.push();
        return 1;
    }

    PushVec3(lua, position.x, position.y, position.z);
    return 1;
}

int LuaAPI::Actor_SetPosition(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1) || !lua.isTable(2)) return 0;

    uint16_t actorId = ReadActorId(lua, 1);
    psyqo::FixedPoint<12> x, y, z;
    ReadVec3(lua, 2, x, y, z);
    s_sceneManager->setActorPosition(actorId, psyqo::Vec3{x, y, z});
    return 0;
}

int LuaAPI::Actor_GetRotation(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) {
        lua.push();
        return 1;
    }

    uint16_t actorId = ReadActorId(lua, 1);
    psyqo::Vec3 rotation;
    if (!s_sceneManager->getActorRotation(actorId, rotation)) {
        lua.push();
        return 1;
    }

    PushVec3(lua, rotation.x, rotation.y, rotation.z);
    return 1;
}

int LuaAPI::Actor_SetRotation(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1) || !lua.isTable(2)) return 0;

    uint16_t actorId = ReadActorId(lua, 1);
    psyqo::FixedPoint<12> x, y, z;
    ReadVec3(lua, 2, x, y, z);
    s_sceneManager->setActorRotation(actorId, psyqo::Vec3{x, y, z});
    return 0;
}

int LuaAPI::Actor_GetEntity(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) {
        lua.push();
        return 1;
    }

    uint16_t actorId = ReadActorId(lua, 1);
    GameObject* go = s_sceneManager->getActorGameObject(actorId);
    if (!go) {
        lua.push();
        return 1;
    }

    lua.push(reinterpret_cast<uint8_t*>(go));
    lua.rawGet(LUA_REGISTRYINDEX);
    if (lua.isTable(-1)) return 1;
    lua.pop();
    lua.push();
    return 1;
}

int LuaAPI::Actor_GetNavRegion(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) {
        lua.push();
        return 1;
    }

    uint16_t actorId = ReadActorId(lua, 1);
    uint16_t region = s_sceneManager->getActorNavRegion(actorId);
    if (region == NAV_NO_REGION) {
        lua.push();
        return 1;
    }

    lua.pushNumber(region);
    return 1;
}

int LuaAPI::Actor_FindPath(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1) || lua.isNoneOrNil(2)) {
        lua.push();
        return 1;
    }

    uint16_t actorId = ReadActorId(lua, 1);
    if (!s_sceneManager->isValidActor(actorId) || !s_sceneManager->isNavLoaded()) {
        lua.push();
        return 1;
    }

    psyqo::Vec3 targetPosition;
    NavPath path;
    bool hasPath = false;

    if (lua.isTable(2)) {
        uint16_t targetActorId = ReadActorId(lua, 2);
        if (targetActorId != 0xFFFF) {
            hasPath = s_sceneManager->findActorPath(actorId, targetActorId, path);
            if (!s_sceneManager->getActorPosition(targetActorId, targetPosition)) {
                lua.push();
                return 1;
            }
        } else {
            ReadVec3(lua, 2, targetPosition.x, targetPosition.y, targetPosition.z);
            hasPath = s_sceneManager->findActorPathToPosition(actorId, targetPosition, path);
        }
    }

    if (!hasPath || path.stepCount <= 0) {
        lua.push();
        return 1;
    }

    lua_newtable(L);
    int waypointIndex = 1;

    for (int i = 1; i < path.stepCount; ++i) {
        psyqo::Vec3 regionCenter;
        if (!s_sceneManager->getNavRegionCenter(path.regions[i], regionCenter)) continue;
        PushVec3(lua, regionCenter.x, regionCenter.y, regionCenter.z);
        lua_rawseti(L, -2, waypointIndex++);
    }

    PushVec3(lua, targetPosition.x, targetPosition.y, targetPosition.z);
    lua_rawseti(L, -2, waypointIndex++);
    return 1;
}

}  // namespace psxsplash
