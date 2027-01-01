#include "../luaapi.hh"
#include "../controls.hh"
#include "../luautility.hh"
#include "../scenemanager.hh"
#include "helpers.hh"

namespace psxsplash {

// PlayerProperty values (Player.SetProperty / GetProperty).
enum : int {
    kPlayerMoveSpeed,
    kPlayerSprintSpeed,
    kPlayerTurnSpeed,
    kPlayerSprintMode,
    kPlayerJumpVelocity,
    kPlayerGravity,
};

void LuaAPI::RegisterPlayer(psyqo::Lua& L) {
    // ========================================================================
    // PLAYER API
    // ========================================================================

    L.newTable();  
    
    L.push(Player_SetPosition);
    L.setField(-2, "SetPosition");

    L.push(Player_GetPosition);
    L.setField(-2, "GetPosition");

    L.push(Player_SetRotation);
    L.setField(-2, "SetRotation");

    L.push(Player_GetRotation);
    L.setField(-2, "GetRotation");

    L.push(Player_SetMoveYaw);
    L.setField(-2, "SetMoveYaw");
    L.push(Player_GetMoveDirection);
    L.setField(-2, "GetMoveDirection");
    L.push(Player_IsGrounded);
    L.setField(-2, "IsGrounded");
    L.push(Player_GetVerticalSpeed);
    L.setField(-2, "GetVerticalSpeed");
    L.push(Player_SetVerticalSpeed);
    L.setField(-2, "SetVerticalSpeed");

    L.push(Player_SetAction);
    L.setField(-2, "SetAction");
    L.push(Player_GetAction);
    L.setField(-2, "GetAction");
    L.push(Player_ResetActions);
    L.setField(-2, "ResetActions");
    L.push(Player_SetProperty);
    L.setField(-2, "SetProperty");
    L.push(Player_GetProperty);
    L.setField(-2, "GetProperty");

    L.setGlobal("Player");

    // What Player.SetAction rebinds (playeractions.hh).
    {
        static const struct {
            const char* name;
            playeractions::Action action;
        } kActions[] = {
            {"Forward", playeractions::Forward},       {"Back", playeractions::Back},
            {"StrafeLeft", playeractions::StrafeLeft}, {"StrafeRight", playeractions::StrafeRight},
            {"TurnLeft", playeractions::TurnLeft},     {"TurnRight", playeractions::TurnRight},
            {"LookUp", playeractions::LookUp},         {"LookDown", playeractions::LookDown},
            {"Jump", playeractions::Jump},             {"Sprint", playeractions::Sprint},
            {"Interact", playeractions::Interact},
        };
        L.newTable();
        for (auto& a : kActions) {
            L.pushNumber(static_cast<lua_Number>(a.action));
            L.setField(-2, a.name);
        }
        L.setGlobal("PlayerAction");
    }

    // What Player.SetProperty sets.
    L.newTable();
    L.pushNumber(kPlayerMoveSpeed);
    L.setField(-2, "MoveSpeed");
    L.pushNumber(kPlayerSprintSpeed);
    L.setField(-2, "SprintSpeed");
    L.pushNumber(kPlayerTurnSpeed);
    L.setField(-2, "TurnSpeed");
    L.pushNumber(kPlayerSprintMode);
    L.setField(-2, "SprintMode");
    L.pushNumber(kPlayerJumpVelocity);
    L.setField(-2, "JumpVelocity");
    L.pushNumber(kPlayerGravity);
    L.setField(-2, "Gravity");
    L.setGlobal("PlayerProperty");

    L.newTable();
    L.pushNumber(static_cast<lua_Number>(playeractions::SprintMode::Hold));
    L.setField(-2, "Hold");
    L.pushNumber(static_cast<lua_Number>(playeractions::SprintMode::Toggle));
    L.setField(-2, "Toggle");
    L.setGlobal("PlayerSprint");
}

// ============================================================================
// PLAYER API IMPLEMENTATION
// ============================================================================

int LuaAPI::Player_SetPosition(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_sceneManager) return 0;
    
    // vec3
    if (lua.isTable(1) && !IsFixedPointSafe(lua, 1)) {
        psyqo::FixedPoint<12> x, y, z;
        ReadVec3(lua, 1, x, y, z);
        s_sceneManager->setPlayerPosition(x,y,z);
        return 0;
    }
    
