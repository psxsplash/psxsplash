#include "../luaapi.hh"
#include "../gameobject.hh"
#include "../luautility.hh"
#include "../scenemanager.hh"
#include "helpers.hh"

#include <psyqo/atan2.hh>
#include <psyqo/xprintf.h>

namespace psxsplash {

void LuaAPI::RegisterEntity(psyqo::Lua& L) {
    // ========================================================================
    // ENTITY API
    // ========================================================================
    L.newTable();  // Entity table
    
    L.push(Entity_FindByScriptIndex);
    L.setField(-2, "FindByScriptIndex");
    
    L.push(Entity_FindByIndex);
    L.setField(-2, "FindByIndex");
    
    L.push(Entity_Find);
    L.setField(-2, "Find");
    
    L.push(Entity_GetCount);
    L.setField(-2, "GetCount");
    
    L.push(Entity_SetActive);
    L.setField(-2, "SetActive");
    
    L.push(Entity_IsActive);
    L.setField(-2, "IsActive");
    
    L.push(Entity_SetVisible);
    L.setField(-2, "SetVisible");
    
    L.push(Entity_IsVisible);
    L.setField(-2, "IsVisible");
    
    L.push(Entity_GetPosition);
    L.setField(-2, "GetPosition");
    
    L.push(Entity_SetPosition);
    L.setField(-2, "SetPosition");
    
    L.push(Entity_GetRotationY);
    L.setField(-2, "GetRotationY");
    
    L.push(Entity_SetRotationY);
    L.setField(-2, "SetRotationY");

    L.push(Entity_SetRotation);
    L.setField(-2, "SetRotation");

    L.push(Entity_GetForward);
    L.setField(-2, "GetForward");

    L.push(Entity_GetRight);
    L.setField(-2, "GetRight");

    L.push(Entity_GetUp);
    L.setField(-2, "GetUp");

    L.push(Entity_MoveForward);
    L.setField(-2, "MoveForward");

    L.push(Entity_MoveBackward);
    L.setField(-2, "MoveBackward");

    L.push(Entity_MoveLeft);
    L.setField(-2, "MoveLeft");

    L.push(Entity_MoveRight);
    L.setField(-2, "MoveRight");

    L.push(Entity_MoveUp);
    L.setField(-2, "MoveUp");

    L.push(Entity_MoveDown);
    L.setField(-2, "MoveDown");
    
    L.push(Entity_ForEach);
    L.setField(-2, "ForEach");

    L.push(Entity_SetUVOffset);
    L.setField(-2, "SetUVOffset");
    
    L.push(Entity_SetUVs);
    L.setField(-2, "SetUVs");

    L.push(Entity_SetTPage);
    L.setField(-2, "SetTPage");

    L.push(Entity_SetParent);
    L.setField(-2, "SetParent");

    L.setGlobal("Entity");
}

// ============================================================================
// ENTITY API IMPLEMENTATION
// ============================================================================

int LuaAPI::Entity_FindByScriptIndex(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!s_sceneManager || !lua.isNumber(1)) {
        lua.push();
        return 1;
    }
    
    // Find first object with matching luaFileIndex
    int16_t luaIdx = static_cast<int16_t>(lua.toNumber(1));
    for (size_t i = 0; i < s_sceneManager->getGameObjectCount(); i++) {
        auto* go = s_sceneManager->getGameObject(static_cast<uint16_t>(i));
        if (go && go->luaFileIndex == luaIdx) {
            lua.push(reinterpret_cast<uint8_t*>(go));
            lua.rawGet(LUA_REGISTRYINDEX);
            if (lua.isTable(-1)) return 1;
            lua.pop();
        }
    }
    
    lua.push();
    return 1;
}

int LuaAPI::Entity_FindByIndex(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!lua.isNumber(1)) {
        lua.push();
        return 1;
    }
    
    int index = static_cast<int>(lua.toNumber(1));
    
    if (s_sceneManager) {
        GameObject* go = s_sceneManager->getGameObject(static_cast<uint16_t>(index));
        if (go) {
            lua.push(reinterpret_cast<uint8_t*>(go));
            lua.rawGet(LUA_REGISTRYINDEX);
            if (lua.isTable(-1)) {
                return 1;
            }
            lua.pop();
        }
    }
    
    lua.push();
    return 1;
}

