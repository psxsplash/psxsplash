#include "luaapi.hh"
#include "../scene/scenemanager.hh"
#include "helpers.hh"

namespace psxsplash {

void LuaAPI::RegisterBackground(psyqo::Lua& L) {
    // ========================================================================
    // BACKGROUND API
    // ========================================================================
    L.newTable();  // Background table

    static const Function kFunctions[] = {
        {"Show", Background_Show},
        {"Hide", Background_Hide},
        {"Current", Background_Current},
    };
    Add(L, kFunctions);
    L.setGlobal("Background");
}

// ============================================================================
// BACKGROUND API IMPLEMENTATION
// ============================================================================

int LuaAPI::Background_Show(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(s_sceneManager && lua.isString(1) && s_sceneManager->showBackground(lua.toString(1)));
    return 1;
}

int LuaAPI::Background_Hide(lua_State* L) {
    if (s_sceneManager) s_sceneManager->hideBackground();
    return 0;
}

int LuaAPI::Background_Current(lua_State* L) {
    psyqo::Lua lua(L);
    const char* name = s_sceneManager ? s_sceneManager->currentBackground() : nullptr;
    if (name)
        lua.push(name);
    else
        lua.push();
    return 1;
}

}  // namespace psxsplash
