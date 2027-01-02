#include "luaapi.hh"
#include "../effects/particlesystem.hh"
#include "../scene/scenemanager.hh"
#include "helpers.hh"

namespace psxsplash {

void LuaAPI::RegisterParticles(psyqo::Lua& L) {
    // ========================================================================
    // PARTICLES API
    // ========================================================================
    L.newTable();  // Particles table

    static const Function kFunctions[] = {
        {"Find", Particles_Find},
        {"Play", Particles_Play},
        {"Stop", Particles_Stop},
        {"StopAll", Particles_StopAll},
        {"Clear", Particles_Clear},
        {"ClearAll", Particles_ClearAll},
        {"Burst", Particles_Burst},
        {"IsPlaying", Particles_IsPlaying},
        {"Count", Particles_Count},
    };
    Add(L, kFunctions);
    L.setGlobal("Particles");
}

// ============================================================================
// PARTICLES API
// ============================================================================
//
// Emitters are named by their object's name (most have no mesh, so no
// GameObject to pass), or by the number Find returned. A real Lua string is a
// name; anything else is read as a number: lua_isstring is true for numbers
// too, which is what made Sprite.Create(1) look for a sheet named "1".

static int particleEmitterArg(psyqo::Lua& lua, ParticleSystem* ps) {
    if (!ps) return -1;
    if (lua.type(1) == LUA_TSTRING) return ps->find(lua.toString(1));
    if (lua.isNumber(1)) return static_cast<int>(lua.toNumber(1));
    return -1;
}

int LuaAPI::Particles_Find(lua_State* L) {
    psyqo::Lua lua(L);
    const int i = (s_particleSystem && lua.type(1) == LUA_TSTRING) ? s_particleSystem->find(lua.toString(1)) : -1;
    if (i < 0) lua.push();
    else lua.pushNumber(i);
    return 1;
}

int LuaAPI::Particles_Play(lua_State* L) {
    psyqo::Lua lua(L);
    if (s_particleSystem) s_particleSystem->play(particleEmitterArg(lua, s_particleSystem));
    return 0;
}

int LuaAPI::Particles_Stop(lua_State* L) {
    psyqo::Lua lua(L);
    if (s_particleSystem) s_particleSystem->stop(particleEmitterArg(lua, s_particleSystem));
    return 0;
}

int LuaAPI::Particles_StopAll(lua_State*) {
    if (s_particleSystem)
        for (int i = 0; i < s_particleSystem->count(); i++) s_particleSystem->stop(i);
    return 0;
}

int LuaAPI::Particles_Clear(lua_State* L) {
    psyqo::Lua lua(L);
    if (s_particleSystem) s_particleSystem->clear(particleEmitterArg(lua, s_particleSystem));
    return 0;
}

int LuaAPI::Particles_ClearAll(lua_State*) {
    if (s_particleSystem)
        for (int i = 0; i < s_particleSystem->count(); i++) s_particleSystem->clear(i);
    return 0;
}

int LuaAPI::Particles_Burst(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_particleSystem) return 0;
    const int i = particleEmitterArg(lua, s_particleSystem);
    const int n = lua.isNumber(2) ? static_cast<int>(lua.toNumber(2)) : 0;
    if (n > 0) s_particleSystem->burst(i, static_cast<uint32_t>(n));
    return 0;
}

int LuaAPI::Particles_IsPlaying(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(s_particleSystem && s_particleSystem->isPlaying(particleEmitterArg(lua, s_particleSystem)));
    return 1;
}

int LuaAPI::Particles_Count(lua_State* L) {
    psyqo::Lua lua(L);
    lua.pushNumber(s_particleSystem ? s_particleSystem->liveParticles(particleEmitterArg(lua, s_particleSystem)) : 0);
    return 1;
}

}  // namespace psxsplash
