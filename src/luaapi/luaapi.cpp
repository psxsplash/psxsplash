#include "luaapi.hh"
#include "../core/usedfeatures.hh"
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
    if (features::used(Feature::Agents)) {
        RegisterAgent(L);
    } else
#endif
        RegisterCompiledOut(L, "Agent", "agents");

#if PSXSPLASH_FEATURE_NET
    if (features::used(Feature::Net)) {
        RegisterNet(L);
    } else
#endif
        RegisterCompiledOut(L, "Net", "net");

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
    if (features::used(Feature::MemCard)) {
        RegisterMemCard(L);
    } else
#endif
        RegisterCompiledOut(L, "MemCard", "memcard");

#if PSXSPLASH_FEATURE_CUTSCENE
    if (features::used(Feature::Cutscene)) {
        RegisterCutscene(L);
    } else
#endif
        RegisterCompiledOut(L, "Cutscene", "cutscene");

#if PSXSPLASH_FEATURE_MUSIC
    if (features::used(Feature::Music)) {
        RegisterMusic(L);
    } else
#endif
        RegisterCompiledOut(L, "Music", "music");

#if PSXSPLASH_FEATURE_MOVIE
    if (features::used(Feature::Movie)) {
        RegisterMovie(L);
    } else
#endif
        RegisterCompiledOut(L, "Movie", "movie");

#if PSXSPLASH_FEATURE_CUTSCENE
    if (features::used(Feature::Cutscene)) {
        RegisterAnimation(L);
    } else
#endif
        RegisterCompiledOut(L, "Animation", "cutscene");

#if PSXSPLASH_FEATURE_SKIN
    if (features::used(Feature::Skin)) {
        RegisterSkinnedAnim(L);
    } else
#endif
        RegisterCompiledOut(L, "SkinnedAnim", "skin");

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
    if (features::used(Feature::Sprites)) {
        RegisterSprite(L);
    } else
#endif
        RegisterCompiledOut(L, "Sprite", "sprites");

#if PSXSPLASH_FEATURE_PARTICLES
    if (features::used(Feature::Particles)) {
        RegisterParticles(L);
    } else
#endif
        RegisterCompiledOut(L, "Particles", "particles");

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
    if (features::used(Feature::Sprites)) {
        RegisterTile(L);
    } else
#endif
        RegisterCompiledOut(L, "Tile", "sprites");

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
                      "%s.%s: there is no %s in this game (engine feature '%s'). Its memory went to the heap because "
                      "no script of the game names %s, or this engine was built without it. Export the game again.",
                      name, field ? field : "?", name, feature, name);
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
