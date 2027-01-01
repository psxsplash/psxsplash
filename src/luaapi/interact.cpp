#include "../luaapi.hh"
#include "../interactmath.hh"
#include "../luautility.hh"
#include "../scenemanager.hh"
#include "helpers.hh"

#include <psyqo/atan2.hh>

namespace psxsplash {

void LuaAPI::RegisterControls(psyqo::Lua& L) {
    // ========================================================================
    // CONTROLS API
    // ========================================================================
    L.newTable();

    L.push(Controls_SetEnabledPlayer1);
    L.setField(-2, "SetEnabledPlayer1");

    L.push(Controls_IsEnabledPlayer1);
    L.setField(-2, "IsEnabledPlayer1");

    L.push(Controls_SetEnabledPlayer2);
    L.setField(-2, "SetEnabledPlayer2");

    L.push(Controls_IsEnabledPlayer2);
    L.setField(-2, "IsEnabledPlayer2");

    L.setGlobal("Controls");
}

void LuaAPI::RegisterInteract(psyqo::Lua& L) {
    // ========================================================================
    // INTERACT API
    // ========================================================================
    L.newTable();

    L.push(Interact_SetEnabled);
    L.setField(-2, "SetEnabled");

    L.push(Interact_IsEnabled);
    L.setField(-2, "IsEnabled");

    L.push(Interact_SetRadius);
    L.setField(-2, "SetRadius");

    L.push(Interact_GetRadius);
    L.setField(-2, "GetRadius");

    L.push(Interact_SetFacingAngle);
    L.setField(-2, "SetFacingAngle");

    L.push(Interact_GetFacingAngle);
    L.setField(-2, "GetFacingAngle");

    L.push(Interact_IsInside);
    L.setField(-2, "IsInside");

    L.push(Interact_GetTarget);
    L.setField(-2, "GetTarget");

    L.setGlobal("Interact");
}

// ============================================================================
// CONTROLS API IMPLEMENTATION
// ============================================================================

int LuaAPI::Controls_SetEnabledPlayer1(lua_State* L) {
    psyqo::Lua lua(L);
    if (s_sceneManager && lua.isBoolean(1)) {
        s_sceneManager->setControlsEnabledPlayer1(lua.toBoolean(1));
    }
    return 0;
}

int LuaAPI::Controls_SetEnabledPlayer2(lua_State* L) {
    psyqo::Lua lua(L);
    if (s_sceneManager && lua.isBoolean(1)) {
        s_sceneManager->setControlsEnabledPlayer2(lua.toBoolean(1));
    }
    return 0;
}

int LuaAPI::Controls_IsEnabledPlayer1(lua_State* L) {
    psyqo::Lua lua(L);
    if (s_sceneManager) {
        lua.push(s_sceneManager->isControlsEnabledPlayer1());
    } else {
        lua.push(false);
    }
    return 1;
}

int LuaAPI::Controls_IsEnabledPlayer2(lua_State* L) {
    psyqo::Lua lua(L);
    if (s_sceneManager) {
        lua.push(s_sceneManager->isControlsEnabledPlayer2());
    }
    else {
        lua.push(false);
    }
    return 1;
}

// ============================================================================
// INTERACT API IMPLEMENTATION
// ============================================================================

int LuaAPI::Interact_SetEnabled(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1) || !lua.isBoolean(2)) return 0;

    lua.getField(1, "__cpp_ptr");
    auto go = lua.toUserdata<psxsplash::GameObject>(-1);
    lua.pop();

    if (go && go->hasInteractable()) {
        auto* inter = s_sceneManager->getInteractable(go->interactableIndex);
        if (inter) {
            inter->setDisabled(!lua.toBoolean(2));
        }
    }
    return 0;
}

int LuaAPI::Interact_IsEnabled(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1)) {
        lua.push(false);
        return 1;
    }

    lua.getField(1, "__cpp_ptr");
    auto go = lua.toUserdata<psxsplash::GameObject>(-1);
    lua.pop();

    if (go && go->hasInteractable()) {
        auto* inter = s_sceneManager->getInteractable(go->interactableIndex);
        if (inter) {
            lua.push(!inter->isDisabled());
            return 1;
        }
    }
    lua.push(false);
    return 1;
}

