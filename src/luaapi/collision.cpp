#include "../luaapi.hh"
#include "../scenemanager.hh"
#include "helpers.hh"

namespace psxsplash {

void LuaAPI::RegisterCollision(psyqo::Lua& L) {
    // ========================================================================
    // TRIGGER API
    // ========================================================================
    L.newTable();

    L.push(Trigger_IsInside);
    L.setField(-2, "IsInside");

    L.push(Trigger_GetInside);
    L.setField(-2, "GetInside");

    L.push(Trigger_SetEnabled);
    L.setField(-2, "SetEnabled");

    L.push(Trigger_IsEnabled);
    L.setField(-2, "IsEnabled");

    L.setGlobal("Trigger");

    // ========================================================================
    // COLLISION API
    // ========================================================================
    L.newTable();

    L.push(Collision_GetGroups);
    L.setField(-2, "GetGroups");

    L.push(Collision_SetGroups);
    L.setField(-2, "SetGroups");

    L.push(Collision_GetHits);
    L.setField(-2, "GetHits");

    L.push(Collision_SetHits);
    L.setField(-2, "SetHits");

    L.push(Collision_InGroup);
    L.setField(-2, "InGroup");

    L.push(Collision_IsTouching);
    L.setField(-2, "IsTouching");

    L.setGlobal("Collision");

    {
        static const struct {
            const char* name;
            uint8_t bit;
        } kGroups[] = {
            {"A", 0x01}, {"B", 0x02}, {"C", 0x04}, {"D", 0x08},
            {"E", 0x10}, {"F", 0x20}, {"G", 0x40}, {"Player", HitBoxes::HITS_PLAYER},
        };
        L.newTable();
        for (auto& g : kGroups) {
            L.pushNumber(g.bit);
            L.setField(-2, g.name);
        }
        L.setGlobal("CollisionGroup");
    }
}

// ============================================================================
// TRIGGER API IMPLEMENTATION
// ============================================================================

// A trigger box index argument, -1 (no box) for anything else.
static int triggerArg(psyqo::Lua& lua, int idx) { return lua.isNumber(idx) ? int(lua.toNumber(idx)) : -1; }

int LuaAPI::Trigger_IsInside(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(s_sceneManager && s_sceneManager->collisionSystem().isInsideTrigger(triggerArg(lua, 1)));
    return 1;
}

int LuaAPI::Trigger_GetInside(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) return 0;
    const CollisionSystem& triggers = s_sceneManager->collisionSystem();
    // More values than the slots a C function starts with.
    luaL_checkstack(L, CollisionSystem::MAX_TRIGGER_BOXES, nullptr);
    int found = 0;
    for (int i = 0; i < triggers.getTriggerBoxCount(); i++) {
        if (!triggers.isInsideTrigger(i)) continue;
        lua.pushNumber(i);
        found++;
    }
    return found;
}

int LuaAPI::Trigger_SetEnabled(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isBoolean(2)) return 0;
    s_sceneManager->collisionSystem().setTriggerEnabled(triggerArg(lua, 1), lua.toBoolean(2),
                                                        !lua.isBoolean(3) || lua.toBoolean(3));
    return 0;
}

int LuaAPI::Trigger_IsEnabled(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(s_sceneManager && s_sceneManager->collisionSystem().isTriggerEnabled(triggerArg(lua, 1)));
    return 1;
}

// ============================================================================
// COLLISION API IMPLEMENTATION
// ============================================================================

// The hit box of the object at `idx`, -1 for none and for anything else.
static int hitBoxArg(psyqo::Lua& lua, int idx, SceneManager* scene) {
    if (!scene || !lua.isTable(idx)) return -1;
    lua.getField(idx, "__cpp_ptr");
    auto* go = lua.toUserdata<GameObject>(-1);
    lua.pop();
    return go ? scene->collisionSystem().hitBoxes().find(uint32_t(go - scene->getGameObject(0))) : -1;
}

int LuaAPI::Collision_GetGroups(lua_State* L) {
    psyqo::Lua lua(L);
    const int box = hitBoxArg(lua, 1, s_sceneManager);
    lua.pushNumber(box < 0 ? 0 : s_sceneManager->collisionSystem().hitBoxes().box(box).groups);
    return 1;
}

int LuaAPI::Collision_SetGroups(lua_State* L) {
    psyqo::Lua lua(L);
    const int box = hitBoxArg(lua, 1, s_sceneManager);
    if (box < 0 || !lua.isNumber(2)) return 0;
    auto& boxes = s_sceneManager->collisionSystem().hitBoxes();
    boxes.setMasks(box, uint8_t(lua.toNumber(2)), boxes.box(box).hits);
    return 0;
}

int LuaAPI::Collision_GetHits(lua_State* L) {
    psyqo::Lua lua(L);
    const int box = hitBoxArg(lua, 1, s_sceneManager);
    lua.pushNumber(box < 0 ? 0 : s_sceneManager->collisionSystem().hitBoxes().box(box).hits);
    return 1;
}

int LuaAPI::Collision_SetHits(lua_State* L) {
    psyqo::Lua lua(L);
    const int box = hitBoxArg(lua, 1, s_sceneManager);
    if (box < 0 || !lua.isNumber(2)) return 0;
    auto& boxes = s_sceneManager->collisionSystem().hitBoxes();
    boxes.setMasks(box, boxes.box(box).groups, uint8_t(lua.toNumber(2)));
    return 0;
}

int LuaAPI::Collision_InGroup(lua_State* L) {
    psyqo::Lua lua(L);
    const int box = hitBoxArg(lua, 1, s_sceneManager);
    lua.push(box >= 0 && lua.isNumber(2) &&
             (s_sceneManager->collisionSystem().hitBoxes().box(box).groups & uint32_t(lua.toNumber(2))) != 0);
    return 1;
}

int LuaAPI::Collision_IsTouching(lua_State* L) {
    psyqo::Lua lua(L);
    const int a = hitBoxArg(lua, 1, s_sceneManager);
    const int b = hitBoxArg(lua, 2, s_sceneManager);
    lua.push(a >= 0 && b >= 0 && s_sceneManager->collisionSystem().hitBoxes().touching(a, b));
    return 1;
}

}  // namespace psxsplash
