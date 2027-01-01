#include "../luaapi.hh"
#include "../scenemanager.hh"
#include "../spritesystem.hh"
#include "helpers.hh"

namespace psxsplash {

void LuaAPI::RegisterSprite(psyqo::Lua& L) {
    // ========================================================================
    // SPRITE API
    // ========================================================================
    L.newTable();  // Sprite table

    L.push(Sprite_SheetIndex);
    L.setField(-2, "SheetIndex");
    L.push(Sprite_AnimIndex);
    L.setField(-2, "AnimIndex");
    L.push(Sprite_Create);
    L.setField(-2, "Create");
    L.push(Sprite_Destroy);
    L.setField(-2, "Destroy");
    L.push(Sprite_SetPos);
    L.setField(-2, "SetPos");
    L.push(Sprite_SetWorldPos);
    L.setField(-2, "SetWorldPos");
    L.push(Sprite_BindToActor);
    L.setField(-2, "BindToActor");
    L.push(Sprite_SetFrame);
    L.setField(-2, "SetFrame");
    L.push(Sprite_PlayAnim);
    L.setField(-2, "PlayAnim");
    L.push(Sprite_StopAnim);
    L.setField(-2, "StopAnim");
    L.push(Sprite_SetFacingFromYaw);
    L.setField(-2, "SetFacingFromYaw");
    L.push(Sprite_SetVisible);
    L.setField(-2, "SetVisible");
    L.push(Sprite_IsVisible);
    L.setField(-2, "IsVisible");
    L.push(Sprite_SetFlip);
    L.setField(-2, "SetFlip");
    L.push(Sprite_SetColor);
    L.setField(-2, "SetColor");
    L.push(Sprite_SetLayer);
    L.setField(-2, "SetLayer");
    L.push(Sprite_SetSize);
    L.setField(-2, "SetSize");
    L.push(Sprite_SetIgnoreViewOffset);
    L.setField(-2, "SetIgnoreViewOffset");
    L.push(Sprite_SetViewOffset);
    L.setField(-2, "SetViewOffset");
    L.push(Sprite_GetViewOffset);
    L.setField(-2, "GetViewOffset");
    L.push(Sprite_Count);
    L.setField(-2, "Count");

    L.setGlobal("Sprite");
}

// ============================================================================
// SPRITE API
// ============================================================================
//
// Handles are ints into a fixed pool, not userdata: they survive being stashed
// in a Lua table across a scene tick and cost nothing to pass around.
//
// Sheets and animations are authored into the splashpack, so a script names them
// and gets an index. A name that does not exist returns -1 rather than raising -
// a missing sheet should show up as a missing sprite, not a dead scene script.

int LuaAPI::Sprite_SheetIndex(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem || !lua.isString(1)) {
        lua.pushNumber(-1);
        return 1;
    }
    lua.pushNumber(s_spriteSystem->sheetIndex(lua.toString(1)));
    return 1;
}

int LuaAPI::Sprite_AnimIndex(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem || !lua.isString(1)) {
        lua.pushNumber(-1);
        return 1;
    }
    lua.pushNumber(s_spriteSystem->animIndex(lua.toString(1)));
    return 1;
}

int LuaAPI::Sprite_Create(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) {
        lua.pushNumber(-1);
        return 1;
    }
    // Accept a sheet name or an index, so callers can skip the SheetIndex step.
    int sheet = lua_type(L, 1) == LUA_TSTRING ? s_spriteSystem->sheetIndex(lua.toString(1))
                                : static_cast<int>(lua.checkNumber(1));
    lua.pushNumber(s_spriteSystem->create(sheet));
    return 1;
}

int LuaAPI::Sprite_Destroy(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->destroy(static_cast<int>(lua.checkNumber(1)));
    return 0;
}

int LuaAPI::Sprite_SetPos(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->setPos(static_cast<int>(lua.checkNumber(1)),
                           static_cast<int16_t>(lua.checkNumber(2)),
                           static_cast<int16_t>(lua.checkNumber(3)));
    return 0;
}

int LuaAPI::Sprite_SetWorldPos(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    psyqo::Vec3 p;
    p.x = readFP(lua, 2);
    p.y = readFP(lua, 3);
    p.z = readFP(lua, 4);
    s_spriteSystem->setWorldPos(static_cast<int>(lua.checkNumber(1)), p);
    return 0;
}

