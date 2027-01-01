#include "../luaapi.hh"
#include "../camera.hh"
#include "../gtemath.hh"
#include "../luautility.hh"
#include "../scenemanager.hh"
#include "../screenfx.hh"
#include "helpers.hh"

#include <psyqo/atan2.hh>
#include <psyqo/soft-math.hh>

namespace psxsplash {

void LuaAPI::RegisterCamera(psyqo::Lua& L) {
    // ========================================================================
    // CAMERA API
    // ========================================================================
    L.newTable();  // Camera table
    
    L.push(Camera_GetPosition);
    L.setField(-2, "GetPosition");
    
    L.push(Camera_SetPosition);
    L.setField(-2, "SetPosition");
    
    L.push(Camera_GetRotation);
    L.setField(-2, "GetRotation");
    
    L.push(Camera_SetRotation);
    L.setField(-2, "SetRotation");

    L.push(Camera_GetForward);
    L.setField(-2, "GetForward");

    L.push(Camera_MoveForward);
    L.setField(-2, "MoveForward");

    L.push(Camera_MoveBackward);
    L.setField(-2, "MoveBackward");

    L.push(Camera_MoveLeft);
    L.setField(-2, "MoveLeft");

    L.push(Camera_MoveRight);
    L.setField(-2, "MoveRight");
    
    L.push(Camera_FollowPsxPlayer);
    L.setField(-2, "FollowPsxPlayer");

    L.push(Camera_SetFollowTarget);
    L.setField(-2, "SetFollowTarget");

    L.push(Camera_GetFollowTarget);
    L.setField(-2, "GetFollowTarget");

    L.push(Camera_ClearFollowTarget);
    L.setField(-2, "ClearFollowTarget");

    L.push(Camera_LookAt);
    L.setField(-2, "LookAt");

    L.push(Camera_GetH);
    L.setField(-2, "GetH");

    L.push(Camera_SetH);
    L.setField(-2, "SetH");
    
    L.setGlobal("Camera");
}

void LuaAPI::RegisterScreen(psyqo::Lua& L) {
    // ========================================================================
    // SCREEN API - fades, flash, shake, letterbox and trail
    // ========================================================================
    L.newTable();

    L.push(Screen_FadeOut);
    L.setField(-2, "FadeOut");

    L.push(Screen_FadeIn);
    L.setField(-2, "FadeIn");

    L.push(Screen_Flash);
    L.setField(-2, "Flash");

    L.push(Screen_Shake);
    L.setField(-2, "Shake");

    L.push(Screen_Letterbox);
    L.setField(-2, "Letterbox");

    L.push(Screen_Trail);
    L.setField(-2, "Trail");

    L.push(Screen_IsFading);
    L.setField(-2, "IsFading");

    L.setGlobal("Screen");
}

// ============================================================================
// CAMERA API IMPLEMENTATION
// ============================================================================

int LuaAPI::Camera_GetPosition(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (s_sceneManager) {
        auto& pos = s_sceneManager->getCamera().GetPosition();
        PushVec3(lua, pos.x, pos.y, pos.z);
    } else {
        PushVec3(lua, psyqo::FixedPoint<12>(0), psyqo::FixedPoint<12>(0), psyqo::FixedPoint<12>(0));
    }
    return 1;
}

int LuaAPI::Camera_SetPosition(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!s_sceneManager || !lua.isTable(1)) return 0;
    
    psyqo::FixedPoint<12> x, y, z;
    ReadVec3(lua, 1, x, y, z);
    s_sceneManager->getCamera().SetPosition(x, y, z);
    return 0;
}

int LuaAPI::Camera_GetRotation(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (s_sceneManager) {
        psyqo::FixedPoint<12> rotX = psyqo::FixedPoint<12>(static_cast<int32_t>(s_sceneManager->getCamera().GetAngleX() * 4), psyqo::FixedPoint<12>::RAW);
        psyqo::FixedPoint<12> rotY = psyqo::FixedPoint<12>(static_cast<int32_t>(s_sceneManager->getCamera().GetAngleY() * 4), psyqo::FixedPoint<12>::RAW);
        psyqo::FixedPoint<12> rotZ = psyqo::FixedPoint<12>(static_cast<int32_t>(s_sceneManager->getCamera().GetAngleZ() * 4), psyqo::FixedPoint<12>::RAW);

        PushVec3(lua, rotX, rotY, rotZ);
    } else {
        // Mirror Camera_GetPosition behavior when no scene manager is available.
        PushVec3(lua, psyqo::FixedPoint<12>(0), psyqo::FixedPoint<12>(0), psyqo::FixedPoint<12>(0));
    }
    return 1;
}