    // Each a FixedPoint in world units, or a whole number of 1/4096ths of one,
    // as a position's _raw is: games written before FixedPoints were taken
    // here count on that.
    psyqo::FixedPoint<12> p[3];
    for (int i = 0; i < 3; i++) {
        if (IsFixedPointSafe(lua, i + 1)) p[i] = lua.toFixedPoint(i + 1);
        else if (lua.isNumber(i + 1)) p[i].value = static_cast<int32_t>(lua.toNumber(i + 1));
        else return 0;
    }
    s_sceneManager->setPlayerPosition(p[0], p[1], p[2]);

    return 0;
}

int LuaAPI::Player_GetPosition(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (s_sceneManager) {
        psyqo::Vec3 pos = s_sceneManager->getPlayerPosition();
        PushVec3(lua, pos.x, pos.y, pos.z);
    } else {
        PushVec3(lua, psyqo::FixedPoint<12>(0), psyqo::FixedPoint<12>(0), psyqo::FixedPoint<12>(0));
    }
    return 1;
}

int LuaAPI::Player_SetRotation(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_sceneManager || !lua.isTable(1)) return 0;
    
    psyqo::FixedPoint<12> x, y, z;
    ReadVec3(lua, 1, x, y, z);

    s_sceneManager->setPlayerRotation(x,y,z);
    
    return 0;
}

int LuaAPI::Player_GetRotation(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (s_sceneManager) {
        psyqo::Vec3 pos = s_sceneManager->getPlayerRotation();
        PushVec3(lua, pos.x, pos.y, pos.z);
    } else {
        PushVec3(lua, psyqo::FixedPoint<12>(0), psyqo::FixedPoint<12>(0), psyqo::FixedPoint<12>(0));
    }
    return 1;
}

int LuaAPI::Player_SetMoveYaw(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) return 0;
    if (lua.isNumber(1) || IsFixedPointSafe(lua, 1)) {
        s_sceneManager->setPlayerMoveYaw(psyqo::FixedPoint<10>(readFP(lua, 1)));
    } else {
        s_sceneManager->clearPlayerMoveYaw();
    }
    return 0;
}

int LuaAPI::Player_GetMoveDirection(lua_State* L) {
    psyqo::Lua lua(L);
    psyqo::Angle yaw;
    if (s_sceneManager && s_sceneManager->getPlayerMoveDirection(yaw)) {
        lua.push(LuaUtility::ToFp12(yaw));
    } else {
        lua.push();
    }
    return 1;
}

int LuaAPI::Player_IsGrounded(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(s_sceneManager && s_sceneManager->isPlayerGrounded());
    return 1;
}

int LuaAPI::Player_GetVerticalSpeed(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(psyqo::FixedPoint<12>(s_sceneManager ? s_sceneManager->getPlayerVerticalSpeed() : 0,
                                   psyqo::FixedPoint<12>::RAW));
    return 1;
}

int LuaAPI::Player_SetVerticalSpeed(lua_State* L) {
    psyqo::Lua lua(L);
    if (s_sceneManager && (lua.isNumber(1) || IsFixedPointSafe(lua, 1))) {
        s_sceneManager->setPlayerVerticalSpeed(readFP(lua, 1).value);
    }
    return 0;
}

// Player.SetAction(action, inputs): inputs is a list of Input constants, one
// Input constant, or nil to switch the action off.
int LuaAPI::Player_SetAction(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isNumber(1)) return 0;
    int action = static_cast<int>(lua.toNumber(1));
    if (action < 0 || action >= playeractions::ACTION_COUNT) return 0;
    uint32_t mask = 0;
    auto add = [&mask](lua_Number n) {
        if (n >= 0 && n < playeractions::INPUT_COUNT) mask |= playeractions::bit(static_cast<int>(n));
    };
    if (lua.isTable(2)) {
        size_t n = lua.rawLen(2);
        for (size_t i = 1; i <= n; i++) {
            lua.rawGetI(2, static_cast<int>(i));
            if (lua.isNumber(-1)) add(lua.toNumber(-1));
            lua.pop();
        }
    } else if (lua.isNumber(2)) {
        add(lua.toNumber(2));
    }
    s_sceneManager->playerBindings().set(static_cast<playeractions::Action>(action), mask);
    return 0;
}

