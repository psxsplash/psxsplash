#include "luaapi.hh"
#include "../features.hh"
#include "../render/renderer.hh"
#include "../scene/scenemanager.hh"
#include "../sprites/spritesystem.hh"
#include "../ui/uisystem.hh"
#include "../ui/uitextri.hh"
#include "helpers.hh"

#include <psyqo/xprintf.h>

namespace psxsplash {

void LuaAPI::RegisterUI(psyqo::Lua& L) {
    // ========================================================================
    // UI API
    // ========================================================================
    L.newTable();  // UI table
    
    static const Function kFunctions[] = {
        {"FindCanvas", UI_FindCanvas},
        {"SetCanvasVisible", UI_SetCanvasVisible},
        {"IsCanvasVisible", UI_IsCanvasVisible},
        {"FindElement", UI_FindElement},
        {"SetVisible", UI_SetVisible},
        {"IsVisible", UI_IsVisible},
        {"SetText", UI_SetText},
        {"GetText", UI_GetText},
        {"SetProgress", UI_SetProgress},
        {"GetProgress", UI_GetProgress},
        {"SetColor", UI_SetColor},
        {"GetColor", UI_GetColor},
        {"SetPosition", UI_SetPosition},
        {"GetPosition", UI_GetPosition},
        {"SetSize", UI_SetSize},
        {"GetSize", UI_GetSize},
        {"SetProgressColors", UI_SetProgressColors},
        {"SetFrame", UI_SetFrame},
        {"GetFrame", UI_GetFrame},
        // PlayAnim(handle [, name] [, restart]) -> boolean: an animation of the image's sheet, or
        // the one it has in the editor.
        {"PlayAnim", UI_PlayAnim},
        {"StopAnim", UI_StopAnim},            // StopAnim(handle)
        {"IsAnimPlaying", UI_IsAnimPlaying},  // IsAnimPlaying(handle) -> boolean
        {"GetElementType", UI_GetElementType},
        {"GetElementCount", UI_GetElementCount},
        {"GetElementByIndex", UI_GetElementByIndex},
        {"DrawLine", UI_DrawLine},
        {"DrawTriangle", UI_DrawTriangle},
        {"DrawTexturedTriangle", UI_DrawTexturedTriangle},
    };
    Add(L, kFunctions);
    L.setGlobal("UI");
}

// ============================================================================
// UI API IMPLEMENTATION
// ============================================================================

int LuaAPI::UI_FindCanvas(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isString(1)) {
        lua.pushNumber(-1);
        return 1;
    }
    const char* name = lua.toString(1);
    int idx = s_uiSystem->findCanvas(name);
    lua.pushNumber(static_cast<lua_Number>(idx));
    return 1;
}

int LuaAPI::UI_SetCanvasVisible(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem) return 0;
    int idx;
    // Accept number (index) or string (name)
    if (lua.isNumber(1)) {
        idx = static_cast<int>(lua.toNumber(1));
    } else if (lua.isString(1)) {
        idx = s_uiSystem->findCanvas(lua.toString(1));
    } else {
        return 0;
    }
    bool visible = lua.toBoolean(2);
    s_uiSystem->setCanvasVisible(idx, visible);
    return 0;
}

int LuaAPI::UI_IsCanvasVisible(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem) {
        lua.push(false);
        return 1;
    }
    int idx;
    if (lua.isNumber(1)) {
        idx = static_cast<int>(lua.toNumber(1));
    } else if (lua.isString(1)) {
        idx = s_uiSystem->findCanvas(lua.toString(1));
    } else {
        lua.push(false);
        return 1;
    }
    lua.push(s_uiSystem->isCanvasVisible(idx));
    return 1;
}

int LuaAPI::UI_FindElement(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1) || !lua.isString(2)) {
        lua.pushNumber(-1);
        return 1;
    }
    int canvasIdx = static_cast<int>(lua.toNumber(1));
    const char* name = lua.toString(2);
    int handle = s_uiSystem->findElement(canvasIdx, name);
    lua.pushNumber(static_cast<lua_Number>(handle));
    return 1;
}