int LuaAPI::Camera_SetRotation(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!s_sceneManager || !lua.isTable(1)) return 0;
    
    // Accept three angles in pi-units (e.g., 0.5 = π/2 = 90 deg)
    // This matches psyqo::Angle convention used by the engine.
    psyqo::FixedPoint<12> x, y, z;
    ReadVec3(lua, 1, x, y, z);

    // Convert to Angle (FixedPoint<10>) 
    psyqo::Angle rx, ry, rz;
    rx.value = x.value >> 2;
    ry.value = y.value >> 2;
    rz.value = z.value >> 2;

    s_sceneManager->getCamera().SetRotation(rx, ry, rz);
    return 0;
}

int LuaAPI::Camera_GetForward(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_sceneManager) {
        psyqo::FixedPoint<12> zero(0);
        PushVec3(lua, zero, zero, zero);
        return 1;
    }
    psyqo::Matrix33 camRotationMatrix = s_sceneManager->getCamera().GetRotation();

    psyqo::FixedPoint<12> fwdX = camRotationMatrix.vs[2].x;
    psyqo::FixedPoint<12> fwdY = camRotationMatrix.vs[2].y;
    psyqo::FixedPoint<12> fwdZ = camRotationMatrix.vs[2].z;

    PushVec3(lua, fwdX, fwdY, fwdZ);
    return 1;
}

// Moves the camera by argument 1 along one of its own axes: row 0 is right, row 2 forward.
static int moveCamera(lua_State* L, SceneManager* sceneManager, int row, int sign) {
    psyqo::Lua lua(L);
    if (!sceneManager || lua.isNoneOrNil(1)) return 0;

    const psyqo::FixedPoint<12> step = readFP(lua, 1);
    auto& cam = sceneManager->getCamera();
    const psyqo::Vec3 axis = cam.GetRotation().vs[row];
    const psyqo::Vec3 pos = cam.GetPosition();
    cam.SetPosition(pos.x + axis.x * step * sign, pos.y + axis.y * step * sign, pos.z + axis.z * step * sign);
    return 0;
}

int LuaAPI::Camera_MoveForward(lua_State* L) { return moveCamera(L, s_sceneManager, 2, 1); }

int LuaAPI::Camera_MoveBackward(lua_State* L) { return moveCamera(L, s_sceneManager, 2, -1); }

int LuaAPI::Camera_MoveLeft(lua_State* L) { return moveCamera(L, s_sceneManager, 0, -1); }

int LuaAPI::Camera_MoveRight(lua_State* L) { return moveCamera(L, s_sceneManager, 0, 1); }

int LuaAPI::Camera_FollowPsxPlayer(lua_State* L) {
    psyqo::Lua lua(L);

    if (s_sceneManager && lua.isBoolean(1)) {
        s_sceneManager->setCameraFollowPlayer(lua.toBoolean(1));
        if (lua.toBoolean(1)) {
            s_sceneManager->setCameraFollowActor(SceneManager::PLAYER_ACTOR_ID);
        }
    }
    return 0;
}

int LuaAPI::Camera_SetFollowTarget(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1)) return 0;

    uint16_t actorId = ReadActorId(lua, 1);
    s_sceneManager->setCameraFollowActor(actorId);
    return 0;
}

int LuaAPI::Camera_GetFollowTarget(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) {
        lua.push();
        return 1;
    }

    uint16_t actorId = s_sceneManager->getCameraFollowActor();
    if (!s_sceneManager->isValidActor(actorId)) {
        lua.push();
        return 1;
    }

    PushActor(lua, actorId);
    return 1;
}

int LuaAPI::Camera_ClearFollowTarget(lua_State* L) {
    psyqo::Lua lua(L);
    (void)lua;
    if (s_sceneManager) {
        s_sceneManager->setCameraFollowPlayer(false);
    }
    return 0;
}

