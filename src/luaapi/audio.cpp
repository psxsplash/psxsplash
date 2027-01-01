#include "../luaapi.hh"
#include "../scenemanager.hh"
#include "../streq.hh"
#include "helpers.hh"

namespace psxsplash {

void LuaAPI::RegisterAudio(psyqo::Lua& L) {
    // ========================================================================
    // AUDIO API (Placeholder)
    // ========================================================================
    L.newTable();  // Audio table
    
    L.push(Audio_Play);
    L.setField(-2, "Play");
    
    L.push(Audio_PlayAt);
    L.setField(-2, "PlayAt");
    
    L.push(Audio_Attach);
    L.setField(-2, "Attach");
    
    L.push(Audio_Detach);
    L.setField(-2, "Detach");
    
    L.push(Audio_Find);
    L.setField(-2, "Find");
    
    L.push(Audio_Stop);
    L.setField(-2, "Stop");
    
    L.push(Audio_SetVolume);
    L.setField(-2, "SetVolume");
    
    L.push(Audio_StopAll);
    L.setField(-2, "StopAll");

    L.push(Audio_PlayCDDA);
    L.setField(-2, "PlayCDDA");

    L.push(Audio_ResumeCDDA);
    L.setField(-2, "ResumeCDDA");

    L.push(Audio_PauseCDDA);
    L.setField(-2, "PauseCDDA");

    L.push(Audio_StopCDDA);
    L.setField(-2, "StopCDDA");

    L.push(Audio_TellCDDA);
    L.setField(-2, "TellCDDA");

    L.push(Audio_SetCDDAVolume);
    L.setField(-2, "SetCDDAVolume");

    L.push(Audio_LoadBank);
    L.setField(-2, "LoadBank");

    L.push(Audio_UnloadBank);
    L.setField(-2, "UnloadBank");

    L.push(Audio_IsBankLoaded);
    L.setField(-2, "IsBankLoaded");
    
    L.setGlobal("Audio");
}

// ============================================================================
// AUDIO API IMPLEMENTATION
// ============================================================================

// What would send the drive a command while a movie streams off it raises an error instead: the
// command would end the stream. onComplete runs once the drive is free.
static int refuseWhileMovie(lua_State* L, const char* what) {
    return luaL_error(L, "%s: not while a movie plays (the drive is streaming it); call it from onComplete", what);
}

// The clip of argument 1, a number (a handle from Audio.Find, or a scene clip's index) or a name
// ("clip" or "bank/clip") like Entity.Find, or -1.
static int clipArg(psyqo::Lua& lua, psxsplash::SceneManager* scene) {
    if (!scene) return -1;
    // Check isNumber FIRST - in Lua, numbers pass isString too.
    if (lua.isNumber(1)) return static_cast<int>(lua.toNumber(1));
    if (lua.isString(1)) return scene->findAudioClipByName(lua.toString(1));
    return -1;
}

int LuaAPI::Audio_Play(lua_State* L) {
    psyqo::Lua lua(L);

    const int soundId = clipArg(lua, s_sceneManager);
    if (soundId < 0) {
        lua.pushNumber(-1);
        return 1;
    }

    int volume = static_cast<int>(lua.optNumber(2, 100));
    int pan = static_cast<int>(lua.optNumber(3, 64));

    int voice = s_sceneManager->getAudio().play(soundId, volume, pan);
    lua.pushNumber(voice);
    return 1;
}


// Where a sound comes from: an entity, the player, or the point of a Vec3, read into point. Null for
// anything else.
const psyqo::Vec3* LuaAPI::soundSourceArg(psyqo::Lua& lua, int idx, psyqo::Vec3& point, bool& follow) {
    follow = false;
    if (!s_sceneManager || !lua.isTable(idx)) return nullptr;
    lua.getField(idx, "__cpp_ptr");
    GameObject* go = lua.toUserdata<GameObject>(-1);
    lua.pop();
    // A handle of Actor.Find has only its id.
    if (!go) {
        const uint16_t actor = ReadActorId(lua, idx);
        if (s_sceneManager->isPlayerActor(actor)) {
            follow = true;
            return &s_sceneManager->getPlayerActorPosition();
        }
        go = s_sceneManager->getActorGameObject(actor);
    }
    if (go) {
        // One that is off may be somewhere else when it is on again.
        follow = go->isActive();
        return &go->position;
    }
    lua.getField(idx, "x");
    const bool isPoint = lua.isNumber(-1) || IsFixedPointSafe(lua, -1);
    lua.pop();
    if (!isPoint) return nullptr;
    ReadVec3(lua, idx, point.x, point.y, point.z);
    return &point;
}

int LuaAPI::Audio_PlayAt(lua_State* L) {
    psyqo::Lua lua(L);

    const int soundId = clipArg(lua, s_sceneManager);
    psyqo::Vec3 point;
    bool follow;
    const psyqo::Vec3* at = soundSourceArg(lua, 2, point, follow);
    AudioManager::PlaceParams params = {.nearRaw = 0, .farRaw = 0, .volume = 100, .squared = false, .pan = true};
    if (soundId < 0 || !at || !s_sceneManager->getAudio().getClipDistances(soundId, params.nearRaw, params.farRaw)) {
        lua.pushNumber(-1);
        return 1;
    }

    if (lua.isTable(3)) {
        lua.getField(3, "near");
        const bool hasNear = !lua.isNil(-1);
        if (hasNear) params.nearRaw = readFP(lua, -1).value;
        lua.pop();
        lua.getField(3, "far");
        const bool hasFar = !lua.isNil(-1);
        if (hasFar) params.farRaw = readFP(lua, -1).value;
        lua.pop();
        // One that leaves no room for the clip's other one moves it: far is 6 times near.
        if (params.nearRaw >= params.farRaw && hasNear != hasFar) {
            if (hasFar) {
                params.nearRaw = params.farRaw / 6;
            } else {
                params.farRaw = params.nearRaw > INT32_MAX / 6 ? INT32_MAX : params.nearRaw * 6;
            }
        }
        lua.getField(3, "volume");
        if (!lua.isNil(-1)) params.volume = static_cast<int>(toWhole(lua, -1));
        lua.pop();
        lua.getField(3, "falloff");
        if (lua.isString(-1)) params.squared = streq(lua.toString(-1), "squared");
        lua.pop();
        lua.getField(3, "pan");
        if (lua.isBoolean(-1)) params.pan = lua.toBoolean(-1);
        lua.pop();
    }

    lua.pushNumber(s_sceneManager->getAudio().playAt(soundId, *at, follow, params, s_sceneManager->getCamera()));
    return 1;
}

int LuaAPI::Audio_Attach(lua_State* L) {
    psyqo::Lua lua(L);
    psyqo::Vec3 point;
    bool follow;
    const psyqo::Vec3* at = soundSourceArg(lua, 2, point, follow);
    if (!lua.isNumber(1) || !at) return 0;
    s_sceneManager->getAudio().attach(static_cast<int>(lua.toNumber(1)), *at, follow);
    return 0;
}

int LuaAPI::Audio_Detach(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isNumber(1)) return 0;
    s_sceneManager->getAudio().detach(static_cast<int>(lua.toNumber(1)));
    return 0;
}

