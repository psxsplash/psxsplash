#include "../luaapi.hh"
#include "../controls.hh"
#include "../scenemanager.hh"
#include "helpers.hh"

namespace psxsplash {

void LuaAPI::RegisterInput(psyqo::Lua& L) {
    // ========================================================================
    // INPUT API
    // ========================================================================
    L.newTable();  // Input table
    
    L.push(Input_IsPressedPlayer1);
    L.setField(-2, "IsPressedPlayer1");
    
    L.push(Input_IsReleasedPlayer1);
    L.setField(-2, "IsReleasedPlayer1");
    
    L.push(Input_IsHeldPlayer1);
    L.setField(-2, "IsHeldPlayer1");
    
    L.push(Input_GetAnalogPlayer1);
    L.setField(-2, "GetAnalogPlayer1");
    
    L.push(Input_IsPressedPlayer2);
    L.setField(-2, "IsPressedPlayer2");

    L.push(Input_IsReleasedPlayer2);
    L.setField(-2, "IsReleasedPlayer2");

    L.push(Input_IsHeldPlayer2);
    L.setField(-2, "IsHeldPlayer2");

    L.push(Input_GetAnalogPlayer2);
    L.setField(-2, "GetAnalogPlayer2");

    // Any player, 1..8: 1 and 2 are ports 1 and 2, 3-5 and 6-8 the multitap
    // slots B-D of port 1 and port 2.
    L.push(Input_IsPressed);
    L.setField(-2, "IsPressed");
    L.push(Input_IsReleased);
    L.setField(-2, "IsReleased");
    L.push(Input_IsHeld);
    L.setField(-2, "IsHeld");
    L.push(Input_GetAnalog);
    L.setField(-2, "GetAnalog");
    L.push(Input_GetDevice);
    L.setField(-2, "GetDevice");
    L.push(Input_GetMouse);
    L.setField(-2, "GetMouse");

    L.push(Input_BindToActor);
    L.setField(-2, "BindToActor");
    L.push(Input_GetBoundActor);
    L.setField(-2, "GetBoundActor");

    L.push(Input_SetAnalogDeadZone);
    L.setField(-2, "SetAnalogDeadZone");
    L.push(Input_GetAnalogDeadZone);
    L.setField(-2, "GetAnalogDeadZone");

    // Register button constants
    RegisterInputConstants(L);
    
    L.setGlobal("Input");
}

// ============================================================================
// INPUT API IMPLEMENTATION
// ============================================================================

void LuaAPI::RegisterInputConstants(psyqo::Lua& L) {
    // The stick directions, as inputs after the sixteen pad buttons: they press
    // when the stick passes Input.SetAnalogDeadZone's threshold.
    static const struct {
        const char* name;
        uint8_t input;
    } kSticks[] = {
        {"LSUP", playeractions::LS_UP},     {"LSDOWN", playeractions::LS_DOWN}, {"LSLEFT", playeractions::LS_LEFT},
        {"LSRIGHT", playeractions::LS_RIGHT}, {"RSUP", playeractions::RS_UP},   {"RSDOWN", playeractions::RS_DOWN},
        {"RSLEFT", playeractions::RS_LEFT}, {"RSRIGHT", playeractions::RS_RIGHT},
    };
    for (auto& s : kSticks) {
        L.pushNumber(static_cast<lua_Number>(s.input));
        L.setField(-2, s.name);
    }

    // Button constants - must match psyqo::AdvancedPad::Button enum
    L.pushNumber(static_cast<lua_Number>(psyqo::AdvancedPad::Button::Cross));
    L.setField(-2, "CROSS");
    
    L.pushNumber(static_cast<lua_Number>(psyqo::AdvancedPad::Button::Circle));
    L.setField(-2, "CIRCLE");
    
    L.pushNumber(static_cast<lua_Number>(psyqo::AdvancedPad::Button::Square));
    L.setField(-2, "SQUARE");
    
    L.pushNumber(static_cast<lua_Number>(psyqo::AdvancedPad::Button::Triangle));
    L.setField(-2, "TRIANGLE");
    
    L.pushNumber(static_cast<lua_Number>(psyqo::AdvancedPad::Button::L1));
    L.setField(-2, "L1");
    
    L.pushNumber(static_cast<lua_Number>(psyqo::AdvancedPad::Button::R1));
    L.setField(-2, "R1");
    
    L.pushNumber(static_cast<lua_Number>(psyqo::AdvancedPad::Button::L2));
    L.setField(-2, "L2");
    
    L.pushNumber(static_cast<lua_Number>(psyqo::AdvancedPad::Button::R2));
    L.setField(-2, "R2");
    
    L.pushNumber(static_cast<lua_Number>(psyqo::AdvancedPad::Button::Start));
    L.setField(-2, "START");
    
    L.pushNumber(static_cast<lua_Number>(psyqo::AdvancedPad::Button::Select));
    L.setField(-2, "SELECT");
    
    L.pushNumber(static_cast<lua_Number>(psyqo::AdvancedPad::Button::Up));
    L.setField(-2, "UP");
    
    L.pushNumber(static_cast<lua_Number>(psyqo::AdvancedPad::Button::Down));
    L.setField(-2, "DOWN");
    
    L.pushNumber(static_cast<lua_Number>(psyqo::AdvancedPad::Button::Left));
    L.setField(-2, "LEFT");
    
    L.pushNumber(static_cast<lua_Number>(psyqo::AdvancedPad::Button::Right));
    L.setField(-2, "RIGHT");
    
    L.pushNumber(static_cast<lua_Number>(psyqo::AdvancedPad::Button::L3));
    L.setField(-2, "L3");
    
    L.pushNumber(static_cast<lua_Number>(psyqo::AdvancedPad::Button::R3));
    L.setField(-2, "R3");

    // A mouse's buttons, in the bits where a pad has R1 and L1.
    L.pushNumber(static_cast<lua_Number>(inputmap::MOUSE_LEFT_BIT));
    L.setField(-2, "MOUSE_LEFT");

    L.pushNumber(static_cast<lua_Number>(inputmap::MOUSE_RIGHT_BIT));
    L.setField(-2, "MOUSE_RIGHT");
}

// The Controls of the player number at idx (1..8), or nullptr when there is no
// scene or it is not a number in range; the getters then answer "nothing held".
static psxsplash::Controls* InputPlayer(psyqo::Lua& lua, int idx, psxsplash::SceneManager* sm) {
    if (!sm || !lua.isNumber(idx)) return nullptr;
    return sm->getControls(static_cast<int>(lua.toNumber(idx)));
}

int LuaAPI::Input_IsPressed(lua_State* L) {
    psyqo::Lua lua(L);
    Controls* c = InputPlayer(lua, 1, s_sceneManager);
    if (!c || !lua.isNumber(2)) {
        lua.push(false);
        return 1;
    }
    auto button = static_cast<psyqo::AdvancedPad::Button>(static_cast<uint16_t>(lua.toNumber(2)));
    lua.push(c->wasButtonPressed(button));
    return 1;
}

int LuaAPI::Input_IsReleased(lua_State* L) {
    psyqo::Lua lua(L);
    Controls* c = InputPlayer(lua, 1, s_sceneManager);
    if (!c || !lua.isNumber(2)) {
        lua.push(false);
        return 1;
    }
    auto button = static_cast<psyqo::AdvancedPad::Button>(static_cast<uint16_t>(lua.toNumber(2)));
    lua.push(c->wasButtonReleased(button));
    return 1;
}

int LuaAPI::Input_IsHeld(lua_State* L) {
    psyqo::Lua lua(L);
    Controls* c = InputPlayer(lua, 1, s_sceneManager);
    if (!c || !lua.isNumber(2)) {
        lua.push(false);
        return 1;
    }
    auto button = static_cast<psyqo::AdvancedPad::Button>(static_cast<uint16_t>(lua.toNumber(2)));
    lua.push(c->isButtonHeld(button));
    return 1;
}

// A stick axis (-128..127) as a FixedPoint from about -1.0 to 1.0. lua_Number is
// an integer here, so a plain number would read -4096..4096.
static void PushStickAxis(psyqo::Lua& lua, int16_t v) {
    lua.push(psyqo::FixedPoint<12>(static_cast<int32_t>(v) * 4096 / 127, psyqo::FixedPoint<12>::RAW));
}

// Both axes of the stick named by argument idx (1 is the right one), 0 and 0 without a pad.
static int PushStick(psyqo::Lua& lua, Controls* c, int idx) {
    if (!c) {
        lua.pushNumber(0);
        lua.pushNumber(0);
        return 2;
    }
    const bool right = lua.isNumber(idx) && static_cast<int>(lua.toNumber(idx)) == 1;
    PushStickAxis(lua, right ? c->getRightStickX() : c->getLeftStickX());
    PushStickAxis(lua, right ? c->getRightStickY() : c->getLeftStickY());
    return 2;
}

int LuaAPI::Input_GetAnalog(lua_State* L) {
    psyqo::Lua lua(L);
    return PushStick(lua, InputPlayer(lua, 1, s_sceneManager), 2);
}

// The stick threshold as a fraction of full deflection: 1 (or a FixedPoint
// 1.0) is the edge, FixedPoint.new(1) / 2 halfway. It applies to every player.
int LuaAPI::Input_SetAnalogDeadZone(lua_State* L) {
    psyqo::Lua lua(L);
    if (lua.isNoneOrNil(1)) {
        Controls::setStickThreshold(0);
        return 0;
    }
    int32_t v = (readFP(lua, 1).value * 127 + 2048) >> 12;
    Controls::setStickThreshold(static_cast<uint8_t>(eastl::clamp<int32_t>(v, 1, 127)));
    return 0;
}

int LuaAPI::Input_GetAnalogDeadZone(lua_State* L) {
    psyqo::Lua lua(L);
    psyqo::FixedPoint<12> v(static_cast<int32_t>((Controls::stickThreshold() * 4096 + 63) / 127),
                            psyqo::FixedPoint<12>::RAW);
    lua.push(v);
    return 1;
}

int LuaAPI::Input_GetDevice(lua_State* L) {
    psyqo::Lua lua(L);
    Controls* c = InputPlayer(lua, 1, s_sceneManager);
    lua.push(inputmap::deviceName(c ? c->device() : inputmap::Device::None));
    return 1;
}

int LuaAPI::Input_GetMouse(lua_State* L) {
    psyqo::Lua lua(L);
    Controls* c = InputPlayer(lua, 1, s_sceneManager);
    // Raw counts, not scaled: the mouse's own units, summed over the frame.
    lua.pushNumber(c ? c->mouseDeltaX() : 0);
    lua.pushNumber(c ? c->mouseDeltaY() : 0);
    return 2;
}

int LuaAPI::Input_IsPressedPlayer1(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!s_sceneManager || !lua.isNumber(1)) {
        lua.push(false);
        return 1;
    }
    