int LuaAPI::UI_SetVisible(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) return 0;
    int handle = static_cast<int>(lua.toNumber(1));
    bool visible = lua.toBoolean(2);
    s_uiSystem->setElementVisible(handle, visible);
    return 0;
}

int LuaAPI::UI_IsVisible(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) {
        lua.push(false);
        return 1;
    }
    int handle = static_cast<int>(lua.toNumber(1));
    lua.push(s_uiSystem->isElementVisible(handle));
    return 1;
}

int LuaAPI::UI_SetText(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) return 0;
    int handle = static_cast<int>(lua.toNumber(1));
    // nil empties it; a FixedPoint shows as its decimals.
    s_uiSystem->setText(handle, lua.isNoneOrNil(2) ? "" : luaL_tolstring(L, 2, nullptr));
    return 0;
}

int LuaAPI::UI_SetProgress(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) return 0;
    int handle = static_cast<int>(lua.toNumber(1));
    int value = static_cast<int>(toWhole(lua, 2));
    if (value < 0) value = 0;
    if (value > 100) value = 100;
    s_uiSystem->setProgress(handle, (uint8_t)value);
    return 0;
}

int LuaAPI::UI_GetProgress(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) {
        lua.pushNumber(0);
        return 1;
    }
    int handle = static_cast<int>(lua.toNumber(1));
    lua.pushNumber(static_cast<lua_Number>(s_uiSystem->getProgress(handle)));
    return 1;
}

int LuaAPI::UI_SetColor(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) return 0;
    int handle = static_cast<int>(lua.toNumber(1));
    uint8_t r = toByte(toWhole(lua, 2));
    uint8_t g = toByte(toWhole(lua, 3));
    uint8_t b = toByte(toWhole(lua, 4));
    s_uiSystem->setColor(handle, r, g, b);
    return 0;
}

int LuaAPI::UI_SetPosition(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) return 0;
    int handle = static_cast<int>(lua.toNumber(1));
    int16_t x = static_cast<int16_t>(toWhole(lua, 2));
    int16_t y = static_cast<int16_t>(toWhole(lua, 3));
    s_uiSystem->setPosition(handle, x, y);
    return 0;
}

int LuaAPI::UI_GetText(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) {
        lua.push("");
        return 1;
    }
    int handle = static_cast<int>(lua.toNumber(1));
    lua.push(eastl::string_view(s_uiSystem->getText(handle)));
    return 1;
}

int LuaAPI::UI_GetColor(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) {
        lua.pushNumber(0); lua.pushNumber(0); lua.pushNumber(0);
        return 3;
    }
    int handle = static_cast<int>(lua.toNumber(1));
    uint8_t r, g, b;
    s_uiSystem->getColor(handle, r, g, b);
    lua.pushNumber(r); lua.pushNumber(g); lua.pushNumber(b);
    return 3;
}

int LuaAPI::UI_GetPosition(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) {
        lua.pushNumber(0); lua.pushNumber(0);
        return 2;
    }
    int handle = static_cast<int>(lua.toNumber(1));
    int16_t x, y;
    s_uiSystem->getPosition(handle, x, y);
    lua.pushNumber(static_cast<lua_Number>(x));
    lua.pushNumber(static_cast<lua_Number>(y));
    return 2;
}

int LuaAPI::UI_SetSize(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) return 0;
    int handle = static_cast<int>(lua.toNumber(1));
    int16_t w = static_cast<int16_t>(toWhole(lua, 2));
    int16_t h = static_cast<int16_t>(toWhole(lua, 3));
    s_uiSystem->setSize(handle, w, h);
    return 0;
}

int LuaAPI::UI_GetSize(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) {
        lua.pushNumber(0); lua.pushNumber(0);
        return 2;
    }
    int handle = static_cast<int>(lua.toNumber(1));
    int16_t w, h;
    s_uiSystem->getSize(handle, w, h);
    lua.pushNumber(static_cast<lua_Number>(w));
    lua.pushNumber(static_cast<lua_Number>(h));
    return 2;
}

