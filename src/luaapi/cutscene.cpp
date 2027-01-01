#include "luaapi.hh"
#include "../cutscene/animation.hh"
#include "../cutscene/cutscene.hh"
#include "helpers.hh"

#include <psyqo/xprintf.h>

namespace psxsplash {

void LuaAPI::RegisterCutscene(psyqo::Lua& L) {
    // ========================================================================
    // CUTSCENE API
    // ========================================================================
    L.newTable();  // Cutscene table
    
    static const Function kFunctions[] = {
        {"Play", Cutscene_Play},
        {"Stop", Cutscene_Stop},
        {"IsPlaying", Cutscene_IsPlaying},
        {"Pause", Cutscene_Pause},
        {"Resume", Cutscene_Resume},
        {"IsPaused", Cutscene_IsPaused},
    };
    Add(L, kFunctions);
    L.setGlobal("Cutscene");
}

void LuaAPI::RegisterAnimation(psyqo::Lua& L) {
    // ========================================================================
    // ANIMATION API
    // ========================================================================
    L.newTable();

    static const Function kFunctions[] = {
        {"Play", Animation_Play},
        {"Stop", Animation_Stop},
        {"IsPlaying", Animation_IsPlaying},
        {"Pause", Animation_Pause},
        {"Resume", Animation_Resume},
        {"IsPaused", Animation_IsPaused},
        {"GetFrame", Animation_GetFrame},
        {"SetFrame", Animation_SetFrame},
    };
    Add(L, kFunctions);
    L.setGlobal("Animation");
}

// ============================================================================
// CUTSCENE API IMPLEMENTATION
// ============================================================================

int LuaAPI::Cutscene_Play(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_cutscenePlayer || !lua.isString(1)) {
        return 0;
    }

    const char* name = lua.toString(1);
    bool loop = false;
    int onCompleteRef = LUA_NOREF;

    // Optional second argument: options table {loop=bool, onComplete=function}
    if (lua.isTable(2)) {
        lua.getField(2, "loop");
        if (lua.isBoolean(-1)) loop = lua.toBoolean(-1);
        lua.pop();

        lua.getField(2, "onComplete");
        if (lua.isFunction(-1)) {
            onCompleteRef = lua.ref();  // pops and stores in registry
        } else {
            lua.pop();
        }
    }

    s_cutscenePlayer->setLuaState(mainState(L));
    if (!s_cutscenePlayer->play(name, loop)) {
        // The one that is playing goes on, with its callback.
        printf("Cutscene.Play: no cutscene '%s'\n", name);
        if (onCompleteRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, onCompleteRef);
        return 0;
    }
    int oldRef = s_cutscenePlayer->getOnCompleteRef();
    if (oldRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, oldRef);
    s_cutscenePlayer->setOnCompleteRef(onCompleteRef);
    return 0;
}

int LuaAPI::Cutscene_Stop(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (s_cutscenePlayer) {
        s_cutscenePlayer->stop();
    }
    return 0;
}

int LuaAPI::Cutscene_IsPlaying(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (s_cutscenePlayer) {
        lua.push(s_cutscenePlayer->isPlaying());
    } else {
        lua.push(false);
    }
    return 1;
}

int LuaAPI::Cutscene_Pause(lua_State* L) {
    if (s_cutscenePlayer) s_cutscenePlayer->setPaused(true);
    return 0;
}

int LuaAPI::Cutscene_Resume(lua_State* L) {
    if (s_cutscenePlayer) s_cutscenePlayer->setPaused(false);
    return 0;
}

int LuaAPI::Cutscene_IsPaused(lua_State* L) {
    psyqo::Lua(L).push(s_cutscenePlayer && s_cutscenePlayer->isPaused());
    return 1;
}

// ============================================================================
// ANIMATION API IMPLEMENTATION
// ============================================================================

int LuaAPI::Animation_Play(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_animationPlayer || !lua.isString(1)) {
        return 0;
    }

    const char* name = lua.toString(1);
    bool loop = false;
    int onCompleteRef = LUA_NOREF;

    if (lua.isTable(2)) {
        lua.getField(2, "loop");
        if (lua.isBoolean(-1)) loop = lua.toBoolean(-1);
        lua.pop();

        lua.getField(2, "onComplete");
        if (lua.isFunction(-1)) {
            onCompleteRef = lua.ref();  // pops and stores in registry
        } else {
            lua.pop();
        }
    }

    s_animationPlayer->setLuaState(mainState(L));
    const int slot = s_animationPlayer->play(name, loop);
    if (slot < 0) {
        printf("Animation.Play: no animation '%s', or too many are playing\n", name);
        if (onCompleteRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, onCompleteRef);
    } else {
        s_animationPlayer->setOnCompleteRef(slot, onCompleteRef);
    }

    return 0;
}

int LuaAPI::Animation_Stop(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_animationPlayer) return 0;

    if (lua.isString(1)) {
        s_animationPlayer->stop(lua.toString(1));
    } else {
        s_animationPlayer->stopAll();
    }
    return 0;
}

int LuaAPI::Animation_IsPlaying(lua_State* L) {
    psyqo::Lua lua(L);

    if (s_animationPlayer && lua.isString(1)) {
        lua.push(s_animationPlayer->isPlaying(lua.toString(1)));
    } else {
        lua.push(false);
    }
    return 1;
}

// Animation.Pause and Resume: no name is every animation, a name that is not
// a string is a mistake in the script and does nothing.
static void pauseAnimations(lua_State* L, AnimationPlayer* player, bool paused) {
    psyqo::Lua lua(L);
    if (player && (lua.isNoneOrNil(1) || lua.isString(1))) player->setPaused(lua.toString(1), paused);
}

int LuaAPI::Animation_Pause(lua_State* L) {
    pauseAnimations(L, s_animationPlayer, true);
    return 0;
}

int LuaAPI::Animation_Resume(lua_State* L) {
    pauseAnimations(L, s_animationPlayer, false);
    return 0;
}

int LuaAPI::Animation_IsPaused(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(s_animationPlayer && lua.isString(1) && s_animationPlayer->isPaused(lua.toString(1)));
    return 1;
}

int LuaAPI::Animation_GetFrame(lua_State* L) {
    psyqo::Lua lua(L);
    lua.pushNumber(s_animationPlayer && lua.isString(1) ? s_animationPlayer->getFrame(lua.toString(1)) : -1);
    return 1;
}

int LuaAPI::Animation_SetFrame(lua_State* L) {
    psyqo::Lua lua(L);
    if (s_animationPlayer && lua.isString(1) && lua.isNumber(2))
        s_animationPlayer->setFrame(lua.toString(1), static_cast<int>(lua.toNumber(2)));
    return 0;
}

}  // namespace psxsplash
