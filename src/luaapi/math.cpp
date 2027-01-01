#include "../luaapi.hh"
#include "../camera.hh"
#include "../renderer.hh"
#include "../scenemanager.hh"
#include "helpers.hh"

#include <psyqo/trigonometry.hh>

namespace psxsplash {

void LuaAPI::RegisterConvert(psyqo::Lua& L) {
    // ========================================================================
    // CONVERT API
    // ========================================================================
    L.newTable();  // Convert table
    
    L.push(Convert_IntToFp);
    L.setField(-2, "IntToFp");

    L.push(Convert_FpToInt);
    L.setField(-2, "FpToInt");
    
    L.setGlobal("Convert");
}

void LuaAPI::RegisterMath(psyqo::Lua& L) {
    // ========================================================================
    // MATH API
    // ========================================================================
    L.newTable();  // PSXMath table (avoid conflict with Lua's math)
    
    L.push(Math_Clamp);
    L.setField(-2, "Clamp");
    
    L.push(Math_Lerp);
    L.setField(-2, "Lerp");
    
    L.push(Math_Sign);
    L.setField(-2, "Sign");
    
    L.push(Math_Abs);
    L.setField(-2, "Abs");
    
    L.push(Math_Min);
    L.setField(-2, "Min");
    
    L.push(Math_Max);
    L.setField(-2, "Max");

    L.push(Math_Cos);
    L.setField(-2, "Cos");
    
    L.push(Math_Sin);
    L.setField(-2, "Sin");

    L.push(Math_Convert3DTo2D);
    L.setField(-2, "Convert3DTo2D");

    L.setGlobal("PSXMath");
}

void LuaAPI::RegisterRandom(psyqo::Lua& L) {
    // ========================================================================
    // RANDOM API
    // ========================================================================

    L.newTable();  // Random table
    
    L.push(Random_Number);
    L.setField(-2, "Number");
    
    L.push(Random_GeneratorNumber);
    L.setField(-2, "GeneratorNumber");

    L.push(Random_Range);
    L.setField(-2, "Range");

    L.push(Random_GeneratorRange);
    L.setField(-2, "GeneratorRange");
    
    L.push(Random_GeneratorSeed);
    L.setField(-2, "GeneratorSeed");
    
    L.setGlobal("Random");
}

// ============================================================================
// FP API IMPLEMENTATION
// ============================================================================

int LuaAPI::Convert_IntToFp(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!lua.isNumber(1)) {
        return 0;
    }

    psyqo::FixedPoint<12> numberFp; 
    numberFp = psyqo::FixedPoint<12>(static_cast<int32_t>(lua.toNumber(1)), psyqo::FixedPoint<12>::RAW);
    
    lua.push(numberFp);
    return 1;
}

int LuaAPI::Convert_FpToInt(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!IsFixedPointSafe(lua, 1)) {
        return 0;
    }

    // raw() is int32_t. Holding it in a uint32_t turned every negative fixed
    // point into a large positive one. Convert_IntToFp is the matching RAW
    // pass-through, so this stays raw() rather than becoming integer().
    int32_t numberInt = lua.toFixedPoint(1).raw();

    lua.pushNumber(numberInt);
    return 1;
}


// ============================================================================
// MATH API IMPLEMENTATION
// ============================================================================

// PSXMath takes whole numbers and gives a whole number, or, when any argument
// is a FixedPoint, works in 4.12 and gives a FixedPoint.
static bool anyFixed(psyqo::Lua& lua, int count) {
    for (int i = 1; i <= count; i++)
        if (IsFixedPointSafe(lua, i)) return true;
    return false;
}

static lua_Number mathArg(psyqo::Lua& lua, int idx, bool fixed) { return fixed ? readFP(lua, idx).value : lua.toNumber(idx); }

static int pushMath(psyqo::Lua& lua, lua_Number v, bool fixed) {
    if (fixed) lua.push(psyqo::FixedPoint<12>(static_cast<int32_t>(v), psyqo::FixedPoint<12>::RAW));
    else lua.pushNumber(v);
    return 1;
}

int LuaAPI::Math_Clamp(lua_State* L) {
    psyqo::Lua lua(L);
    const bool fixed = anyFixed(lua, 3);
    lua_Number value = mathArg(lua, 1, fixed);
    const lua_Number minVal = mathArg(lua, 2, fixed), maxVal = mathArg(lua, 3, fixed);
    if (value < minVal) value = minVal;
    if (value > maxVal) value = maxVal;
    return pushMath(lua, value, fixed);
}

