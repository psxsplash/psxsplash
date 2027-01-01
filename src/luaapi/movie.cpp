#include "../luaapi.hh"
#include "../scenemanager.hh"
#include "helpers.hh"

#include <psyqo/xprintf.h>

namespace psxsplash {

void LuaAPI::RegisterMovie(psyqo::Lua& L) {
    // ========================================================================
    // MOVIE API
    // ========================================================================
    L.newTable();

    L.push(Movie_Play);
    L.setField(-2, "Play");

    L.push(Movie_Stop);
    L.setField(-2, "Stop");

    L.push(Movie_IsPlaying);
    L.setField(-2, "IsPlaying");

    L.push(Movie_Frame);
    L.setField(-2, "Frame");

    L.push(Movie_ReadSpeed);
    L.setField(-2, "ReadSpeed");

    L.push(Movie_PlayOn);
    L.setField(-2, "PlayOn");

    L.push(Movie_StopOn);
    L.setField(-2, "StopOn");

    L.setGlobal("Movie");
}

int LuaAPI::Movie_Play(lua_State* L) {
    psyqo::Lua lua(L);

    MoviePlayer::Request request;
    if (!s_sceneManager || !lua.isString(1) || !copyDiscName(lua.toString(1), request.name, sizeof request.name)) {
        lua.push(false);
        return 1;
    }

    // Optional second argument: {skip=bool, loop=bool, overlay=bool, x=n, y=n, speed=1|2,
    // thenScene=n, rgb24=bool, onComplete=function, onUpdate=function}
    bool rgb24Set = false;
    if (lua.isTable(2)) {
        lua.getField(2, "skip");
        if (lua.isBoolean(-1)) request.skippable = lua.toBoolean(-1);
        lua.pop();

        lua.getField(2, "loop");
        if (lua.isBoolean(-1)) request.loop = lua.toBoolean(-1);
        lua.pop();

        lua.getField(2, "overlay");
        if (lua.isBoolean(-1)) request.overlay = lua.toBoolean(-1);
        lua.pop();

        lua.getField(2, "speed");
        if (lua.isNumber(-1)) request.speed = static_cast<uint8_t>(lua.toNumber(-1));
        lua.pop();

        lua.getField(2, "x");
        if (lua.isNumber(-1)) request.x = static_cast<int16_t>(lua.toNumber(-1));
        lua.pop();

        lua.getField(2, "y");
        if (lua.isNumber(-1)) request.y = static_cast<int16_t>(lua.toNumber(-1));
        lua.pop();

        lua.getField(2, "thenScene");
        if (lua.isNumber(-1)) request.thenScene = static_cast<int>(lua.toNumber(-1));
        lua.pop();

        lua.getField(2, "rgb24");
        if (lua.isBoolean(-1)) {
            request.rgb24 = lua.toBoolean(-1);
            rgb24Set = true;
        }
        lua.pop();

        // A callback needs the scene's Lua, which a then-scene movie frees.
        lua.getField(2, "onComplete");
        if (lua.isFunction(-1) && request.thenScene < 0) {
            request.onComplete = lua.ref();  // pops and stores in registry
        } else {
            lua.pop();
        }

        lua.getField(2, "onUpdate");
        if (lua.isFunction(-1) && request.thenScene < 0) {
            request.onUpdate = lua.ref();
        } else {
            lua.pop();
        }
    }

    // A 16-bit UI image, drawn behind the scene, that the movie plays into as the game runs.
    if (lua.isTable(2)) {
        lua.getField(2, "behind");
        const bool wanted = lua.isNumber(-1);
        const bool ready = wanted && s_sceneManager->setMovieBehind(static_cast<int>(lua.toNumber(-1)), request);
        lua.pop();
        if (wanted && !ready) {
            if (request.onComplete != MoviePlayer::c_noRef) luaL_unref(L, LUA_REGISTRYINDEX, request.onComplete);
            if (request.onUpdate != MoviePlayer::c_noRef) luaL_unref(L, LUA_REGISTRYINDEX, request.onUpdate);
            lua.push(false);
            return 1;
        }
    }
    // In place the picture has to stay inside the framebuffers: 24 bits would
    // run over the textures beside them, which the scene still needs.
    if (request.thenScene >= 0 && !rgb24Set) request.rgb24 = true;
    if (request.thenScene < 0) request.rgb24 = false;
    if (request.rgb24 || request.thenScene >= 0 || request.behind()) request.overlay = false;  // nothing to lay it over
    // No script runs to end a looping movie unless onUpdate does (Movie.Stop); behind, the scene's load does.
    if (request.loop && request.onUpdate == MoviePlayer::c_noRef && !request.behind()) request.skippable = true;

    const bool queued = s_sceneManager->requestMovie(request);
    if (!queued && request.onComplete != MoviePlayer::c_noRef) luaL_unref(L, LUA_REGISTRYINDEX, request.onComplete);
    if (!queued && request.onUpdate != MoviePlayer::c_noRef) luaL_unref(L, LUA_REGISTRYINDEX, request.onUpdate);
    lua.push(queued);
    return 1;
}

int LuaAPI::Movie_Stop(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(s_sceneManager && s_sceneManager->stopMovie());
    return 1;
}

int LuaAPI::Movie_IsPlaying(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(s_sceneManager && s_sceneManager->isMovieBusy());
    return 1;
}

int LuaAPI::Movie_ReadSpeed(lua_State* L) {
    psyqo::Lua lua(L);
    lua.pushNumber(static_cast<lua_Number>(s_sceneManager ? s_sceneManager->readSpeed() : 0));
    return 1;
}

int LuaAPI::Movie_Frame(lua_State* L) {
    psyqo::Lua lua(L);
    lua.pushNumber(static_cast<lua_Number>(s_sceneManager ? s_sceneManager->movieFramesShown() : 0));
    return 1;
}

int LuaAPI::Movie_PlayOn(lua_State* L) {
    psyqo::Lua lua(L);

    char name[9];
    if (!s_sceneManager || !lua.isString(2) || !copyDiscName(lua.toString(2), name, sizeof name)) {
        lua.push(false);
        return 1;
    }
    // One stream at a time: a full-screen or behind movie has the drive.
    if (s_sceneManager->movieStreaming()) {
        printf("Movie %s: not while a movie plays\n", name);
        lua.push(false);
        return 1;
    }
    // An entity, or a UI image's handle from UI.FindElement.
    GameObject* target = nullptr;
    int element = -1;
    if (lua.isNumber(1)) {
        element = static_cast<int>(lua.toNumber(1));
    } else if (lua.isTable(1)) {
        lua.getField(1, "__cpp_ptr");
        target = lua.toUserdata<GameObject>(-1);
        lua.pop();
    }
    if (!target && element < 0) {
        lua.push(false);
        return 1;
    }

    // Optional third argument: {fps=n, loop=bool, onComplete=function}
    MovieTexture::Options options;
    if (lua.isTable(3)) {
        lua.getField(3, "fps");
        if (lua.isNumber(-1)) options.fps = static_cast<uint8_t>(lua.toNumber(-1));
        lua.pop();

        lua.getField(3, "loop");
        if (lua.isBoolean(-1)) options.loop = lua.toBoolean(-1);
        lua.pop();

        lua.getField(3, "onComplete");
        if (lua.isFunction(-1)) {
            options.onComplete = lua.ref();  // pops and stores in registry
        } else {
            lua.pop();
        }
    }

    const bool started = target ? s_sceneManager->playMovieOn(name, target, options)
                                : s_sceneManager->playMovieOnImage(name, element, options);
    if (!started && options.onComplete != MovieTexture::c_noRef) {
        luaL_unref(L, LUA_REGISTRYINDEX, options.onComplete);
    }
    lua.push(started);
    return 1;
}

int LuaAPI::Movie_StopOn(lua_State* L) {
    if (s_sceneManager) s_sceneManager->stopMovieOn();
    return 0;
}

}  // namespace psxsplash
