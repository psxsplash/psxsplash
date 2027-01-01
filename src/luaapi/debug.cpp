#include "luaapi.hh"
#include "../render/renderer.hh"
#include "../scene/scenemanager.hh"
#include "helpers.hh"

#include <psyqo/xprintf.h>

namespace psxsplash {

void LuaAPI::RegisterDebug(psyqo::Lua& L) {
    // ========================================================================
    // DEBUG API
    // ========================================================================
    L.newTable();  // Debug table
    
    static const Function kFunctions[] = {
        {"Log", Debug_Log},
        {"DrawLine", Debug_DrawLine},
        {"DrawBox", Debug_DrawBox},
    };
    Add(L, kFunctions);
    L.setGlobal("Debug");
}

// ============================================================================
// DEBUG API IMPLEMENTATION
// ============================================================================

int LuaAPI::Debug_Log(lua_State* L) {
    // As print does: a FixedPoint, a boolean, nil and a table have a text too.
    if (lua_gettop(L) == 0) return 0;
    printf("%s\n", luaL_tolstring(L, 1, nullptr));
    lua_pop(L, 1);
    return 0;
}

int LuaAPI::Debug_DrawLine(lua_State* L) {
    psyqo::Lua lua(L);
    
    // Parse start and end Vec3 tables, optional color
    psyqo::FixedPoint<12> sx, sy, sz, ex, ey, ez;
    if (lua.isTable(1) && lua.isTable(2)) {
        ReadVec3(lua, 1, sx, sy, sz);
        ReadVec3(lua, 2, ex, ey, ez);
    }
    
    // TODO: Queue LINE_G2 primitive through Renderer
    return 0;
}

int LuaAPI::Debug_DrawBox(lua_State* L) {
    psyqo::Lua lua(L);
    
    // Parse center and size Vec3 tables, optional color
    psyqo::FixedPoint<12> cx, cy, cz, hx, hy, hz;
    if (lua.isTable(1) && lua.isTable(2)) {
        ReadVec3(lua, 1, cx, cy, cz);
        ReadVec3(lua, 2, hx, hy, hz);
    }
    
    // TODO: Queue 12 LINE_G2 primitives (box wireframe) through Renderer
    return 0;
}

}  // namespace psxsplash