int LuaAPI::Sprite_BindToActor(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    int id = static_cast<int>(lua.checkNumber(1));

    GameObject* go = nullptr;
    if (lua.isTable(2)) {
        // An entity handle carries __cpp_ptr; an Actor.Find handle carries only
        // __actor_id. Accept either - sprites are almost always bound to actors,
        // and reading __cpp_ptr off an actor table would (silently) bind to null,
        // leaving every sprite stacked at the origin and dragged only by the view
        // offset.
        lua.getField(2, "__cpp_ptr");
        go = lua.toUserdata<GameObject>(-1);
        lua.pop();
        if (!go && s_sceneManager) {
            go = s_sceneManager->getActorGameObject(ReadActorId(lua, 2));
        }
    }

    // Default to the screen plane: world-space sprites are carried through the
    // data model but not drawn yet.
    SpritePlane plane = SpritePlane::Screen;
    if (lua.isNumber(3) && static_cast<int>(lua.toNumber(3)) == 1) plane = SpritePlane::World;

    int16_t offX = lua.isNumber(4) ? static_cast<int16_t>(lua.toNumber(4)) : 0;
    int16_t offY = lua.isNumber(5) ? static_cast<int16_t>(lua.toNumber(5)) : 0;

    s_spriteSystem->bindToActor(id, go, plane, offX, offY);
    return 0;
}

int LuaAPI::Sprite_SetFrame(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->setFrame(static_cast<int>(lua.checkNumber(1)),
                             static_cast<uint8_t>(lua.checkNumber(2)));
    return 0;
}

int LuaAPI::Sprite_PlayAnim(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    int id = static_cast<int>(lua.checkNumber(1));
    int anim = lua_type(L, 2) == LUA_TSTRING ? s_spriteSystem->animIndex(lua.toString(2))
                               : static_cast<int>(lua.checkNumber(2));
    // Default to NOT restarting: re-issuing the same anim every frame (the
    // natural way to write a movement script) must not pin it to frame 0.
    bool restart = lua.isBoolean(3) ? lua.toBoolean(3) : false;
    s_spriteSystem->playAnim(id, anim, restart);
    return 0;
}

int LuaAPI::Sprite_StopAnim(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->stopAnim(static_cast<int>(lua.checkNumber(1)));
    return 0;
}

int LuaAPI::Sprite_SetFacingFromYaw(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    int id = static_cast<int>(lua.checkNumber(1));
    int animBase = lua_type(L, 2) == LUA_TSTRING ? s_spriteSystem->animIndex(lua.toString(2))
                                   : static_cast<int>(lua.checkNumber(2));
    uint8_t dirCount = static_cast<uint8_t>(lua.checkNumber(3));

    // Yaw arrives in the same units as Entity.SetRotationY: a Lua number where
    // 1.0 is 180 degrees. Convert to the raw Angle the math expects.
    psyqo::FixedPoint<12> fp12 = readFP(lua, 4);
    int32_t yawRaw = fp12.value >> 2;

    s_spriteSystem->setFacingFromYaw(id, animBase, dirCount, yawRaw);
    return 0;
}

int LuaAPI::Sprite_SetVisible(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->setVisible(static_cast<int>(lua.checkNumber(1)), lua.toBoolean(2));
    return 0;
}

int LuaAPI::Sprite_IsVisible(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) {
        lua.push(false);
        return 1;
    }
    lua.push(s_spriteSystem->isVisible(static_cast<int>(lua.checkNumber(1))));
    return 1;
}

int LuaAPI::Sprite_SetFlip(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->setFlip(static_cast<int>(lua.checkNumber(1)), lua.toBoolean(2),
                            lua.toBoolean(3));
    return 0;
}

int LuaAPI::Sprite_SetColor(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->setColor(static_cast<int>(lua.checkNumber(1)),
                             toByte(lua.checkNumber(2)),
                             toByte(lua.checkNumber(3)),
                             toByte(lua.checkNumber(4)));
    return 0;
}

int LuaAPI::Sprite_SetLayer(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->setLayer(static_cast<int>(lua.checkNumber(1)),
                             static_cast<uint8_t>(lua.checkNumber(2)));
    return 0;
}

int LuaAPI::Sprite_SetSize(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    // 0 means "the sheet's cell size", which is also the only size that takes
    // the cheap 1:1 blit instead of a quad.
    s_spriteSystem->setSize(static_cast<int>(lua.checkNumber(1)),
                            static_cast<int16_t>(lua.checkNumber(2)),
                            static_cast<int16_t>(lua.checkNumber(3)));
    return 0;
}

int LuaAPI::Sprite_SetIgnoreViewOffset(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->setIgnoreViewOffset(static_cast<int>(lua.checkNumber(1)), lua.toBoolean(2));
    return 0;
}

int LuaAPI::Sprite_SetViewOffset(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->setViewOffset(static_cast<int16_t>(lua.checkNumber(1)),
                                  static_cast<int16_t>(lua.checkNumber(2)));
    return 0;
}

int LuaAPI::Sprite_GetViewOffset(lua_State* L) {
    psyqo::Lua lua(L);
    int16_t x = 0, y = 0;
    if (s_spriteSystem) s_spriteSystem->getViewOffset(x, y);
    lua.pushNumber(static_cast<lua_Number>(x));
    lua.pushNumber(static_cast<lua_Number>(y));
    return 2;
}

int LuaAPI::Sprite_Count(lua_State* L) {
    psyqo::Lua lua(L);
    lua.pushNumber(s_spriteSystem ? s_spriteSystem->spriteCount() : 0);
    return 1;
}

}  // namespace psxsplash