int LuaAPI::Entity_Find(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_sceneManager) {
        lua.push();
        return 1;
    }

    // Accept number (index) or string (name lookup) for backwards compat
    // Check isNumber FIRST - in Lua, numbers pass isString too.
    if (lua.isNumber(1)) {
        int index = static_cast<int>(lua.toNumber(1));
        GameObject* go = s_sceneManager->getGameObject(static_cast<uint16_t>(index));
        if (go) {
            lua.push(reinterpret_cast<uint8_t*>(go));
            lua.rawGet(LUA_REGISTRYINDEX);
            if (lua.isTable(-1)) return 1;
            lua.pop();
        }
    } else if (lua.isString(1)) {
        const char* name = lua.toString(1);
        GameObject* go = s_sceneManager->findObjectByName(name);
        if (go) {
            lua.push(reinterpret_cast<uint8_t*>(go));
            lua.rawGet(LUA_REGISTRYINDEX);
            if (lua.isTable(-1)) return 1;
            lua.pop();
        }
    }

    lua.push();
    return 1;
}

int LuaAPI::Entity_GetCount(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (s_sceneManager) {
        lua.pushNumber(static_cast<lua_Number>(s_sceneManager->getScriptObjectCount()));
    } else {
        lua.pushNumber(0);
    }
    return 1;
}


int LuaAPI::Entity_SetActive(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!lua.isTable(1)) {
        return 0;
    }
    
    lua.getField(1, "__cpp_ptr");
    auto go = lua.toUserdata<GameObject>(-1);
    lua.pop();
    
    bool active = lua.toBoolean(2);
    
    if (go && s_sceneManager) {
        s_sceneManager->setObjectActive(go, active);
    }
    
    return 0;
}

int LuaAPI::Entity_IsActive(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!lua.isTable(1)) {
        lua.push(false);
        return 1;
    }
    
    lua.getField(1, "__cpp_ptr");
    auto go = lua.toUserdata<GameObject>(-1);
    lua.pop();
    
    if (go) {
        lua.push(go->isActive());
    } else {
        lua.push(false);
    }
    
    return 1;
}

int LuaAPI::Entity_SetVisible(lua_State* L) {
    psyqo::Lua lua(L);
    if (!lua.isTable(1)) return 0;
    lua.getField(1, "__cpp_ptr");
    auto go = lua.toUserdata<GameObject>(-1);
    lua.pop();
    if (go) go->setVisible(lua.toBoolean(2));
    return 0;
}

int LuaAPI::Entity_IsVisible(lua_State* L) {
    psyqo::Lua lua(L);
    GameObject* go = nullptr;
    if (lua.isTable(1)) {
        lua.getField(1, "__cpp_ptr");
        go = lua.toUserdata<GameObject>(-1);
        lua.pop();
    }
    lua.push(go && go->isVisible());
    return 1;
}

int LuaAPI::Entity_GetPosition(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!lua.isTable(1)) {
        lua.push();
        return 1;
    }
    
    lua.getField(1, "__cpp_ptr");
    auto go = lua.toUserdata<GameObject>(-1);
    lua.pop();
    
    if (go) {
        PushVec3(lua, go->position.x, go->position.y, go->position.z);
        return 1;
    }
    
    lua.push();
    return 1;
}

int LuaAPI::Entity_SetPosition(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!lua.isTable(1) || !lua.isTable(2)) {
        return 0;
    }
    
    lua.getField(1, "__cpp_ptr");
    auto go = lua.toUserdata<GameObject>(-1);
    lua.pop();
    
    if (!go) return 0;
    
    psyqo::FixedPoint<12> x, y, z;
    ReadVec3(lua, 2, x, y, z);

    LuaUtility::SetPosition(go,x,y,z);
    
    return 0;
}

int LuaAPI::Entity_GetRotationY(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!lua.isTable(1)) {
        lua.pushNumber(0);
        return 1;
    }
    
    lua.getField(1, "__cpp_ptr");
    auto go = lua.toUserdata<GameObject>(-1);
    lua.pop();
    
    if (!go) { lua.pushNumber(0); return 1; }
    
    // Y rotation matrix: vs[0].x = cos(θ), vs[0].z = sin(θ)
    int32_t sinRaw = go->rotation.vs[0].z.raw();
    int32_t cosRaw = go->rotation.vs[0].x.raw();
    
    lua.push(LuaUtility::ToFp12(psyqo::atan2(sinRaw, cosRaw)));
    return 1;
}

