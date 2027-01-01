#include "../luaapi.hh"
#include "helpers.hh"

namespace psxsplash {

void LuaAPI::RegisterVec3(psyqo::Lua& L) {
    // ========================================================================
    // VEC3 API
    // ========================================================================
    L.newTable();  // Vec3 table
    
    L.push(Vec3_New);
    L.setField(-2, "new");
    
    L.push(Vec3_Add);
    L.setField(-2, "add");
    
    L.push(Vec3_Sub);
    L.setField(-2, "sub");
    
    L.push(Vec3_Mul);
    L.setField(-2, "mul");
    
    L.push(Vec3_Dot);
    L.setField(-2, "dot");
    
    L.push(Vec3_Cross);
    L.setField(-2, "cross");
    
    L.push(Vec3_Length);
    L.setField(-2, "length");
    
    L.push(Vec3_LengthSq);
    L.setField(-2, "lengthSq");
    
    L.push(Vec3_Normalize);
    L.setField(-2, "normalize");
    
    L.push(Vec3_Distance);
    L.setField(-2, "distance");
    
    L.push(Vec3_DistanceSq);
    L.setField(-2, "distanceSq");
    
    L.push(Vec3_Lerp);
    L.setField(-2, "lerp");
    
    L.setGlobal("Vec3");
}

// ============================================================================
// VEC3 API IMPLEMENTATION
// ============================================================================

void LuaAPI::PushVec3(psyqo::Lua& L, psyqo::FixedPoint<12> x,
                      psyqo::FixedPoint<12> y, psyqo::FixedPoint<12> z) {
    L.createTable(0, 3);
    L.push(x);
    L.setField(-2, "x");
    L.push(y);
    L.setField(-2, "y");
    L.push(z);
    L.setField(-2, "z");
}

void LuaAPI::ReadVec3(psyqo::Lua& L, int idx,
                      psyqo::FixedPoint<12>& x,
                      psyqo::FixedPoint<12>& y,
                      psyqo::FixedPoint<12>& z) {
    L.getField(idx, "x");
    x = readFP(L, -1);
    L.pop();

    L.getField(idx, "y");
    y = readFP(L, -1);
    L.pop();

    L.getField(idx, "z");
    z = readFP(L, -1);
    L.pop();
}

int LuaAPI::Vec3_New(lua_State* L) {
    psyqo::Lua lua(L);

    psyqo::FixedPoint<12> x = lua.isNoneOrNil(1) ? psyqo::FixedPoint<12>() : readFP(lua, 1);
    psyqo::FixedPoint<12> y = lua.isNoneOrNil(2) ? psyqo::FixedPoint<12>() : readFP(lua, 2);
    psyqo::FixedPoint<12> z = lua.isNoneOrNil(3) ? psyqo::FixedPoint<12>() : readFP(lua, 3);

    PushVec3(lua, x, y, z);
    return 1;
}

int LuaAPI::Vec3_Add(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!lua.isTable(1) || !lua.isTable(2)) {
        lua.push();
        return 1;
    }
    
    psyqo::FixedPoint<12> ax, ay, az;
    psyqo::FixedPoint<12> bx, by, bz;
    
    ReadVec3(lua, 1, ax, ay, az);
    ReadVec3(lua, 2, bx, by, bz);
    
    PushVec3(lua, ax + bx, ay + by, az + bz);
    return 1;
}

int LuaAPI::Vec3_Sub(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!lua.isTable(1) || !lua.isTable(2)) {
        lua.push();
        return 1;
    }
    
    psyqo::FixedPoint<12> ax, ay, az;
    psyqo::FixedPoint<12> bx, by, bz;
    
    ReadVec3(lua, 1, ax, ay, az);
    ReadVec3(lua, 2, bx, by, bz);
    
    PushVec3(lua, ax - bx, ay - by, az - bz);
    return 1;
}

int LuaAPI::Vec3_Mul(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!lua.isTable(1)) {
        lua.push();
        return 1;
    }
    
    psyqo::FixedPoint<12> x, y, z;
    ReadVec3(lua, 1, x, y, z);
    
    psyqo::FixedPoint<12> scalar = readFP(lua, 2);
    
    PushVec3(lua, x * scalar, y * scalar, z * scalar);
    return 1;
}

int LuaAPI::Vec3_Dot(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!lua.isTable(1) || !lua.isTable(2)) {
        lua.pushNumber(0);
        return 1;
    }
    
    psyqo::FixedPoint<12> ax, ay, az;
    psyqo::FixedPoint<12> bx, by, bz;
    
    ReadVec3(lua, 1, ax, ay, az);
    ReadVec3(lua, 2, bx, by, bz);
    
    auto dot = ax * bx + ay * by + az * bz;
    lua.push(dot);
    return 1;
}

int LuaAPI::Vec3_Cross(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!lua.isTable(1) || !lua.isTable(2)) {
        lua.push();
        return 1;
    }
    
    psyqo::FixedPoint<12> ax, ay, az;
    psyqo::FixedPoint<12> bx, by, bz;
    
    ReadVec3(lua, 1, ax, ay, az);
    ReadVec3(lua, 2, bx, by, bz);
    
    psyqo::FixedPoint<12> cx = ay * bz - az * by;
    psyqo::FixedPoint<12> cy = az * bx - ax * bz;
    psyqo::FixedPoint<12> cz = ax * by - ay * bx;
    
    PushVec3(lua, cx, cy, cz);
    return 1;
}

int LuaAPI::Vec3_LengthSq(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!lua.isTable(1)) {
        lua.pushNumber(0);
        return 1;
    }
    
    psyqo::FixedPoint<12> x, y, z;
    ReadVec3(lua, 1, x, y, z);
    
    auto lengthSq = x * x + y * y + z * z;
    lua.push(lengthSq);
    return 1;
}