int LuaAPI::UI_SetProgressColors(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) return 0;
    int handle = static_cast<int>(lua.toNumber(1));
    uint8_t bgR = toByte(toWhole(lua, 2));
    uint8_t bgG = toByte(toWhole(lua, 3));
    uint8_t bgB = toByte(toWhole(lua, 4));
    uint8_t fR  = toByte(toWhole(lua, 5));
    uint8_t fG  = toByte(toWhole(lua, 6));
    uint8_t fB  = toByte(toWhole(lua, 7));
    s_uiSystem->setProgressColors(handle, bgR, bgG, bgB, fR, fG, fB);
    return 0;
}

int LuaAPI::UI_SetFrame(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1) || !lua.isNumber(2)) return 0;
    int handle = static_cast<int>(lua.toNumber(1));
    int frame = static_cast<int>(lua.toNumber(2));
    if (frame < 0) frame = 0;
    if (frame > 255) frame = 255;
    s_uiSystem->setFrame(handle, static_cast<uint8_t>(frame));
    return 0;
}

int LuaAPI::UI_GetFrame(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) {
        // pushNumber, not push: push(int) resolves to push(bool) - see the note
        // on every other integer return in this file.
        lua.pushNumber(-1);
        return 1;
    }
    int handle = static_cast<int>(lua.toNumber(1));
    lua.pushNumber(static_cast<lua_Number>(s_uiSystem->getFrame(handle)));
    return 1;
}

int LuaAPI::UI_PlayAnim(lua_State* L) {
    psyqo::Lua lua(L);
    bool plays = false;
#if PSXSPLASH_FEATURE_SPRITES
    const bool named = lua_type(L, 2) == LUA_TSTRING;
    if (s_uiSystem && s_spriteSystem && lua.isNumber(1)) {
        const int anim = named ? s_spriteSystem->animIndex(lua.toString(2)) : -1;
        const int restart = named || lua.isNil(2) ? 3 : 2;
        plays = (!named || anim >= 0) &&
                s_uiSystem->playAnim(static_cast<int>(lua.toNumber(1)), *s_spriteSystem, anim,
                                     lua.isBoolean(restart) && lua.toBoolean(restart));
    }
#endif
    lua.push(plays);
    return 1;
}

int LuaAPI::UI_StopAnim(lua_State* L) {
#if PSXSPLASH_FEATURE_SPRITES
    psyqo::Lua lua(L);
    if (s_uiSystem && lua.isNumber(1)) s_uiSystem->stopAnim(static_cast<int>(lua.toNumber(1)));
#endif
    return 0;
}

int LuaAPI::UI_IsAnimPlaying(lua_State* L) {
    psyqo::Lua lua(L);
    bool plays = false;
#if PSXSPLASH_FEATURE_SPRITES
    plays = s_uiSystem && lua.isNumber(1) && s_uiSystem->isAnimPlaying(static_cast<int>(lua.toNumber(1)));
#endif
    lua.push(plays);
    return 1;
}

int LuaAPI::UI_GetElementType(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) {
        lua.pushNumber(-1);
        return 1;
    }
    int handle = static_cast<int>(lua.toNumber(1));
    lua.pushNumber(static_cast<lua_Number>(static_cast<uint8_t>(s_uiSystem->getElementType(handle))));
    return 1;
}

int LuaAPI::UI_GetElementCount(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) {
        lua.pushNumber(0);
        return 1;
    }
    int canvasIdx = static_cast<int>(lua.toNumber(1));
    lua.pushNumber(static_cast<lua_Number>(s_uiSystem->getCanvasElementCount(canvasIdx)));
    return 1;
}