int LuaAPI::Entity_SetRotationY(lua_State* L) {
    psyqo::Lua lua(L);

    if (!lua.isTable(1)) return 0;

    lua.getField(1, "__cpp_ptr");
    auto go = lua.toUserdata<GameObject>(-1);
    lua.pop();

    if (!go) return 0;

    // Accept FixedPoint or number, convert to Angle (FixedPoint<10>)
    setRotationY(go, readFP(lua, 2));
    return 0;
}

int LuaAPI::Entity_SetRotation(lua_State* L) {
    psyqo::Lua lua(L);

    if (!lua.isTable(1) || !lua.isTable(2)) return 0;

    lua.getField(1, "__cpp_ptr");
    auto go = lua.toUserdata<GameObject>(-1);
    lua.pop();

    if (!go) return 0;


    // Accept three angles in pi-units (e.g., 0.5 = π/2 = 90 deg)
    // This matches psyqo::Angle convention used by the engine.
    psyqo::FixedPoint<12> x, y, z;
    ReadVec3(lua, 2, x, y, z);
    go->rotation = RotationFromPiUnits(x, y, z);

    return 0;
}


int LuaAPI::Entity_GetForward(lua_State* L) {
    psyqo::Lua lua(L);

    if (!lua.isTable(1)) return 0;

    lua.getField(1, "__cpp_ptr");
    auto go = lua.toUserdata<GameObject>(-1);
    lua.pop();

    if (!go) {
        psyqo::FixedPoint<12> zero(0);
        PushVec3(lua, zero, zero, zero);
        return 1;
    }

    psyqo::Vec3 directionVector = LuaUtility::GetForward(go->rotation);

    PushVec3(lua, directionVector.x, directionVector.y, directionVector.z);
    return 1;
}

int LuaAPI::Entity_GetRight(lua_State* L) {
    psyqo::Lua lua(L);

    if (!lua.isTable(1)) return 0;

    lua.getField(1, "__cpp_ptr");
    auto go = lua.toUserdata<GameObject>(-1);
    lua.pop();

    if (!go) {
        psyqo::FixedPoint<12> zero(0);
        PushVec3(lua, zero, zero, zero);
        return 1;
    }

    psyqo::Vec3 directionVector = LuaUtility::GetRight(go->rotation);

    PushVec3(lua, directionVector.x, directionVector.y, directionVector.z);
    return 1;
}

int LuaAPI::Entity_GetUp(lua_State* L) {
    psyqo::Lua lua(L);

    if (!lua.isTable(1)) return 0;

    lua.getField(1, "__cpp_ptr");
    auto go = lua.toUserdata<GameObject>(-1);
    lua.pop();

    if (!go) {
        psyqo::FixedPoint<12> zero(0);
        PushVec3(lua, zero, zero, zero);
        return 1;
    }

    psyqo::Vec3 directionVector = LuaUtility::GetUp(go->rotation);

    PushVec3(lua, directionVector.x, directionVector.y, directionVector.z);
    return 1;
}

int LuaAPI::Entity_MoveForward(lua_State* L) {
    psyqo::Lua lua(L);

    if (!lua.isTable(1)) return 0;

    lua.getField(1, "__cpp_ptr");

    auto go = lua.toUserdata<GameObject>(-1);

    lua.pop();

    if (!go) return 0;

    psyqo::FixedPoint<12> stepAmount = readFP(lua, 2);

    psyqo::Vec3 newPos = LuaUtility::GetForward(go->rotation) * stepAmount;
    newPos = newPos + go->position;

    LuaUtility::SetPosition(go,newPos);
   
    return 0;
}

int LuaAPI::Entity_MoveBackward(lua_State* L) {
    psyqo::Lua lua(L);

    if (!lua.isTable(1)) return 0;

    lua.getField(1, "__cpp_ptr");

    auto go = lua.toUserdata<GameObject>(-1);

    lua.pop();

    if (!go) return 0;

    psyqo::FixedPoint<12> stepAmount = readFP(lua, 2);

    psyqo::Vec3 newPos = LuaUtility::GetBackward(go->rotation) * stepAmount;
    newPos = newPos + go->position;

    LuaUtility::SetPosition(go,newPos);
   
    return 0;
}

int LuaAPI::Entity_MoveLeft(lua_State* L) {
    psyqo::Lua lua(L);

    if (!lua.isTable(1)) return 0;

    lua.getField(1, "__cpp_ptr");

    auto go = lua.toUserdata<GameObject>(-1);

    lua.pop();

    if (!go) return 0;

    psyqo::FixedPoint<12> stepAmount = readFP(lua, 2);

    psyqo::Vec3 newPos = LuaUtility::GetLeft(go->rotation) * stepAmount;
    newPos = newPos + go->position;

    LuaUtility::SetPosition(go,newPos);
   
    return 0;
}

