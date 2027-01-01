#include "../luaapi.hh"
#include "../luautility.hh"
#include "../scenemanager.hh"
#include "helpers.hh"

namespace psxsplash {

void LuaAPI::RegisterScene(psyqo::Lua& L) {
    // ========================================================================
    // SCENE API
    // ========================================================================
    L.newTable();  // Scene table
    
    L.push(Scene_Load);
    L.setField(-2, "Load");
    
    L.push(Scene_GetIndex);
    L.setField(-2, "GetIndex");

    L.push(Scene_Spawn);
    L.setField(-2, "Spawn");

    L.push(Scene_Despawn);
    L.setField(-2, "Despawn");

    L.push(Scene_PoolCount);
    L.setField(-2, "PoolCount");
    
    L.setGlobal("Scene");
}

void LuaAPI::RegisterRoom(psyqo::Lua& L) {
    // ========================================================================
    // ROOM API
    // ========================================================================
    L.newTable();  // Room table

    L.push(Room_SetVisible);
    L.setField(-2, "SetVisible");

    L.push(Room_IsVisible);
    L.setField(-2, "IsVisible");

    L.push(Room_GetCurrent);
    L.setField(-2, "GetCurrent");

    L.push(Room_Count);
    L.setField(-2, "Count");

    L.setGlobal("Room");
}

// ============================================================================
// ROOM API IMPLEMENTATION
// ============================================================================

// The room index at idx, or -1 when it is not a number or no such room.
static int RoomArg(psyqo::Lua& lua, int idx, SceneManager* scene) {
    if (!scene || !lua.isNumber(idx)) return -1;
    int room = static_cast<int>(lua.toNumber(idx));
    return (room >= 0 && room < scene->roomCount()) ? room : -1;
}

int LuaAPI::Room_SetVisible(lua_State* L) {
    psyqo::Lua lua(L);
    int room = RoomArg(lua, 1, s_sceneManager);
    if (room < 0) return 0;
    s_sceneManager->setRoomVisible(room, lua.toBoolean(2), lua.toBoolean(3));
    return 0;
}

int LuaAPI::Room_IsVisible(lua_State* L) {
    psyqo::Lua lua(L);
    int room = RoomArg(lua, 1, s_sceneManager);
    if (room < 0)
        lua.push();
    else
        lua.push(s_sceneManager->isRoomVisible(room));
    return 1;
}

int LuaAPI::Room_GetCurrent(lua_State* L) {
    psyqo::Lua lua(L);
    int room = s_sceneManager ? s_sceneManager->currentRoom() : -1;
    if (room < 0)
        lua.push();
    else
        lua.pushNumber(room);
    return 1;
}

int LuaAPI::Room_Count(lua_State* L) {
    psyqo::Lua lua(L);
    lua.pushNumber(s_sceneManager ? s_sceneManager->roomCount() : 0);
    return 1;
}

// ============================================================================
// SCENE API IMPLEMENTATION
// ============================================================================

int LuaAPI::Scene_Load(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!s_sceneManager || !lua.isNumber(1)) {
        return 0;
    }
    
    int sceneIndex = static_cast<int>(lua.toNumber(1));
    s_sceneManager->requestSceneLoad(sceneIndex);
    return 0;
}

int LuaAPI::Scene_GetIndex(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!s_sceneManager) {
        lua.pushNumber(0);
        return 1;
    }
    
    lua.pushNumber(static_cast<lua_Number>(s_sceneManager->getCurrentSceneIndex()));
    return 1;
}

int LuaAPI::Scene_Spawn(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_sceneManager || !lua.isString(1)) {
        lua.push();
        return 1;
    }

    const SpawnPools& pools = s_sceneManager->spawnPools();
    const int pool = pools.find(lua.toString(1));
    if (pool == SpawnPools::NONE) {
        lua.push();
        return 1;
    }

    const int index = pools.pickFree(pool, [](uint32_t i) {
        GameObject* c = s_sceneManager->getGameObject(static_cast<uint16_t>(i));
        return c && c->isActive();
    });
    GameObject* go = index >= 0 ? s_sceneManager->getGameObject(static_cast<uint16_t>(index)) : nullptr;
    if (!go) {
        lua.push();
        return 1;
    }

    // The handle is checked first: a copy with no script handle is not handed
    // out half set up. It is fetched again below, once onEnable has run, so the
    // value returned is the top of the stack whatever that call left there.
    lua.push(reinterpret_cast<uint8_t*>(go));
    lua.rawGet(LUA_REGISTRYINDEX);
    const bool hasHandle = lua.isTable(-1);
    lua.pop();
    if (!hasHandle) {
        lua.push();
        return 1;
    }

    // Placed like Entity.SetPosition, turned like Entity.SetRotationY, then
    // activated by the path Entity.SetActive takes, so onEnable fires once.
    LuaUtility::SetPosition(go, readFP(lua, 2), readFP(lua, 3), readFP(lua, 4));
    if (lua.isNumber(5) || IsFixedPointSafe(lua, 5)) setRotationY(go, readFP(lua, 5));
    s_sceneManager->setObjectActive(go, true);

    lua.push(reinterpret_cast<uint8_t*>(go));
    lua.rawGet(LUA_REGISTRYINDEX);
    return 1;
}

int LuaAPI::Scene_Despawn(lua_State* L) {
    psyqo::Lua lua(L);

    GameObject* go = nullptr;
    if (s_sceneManager && lua.isTable(1)) {
        lua.getField(1, "__cpp_ptr");
        go = lua.toUserdata<GameObject>(-1);
        lua.pop();
    }

    bool despawned = false;
    if (go) {
        const int index = s_sceneManager->objectIndexOf(go);
        if (index >= 0 && s_sceneManager->spawnPools().poolOf(static_cast<uint32_t>(index)) != SpawnPools::NONE &&
            go->isActive()) {
            s_sceneManager->setObjectActive(go, false);
            despawned = true;
        }
    }

    lua.push(despawned);
    return 1;
}

int LuaAPI::Scene_PoolCount(lua_State* L) {
    psyqo::Lua lua(L);

    uint16_t active = 0, capacity = 0;
    if (s_sceneManager && lua.isString(1)) {
        const SpawnPools& pools = s_sceneManager->spawnPools();
        const int pool = pools.find(lua.toString(1));
        if (pool != SpawnPools::NONE) {
            capacity = pools.capacity(pool);
            active = pools.activeCount(pool, [](uint32_t i) {
                GameObject* c = s_sceneManager->getGameObject(static_cast<uint16_t>(i));
                return c && c->isActive();
            });
        }
    }
    lua.pushNumber(static_cast<lua_Number>(active));
    lua.pushNumber(static_cast<lua_Number>(capacity));
    return 2;
}

}  // namespace psxsplash