int LuaAPI::UI_GetElementByIndex(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1) || !lua.isNumber(2)) {
        lua.pushNumber(-1);
        return 1;
    }
    int canvasIdx = static_cast<int>(lua.toNumber(1));
    int elemIdx = static_cast<int>(lua.toNumber(2));
    int handle = s_uiSystem->getCanvasElementHandle(canvasIdx, elemIdx);
    lua.pushNumber(static_cast<lua_Number>(handle));
    return 1;
}

/*void renderLine(Renderer::OT& ot,
    Renderer::Balloc& balloc)
{

}*/

// parameters: UI_DrawLine({x1, y1}, {x2, y2}, {r, g, b})
int LuaAPI::UI_DrawLine(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_uiSystem || !lua.isTable(1) || !lua.isTable(2) || !lua.isTable(3)) return 0;

    // lua.rawGetI always goes: (table, index)

    // x1, y1
    lua.rawGetI(1, 1);
    uint16_t x1 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    lua.rawGetI(1, 2);
    uint16_t y1 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    // x2, y2
    lua.rawGetI(2, 1);
    uint16_t x2 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    lua.rawGetI(2, 2);
    uint16_t y2 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    // r, g, b
    lua.rawGetI(3, 1);
    uint8_t r = toByte(lua.checkNumber(-1));
    lua.pop();

    lua.rawGetI(3, 2);
    uint8_t g = toByte(lua.checkNumber(-1));
    lua.pop();

    lua.rawGetI(3, 3);
    uint8_t b = toByte(lua.checkNumber(-1));
    lua.pop();

    /*auto& frag = balloc.allocateFragment<psyqo::Prim::Rectangle>();
    frag.primitive.setColor(psyqo::Color{ .r = r, .g = g, .b = b });
    frag.primitive.position = { .x = x1, .y = y1 };
    frag.primitive.size = { .x = x2, .y = y2 };
    frag.primitive.setOpaque();
    ot.insert(frag, 0);*/

    //renderLine(nullptr, nullptr);

    auto& gpu = Renderer::GetInstance().getGPU();

    psyqo::Prim::GouraudLine thisLine;

    thisLine.pointA.x = x1;
    thisLine.pointA.y = y1;

    thisLine.pointB.x = x2;
    thisLine.pointB.y = y2;

    thisLine.setColorA(psyqo::Color{ r, g, b });
    thisLine.setColorB(psyqo::Color{ r, g, b });

    gpu.sendPrimitive(thisLine);

    return 0;
}