// The interactable behind an entity table, or nullptr.
static psxsplash::Interactable* interactableArg(psyqo::Lua& lua, int idx, psxsplash::SceneManager* scene) {
    if (!scene || !lua.isTable(idx)) return nullptr;
    lua.getField(idx, "__cpp_ptr");
    auto go = lua.toUserdata<psxsplash::GameObject>(-1);
    lua.pop();
    if (!go || !go->hasInteractable()) return nullptr;
    return scene->getInteractable(go->interactableIndex);
}

int LuaAPI::Interact_SetRadius(lua_State* L) {
    psyqo::Lua lua(L);
    auto* inter = interactableArg(lua, 1, s_sceneManager);
    if (!inter || !(lua.isNumber(2) || IsFixedPointSafe(lua, 2))) return 0;
    // Kept squared, floored (interactmath.hh).
    inter->radiusSquared.value = interactmath::radiusSquaredFromRadius(readFP(lua, 2).value);
    return 0;
}

int LuaAPI::Interact_GetRadius(lua_State* L) {
    psyqo::Lua lua(L);
    auto* inter = interactableArg(lua, 1, s_sceneManager);
    psyqo::FixedPoint<12> radius;
    if (inter) radius.value = interactmath::radiusFromRadiusSquared(inter->radiusSquared.value);
    lua.push(radius);
    return 1;
}

int LuaAPI::Interact_SetFacingAngle(lua_State* L) {
    psyqo::Lua lua(L);
    auto* inter = interactableArg(lua, 1, s_sceneManager);
    if (!inter || !(lua.isNumber(2) || IsFixedPointSafe(lua, 2))) return 0;
    int32_t angle = readFP(lua, 2).value;  // fp12, 4096 = 180 degrees
    if (angle < 0) angle = 0;
    if (angle >= 4096) {
        inter->facingCosine = -4096;
        inter->setRequireLineOfSight(false);
        return 0;
    }
    psyqo::Angle a;
    a.value = angle >> 2;
    inter->facingCosine = static_cast<int16_t>(s_trig.cos(a).value);
    inter->setRequireLineOfSight(true);
    return 0;
}

int LuaAPI::Interact_GetFacingAngle(lua_State* L) {
    psyqo::Lua lua(L);
    auto* inter = interactableArg(lua, 1, s_sceneManager);
    psyqo::FixedPoint<12> angle(4096, psyqo::FixedPoint<12>::RAW);  // 180 degrees: any direction
    if (inter && inter->requireLineOfSight()) {
        int32_t c = inter->facingCosine;
        if (c > 4096) c = 4096;
        if (c < -4096) c = -4096;
        int32_t s = static_cast<int32_t>(interactmath::isqrt64(static_cast<uint64_t>(4096 * 4096 - c * c)));
        angle = LuaUtility::ToFp12(psyqo::atan2(s, c));
    }
    lua.push(angle);
    return 1;
}

int LuaAPI::Interact_IsInside(lua_State* L) {
    psyqo::Lua lua(L);
    auto* inter = interactableArg(lua, 1, s_sceneManager);
    lua.push(inter && inter->isInside());
    return 1;
}

int LuaAPI::Interact_GetTarget(lua_State* L) {
    psyqo::Lua lua(L);
    auto* inter = s_sceneManager ? s_sceneManager->getInteractTarget() : nullptr;
    auto* go = inter && !inter->isDisabled() ? s_sceneManager->getGameObject(inter->gameObjectIndex) : nullptr;
    if (go) {
        lua.push(reinterpret_cast<uint8_t*>(go));
        lua.rawGet(LUA_REGISTRYINDEX);
        if (lua.isTable(-1)) return 1;
        lua.pop();
    }
    lua.push();
    return 1;
}

}  // namespace psxsplash