int LuaAPI::Audio_Find(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (!s_sceneManager || !lua.isString(1)) {
        lua.push();  // nil
        return 1;
    }
    
    const char* name = lua.toString(1);
    int clipIndex;
    if (lua.isString(2)) {
        // Audio.Find(clip, bank)
        clipIndex = s_sceneManager->getAudio().findBankClip(lua.toString(2), name);
    } else {
        clipIndex = s_sceneManager->findAudioClipByName(name);
    }
    
    if (clipIndex >= 0) {
        lua.pushNumber(static_cast<lua_Number>(clipIndex));
    } else {
        lua.push();  // nil
    }
    return 1;
}

// Audio.LoadBank(name) -> true when the bank is loaded (or already was).
int LuaAPI::Audio_LoadBank(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isString(1)) {
        lua.push(false);
        return 1;
    }
    const char* name = lua.toString(1);
    if (s_sceneManager->movieStreaming()) return refuseWhileMovie(L, "Audio.LoadBank");
    lua.push(s_sceneManager->loadSoundBank(name));
    return 1;
}

// Audio.UnloadBank(name) -> true when a bank of that name was loaded.
int LuaAPI::Audio_UnloadBank(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(s_sceneManager && lua.isString(1) && s_sceneManager->unloadSoundBank(lua.toString(1)));
    return 1;
}

int LuaAPI::Audio_IsBankLoaded(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(s_sceneManager && lua.isString(1) && s_sceneManager->soundBankLoaded(lua.toString(1)));
    return 1;
}

int LuaAPI::Audio_Stop(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) return 0;
    int channelId = static_cast<int>(lua.toNumber(1));
    s_sceneManager->getAudio().stopVoice(channelId);
    return 0;
}

int LuaAPI::Audio_SetVolume(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) return 0;
    int channelId = static_cast<int>(lua.toNumber(1));
    int volume = static_cast<int>(lua.toNumber(2));
    int pan = static_cast<int>(lua.optNumber(3, 64));
    s_sceneManager->getAudio().setVoiceVolume(channelId, volume, pan);
    return 0;
}

int LuaAPI::Audio_StopAll(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) return 0;
    s_sceneManager->getAudio().stopAll();
    return 0;
}


// Audio.PlayCDDA(trackNo[, loop]): loop true plays the track again each time it ends (luaapi.hh).
int LuaAPI::Audio_PlayCDDA(lua_State *L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) return 0;
    if (s_sceneManager->movieStreaming()) return refuseWhileMovie(L, "Audio.PlayCDDA");
    s_sceneManager->getMusic().playCDDATrack(static_cast<int>(lua.toNumber(1)), lua.toBoolean(2));
    return 0;
}

int LuaAPI::Audio_ResumeCDDA(lua_State *L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) return 0;
    if (s_sceneManager->movieStreaming()) return refuseWhileMovie(L, "Audio.ResumeCDDA");
    s_sceneManager->getMusic().resumeCDDA();
    return 0;
}

int LuaAPI::Audio_PauseCDDA(lua_State *L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) return 0;
    if (s_sceneManager->movieStreaming()) return refuseWhileMovie(L, "Audio.PauseCDDA");
    s_sceneManager->getMusic().pauseCDDA();
    return 0;
}

int LuaAPI::Audio_StopCDDA(lua_State *L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) return 0;
    if (s_sceneManager->movieStreaming()) return refuseWhileMovie(L, "Audio.StopCDDA");
    s_sceneManager->getMusic().stopCDDA();
    return 0;
}

int LuaAPI::Audio_TellCDDA(lua_State *L) {
    if (!s_sceneManager) return 0;
    if (s_sceneManager->movieStreaming()) return refuseWhileMovie(L, "Audio.TellCDDA");
    if (!lua_isfunction(L, 1)) return 0;
    lua_settop(L, 1);  // tellCDDA takes the one on top
    s_sceneManager->getMusic().tellCDDA(L);
    return 0;
}

int LuaAPI::Audio_SetCDDAVolume(lua_State *L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) return 0;
    s_sceneManager->getMusic().setCDDAVolume(static_cast<int>(lua.toNumber(1)), static_cast<int>(lua.toNumber(2)));
    return 0;
}

}  // namespace psxsplash