// parameters: UI_DrawTriangle({x1, y1}, {x2, y2}, {x3, y3}, {r1, g1, b1}, {r2, g2, b2}, {r3, g3, b3})
int LuaAPI::UI_DrawTriangle(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_uiSystem || !lua.isTable(1) || !lua.isTable(2) || !lua.isTable(3) || !lua.isTable(4) ||
        !lua.isTable(5) || !lua.isTable(6))
        return 0;

    // lua.rawGetI always goes: (table, index)

    // x1, y1
    lua.rawGetI(1, 1);
    uint16_t x1 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    lua.rawGetI(1, 2);
    uint16_t y1 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    // x2, y2
    lua.rawGetI(2, 1);
    uint16_t x2 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    lua.rawGetI(2, 2);
    uint16_t y2 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    // x3, y3
    lua.rawGetI(3, 1);
    uint16_t x3 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    lua.rawGetI(3, 2);
    uint16_t y3 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    // r1, g1, b1
    lua.rawGetI(4, 1);
    uint8_t r1 = toByte(lua.checkNumber(-1));
    lua.pop();

    lua.rawGetI(4, 2);
    uint8_t g1 = toByte(lua.checkNumber(-1));
    lua.pop();

    lua.rawGetI(4, 3);
    uint8_t b1 = toByte(lua.checkNumber(-1));
    lua.pop();

    // r2, g2, b2
    lua.rawGetI(5, 1);
    uint8_t r2 = toByte(lua.checkNumber(-1));
    lua.pop();

    lua.rawGetI(5, 2);
    uint8_t g2 = toByte(lua.checkNumber(-1));
    lua.pop();

    lua.rawGetI(5, 3);
    uint8_t b2 = toByte(lua.checkNumber(-1));
    lua.pop();

    // r3, g3, b3
    lua.rawGetI(6, 1);
    uint8_t r3 = toByte(lua.checkNumber(-1));
    lua.pop();

    lua.rawGetI(6, 2);
    uint8_t g3 = toByte(lua.checkNumber(-1));
    lua.pop();

    lua.rawGetI(6, 3);
    uint8_t b3 = toByte(lua.checkNumber(-1));
    lua.pop();

    /*auto& frag = balloc.allocateFragment<psyqo::Prim::Rectangle>();
    frag.primitive.setColor(psyqo::Color{ .r = r, .g = g, .b = b });
    frag.primitive.position = { .x = x1, .y = y1 };
    frag.primitive.size = { .x = x2, .y = y2 };
    frag.primitive.setOpaque();
    ot.insert(frag, 0);*/

    //renderLine(nullptr, nullptr);

    auto& gpu = Renderer::GetInstance().getGPU();

    psyqo::Prim::GouraudTriangle thisTri;

    thisTri.pointA.x = x1;
    thisTri.pointA.y = y1;

    thisTri.pointB.x = x2;
    thisTri.pointB.y = y2;

    thisTri.pointC.x = x3;
    thisTri.pointC.y = y3;

    thisTri.setColorA(psyqo::Color{ r1, g1, b1 });
    thisTri.setColorB(psyqo::Color{ r2, g2, b2 });
    thisTri.setColorC(psyqo::Color{ r3, g3, b3 });

    gpu.sendPrimitive(thisTri);

    return 0;
}

namespace {

// t[1], t[2] (and t[3]) of the table at idx, as integers.
int32_t tableInt(psyqo::Lua& lua, int idx, int i) {
    lua.rawGetI(idx, i);
    int32_t v = (int32_t)lua.checkNumber(-1);
    lua.pop();
    return v;
}

psyqo::Color tableColor(psyqo::Lua& lua, int idx) {
    return psyqo::Color{.r = toByte(tableInt(lua, idx, 1)),
                        .g = toByte(tableInt(lua, idx, 2)),
                        .b = toByte(tableInt(lua, idx, 3))};
}

// Missing sheets already logged, so a script drawing one every frame prints
// its name once.
uitextri::ReportedNames s_missingSheets;

}  // namespace

// parameters: UI.DrawTexturedTriangle(sheet, p1, p2, p3, uv1, uv2, uv3 [, c1, c2, c3] [, blend])
// sheet is a sprite sheet's name or index. p* are {x, y} screen points, uv*
// {u, v} texels from the sheet texture's top-left, c* {r, g, b} tints (all
// three or none; none is 128, the plain texture). blend is "half", "add",
// "subtract", "addQuarter" or 1-4; omitted, "opaque" or 0 is opaque. A
// textured triangle blends only the texels with STP set: the editor's sprite
// sheet "Semi-transparent" option. An unknown sheet draws a flat magenta
// triangle and logs its name once.
int LuaAPI::UI_DrawTexturedTriangle(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_uiSystem || !lua.isTable(2) || !lua.isTable(3) || !lua.isTable(4) || !lua.isTable(5) || !lua.isTable(6) ||
        !lua.isTable(7))
        return 0;

    psyqo::Vertex p[3];
    uint8_t u[3], v[3];
    int32_t uvRel[3][2];
    for (int i = 0; i < 3; i++) {
        p[i].x = (int16_t)tableInt(lua, 2 + i, 1);
        p[i].y = (int16_t)tableInt(lua, 2 + i, 2);
        uvRel[i][0] = tableInt(lua, 5 + i, 1);
        uvRel[i][1] = tableInt(lua, 5 + i, 2);
    }

    // Colours are three tables or none; the blend follows them or the UVs.
    psyqo::Color c[3] = {{.r = 128, .g = 128, .b = 128}, {.r = 128, .g = 128, .b = 128}, {.r = 128, .g = 128, .b = 128}};
    int blendArg = 8;
    if (lua.isTable(8)) {
        if (!lua.isTable(9) || !lua.isTable(10)) return luaL_error(L, "UI.DrawTexturedTriangle: give all three colours or none");
        for (int i = 0; i < 3; i++) c[i] = tableColor(lua, 8 + i);
        blendArg = 11;
    }
    UIBlend blend = UIBlend::Opaque;
    if (lua_type(L, blendArg) == LUA_TSTRING) blend = uitextri::blendFromName(lua.toString(blendArg));
    else if (lua_type(L, blendArg) == LUA_TNUMBER) blend = uitextri::blendFromCode((int32_t)lua.toNumber(blendArg));

    // The sheet, by name or index. lua_type, not isString: a number is a
    // string to lua_isstring.
    const SpriteSheet* sheet = nullptr;
    const char* name = nullptr;
    int32_t index = -1;
    if (lua_type(L, 1) == LUA_TSTRING) {
        name = lua.toString(1);
#if PSXSPLASH_FEATURE_SPRITES
        if (s_spriteSystem) index = s_spriteSystem->sheetIndex(name);
#endif
    } else {
        index = (int32_t)lua.toNumber(1);
    }