int LuaAPI::Entity_MoveRight(lua_State* L) {
    psyqo::Lua lua(L);

    if (!lua.isTable(1)) return 0;

    lua.getField(1, "__cpp_ptr");

    auto go = lua.toUserdata<GameObject>(-1);

    lua.pop();

    if (!go) return 0;

    psyqo::FixedPoint<12> stepAmount = readFP(lua, 2);

    psyqo::Vec3 newPos = LuaUtility::GetRight(go->rotation) * stepAmount;
    newPos = newPos + go->position;

    LuaUtility::SetPosition(go,newPos);
   
    return 0;
}

int LuaAPI::Entity_MoveUp(lua_State* L) {
    psyqo::Lua lua(L);

    if (!lua.isTable(1)) return 0;

    lua.getField(1, "__cpp_ptr");

    auto go = lua.toUserdata<GameObject>(-1);

    lua.pop();

    if (!go) return 0;

    psyqo::FixedPoint<12> stepAmount = readFP(lua, 2);

    psyqo::Vec3 newPos = LuaUtility::GetUp(go->rotation) * stepAmount;
    newPos = newPos + go->position;

    LuaUtility::SetPosition(go,newPos);
   
    return 0;
}

int LuaAPI::Entity_MoveDown(lua_State* L) {
    psyqo::Lua lua(L);

    if (!lua.isTable(1)) return 0;

    lua.getField(1, "__cpp_ptr");

    auto go = lua.toUserdata<GameObject>(-1);

    lua.pop();

    if (!go) return 0;

    psyqo::FixedPoint<12> stepAmount = readFP(lua, 2);

    psyqo::Vec3 newPos = LuaUtility::GetDown(go->rotation) * stepAmount;
    newPos = newPos + go->position;

    LuaUtility::SetPosition(go,newPos);
   
    return 0;
}

int LuaAPI::Entity_ForEach(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!s_sceneManager || !lua.isFunction(1)) return 0;
    
    size_t count = s_sceneManager->getGameObjectCount();
    for (size_t i = 0; i < count; i++) {
        auto* go = s_sceneManager->getGameObject(static_cast<uint16_t>(i));
        if (!go || !go->isActive()) continue;
        
        // Push callback copy
        lua.copy(1);
        // Look up registered Lua table for this object (keyed by C++ pointer)
        lua.push(reinterpret_cast<uint8_t*>(go));
        lua.rawGet(LUA_REGISTRYINDEX);
        if (!lua.isTable(-1)) {
            lua.pop(2);  // pop non-table + callback copy
            continue;
        }
        lua.pushNumber(i);  // push index as second argument
        if (lua.pcall(2, 0) != LUA_OK) {
            printf("Entity.ForEach: %s\n", lua.optString(-1, "unknown error"));
            lua.pop();
        }
    }
    
    return 0;
}

int LuaAPI::Entity_SetUVOffset(lua_State* L) {
    psyqo::Lua lua(L);

    if (!lua.isTable(1)) return 0;

    lua.getField(1, "__cpp_ptr");
    auto go = lua.toUserdata<GameObject>(-1);
    lua.pop();

    if (!go) return 0;

    // Absolute UV offset applied non-destructively at render time (also the
    // field animated by TrackType::ObjectUVOffset). Unlike SetUVs, this leaves
    // the source polygon UVs untouched.
    int u = (int)lua.checkNumber(2);
    int v = (int)lua.checkNumber(3);

    go->uvOffset.u = (uint8_t)u;
    go->uvOffset.v = (uint8_t)v;

    return 0;
}

