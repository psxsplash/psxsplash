#pragma once

// What the files of src/luaapi share.

#include <stddef.h>
#include <stdint.h>

#include <psyqo-lua/lua.hh>
#include <psyqo/fixed-point.hh>
#include <psyqo/matrix.hh>
#include <psyqo/trigonometry.hh>

#include "../core/gameobject.hh"

namespace psxsplash {

// Scale factor: FixedPoint<12> stores 1.0 as raw 4096.
// Lua scripts work in world-space units (1 = one unit), so we convert.
inline constexpr lua_Number kFixedScale = 4096;

// Angle scale: psyqo::Angle is FixedPoint<10>, so 1.0_pi = raw 1024
inline constexpr lua_Number kAngleScale = 1024;

extern psyqo::Trig<> s_trig;

// Read a FixedPoint<12> from the stack, accepting either a FixedPoint object
// or a plain integer (which gets scaled by 4096 to become fp12).
psyqo::FixedPoint<12> readFP(psyqo::Lua& L, int idx);

// A whole number, from one or from a FixedPoint rounded to the nearest.
lua_Number toWhole(psyqo::Lua& L, int idx);

// The state a callback runs in later: L may be a coroutine, gone by then.
lua_State* mainState(lua_State* L);

// A colour channel or another byte: clamped, where a cast would wrap 256 to 0.
uint8_t toByte(lua_Number v);

// Ry * Rx * Rz from three angles in pi units (0.5 = 90 deg): the matrix
// Entity.SetRotation stores in GameObject::rotation.
psyqo::Matrix33 RotationFromPiUnits(psyqo::FixedPoint<12> x, psyqo::FixedPoint<12> y,
                                    psyqo::FixedPoint<12> z);

// Entity.SetRotationY and Scene.Spawn's rotation: the angle arrives in 20.12
// and the matrix wants a FixedPoint<10> Angle.
void setRotationY(GameObject* go, psyqo::FixedPoint<12> fp12);

// The disc holds MOVIES/<NAME>.STR and MUSIC/<NAME>.XMP, so a name is what an ISO 9660 file name can be.
bool copyDiscName(const char* name, char* out, size_t size);

}  // namespace psxsplash
