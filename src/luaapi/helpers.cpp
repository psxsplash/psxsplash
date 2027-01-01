#include "helpers.hh"

#include "../math/gtemath.hh"
#include "luaapi.hh"

#include <psyqo/gte-math.hh>
#include <psyqo/soft-math.hh>

namespace psxsplash {

psyqo::Trig<> s_trig;

psyqo::FixedPoint<12> readFP(psyqo::Lua& L, int idx) {
    if (IsFixedPointSafe(L, idx)) {
        return L.toFixedPoint(idx);
    }
    return psyqo::FixedPoint<12>(wholeToFp12(L.toNumber(idx)), psyqo::FixedPoint<12>::RAW);
}

lua_Number toWhole(psyqo::Lua& L, int idx) {
    return IsFixedPointSafe(L, idx) ? (L.toFixedPoint(idx).value + 2048) >> 12 : L.toNumber(idx);
}

lua_State* mainState(lua_State* L) {
    lua_rawgeti(L, LUA_REGISTRYINDEX, LUA_RIDX_MAINTHREAD);
    lua_State* main = lua_tothread(L, -1);
    lua_pop(L, 1);
    return main;
}

uint8_t toByte(lua_Number v) { return v < 0 ? 0 : v > 255 ? 255 : static_cast<uint8_t>(v); }

psyqo::Matrix33 RotationFromPiUnits(psyqo::FixedPoint<12> x, psyqo::FixedPoint<12> y,
                                    psyqo::FixedPoint<12> z) {
    // Convert to Angle (FixedPoint<10>)
    psyqo::Angle rx, ry, rz;
    rx.value = x.value >> 2;
    ry.value = y.value >> 2;
    rz.value = z.value >> 2;

    auto matY = psyqo::SoftMath::generateRotationMatrix33(ry, psyqo::SoftMath::Axis::Y, s_trig);
    auto matX = psyqo::SoftMath::generateRotationMatrix33(rx, psyqo::SoftMath::Axis::X, s_trig);
    auto matZ = psyqo::SoftMath::generateRotationMatrix33(rz, psyqo::SoftMath::Axis::Z, s_trig);
    psyqo::Matrix33 temp;
    psyqo::GteMath::multiplyMatrix33(matY, matX, &temp);
    // Aliasing out onto an input is explicitly supported.
    psyqo::GteMath::multiplyMatrix33(temp, matZ, &temp);
    return psxsplash::transposeMatrix33(temp);
}

void setRotationY(GameObject* go, psyqo::FixedPoint<12> fp12) {
    psyqo::Angle angle;
    angle.value = fp12.value >> 2;
    go->rotation = psxsplash::transposeMatrix33(
        psyqo::SoftMath::generateRotationMatrix33(angle, psyqo::SoftMath::Axis::Y, s_trig));
}

bool copyDiscName(const char* name, char* out, size_t size) {
    size_t i = 0;
    for (; name[i]; i++) {
        char c = name[i];
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        if (i + 1 >= size || !((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) return false;
        out[i] = c;
    }
    out[i] = 0;
    return i > 0;
}

}  // namespace psxsplash