int LuaAPI::Entity_SetUVs(lua_State* L) {
    psyqo::Lua lua(L);

    if (!lua.isTable(1) || !lua.isTable(2))
    {
        return 0;
    }

    lua.getField(1, "__cpp_ptr");
    auto go = lua.toUserdata<GameObject>(-1);
    lua.pop();

    // get index 1 from table 2
    lua.rawGetI(2, 1);
    int xVal = (int)lua.checkNumber(-1);
    lua.pop();

    // get index 2 from table 2
    lua.rawGetI(2, 2);
    int yVal = (int)lua.checkNumber(-1);
    lua.pop();

    if (!go) return 0;

    // check if the gameobject has polygons
    if (go->isCompact())
    {
        // every triangle's UVs are in the faces, once
        CompactFace* faces = go->compactMesh->faces();
        for (int i = 0; i < go->compactMesh->faceCount; i++)
        {
            for (auto& uv : faces[i].uv)
            {
                uv.u += xVal;
                uv.v += yVal;
            }
        }
    }
    else if (go->polyCount > 0)
    {
        // alter the uvs of the polygons
        for (int i = 0; i < go->polyCount; i++)
        {
            go->polygons[i].uvA.u = (go->polygons[i].uvA.u + xVal);
            go->polygons[i].uvA.v = (go->polygons[i].uvA.v + yVal);

            go->polygons[i].uvB.u = (go->polygons[i].uvB.u + xVal);
            go->polygons[i].uvB.v = (go->polygons[i].uvB.v + yVal);

            go->polygons[i].uvC.u = (go->polygons[i].uvC.u + xVal);
            go->polygons[i].uvC.v = (go->polygons[i].uvC.v + yVal);
        }
    }

    return 0;
}

int LuaAPI::Entity_SetTPage(lua_State* L) {
    psyqo::Lua lua(L);

    if (!lua.isTable(1) || !lua.isTable(2))
    {
        return 0;
    }

    lua.getField(1, "__cpp_ptr");
    auto go = lua.toUserdata<GameObject>(-1);
    lua.pop();

    // get index 1 from table 2
    lua.rawGetI(2, 1);
    int xVal = (int)lua.checkNumber(-1);
    lua.pop();

    // get index 2 from table 2
    lua.rawGetI(2, 2);
    int yVal = (int)lua.checkNumber(-1);
    lua.pop();

    if (!go) return 0;

    // check if the gameobject has polygons
    if (go->isCompact())
    {
        CompactMaterial* materials = go->compactMesh->materials();
        for (int i = 0; i < go->compactMesh->materialCount; i++)
        {
            materials[i].tpage.setPageX(xVal);
            materials[i].tpage.setPageY(yVal);
        }
    }
    else if (go->polyCount > 0)
    {
        // change the texture page of the polygons
        for (int i = 0; i < go->polyCount; i++)
        {
            go->polygons[i].tpage.setPageX(xVal);
            go->polygons[i].tpage.setPageY(yVal);
        }
    }

    return 0;
}

int LuaAPI::Entity_SetParent(lua_State* L)
{
    psyqo::Lua lua(L);

    if (!lua.isTable(1) || !lua.isTable(2) || !lua.isTable(3))
        return 0;

    lua.getField(1, "__cpp_ptr");
    auto goParent = lua.toUserdata<GameObject>(-1);
    lua.pop();

    lua.getField(2, "__cpp_ptr");
    auto goChild = lua.toUserdata<GameObject>(-1);
    lua.pop();

    psyqo::FixedPoint<12> offX, offY, offZ;
    ReadVec3(lua, 3, offX, offY, offZ);

    if (!goParent || !goChild)
        return 0;

    //offX = psyqo::FixedPoint<12>(0.025_fp);
    //offY = psyqo::FixedPoint<12>(0.025_fp);
    //offZ = psyqo::FixedPoint<12>(0.025_fp);

    psyqo::Vec3 localOffset = {
        .x = offX,
        .y = offY,
        .z = offZ,
    };

    psyqo::Vec3 worldOffset;

    worldOffset.x =
        psyqo::FixedPoint<12>(
            (goParent->rotation.vs[0].x * localOffset.x +
                goParent->rotation.vs[0].y * localOffset.y +
                goParent->rotation.vs[0].z * localOffset.z)
        );

    worldOffset.y =
        psyqo::FixedPoint<12>(
            (goParent->rotation.vs[1].x * localOffset.x +
                goParent->rotation.vs[1].y * localOffset.y +
                goParent->rotation.vs[1].z * localOffset.z)
        );

    worldOffset.z =
        psyqo::FixedPoint<12>(
            (goParent->rotation.vs[2].x * localOffset.x +
                goParent->rotation.vs[2].y * localOffset.y +
                goParent->rotation.vs[2].z * localOffset.z)
        );

    // Its bounds move with it, for culling.
    LuaUtility::SetPosition(goChild, goParent->position.x + worldOffset.x, goParent->position.y + worldOffset.y,
                            goParent->position.z + worldOffset.z);

    goChild->rotation = goParent->rotation;

    return 0;
}

}  // namespace psxsplash