    auto button = static_cast<psyqo::AdvancedPad::Button>(static_cast<uint16_t>(lua.toNumber(1)));
    lua.push(s_sceneManager->getControlsPlayer1().wasButtonPressed(button));
    return 1;
}

int LuaAPI::Input_IsPressedPlayer2(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_sceneManager || !lua.isNumber(1)) {
        lua.push(false);
        return 1;
    }

    auto button = static_cast<psyqo::AdvancedPad::Button>(static_cast<uint16_t>(lua.toNumber(1)));
    lua.push(s_sceneManager->getControlsPlayer2().wasButtonPressed(button));
    return 1;
}

int LuaAPI::Input_IsReleasedPlayer1(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!s_sceneManager || !lua.isNumber(1)) {
        lua.push(false);
        return 1;
    }
    
    auto button = static_cast<psyqo::AdvancedPad::Button>(static_cast<uint16_t>(lua.toNumber(1)));
    lua.push(s_sceneManager->getControlsPlayer1().wasButtonReleased(button));
    return 1;
}

int LuaAPI::Input_IsReleasedPlayer2(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_sceneManager || !lua.isNumber(1)) {
        lua.push(false);
        return 1;
    }

    auto button = static_cast<psyqo::AdvancedPad::Button>(static_cast<uint16_t>(lua.toNumber(1)));
    lua.push(s_sceneManager->getControlsPlayer2().wasButtonReleased(button));
    return 1;
}

