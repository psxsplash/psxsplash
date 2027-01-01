#include "luaapi.hh"
#include "../features.hh"
#include "../scene/scenemanager.hh"

namespace psxsplash {

// Static member
SceneManager* LuaAPI::s_sceneManager = nullptr;
CutscenePlayer* LuaAPI::s_cutscenePlayer = nullptr;
AnimationPlayer* LuaAPI::s_animationPlayer = nullptr;
UISystem* LuaAPI::s_uiSystem = nullptr;
SpriteSystem* LuaAPI::s_spriteSystem = nullptr;
TileSystem* LuaAPI::s_tileSystem = nullptr;
ParticleSystem* LuaAPI::s_particleSystem = nullptr;
uint32_t LuaAPI::s_frameCount = 0;

// ============================================================================
// REGISTRATION
// ============================================================================

void LuaAPI::RegisterAll(psyqo::Lua& L, SceneManager* scene, CutscenePlayer* cutscenePlayer, AnimationPlayer* animationPlayer, UISystem* uiSystem, SpriteSystem* spriteSystem, TileSystem* tileSystem, ParticleSystem* particleSystem) {
    s_sceneManager = scene;
    s_cutscenePlayer = cutscenePlayer;
    s_animationPlayer = animationPlayer;
    s_uiSystem = uiSystem;
    s_spriteSystem = spriteSystem;
    s_tileSystem = tileSystem;
    s_particleSystem = particleSystem;

    RegisterActor(L);

#if PSXSPLASH_FEATURE_AGENTS
    RegisterAgent(L);
#else
    RegisterCompiledOut(L, "Agent", "agents");
#endif

#if PSXSPLASH_FEATURE_NET
    RegisterNet(L);
#else
    RegisterCompiledOut(L, "Net", "net");
#endif

    RegisterEntity(L);

    RegisterVec3(L);

    RegisterInput(L);

    // ========================================================================
    // TIMER API
    // ========================================================================
    L.newTable();  // Timer table

    L.push(Timer_GetFrameCount);
    L.setField(-2, "GetFrameCount");

    L.setGlobal("Timer");

    RegisterCamera(L);

    RegisterScreen(L);

    RegisterAudio(L);

    RegisterDebug(L);

    RegisterConvert(L);

    RegisterMath(L);

    RegisterRandom(L);

    RegisterScene(L);

    RegisterRoom(L);

    RegisterPersist(L);

#if PSXSPLASH_FEATURE_MEMCARD
    RegisterMemCard(L);
#else
    RegisterCompiledOut(L, "MemCard", "memcard");
#endif

#if PSXSPLASH_FEATURE_CUTSCENE
    RegisterCutscene(L);
#else
    RegisterCompiledOut(L, "Cutscene", "cutscene");
#endif

#if PSXSPLASH_FEATURE_MUSIC
    RegisterMusic(L);
#else
    RegisterCompiledOut(L, "Music", "music");
#endif

#if PSXSPLASH_FEATURE_MOVIE
    RegisterMovie(L);
#else
    RegisterCompiledOut(L, "Movie", "movie");
#endif

#if PSXSPLASH_FEATURE_CUTSCENE
    RegisterAnimation(L);
#else
    RegisterCompiledOut(L, "Animation", "cutscene");
#endif

#if PSXSPLASH_FEATURE_SKIN
    RegisterSkinnedAnim(L);
#else
    RegisterCompiledOut(L, "SkinnedAnim", "skin");
#endif

    RegisterControls(L);

    RegisterInteract(L);

#if PSXSPLASH_FEATURE_COLLISION
    RegisterCollision(L);
#endif

#if PSXSPLASH_FEATURE_UI
    RegisterUI(L);
#else
    RegisterCompiledOut(L, "UI", "ui");
#endif

#if PSXSPLASH_FEATURE_SPRITES
    RegisterSprite(L);
#else
    RegisterCompiledOut(L, "Sprite", "sprites");
#endif

#if PSXSPLASH_FEATURE_PARTICLES
    RegisterParticles(L);
#else
    RegisterCompiledOut(L, "Particles", "particles");
#endif

#if PSXSPLASH_FEATURE_LIGHTS
    RegisterLight(L);
#else
    RegisterCompiledOut(L, "Light", "lights");
#endif

#if PSXSPLASH_FEATURE_BACKGROUNDS
    RegisterBackground(L);
#else
    RegisterCompiledOut(L, "Background", "backgrounds");
#endif

#if PSXSPLASH_FEATURE_SPRITES
    RegisterTile(L);
#else
    RegisterCompiledOut(L, "Tile", "sprites");
#endif

    RegisterPlayer(L);
}

void LuaAPI::Add(psyqo::Lua& L, const Function* fields, size_t count) {
    for (size_t i = 0; i < count; i++) {
        L.push(fields[i].function);
        L.setField(-2, fields[i].name);
    }
}

void LuaAPI::Add(psyqo::Lua& L, const Constant* fields, size_t count) {
    for (size_t i = 0; i < count; i++) {
        L.pushNumber(fields[i].value);
        L.setField(-2, fields[i].name);
    }
}

[[maybe_unused]] static int CompiledOut_Index(lua_State* L) {
    const char* name = lua_tostring(L, lua_upvalueindex(1));
    const char* feature = lua_tostring(L, lua_upvalueindex(2));
    const char* field = lua_tostring(L, 2);
    return luaL_error(L,
                      "%s.%s: %s is not included in this build (engine feature '%s'). SplashEdit "
                      "builds it in when a scene or script uses %s; re-export, or add '%s' to FEATURES.",
                      name, field ? field : "?", name, feature, name, feature);
}

void LuaAPI::RegisterCompiledOut(psyqo::Lua& L, const char* name, const char* feature) {
    lua_State* s = L.getState();
    lua_newtable(s);
    lua_newtable(s);
    lua_pushstring(s, name);
    lua_pushstring(s, feature);
    lua_pushcclosure(s, CompiledOut_Index, 2);
    lua_setfield(s, -2, "__index");
    lua_setmetatable(s, -2);
    lua_setglobal(s, name);
}

// ============================================================================
// TIMER API IMPLEMENTATION
// ============================================================================

void LuaAPI::IncrementFrameCount() {
    s_frameCount++;
    // Advance the shared RNG once per frame so draws depend on timing. It is not
    // multiplied into the seed: repeated even factors shift in zero bits until the
    // xorshift state is 0, which it never leaves. m_randomGenerator is
    // deliberately untouched: it is the explicitly-seeded, reproducible generator
    // that Random.GeneratorSeed owns.
    SceneManager::m_random.rand();
}

void LuaAPI::ResetFrameCount() {
    s_frameCount = 0;
}

int LuaAPI::Timer_GetFrameCount(lua_State* L) {
    psyqo::Lua lua(L);
    lua.pushNumber(s_frameCount);
    return 1;
}

}  // namespace psxsplash