int LuaAPI::Math_Lerp(lua_State* L) {
    psyqo::Lua lua(L);
    const bool fixed = anyFixed(lua, 3);
    const lua_Number a = mathArg(lua, 1, fixed), b = mathArg(lua, 2, fixed), t = mathArg(lua, 3, fixed);
    if (!fixed) return pushMath(lua, a + (b - a) * t, false);
    return pushMath(lua, a + static_cast<int32_t>(((static_cast<int64_t>(b) - a) * t) >> 12), true);
}

int LuaAPI::Math_Sign(lua_State* L) {
    psyqo::Lua lua(L);
    const lua_Number value = mathArg(lua, 1, anyFixed(lua, 1));
    lua.pushNumber(value > 0 ? 1 : value < 0 ? -1 : 0);
    return 1;
}

int LuaAPI::Math_Abs(lua_State* L) {
    psyqo::Lua lua(L);
    const bool fixed = anyFixed(lua, 1);
    const lua_Number value = mathArg(lua, 1, fixed);
    return pushMath(lua, value < 0 ? -value : value, fixed);
}

int LuaAPI::Math_Min(lua_State* L) {
    psyqo::Lua lua(L);
    const bool fixed = anyFixed(lua, 2);
    const lua_Number a = mathArg(lua, 1, fixed), b = mathArg(lua, 2, fixed);
    return pushMath(lua, a < b ? a : b, fixed);
}

int LuaAPI::Math_Max(lua_State* L) {
    psyqo::Lua lua(L);
    const bool fixed = anyFixed(lua, 2);
    const lua_Number a = mathArg(lua, 1, fixed), b = mathArg(lua, 2, fixed);
    return pushMath(lua, a > b ? a : b, fixed);
}

// An angle in degrees, whole or FixedPoint. False if the argument is neither.
static bool readDegrees(psyqo::Lua& lua, int idx, psyqo::Angle& angle) {
    if (IsFixedPointSafe(lua, idx)) {
        // 4.12 degrees to 1024ths of pi: * 1024 / 180 / 4096.
        angle.value = lua.toFixedPoint(idx).value / 720;
    } else if (lua.isNumber(idx)) {
        const int32_t degrees = static_cast<int32_t>(lua.toNumber(idx)) % 360;
        angle.value = degrees * 1024 / 180;
    } else {
        return false;
    }
    return true;
}

int LuaAPI::Math_Cos(lua_State* L) {
    psyqo::Lua lua(L);
    psyqo::Angle angle;
    if (!readDegrees(lua, 1, angle)) return 0;
    lua.push(s_trig.cos(angle));
    return 1;
}

int LuaAPI::Math_Sin(lua_State* L) {
    psyqo::Lua lua(L);
    psyqo::Angle angle;
    if (!readDegrees(lua, 1, angle)) return 0;
    lua.push(s_trig.sin(angle));
    return 1;
}

// Copied directly from renderer.cpp
static inline void worldToCamera(int32_t wx, int32_t wy, int32_t wz,
    int32_t camX, int32_t camY, int32_t camZ,
    const psyqo::Matrix33& camRot,
    int32_t& outX, int32_t& outY, int32_t& outZ) {
    int32_t rx = wx - camX, ry = wy - camY, rz = wz - camZ;
    outX = (int32_t)(((int64_t)camRot.vs[0].x.value * rx + (int64_t)camRot.vs[0].y.value * ry +
        (int64_t)camRot.vs[0].z.value * rz) >> 12);
    outY = (int32_t)(((int64_t)camRot.vs[1].x.value * rx + (int64_t)camRot.vs[1].y.value * ry +
        (int64_t)camRot.vs[1].z.value * rz) >> 12);
    outZ = (int32_t)(((int64_t)camRot.vs[2].x.value * rx + (int64_t)camRot.vs[2].y.value * ry +
        (int64_t)camRot.vs[2].z.value * rz) >> 12);
}

// Copied directly from renderer.cpp
// (The bit-shifts on rawX and rawY were scrapped to allow for more precision)
static inline bool projectToScreen(int32_t vx, int32_t vy, int32_t vz,
    int32_t projH, int16_t& sx, int16_t& sy) {
    if (vz <= 0) return false;
    int32_t vzs = vz >> 4; if (vzs <= 0) vzs = 1;
    int32_t rawX = ((vx * projH) / vz) + currentScreen().width / 2;
    int32_t rawY = ((vy * projH) / vz) + currentScreen().height / 2;
    if (rawX < -2048) rawX = -2048; else if (rawX > 2048) rawX = 2048;
    if (rawY < -2048) rawY = -2048; else if (rawY > 2048) rawY = 2048;
    sx = (int16_t)rawX;
    sy = (int16_t)rawY;
    return true;
}