int LuaAPI::Input_IsHeldPlayer1(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!s_sceneManager || !lua.isNumber(1)) {
        lua.push(false);
        return 1;
    }
    
    auto button = static_cast<psyqo::AdvancedPad::Button>(static_cast<uint16_t>(lua.toNumber(1)));
    lua.push(s_sceneManager->getControlsPlayer1().isButtonHeld(button));
    return 1;
}

int LuaAPI::Input_IsHeldPlayer2(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_sceneManager || !lua.isNumber(1)) {
        lua.push(false);
        return 1;
    }

    auto button = static_cast<psyqo::AdvancedPad::Button>(static_cast<uint16_t>(lua.toNumber(1)));
    lua.push(s_sceneManager->getControlsPlayer2().isButtonHeld(button));
    return 1;
}

int LuaAPI::Input_GetAnalogPlayer1(lua_State* L) {
    psyqo::Lua lua(L);
    return PushStick(lua, s_sceneManager ? &s_sceneManager->getControlsPlayer1() : nullptr, 1);
}

int LuaAPI::Input_GetAnalogPlayer2(lua_State* L) {
    psyqo::Lua lua(L);
    return PushStick(lua, s_sceneManager ? &s_sceneManager->getControlsPlayer2() : nullptr, 1);
}

int LuaAPI::Input_BindToActor(lua_State* L) {
    psyqo::Lua lua(L);
    // Input.BindToActor(player, actor) - player is 1..8. Bind to the player
    // actor (Actor.GetPlayer()) to restore default player locomotion.
    int player = static_cast<int>(lua.checkNumber(1)) - 1;
    uint16_t actorId = ReadActorId(lua, 2);
    if (s_sceneManager) s_sceneManager->setControlBoundActor(player, actorId);
    return 0;
}

int LuaAPI::Input_GetBoundActor(lua_State* L) {
    psyqo::Lua lua(L);
    int player = static_cast<int>(lua.checkNumber(1)) - 1;
    uint16_t actorId = s_sceneManager ? s_sceneManager->getControlBoundActor(player) : 0;
    lua.pushNumber(static_cast<lua_Number>(actorId));
    return 1;
}

}  // namespace psxsplash