int LuaAPI::Vec3_Length(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!lua.isTable(1)) {
        lua.pushNumber(0);
        return 1;
    }
    
    psyqo::FixedPoint<12> x, y, z;
    ReadVec3(lua, 1, x, y, z);
    
    // lengthSq in fp12: (x*x + y*y + z*z) is fp24 (two fp12 multiplied).
    // We need sqrt(lengthSq) as fp12.
    // lengthSq raw = sum of (raw*raw >> 12) values = fp12 result
    auto lengthSq = x * x + y * y + z * z;
    int32_t lsRaw = lengthSq.raw();

    if (lsRaw <= 0) {
        lua.push(psyqo::FixedPoint<12>());
        return 1;
    }

    // Integer sqrt of (lsRaw << 12) to get result in fp12
    // sqrt(fp12_value) = sqrt(raw/4096) = sqrt(raw)/64
    // So: result_raw = isqrt(raw * 4096) = isqrt(raw << 12)
    // isqrt(lsRaw) gives integer sqrt. Multiply by 64 (sqrt(4096)) to get fp12.
    // Newton's method in 32-bit: isqrt(n)
    uint32_t n = (uint32_t)lsRaw;
    uint32_t guess = n;
    for (int i = 0; i < 16; i++) {
        if (guess == 0) break;
        guess = (guess + n / guess) / 2;
    }
    // guess = isqrt(lsRaw). lsRaw is in fp12, so sqrt needs * sqrt(4096) = 64
    psyqo::FixedPoint<12> result;
    result.value = (int32_t)(guess * 64);
    lua.push(result);
    return 1;
}

int LuaAPI::Vec3_Normalize(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!lua.isTable(1)) {
        lua.push();
        return 1;
    }
    
    psyqo::FixedPoint<12> x, y, z;
    ReadVec3(lua, 1, x, y, z);
    
    auto lengthSq = x * x + y * y + z * z;
    int32_t lsRaw = lengthSq.raw();

    if (lsRaw <= 0) {
        PushVec3(lua, psyqo::FixedPoint<12>(), psyqo::FixedPoint<12>(), psyqo::FixedPoint<12>());
        return 1;
    }

    // isqrt(lsRaw) * 64 = length in fp12
    uint32_t n = (uint32_t)lsRaw;
    uint32_t guess = n;
    for (int i = 0; i < 16; i++) {
        if (guess == 0) break;
        guess = (guess + n / guess) / 2;
    }
    int32_t len = (int32_t)(guess * 64);
    if (len == 0) len = 1;

    // Divide each component by length: component / length in fp12
    // (x.raw * 4096) / len using 32-bit math (safe since raw values fit int16 range)
    psyqo::FixedPoint<12> nx, ny, nz;
    nx.value = (x.raw() * 4096) / len;
    ny.value = (y.raw() * 4096) / len;
    nz.value = (z.raw() * 4096) / len;
    PushVec3(lua, nx, ny, nz);
    return 1;
}

int LuaAPI::Vec3_DistanceSq(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!lua.isTable(1) || !lua.isTable(2)) {
        lua.pushNumber(0);
        return 1;
    }
    
    psyqo::FixedPoint<12> ax, ay, az;
    psyqo::FixedPoint<12> bx, by, bz;
    
    ReadVec3(lua, 1, ax, ay, az);
    ReadVec3(lua, 2, bx, by, bz);
    
    auto dx = ax - bx;
    auto dy = ay - by;
    auto dz = az - bz;
    
    auto distSq = dx * dx + dy * dy + dz * dz;
    lua.push(distSq);
    return 1;
}

int LuaAPI::Vec3_Distance(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!lua.isTable(1) || !lua.isTable(2)) {
        lua.pushNumber(0);
        return 1;
    }
    
    psyqo::FixedPoint<12> ax, ay, az;
    psyqo::FixedPoint<12> bx, by, bz;
    
    ReadVec3(lua, 1, ax, ay, az);
    ReadVec3(lua, 2, bx, by, bz);
    
    auto dx = ax - bx;
    auto dy = ay - by;
    auto dz = az - bz;

    auto distSq = dx * dx + dy * dy + dz * dz;
    int32_t dsRaw = distSq.raw();

    if (dsRaw <= 0) {
        lua.push(psyqo::FixedPoint<12>());
        return 1;
    }

    uint32_t n = (uint32_t)dsRaw;
    uint32_t guess = n;
    for (int i = 0; i < 16; i++) {
        if (guess == 0) break;
        guess = (guess + n / guess) / 2;
    }

    psyqo::FixedPoint<12> result;
    result.value = (int32_t)(guess * 64);
    lua.push(result);
    return 1;
}

int LuaAPI::Vec3_Lerp(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!lua.isTable(1) || !lua.isTable(2)) {
        lua.push();
        return 1;
    }
    
    psyqo::FixedPoint<12> ax, ay, az;
    psyqo::FixedPoint<12> bx, by, bz;
    
    ReadVec3(lua, 1, ax, ay, az);
    ReadVec3(lua, 2, bx, by, bz);
    
    psyqo::FixedPoint<12> t = readFP(lua, 3);
    psyqo::FixedPoint<12> oneMinusT = psyqo::FixedPoint<12>(4096, psyqo::FixedPoint<12>::RAW) - t;
    
    psyqo::FixedPoint<12> rx = ax * oneMinusT + bx * t;
    psyqo::FixedPoint<12> ry = ay * oneMinusT + by * t;
    psyqo::FixedPoint<12> rz = az * oneMinusT + bz * t;
    
    PushVec3(lua, rx, ry, rz);
    return 1;
}

}  // namespace psxsplash
