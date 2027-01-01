#include "../luaapi.hh"
#include "../scenemanager.hh"
#include "../songplayer.hh"
#include "helpers.hh"

namespace psxsplash {

void LuaAPI::RegisterMusic(psyqo::Lua& L) {
    // ========================================================================
    // MUSIC API
    // ========================================================================
    L.newTable();

    L.push(Music_Play);
    L.setField(-2, "Play");

    L.push(Music_Stop);
    L.setField(-2, "Stop");

    L.push(Music_SetVolume);
    L.setField(-2, "SetVolume");

    L.push(Music_IsPlaying);
    L.setField(-2, "IsPlaying");

    L.push(Music_Position);
    L.setField(-2, "Position");

    L.setGlobal("Music");
}

int LuaAPI::Music_Play(lua_State* L) {
    psyqo::Lua lua(L);
    char name[SongPlayer::c_nameSize] = {};
    const bool ok = lua.isString(1) && copyDiscName(lua.toString(1), name, sizeof name);
    if (ok) SongPlayer::Get().request(name);
    lua.push(ok);
    return 1;
}

int LuaAPI::Music_Stop(lua_State* L) {
    SongPlayer::Get().requestStop();
    return 0;
}

int LuaAPI::Music_SetVolume(lua_State* L) {
    psyqo::Lua lua(L);
    SongPlayer::Get().setVolume(static_cast<int>(lua.toNumber(1)));
    return 0;
}

int LuaAPI::Music_IsPlaying(lua_State* L) {
    psyqo::Lua lua(L);
    char name[SongPlayer::c_nameSize] = {};
    const SongPlayer& player = SongPlayer::Get();
    if (lua.isString(1)) {
        lua.push(copyDiscName(lua.toString(1), name, sizeof name) && player.playing(name));
    } else {
        lua.push(player.playing());
    }
    return 1;
}

int LuaAPI::Music_Position(lua_State* L) {
    psyqo::Lua lua(L);
    const SongPlayer& player = SongPlayer::Get();
    if (!player.playing()) return 0;
    // The row can turn between the two reads.
    unsigned order, row;
    do {
        order = player.order();
        row = player.row();
    } while (order != player.order());
    lua.pushNumber(static_cast<lua_Number>(order));
    lua.pushNumber(static_cast<lua_Number>(row));
    return 2;
}

}  // namespace psxsplash