// The inputs an action reads on player 1's pad, as a list (empty when off).
// Interact before any SetAction returns nil: each Interactable uses its own button.
int LuaAPI::Player_GetAction(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isNumber(1)) {
        lua.push();
        return 1;
    }
    int action = static_cast<int>(lua.toNumber(1));
    if (action < 0 || action >= playeractions::ACTION_COUNT) {
        lua.push();
        return 1;
    }
    if (action == playeractions::Interact && !s_sceneManager->playerBindings().isSet(playeractions::Interact)) {
        lua.push();
        return 1;
    }
    bool analog = inputmap::hasSticks(s_sceneManager->getControlsPlayer1().device());
    uint32_t mask = s_sceneManager->playerBindings().get(static_cast<playeractions::Action>(action), analog);
    lua.newTable();
    int n = 0;
    for (int in = 0; in < playeractions::INPUT_COUNT; in++) {
        if (!((mask >> in) & 1)) continue;
        lua.pushNumber(in);
        lua.rawSetI(-2, ++n);
    }
    return 1;
}

int LuaAPI::Player_ResetActions(lua_State* L) {
    if (s_sceneManager) s_sceneManager->playerBindings().reset();
    return 0;
}

// Player.SetProperty(property, value). MoveSpeed and SprintSpeed are engine
// units per 30fps frame (as Actor.SetMoveSpeed), TurnSpeed pi-units per frame at
// full stick, JumpVelocity units per second, Gravity units per second squared,
// SprintMode a PlayerSprint value. Every controller gets it, as the scene's
// settings do at load.
int LuaAPI::Player_SetProperty(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isNumber(1) || lua.isNoneOrNil(2)) return 0;
    int prop = static_cast<int>(lua.toNumber(1));
    if (prop == kPlayerJumpVelocity || prop == kPlayerGravity) {
        int32_t v = readFP(lua, 2).value;
        if (prop == kPlayerJumpVelocity) s_sceneManager->setPlayerJump(v, s_sceneManager->getPlayerGravity());
        else s_sceneManager->setPlayerJump(s_sceneManager->getPlayerJumpVelocity(), v);
        return 0;
    }
    for (int p = 1; p <= inputmap::MAX_PLAYERS; p++) {
        Controls* c = s_sceneManager->getControls(p);
        switch (prop) {
            case kPlayerMoveSpeed:
            case kPlayerSprintSpeed: {
                int32_t v = eastl::clamp<int32_t>(readFP(lua, 2).value, 0, 65535);
                psyqo::FixedPoint<12, uint16_t> fp(static_cast<uint16_t>(v), psyqo::FixedPoint<12, uint16_t>::RAW);
                if (prop == kPlayerMoveSpeed) c->setMoveSpeed(fp);
                else c->setSprintSpeed(fp);
                break;
            }
            case kPlayerTurnSpeed:
                c->setTurnSpeed(readFP(lua, 2).value);
                break;
            case kPlayerSprintMode:
                c->setSprintMode(static_cast<int>(lua.toNumber(2)) == 1 ? playeractions::SprintMode::Toggle
                                                                        : playeractions::SprintMode::Hold);
                break;
            default:
                return 0;
        }
    }
    return 0;
}

int LuaAPI::Player_GetProperty(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isNumber(1)) {
        lua.push();
        return 1;
    }
    Controls& c = s_sceneManager->getControlsPlayer1();
    auto fp = [&lua](int32_t raw) { lua.push(psyqo::FixedPoint<12>(raw, psyqo::FixedPoint<12>::RAW)); };
    switch (static_cast<int>(lua.toNumber(1))) {
        case kPlayerMoveSpeed: fp(c.moveSpeed().value); break;
        case kPlayerSprintSpeed: fp(c.sprintSpeed().value); break;
        case kPlayerTurnSpeed: fp(c.turnSpeed()); break;
        case kPlayerSprintMode: lua.pushNumber(static_cast<lua_Number>(c.sprintMode())); break;
        case kPlayerJumpVelocity: fp(s_sceneManager->getPlayerJumpVelocity()); break;
        case kPlayerGravity: fp(s_sceneManager->getPlayerGravity()); break;
        default: lua.push(); break;
    }
    return 1;
}

}  // namespace psxsplash