int LuaAPI::Camera_LookAt(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!s_sceneManager) return 0;
    
    psyqo::FixedPoint<12> tx, ty, tz;
    
    // A FixedPoint is a table too: there it is the x of x, y, z.
    if (lua.isTable(1) && !IsFixedPointSafe(lua, 1)) {
        ReadVec3(lua, 1, tx, ty, tz);
    } else {
        tx = lua.isNoneOrNil(1) ? psyqo::FixedPoint<12>() : readFP(lua, 1);
        ty = lua.isNoneOrNil(2) ? psyqo::FixedPoint<12>() : readFP(lua, 2);
        tz = lua.isNoneOrNil(3) ? psyqo::FixedPoint<12>() : readFP(lua, 3);
    }
    
    auto& cam = s_sceneManager->getCamera();
    auto& pos = cam.GetPosition();
    
    // Compute direction vector from camera to target
    auto dx = tx - pos.x;
    auto dy = ty - pos.y;
    auto dz = tz - pos.z;

    // Horizontal distance, for pitch. SoftMath::squareRoot keeps the fixed-point
    // scale, so its result shares units with dy and atan2 sees a consistent pair.
    auto horizDist = psyqo::SoftMath::squareRoot(dx * dx + dz * dz);

    // Yaw: the engine's own forward vector is (sin(yaw), *, cos(yaw)) - see the
    // line-of-sight direction in SceneManager - so yaw is atan2(dx, dz).
    // Pitch: look-down decrements playerRotationX in Controls, so positive pitch
    // is up. World Y points down, so a target above the camera has dy < 0 and
    // wants atan2(-dy, horizDist).
    psyqo::Angle yaw = psyqo::atan2(dx.raw(), dz.raw());
    psyqo::Angle pitch = psyqo::atan2(-dy.raw(), horizDist.raw());

    // Same entry point first-person aiming uses, so the result stays consistent
    // with the player-driven camera by construction.
    cam.SetRotation(pitch, yaw, psyqo::Angle());
    return 0;
}

int LuaAPI::Camera_GetH(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) { lua.pushNumber(120); return 1; }
    lua.pushNumber(static_cast<lua_Number>(s_sceneManager->getCamera().GetProjectionH()));
    return 1;
}

int LuaAPI::Camera_SetH(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) return 0;
    int32_t h = static_cast<int32_t>(lua.toNumber(1));
    if (h < 1) h = 1;
    if (h > 1024) h = 1024;
    s_sceneManager->getCamera().SetProjectionH(h);
    return 0;
}

// ============================================================================
// SCREEN API IMPLEMENTATION
// ============================================================================

static uint8_t screenByte(psyqo::Lua& lua, int i) {
    int32_t v = lua.isNumber(i) ? static_cast<int32_t>(lua.toNumber(i)) : 0;
    return static_cast<uint8_t>(v < 0 ? 0 : v > 255 ? 255 : v);
}

static int32_t screenInt(psyqo::Lua& lua, int i) {
    return lua.isNumber(i) ? static_cast<int32_t>(lua.toNumber(i)) : 0;
}

int LuaAPI::Screen_FadeOut(lua_State* L) {
    psyqo::Lua lua(L);
    ScreenFx::get().state().fadeOut(screenByte(lua, 1), screenByte(lua, 2), screenByte(lua, 3), screenInt(lua, 4));
    return 0;
}

int LuaAPI::Screen_FadeIn(lua_State* L) {
    psyqo::Lua lua(L);
    ScreenFx::get().state().fadeIn(screenInt(lua, 1));
    return 0;
}

int LuaAPI::Screen_Flash(lua_State* L) {
    psyqo::Lua lua(L);
    ScreenFx::get().state().startFlash(screenByte(lua, 1), screenByte(lua, 2), screenByte(lua, 3), screenInt(lua, 4));
    return 0;
}

int LuaAPI::Screen_Shake(lua_State* L) {
    psyqo::Lua lua(L);
    ScreenFx::get().state().startShake(screenInt(lua, 1), screenInt(lua, 2));
    return 0;
}

int LuaAPI::Screen_Letterbox(lua_State* L) {
    psyqo::Lua lua(L);
    auto& fx = ScreenFx::get();
    fx.state().startLetterbox(screenInt(lua, 1), screenInt(lua, 2), fx.height());
    return 0;
}

int LuaAPI::Screen_Trail(lua_State* L) {
    psyqo::Lua lua(L);
    ScreenFx::get().trail(screenInt(lua, 1));
    return 0;
}

int LuaAPI::Screen_IsFading(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(ScreenFx::get().state().isFading());
    return 1;
}

}  // namespace psxsplash