#if PSXSPLASH_FEATURE_SPRITES
    if (s_spriteSystem) sheet = s_spriteSystem->sheet(index);
#endif

    auto& gpu = Renderer::GetInstance().getGPU();

    if (!sheet) {
        // Untextured, the primitive takes its blend from the draw mode: set it.
        if (name ? s_missingSheets.first(uitextri::nameKey(name)) : s_missingSheets.first(uitextri::indexKey(index))) {
            if (name) printf("UI.DrawTexturedTriangle: no sprite sheet named '%s', drawing magenta\n", name);
            else printf("UI.DrawTexturedTriangle: no sprite sheet %d, drawing magenta\n", (int)index);
        }
        psyqo::Prim::Triangle tri(psyqo::Color{.r = 255, .g = 0, .b = 255});
        tri.pointA = p[0];
        tri.pointB = p[1];
        tri.pointC = p[2];
        if (blend == UIBlend::Opaque) {
            tri.setOpaque();
        } else {
            psyqo::Prim::TPage tp;
            tp.attr.set(static_cast<psyqo::Prim::TPageAttr::SemiTrans>(uiblend::gpuMode(blend)));
            gpu.sendPrimitive(tp);
            tri.setSemiTrans();
        }
        gpu.sendPrimitive(tri);
        return 0;
    }

    for (int i = 0; i < 3; i++) {
        u[i] = uitextri::texCoord(sheet->u0, uvRel[i][0]);
        v[i] = uitextri::texCoord(sheet->v0, uvRel[i][1]);
    }

    psyqo::PrimPieces::TPageAttr tpage = SpriteSystem::makeTPage(*sheet);
    if (blend != UIBlend::Opaque)
        tpage.set(static_cast<psyqo::Prim::TPageAttr::SemiTrans>(uiblend::gpuMode(blend)));

    psyqo::Prim::GouraudTexturedTriangle tri;
    tri.pointA = p[0];
    tri.pointB = p[1];
    tri.pointC = p[2];
    tri.uvA.u = u[0]; tri.uvA.v = v[0];
    tri.uvB.u = u[1]; tri.uvB.v = v[1];
    tri.uvC.u = u[2]; tri.uvC.v = v[2];
    tri.tpage = tpage;
    tri.clutIndex = psyqo::PrimPieces::ClutIndex(sheet->clutX, sheet->clutY);
    tri.setColorA(c[0]);
    tri.setColorB(c[1]);
    tri.setColorC(c[2]);
    if (blend == UIBlend::Opaque) tri.setOpaque();
    else tri.setSemiTrans();
    gpu.sendPrimitive(tri);

    return 0;
}

}  // namespace psxsplash
