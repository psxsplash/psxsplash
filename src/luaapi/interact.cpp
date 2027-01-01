#include "luaapi.hh"
#include "../scene/interactmath.hh"
#include "../lua/luautility.hh"
#include "../scene/scenemanager.hh"
#include "helpers.hh"

#include <psyqo/atan2.hh>

namespace psxsplash {

void LuaAPI::RegisterControls(psyqo::Lua& L) {
    // ========================================================================
    // CONTROLS API
    // ========================================================================
    L.newTable();

    static const Function kFunctions[] = {
        {"SetEnabledPlayer1", Controls_SetEnabledPlayer1},
        {"IsEnabledPlayer1", Controls_IsEnabledPlayer1},
        {"SetEnabledPlayer2", Controls_SetEnabledPlayer2},
        {"IsEnabledPlayer2", Controls_IsEnabledPlayer2},
    };
    Add(L, kFunctions);
    L.setGlobal("Controls");
}

void LuaAPI::RegisterInteract(psyqo::Lua& L) {
    // ========================================================================
    // INTERACT API
    // ========================================================================
    L.newTable();

    static const Function kFunctions[] = {
        {"SetEnabled", Interact_SetEnabled},
        {"IsEnabled", Interact_IsEnabled},
        {"SetRadius", Interact_SetRadius},
        {"GetRadius", Interact_GetRadius},
        {"SetFacingAngle", Interact_SetFacingAngle},
        {"GetFacingAngle", Interact_GetFacingAngle},
        {"IsInside", Interact_IsInside},
        {"GetTarget", Interact_GetTarget},
    };
    Add(L, kFunctions);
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