static inline bool projectWorldToScreen(
    int32_t wx, int32_t wy, int32_t wz,
    const psyqo::Vec3& camPos,
    const psyqo::Matrix33& camRot,
    int32_t projH,
    int16_t& outX, int16_t& outY)
{
    int32_t vx, vy, vz;
    worldToCamera(wx, wy, wz,
        camPos.x.raw(), camPos.y.raw(), camPos.z.raw(),
        camRot, vx, vy, vz);

    if (vz <= 0) {
        outX = 0;
        outY = 0;
        return false;
    }

    return projectToScreen(vx, vy, vz, projH, outX, outY);
}

int LuaAPI::Math_Convert3DTo2D(lua_State* L)
{
    psyqo::Lua lua(L);

    if (!lua.isTable(1))
    {
        return 0;
    }

    psyqo::FixedPoint<12> pos_x, pos_y, pos_z;
    ReadVec3(lua, 1, pos_x, pos_y, pos_z);

    auto& cam = s_sceneManager->getCamera();
    psyqo::Vec3 camPos = cam.GetPosition();
    psyqo::Matrix33 camRotationMatrix = cam.GetRotation();
    int32_t projH = scaledProjectionH(cam.GetProjectionH(), currentScreen());

    int16_t screenX = 0;
    int16_t screenY = 0;

    bool visible = projectWorldToScreen(
        pos_x.raw(), pos_y.raw(), pos_z.raw(),
        camPos, camRotationMatrix, projH,
        screenX, screenY);

    lua.pushNumber(screenX);
    lua.pushNumber(screenY);
    // Third return, so a script can tell a point behind the camera from one that
    // genuinely projects to (0,0). Extra results are discarded by callers that
    // only unpack two, so existing scripts are unaffected.
    lua.push(visible);

    return 3;
}

// ============================================================================
// RANDOM API IMPLEMENTATION
// ============================================================================

int LuaAPI::Random_Number(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!s_sceneManager || !lua.isNumber(1)) {
        return 0;
    }

    // A max below 1 has no value in 1..max; read signed so a negative max does
    // not become a ~2^32 modulus, and answer 1 as Number(0) already did.
    int32_t max = lua.toNumber(1);
    if (max < 1) max = 1;
    uint32_t value = s_sceneManager->m_random.number(max)+1;

    lua.pushNumber(value);
    return 1;
}

int LuaAPI::Random_GeneratorNumber(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!s_sceneManager || !lua.isNumber(1)) {
        return 0;
    }

    // A max below 1 has no value in 1..max; read signed so a negative max does
    // not become a ~2^32 modulus, and answer 1 as Number(0) already did.
    int32_t max = lua.toNumber(1);
    if (max < 1) max = 1;
    uint32_t value = s_sceneManager->m_randomGenerator.number(max)+1;

    lua.pushNumber(value);
    return 1;
}

int LuaAPI::Random_Range(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!s_sceneManager || !lua.isNumber(1) || !lua.isNumber(2)) {
        return 0;
    }

    int32_t min = lua.toNumber(1);
    int32_t max = lua.toNumber(2);
    // Reversed bounds used to wrap: min == max + 1 makes difference 0xFFFFFFFF
    // and difference + 1 exactly 0, so number() divided by zero. Bounds are
    // signed, so a range spanning zero must be compared as such.
    if (min > max) {
        int32_t t = min;
        min = max;
        max = t;
    }
    uint32_t difference = uint32_t(max) - uint32_t(min);

    uint32_t value = s_sceneManager->m_random.number(difference+1) + min;

    lua.pushNumber(value);
    return 1;
}

int LuaAPI::Random_GeneratorRange(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!s_sceneManager || !lua.isNumber(1) || !lua.isNumber(2)) {
        return 0;
    }
    int32_t min = lua.toNumber(1);
    int32_t max = lua.toNumber(2);
    if (min > max) {
        int32_t t = min;
        min = max;
        max = t;
    }
    uint32_t difference = uint32_t(max) - uint32_t(min);

    uint32_t value = s_sceneManager->m_randomGenerator.number(difference+1) + min;

    lua.pushNumber(value);
    return 1;
}

int LuaAPI::Random_GeneratorSeed(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_sceneManager || !lua.isNumber(1)) {
        return 0;
    }

    uint32_t newSeed = static_cast<uint32_t>(lua.toNumber(1));

    if(newSeed == 0){
        newSeed = 108;
    }

    s_sceneManager->m_randomGenerator.seed(newSeed);

    return 0;
}

}  // namespace psxsplash
