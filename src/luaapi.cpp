#include "luaapi.hh"
#include "features.hh"
#include "memorycardmanager.hh"
#include "scenemanager.hh"
#include "gameobject.hh"
#include "controls.hh"
#include "camera.hh"
#include "cutscene.hh"
#include "animation.hh"
#include "skinmesh.hh"
#include "sio1.hh"
#include "songplayer.hh"
#include "spritesystem.hh"
#include "tilesystem.hh"
#include "particlesystem.hh"
#include "uisystem.hh"
#include "uitextri.hh"
#include "networkmanager.hh"

#include "renderer.hh"
#include "screenfx.hh"

#include <psyqo/atan2.hh>
#include <psyqo/gte-math.hh>
#include <psyqo/soft-math.hh>
#include <psyqo/trigonometry.hh>
#include <psyqo/fixed-point.hh>
#include "gtemath.hh"
#include "luautility.hh"
#include "interactmath.hh"
#include "luaapi/helpers.hh"
#include "streq.hh"

#include <psyqo/xprintf.h>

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

// PlayerProperty values (Player.SetProperty / GetProperty).
enum : int {
    kPlayerMoveSpeed,
    kPlayerSprintSpeed,
    kPlayerTurnSpeed,
    kPlayerSprintMode,
    kPlayerJumpVelocity,
    kPlayerGravity,
};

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
    // ========================================================================
    // CUTSCENE API
    // ========================================================================
    L.newTable();  // Cutscene table
    
    L.push(Cutscene_Play);
    L.setField(-2, "Play");
    
    L.push(Cutscene_Stop);
    L.setField(-2, "Stop");
    
    L.push(Cutscene_IsPlaying);
    L.setField(-2, "IsPlaying");

    L.push(Cutscene_Pause);
    L.setField(-2, "Pause");

    L.push(Cutscene_Resume);
    L.setField(-2, "Resume");

    L.push(Cutscene_IsPaused);
    L.setField(-2, "IsPaused");
    
    L.setGlobal("Cutscene");
#else
    RegisterCompiledOut(L, "Cutscene", "cutscene");
#endif

#if PSXSPLASH_FEATURE_MUSIC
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
#else
    RegisterCompiledOut(L, "Music", "music");
#endif

#if PSXSPLASH_FEATURE_MOVIE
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
#else
    RegisterCompiledOut(L, "Movie", "movie");
#endif

#if PSXSPLASH_FEATURE_CUTSCENE
    // ========================================================================
    // ANIMATION API
    // ========================================================================
    L.newTable();

    L.push(Animation_Play);
    L.setField(-2, "Play");

    L.push(Animation_Stop);
    L.setField(-2, "Stop");

    L.push(Animation_IsPlaying);
    L.setField(-2, "IsPlaying");

    L.push(Animation_Pause);
    L.setField(-2, "Pause");

    L.push(Animation_Resume);
    L.setField(-2, "Resume");

    L.push(Animation_IsPaused);
    L.setField(-2, "IsPaused");

    L.setGlobal("Animation");
#else
    RegisterCompiledOut(L, "Animation", "cutscene");
#endif

#if PSXSPLASH_FEATURE_SKIN
    // ========================================================================
    // SKINNED ANIMATION API
    // ========================================================================
    L.newTable();

    L.push(SkinnedAnim_Play);
    L.setField(-2, "Play");

    L.push(SkinnedAnim_Stop);
    L.setField(-2, "Stop");

    L.push(SkinnedAnim_IsPlaying);
    L.setField(-2, "IsPlaying");

    L.push(SkinnedAnim_Pause);
    L.setField(-2, "Pause");

    L.push(SkinnedAnim_Resume);
    L.setField(-2, "Resume");

    L.push(SkinnedAnim_IsPaused);
    L.setField(-2, "IsPaused");

    L.push(SkinnedAnim_GetClip);
    L.setField(-2, "GetClip");

    L.push(SkinnedAnim_GetBone);
    L.setField(-2, "GetBone");

    L.setGlobal("SkinnedAnim");
#else
    RegisterCompiledOut(L, "SkinnedAnim", "skin");
#endif

    // ========================================================================
    // CONTROLS API
    // ========================================================================
    L.newTable();

    L.push(Controls_SetEnabledPlayer1);
    L.setField(-2, "SetEnabledPlayer1");

    L.push(Controls_IsEnabledPlayer1);
    L.setField(-2, "IsEnabledPlayer1");

    L.push(Controls_SetEnabledPlayer2);
    L.setField(-2, "SetEnabledPlayer2");

    L.push(Controls_IsEnabledPlayer2);
    L.setField(-2, "IsEnabledPlayer2");

    L.setGlobal("Controls");

    // ========================================================================
    // INTERACT API
    // ========================================================================
    L.newTable();

    L.push(Interact_SetEnabled);
    L.setField(-2, "SetEnabled");

    L.push(Interact_IsEnabled);
    L.setField(-2, "IsEnabled");

    L.push(Interact_SetRadius);
    L.setField(-2, "SetRadius");

    L.push(Interact_GetRadius);
    L.setField(-2, "GetRadius");

    L.push(Interact_SetFacingAngle);
    L.setField(-2, "SetFacingAngle");

    L.push(Interact_GetFacingAngle);
    L.setField(-2, "GetFacingAngle");

    L.push(Interact_IsInside);
    L.setField(-2, "IsInside");

    L.push(Interact_GetTarget);
    L.setField(-2, "GetTarget");

    L.setGlobal("Interact");

#if PSXSPLASH_FEATURE_COLLISION
    // ========================================================================
    // TRIGGER API
    // ========================================================================
    L.newTable();

    L.push(Trigger_IsInside);
    L.setField(-2, "IsInside");

    L.push(Trigger_GetInside);
    L.setField(-2, "GetInside");

    L.push(Trigger_SetEnabled);
    L.setField(-2, "SetEnabled");

    L.push(Trigger_IsEnabled);
    L.setField(-2, "IsEnabled");

    L.setGlobal("Trigger");

    // ========================================================================
    // COLLISION API
    // ========================================================================
    L.newTable();

    L.push(Collision_GetGroups);
    L.setField(-2, "GetGroups");

    L.push(Collision_SetGroups);
    L.setField(-2, "SetGroups");

    L.push(Collision_GetHits);
    L.setField(-2, "GetHits");

    L.push(Collision_SetHits);
    L.setField(-2, "SetHits");

    L.push(Collision_InGroup);
    L.setField(-2, "InGroup");

    L.push(Collision_IsTouching);
    L.setField(-2, "IsTouching");

    L.setGlobal("Collision");

    {
        static const struct {
            const char* name;
            uint8_t bit;
        } kGroups[] = {
            {"A", 0x01}, {"B", 0x02}, {"C", 0x04}, {"D", 0x08},
            {"E", 0x10}, {"F", 0x20}, {"G", 0x40}, {"Player", HitBoxes::HITS_PLAYER},
        };
        L.newTable();
        for (auto& g : kGroups) {
            L.pushNumber(g.bit);
            L.setField(-2, g.name);
        }
        L.setGlobal("CollisionGroup");
    }
#endif

#if PSXSPLASH_FEATURE_UI
    // ========================================================================
    // UI API
    // ========================================================================
    L.newTable();  // UI table
    
    L.push(UI_FindCanvas);
    L.setField(-2, "FindCanvas");
    
    L.push(UI_SetCanvasVisible);
    L.setField(-2, "SetCanvasVisible");
    
    L.push(UI_IsCanvasVisible);
    L.setField(-2, "IsCanvasVisible");
    
    L.push(UI_FindElement);
    L.setField(-2, "FindElement");
    
    L.push(UI_SetVisible);
    L.setField(-2, "SetVisible");
    
    L.push(UI_IsVisible);
    L.setField(-2, "IsVisible");
    
    L.push(UI_SetText);
    L.setField(-2, "SetText");

    L.push(UI_GetText);
    L.setField(-2, "GetText");
    
    L.push(UI_SetProgress);
    L.setField(-2, "SetProgress");
    
    L.push(UI_GetProgress);
    L.setField(-2, "GetProgress");
    
    L.push(UI_SetColor);
    L.setField(-2, "SetColor");

    L.push(UI_GetColor);
    L.setField(-2, "GetColor");
    
    L.push(UI_SetPosition);
    L.setField(-2, "SetPosition");

    L.push(UI_GetPosition);
    L.setField(-2, "GetPosition");

    L.push(UI_SetSize);
    L.setField(-2, "SetSize");

    L.push(UI_GetSize);
    L.setField(-2, "GetSize");

    L.push(UI_SetProgressColors);
    L.setField(-2, "SetProgressColors");

    L.push(UI_SetFrame);
    L.setField(-2, "SetFrame");

    L.push(UI_GetFrame);
    L.setField(-2, "GetFrame");

    L.push(UI_GetElementType);
    L.setField(-2, "GetElementType");

    L.push(UI_GetElementCount);
    L.setField(-2, "GetElementCount");

    L.push(UI_GetElementByIndex);
    L.setField(-2, "GetElementByIndex");
    
    L.push(UI_DrawLine);
    L.setField(-2, "DrawLine");

    L.push(UI_DrawTriangle);
    L.setField(-2, "DrawTriangle");

    L.push(UI_DrawTexturedTriangle);
    L.setField(-2, "DrawTexturedTriangle");

    L.setGlobal("UI");
#else
    RegisterCompiledOut(L, "UI", "ui");
#endif

#if PSXSPLASH_FEATURE_SPRITES
    // ========================================================================
    // SPRITE API
    // ========================================================================
    L.newTable();  // Sprite table

    L.push(Sprite_SheetIndex);
    L.setField(-2, "SheetIndex");
    L.push(Sprite_AnimIndex);
    L.setField(-2, "AnimIndex");
    L.push(Sprite_Create);
    L.setField(-2, "Create");
    L.push(Sprite_Destroy);
    L.setField(-2, "Destroy");
    L.push(Sprite_SetPos);
    L.setField(-2, "SetPos");
    L.push(Sprite_SetWorldPos);
    L.setField(-2, "SetWorldPos");
    L.push(Sprite_BindToActor);
    L.setField(-2, "BindToActor");
    L.push(Sprite_SetFrame);
    L.setField(-2, "SetFrame");
    L.push(Sprite_PlayAnim);
    L.setField(-2, "PlayAnim");
    L.push(Sprite_StopAnim);
    L.setField(-2, "StopAnim");
    L.push(Sprite_SetFacingFromYaw);
    L.setField(-2, "SetFacingFromYaw");
    L.push(Sprite_SetVisible);
    L.setField(-2, "SetVisible");
    L.push(Sprite_IsVisible);
    L.setField(-2, "IsVisible");
    L.push(Sprite_SetFlip);
    L.setField(-2, "SetFlip");
    L.push(Sprite_SetColor);
    L.setField(-2, "SetColor");
    L.push(Sprite_SetLayer);
    L.setField(-2, "SetLayer");
    L.push(Sprite_SetSize);
    L.setField(-2, "SetSize");
    L.push(Sprite_SetIgnoreViewOffset);
    L.setField(-2, "SetIgnoreViewOffset");
    L.push(Sprite_SetViewOffset);
    L.setField(-2, "SetViewOffset");
    L.push(Sprite_GetViewOffset);
    L.setField(-2, "GetViewOffset");
    L.push(Sprite_Count);
    L.setField(-2, "Count");

    L.setGlobal("Sprite");
#else
    RegisterCompiledOut(L, "Sprite", "sprites");
#endif

#if PSXSPLASH_FEATURE_PARTICLES
    // ========================================================================
    // PARTICLES API
    // ========================================================================
    L.newTable();  // Particles table

    L.push(Particles_Find);
    L.setField(-2, "Find");
    L.push(Particles_Play);
    L.setField(-2, "Play");
    L.push(Particles_Stop);
    L.setField(-2, "Stop");
    L.push(Particles_Clear);
    L.setField(-2, "Clear");
    L.push(Particles_Burst);
    L.setField(-2, "Burst");
    L.push(Particles_IsPlaying);
    L.setField(-2, "IsPlaying");
    L.push(Particles_Count);
    L.setField(-2, "Count");

    L.setGlobal("Particles");
#else
    RegisterCompiledOut(L, "Particles", "particles");
#endif

#if PSXSPLASH_FEATURE_LIGHTS
    // ========================================================================
    // LIGHT API
    // ========================================================================
    L.newTable();  // Light table

    L.push(Light_Find);
    L.setField(-2, "Find");
    L.push(Light_SetPosition);
    L.setField(-2, "SetPosition");
    L.push(Light_SetColor);
    L.setField(-2, "SetColor");
    L.push(Light_SetRadius);
    L.setField(-2, "SetRadius");
    L.push(Light_SetIntensity);
    L.setField(-2, "SetIntensity");
    L.push(Light_SetEnabled);
    L.setField(-2, "SetEnabled");

    L.setGlobal("Light");
#else
    RegisterCompiledOut(L, "Light", "lights");
#endif

#if PSXSPLASH_FEATURE_BACKGROUNDS
    // ========================================================================
    // BACKGROUND API
    // ========================================================================
    L.newTable();  // Background table

    L.push(Background_Show);
    L.setField(-2, "Show");
    L.push(Background_Hide);
    L.setField(-2, "Hide");
    L.push(Background_Current);
    L.setField(-2, "Current");

    L.setGlobal("Background");
#else
    RegisterCompiledOut(L, "Background", "backgrounds");
#endif

#if PSXSPLASH_FEATURE_SPRITES
    // ========================================================================
    // TILE API
    // ========================================================================
    L.newTable();  // Tile table

    L.push(Tile_Walkable);
    L.setField(-2, "Walkable");
    L.push(Tile_RayClear);
    L.setField(-2, "RayClear");
    L.push(Tile_MoveActor);
    L.setField(-2, "MoveActor");
    L.push(Tile_Active);
    L.setField(-2, "Active");
    L.push(Tile_MapSize);
    L.setField(-2, "MapSize");
    L.push(Tile_ObjectCount);
    L.setField(-2, "ObjectCount");
    L.push(Tile_ObjectAt);
    L.setField(-2, "ObjectAt");

    // No Tile.KIND here on purpose: the engine attaches no meaning to an object's
    // kind byte. A game defines its own kind constants, and the values only have
    // to agree with what its tilemap was painted with.
    L.setGlobal("Tile");
#else
    RegisterCompiledOut(L, "Tile", "sprites");
#endif

    // ========================================================================
    // PLAYER API
    // ========================================================================

    L.newTable();  
    
    L.push(Player_SetPosition);
    L.setField(-2, "SetPosition");

    L.push(Player_GetPosition);
    L.setField(-2, "GetPosition");

    L.push(Player_SetRotation);
    L.setField(-2, "SetRotation");

    L.push(Player_GetRotation);
    L.setField(-2, "GetRotation");

    L.push(Player_SetMoveYaw);
    L.setField(-2, "SetMoveYaw");
    L.push(Player_GetMoveDirection);
    L.setField(-2, "GetMoveDirection");
    L.push(Player_IsGrounded);
    L.setField(-2, "IsGrounded");
    L.push(Player_GetVerticalSpeed);
    L.setField(-2, "GetVerticalSpeed");
    L.push(Player_SetVerticalSpeed);
    L.setField(-2, "SetVerticalSpeed");

    L.push(Player_SetAction);
    L.setField(-2, "SetAction");
    L.push(Player_GetAction);
    L.setField(-2, "GetAction");
    L.push(Player_ResetActions);
    L.setField(-2, "ResetActions");
    L.push(Player_SetProperty);
    L.setField(-2, "SetProperty");
    L.push(Player_GetProperty);
    L.setField(-2, "GetProperty");

    L.setGlobal("Player");

    // What Player.SetAction rebinds (playeractions.hh).
    {
        static const struct {
            const char* name;
            playeractions::Action action;
        } kActions[] = {
            {"Forward", playeractions::Forward},       {"Back", playeractions::Back},
            {"StrafeLeft", playeractions::StrafeLeft}, {"StrafeRight", playeractions::StrafeRight},
            {"TurnLeft", playeractions::TurnLeft},     {"TurnRight", playeractions::TurnRight},
            {"LookUp", playeractions::LookUp},         {"LookDown", playeractions::LookDown},
            {"Jump", playeractions::Jump},             {"Sprint", playeractions::Sprint},
            {"Interact", playeractions::Interact},
        };
        L.newTable();
        for (auto& a : kActions) {
            L.pushNumber(static_cast<lua_Number>(a.action));
            L.setField(-2, a.name);
        }
        L.setGlobal("PlayerAction");
    }

    // What Player.SetProperty sets.
    L.newTable();
    L.pushNumber(kPlayerMoveSpeed);
    L.setField(-2, "MoveSpeed");
    L.pushNumber(kPlayerSprintSpeed);
    L.setField(-2, "SprintSpeed");
    L.pushNumber(kPlayerTurnSpeed);
    L.setField(-2, "TurnSpeed");
    L.pushNumber(kPlayerSprintMode);
    L.setField(-2, "SprintMode");
    L.pushNumber(kPlayerJumpVelocity);
    L.setField(-2, "JumpVelocity");
    L.pushNumber(kPlayerGravity);
    L.setField(-2, "Gravity");
    L.setGlobal("PlayerProperty");

    L.newTable();
    L.pushNumber(static_cast<lua_Number>(playeractions::SprintMode::Hold));
    L.setField(-2, "Hold");
    L.pushNumber(static_cast<lua_Number>(playeractions::SprintMode::Toggle));
    L.setField(-2, "Toggle");
    L.setGlobal("PlayerSprint");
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

#if PSXSPLASH_FEATURE_MOVIE || PSXSPLASH_FEATURE_MUSIC
// The disc holds MOVIES/<NAME>.STR and MUSIC/<NAME>.XMP, so a name is what an ISO 9660 file name can be.
static bool copyDiscName(const char* name, char* out, size_t size) {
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
#endif

#if PSXSPLASH_FEATURE_MUSIC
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
#endif

#if PSXSPLASH_FEATURE_MOVIE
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
#endif

#if PSXSPLASH_FEATURE_CUTSCENE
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

#endif
#if PSXSPLASH_FEATURE_SKIN
// ============================================================================
// SKINNED ANIMATION API IMPLEMENTATION
// ============================================================================

// The skinned object an argument stands for: its handle, or its name (the
// first object with it, so a spawn pool's copies need the handle). -1 for none.
int LuaAPI::ReadSkin(psyqo::Lua& lua, int idx) {
    if (!s_sceneManager) return -1;
    if (lua.isTable(idx)) {
        const uint16_t actor = ReadActorId(lua, idx);
        return actor != 0xFFFF && actor > 0 ? s_sceneManager->skinAnimOfObject(actor - 1) : -1;
    }
    return lua.isString(idx) ? s_sceneManager->findSkinAnimByObjectName(lua.toString(idx)) : -1;
}

// One object's clip, or every one in the scene without an argument.
void LuaAPI::PauseSkins(psyqo::Lua lua, bool paused) {
    if (!s_sceneManager) return;
    auto set = [paused](int si) {
        SkinAnimState& state = s_sceneManager->getSkinAnimState(si);
        // Nothing to hold when its clip has ended, and any crossfade with it.
        state.paused = paused && (state.playing || state.fadeLength > 0);
    };
    if (lua.isNoneOrNil(1)) {
        for (int si = 0; si < s_sceneManager->getSkinnedMeshCount(); si++) set(si);
    } else if (const int si = ReadSkin(lua, 1); si >= 0) {
        set(si);
    }
}

int LuaAPI::SkinnedAnim_Pause(lua_State* L) {
    PauseSkins(L, true);
    return 0;
}

int LuaAPI::SkinnedAnim_Resume(lua_State* L) {
    PauseSkins(L, false);
    return 0;
}

int LuaAPI::SkinnedAnim_IsPaused(lua_State* L) {
    psyqo::Lua lua(L);
    const int si = ReadSkin(lua, 1);
    lua.push(si >= 0 && s_sceneManager->getSkinAnimState(si).paused);
    return 1;
}

int LuaAPI::SkinnedAnim_Play(lua_State* L) {
    psyqo::Lua lua(L);
    if (!lua.isString(2)) return 0;

    const char* clipName = lua.toString(2);

    int si = ReadSkin(lua, 1);
    if (si < 0) return 0;

    SkinAnimSet& animSet = s_sceneManager->getSkinAnimSet(si);
    SkinAnimState& animState = s_sceneManager->getSkinAnimState(si);

    // Find clip by name
    int clipIdx = -1;
    for (int ci = 0; ci < animSet.clipCount; ci++) {
        if (animSet.clips[ci].name && streq(animSet.clips[ci].name, clipName)) {
            clipIdx = ci;
            break;
        }
    }
    if (clipIdx < 0) return 0;

    bool loop = false;
    uint16_t fade = 0;
    int onCompleteRef = LUA_NOREF;

    if (lua.isTable(3)) {
        lua.getField(3, "loop");
        if (lua.isBoolean(-1)) loop = lua.toBoolean(-1);
        lua.pop();

        // fade: crossfade length in 30 fps frames from the pose being drawn.
        lua.getField(3, "fade");
        if (lua.isNumber(-1)) {
            int32_t f = static_cast<int32_t>(lua.toNumber(-1));
            fade = f <= 0 ? 0 : (f > 0xFFFF ? 0xFFFF : (uint16_t)f);
        }
        lua.pop();

        lua.getField(3, "onComplete");
        if (lua.isFunction(-1)) {
            onCompleteRef = lua.ref();  // pops and stores in registry
        } else {
            lua.pop();
        }
    }

    // Snapshot the outgoing clip before it is replaced (fade 0: snap).
    SkinPose_BeginFade(animSet, &animState, fade);
    animState.currentClip = (uint8_t)clipIdx;
    animState.currentFrame = 0;
    animState.subFrame = 0;
    animState.playing = true;
    animState.paused = false;
    animState.loop = loop;

    // Release old callback if any
    if (animState.luaCallbackRef != LUA_NOREF) {
        luaL_unref(L, LUA_REGISTRYINDEX, animState.luaCallbackRef);
    }
    animState.luaCallbackRef = onCompleteRef;

    return 0;
}

int LuaAPI::SkinnedAnim_Stop(lua_State* L) {
    psyqo::Lua lua(L);
    int si = ReadSkin(lua, 1);
    if (si < 0) return 0;

    SkinAnimState& animState = s_sceneManager->getSkinAnimState(si);
    animState.playing = false;
    animState.paused = false;
    SkinPose_BeginFade(s_sceneManager->getSkinAnimSet(si), &animState, 0);  // freeze on the current clip

    // Release callback
    if (animState.luaCallbackRef != LUA_NOREF) {
        luaL_unref(L, LUA_REGISTRYINDEX, animState.luaCallbackRef);
        animState.luaCallbackRef = LUA_NOREF;
    }

    return 0;
}

int LuaAPI::SkinnedAnim_IsPlaying(lua_State* L) {
    psyqo::Lua lua(L);
    int si = ReadSkin(lua, 1);
    if (si < 0) {
        lua.push(false);
        return 1;
    }

    lua.push(s_sceneManager->getSkinAnimState(si).playing);
    return 1;
}

// A joint's posed world transform. The skin matrix M (rotation boneRot,
// translation t) carries the joint's bind position, plus an offset given in the
// bone's own frame, into object space; the object's transform then takes it to
// the world. rot = objRot * boneRot, the frame the offset is measured in.
static bool SkinBoneWorld(const SkinAnimSet& set, const SkinAnimState& state, const GameObject& go,
                          int bi, const psyqo::Vec3& offset, psyqo::Vec3* pos, psyqo::Matrix33* rot) {
    // The same pose the renderer draws, frame lerp and crossfade included.
    BakedBoneMatrix pose;
    if (!set.bindPositions || bi < 0 || bi >= set.boneCount ||
        !SkinPose_ComputeBone(set, state, bi, &pose)) {
        return false;
    }
    psyqo::Matrix33 boneRot;
    for (int r = 0; r < 3; r++) {
        boneRot.vs[r].x.value = pose.r[r * 3];
        boneRot.vs[r].y.value = pose.r[r * 3 + 1];
        boneRot.vs[r].z.value = pose.r[r * 3 + 2];
    }

    const int16_t* bind = &set.bindPositions[bi * 3];
    psyqo::Vec3 p;
    p.x.value = bind[0] + offset.x.value;
    p.y.value = bind[1] + offset.y.value;
    p.z.value = bind[2] + offset.z.value;
    psyqo::Vec3 local;
    psyqo::SoftMath::matrixVecMul3(boneRot, p, &local);
    local.x.value += pose.t[0];
    local.y.value += pose.t[1];
    local.z.value += pose.t[2];

    psyqo::SoftMath::matrixVecMul3(go.rotation, local, pos);
    pos->x += go.position.x;
    pos->y += go.position.y;
    pos->z += go.position.z;
    *rot = psyqo::SoftMath::multiplyMatrix33(boneRot, go.rotation);
    return true;
}

// Splits R as Ry * Rx * Rz into three angles in pi units, the order and
// units Entity.SetRotation takes.
static psyqo::Vec3 RotationToPiUnits(const psyqo::Matrix33& rot) {
    int32_t r10 = rot.vs[1].x.value, r11 = rot.vs[1].y.value, r12 = rot.vs[1].z.value;
    int32_t c = psyqo::SoftMath::squareRoot(static_cast<uint32_t>(r10 * r10) + static_cast<uint32_t>(r11 * r11));
    psyqo::Angle rx = psyqo::atan2(-r12, c);
    psyqo::Angle ry, rz;
    if (c > 16) {
        ry = psyqo::atan2(rot.vs[0].z.value, rot.vs[2].z.value);
        rz = psyqo::atan2(r10, r11);
    } else {
        // Pointing straight up or down: roll and yaw are one axis.
        ry = psyqo::atan2(-rot.vs[2].x.value, rot.vs[0].x.value);
        rz.value = 0;
    }
    psyqo::Vec3 out;
    out.x = LuaUtility::ToFp12(rx);
    out.y = LuaUtility::ToFp12(ry);
    out.z = LuaUtility::ToFp12(rz);
    return out;
}

int LuaAPI::SkinnedAnim_GetBone(lua_State* L) {
    psyqo::Lua lua(L);
    int si = ReadSkin(lua, 1);
    if (si < 0) {
        lua.push();
        return 1;
    }
    const SkinAnimSet& set = s_sceneManager->getSkinAnimSet(si);
    const SkinAnimState& state = s_sceneManager->getSkinAnimState(si);
    GameObject* go = s_sceneManager->getGameObject(set.gameObjectIndex);

    int bi = -1;
    if (lua_type(L, 2) == LUA_TSTRING) {
        bi = SkinMesh_FindBone(set, lua.toString(2));
    } else if (lua.isNumber(2)) {
        bi = static_cast<int>(lua.toNumber(2));
    }

    // Optional offset in the bone's frame, in world units, and rotation in the
    // bone's frame, in Entity.SetRotation units. Read both before pushing
    // anything: a pushed result would sit where an absent argument was.
    psyqo::Vec3 offset;
    offset.x.value = offset.y.value = offset.z.value = 0;
    if (lua.isTable(3)) ReadVec3(lua, 3, offset.x, offset.y, offset.z);
    bool turn = lua.isTable(4);
    psyqo::Vec3 turnAngles;
    if (turn) ReadVec3(lua, 4, turnAngles.x, turnAngles.y, turnAngles.z);

    psyqo::Vec3 pos;
    psyqo::Matrix33 rot;
    if (!go || !SkinBoneWorld(set, state, *go, bi, offset, &pos, &rot)) {
        lua.push();
        return 1;
    }
    if (turn) {
        rot = psyqo::SoftMath::multiplyMatrix33(
            RotationFromPiUnits(turnAngles.x, turnAngles.y, turnAngles.z), rot);
    }
    PushVec3(lua, pos.x, pos.y, pos.z);
    psyqo::Vec3 angles = RotationToPiUnits(rot);
    PushVec3(lua, angles.x, angles.y, angles.z);
    return 2;
}

int LuaAPI::SkinnedAnim_GetClip(lua_State* L) {
    psyqo::Lua lua(L);
    int si = ReadSkin(lua, 1);
    if (si < 0) {
        lua_pushnil(L);
        return 1;
    }

    const SkinAnimSet& animSet = s_sceneManager->getSkinAnimSet(si);
    const SkinAnimState& animState = s_sceneManager->getSkinAnimState(si);

    if (animState.currentClip < animSet.clipCount &&
        animSet.clips[animState.currentClip].name) {
        lua.push(eastl::string_view(animSet.clips[animState.currentClip].name));
    } else {
        lua_pushnil(L);
    }
    return 1;
}

#endif
// ============================================================================
// CONTROLS API IMPLEMENTATION
// ============================================================================

int LuaAPI::Controls_SetEnabledPlayer1(lua_State* L) {
    psyqo::Lua lua(L);
    if (s_sceneManager && lua.isBoolean(1)) {
        s_sceneManager->setControlsEnabledPlayer1(lua.toBoolean(1));
    }
    return 0;
}

int LuaAPI::Controls_SetEnabledPlayer2(lua_State* L) {
    psyqo::Lua lua(L);
    if (s_sceneManager && lua.isBoolean(1)) {
        s_sceneManager->setControlsEnabledPlayer2(lua.toBoolean(1));
    }
    return 0;
}

int LuaAPI::Controls_IsEnabledPlayer1(lua_State* L) {
    psyqo::Lua lua(L);
    if (s_sceneManager) {
        lua.push(s_sceneManager->isControlsEnabledPlayer1());
    } else {
        lua.push(false);
    }
    return 1;
}

int LuaAPI::Controls_IsEnabledPlayer2(lua_State* L) {
    psyqo::Lua lua(L);
    if (s_sceneManager) {
        lua.push(s_sceneManager->isControlsEnabledPlayer2());
    }
    else {
        lua.push(false);
    }
    return 1;
}

// ============================================================================
// INTERACT API IMPLEMENTATION
// ============================================================================

int LuaAPI::Interact_SetEnabled(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1) || !lua.isBoolean(2)) return 0;

    lua.getField(1, "__cpp_ptr");
    auto go = lua.toUserdata<psxsplash::GameObject>(-1);
    lua.pop();

    if (go && go->hasInteractable()) {
        auto* inter = s_sceneManager->getInteractable(go->interactableIndex);
        if (inter) {
            inter->setDisabled(!lua.toBoolean(2));
        }
    }
    return 0;
}

int LuaAPI::Interact_IsEnabled(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1)) {
        lua.push(false);
        return 1;
    }

    lua.getField(1, "__cpp_ptr");
    auto go = lua.toUserdata<psxsplash::GameObject>(-1);
    lua.pop();

    if (go && go->hasInteractable()) {
        auto* inter = s_sceneManager->getInteractable(go->interactableIndex);
        if (inter) {
            lua.push(!inter->isDisabled());
            return 1;
        }
    }
    lua.push(false);
    return 1;
}

// The interactable behind an entity table, or nullptr.
static psxsplash::Interactable* interactableArg(psyqo::Lua& lua, int idx, psxsplash::SceneManager* scene) {
    if (!scene || !lua.isTable(idx)) return nullptr;
    lua.getField(idx, "__cpp_ptr");
    auto go = lua.toUserdata<psxsplash::GameObject>(-1);
    lua.pop();
    if (!go || !go->hasInteractable()) return nullptr;
    return scene->getInteractable(go->interactableIndex);
}

int LuaAPI::Interact_SetRadius(lua_State* L) {
    psyqo::Lua lua(L);
    auto* inter = interactableArg(lua, 1, s_sceneManager);
    if (!inter || !(lua.isNumber(2) || IsFixedPointSafe(lua, 2))) return 0;
    // Kept squared, floored (interactmath.hh).
    inter->radiusSquared.value = interactmath::radiusSquaredFromRadius(readFP(lua, 2).value);
    return 0;
}

int LuaAPI::Interact_GetRadius(lua_State* L) {
    psyqo::Lua lua(L);
    auto* inter = interactableArg(lua, 1, s_sceneManager);
    psyqo::FixedPoint<12> radius;
    if (inter) radius.value = interactmath::radiusFromRadiusSquared(inter->radiusSquared.value);
    lua.push(radius);
    return 1;
}

int LuaAPI::Interact_SetFacingAngle(lua_State* L) {
    psyqo::Lua lua(L);
    auto* inter = interactableArg(lua, 1, s_sceneManager);
    if (!inter || !(lua.isNumber(2) || IsFixedPointSafe(lua, 2))) return 0;
    int32_t angle = readFP(lua, 2).value;  // fp12, 4096 = 180 degrees
    if (angle < 0) angle = 0;
    if (angle >= 4096) {
        inter->facingCosine = -4096;
        inter->setRequireLineOfSight(false);
        return 0;
    }
    psyqo::Angle a;
    a.value = angle >> 2;
    inter->facingCosine = static_cast<int16_t>(s_trig.cos(a).value);
    inter->setRequireLineOfSight(true);
    return 0;
}

int LuaAPI::Interact_GetFacingAngle(lua_State* L) {
    psyqo::Lua lua(L);
    auto* inter = interactableArg(lua, 1, s_sceneManager);
    psyqo::FixedPoint<12> angle(4096, psyqo::FixedPoint<12>::RAW);  // 180 degrees: any direction
    if (inter && inter->requireLineOfSight()) {
        int32_t c = inter->facingCosine;
        if (c > 4096) c = 4096;
        if (c < -4096) c = -4096;
        int32_t s = static_cast<int32_t>(interactmath::isqrt64(static_cast<uint64_t>(4096 * 4096 - c * c)));
        angle = LuaUtility::ToFp12(psyqo::atan2(s, c));
    }
    lua.push(angle);
    return 1;
}

int LuaAPI::Interact_IsInside(lua_State* L) {
    psyqo::Lua lua(L);
    auto* inter = interactableArg(lua, 1, s_sceneManager);
    lua.push(inter && inter->isInside());
    return 1;
}

int LuaAPI::Interact_GetTarget(lua_State* L) {
    psyqo::Lua lua(L);
    auto* inter = s_sceneManager ? s_sceneManager->getInteractTarget() : nullptr;
    auto* go = inter && !inter->isDisabled() ? s_sceneManager->getGameObject(inter->gameObjectIndex) : nullptr;
    if (go) {
        lua.push(reinterpret_cast<uint8_t*>(go));
        lua.rawGet(LUA_REGISTRYINDEX);
        if (lua.isTable(-1)) return 1;
        lua.pop();
    }
    lua.push();
    return 1;
}

// ============================================================================
// TRIGGER API IMPLEMENTATION
// ============================================================================

#if PSXSPLASH_FEATURE_COLLISION
// A trigger box index argument, -1 (no box) for anything else.
static int triggerArg(psyqo::Lua& lua, int idx) { return lua.isNumber(idx) ? int(lua.toNumber(idx)) : -1; }

int LuaAPI::Trigger_IsInside(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(s_sceneManager && s_sceneManager->collisionSystem().isInsideTrigger(triggerArg(lua, 1)));
    return 1;
}

int LuaAPI::Trigger_GetInside(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) return 0;
    const CollisionSystem& triggers = s_sceneManager->collisionSystem();
    // More values than the slots a C function starts with.
    luaL_checkstack(L, CollisionSystem::MAX_TRIGGER_BOXES, nullptr);
    int found = 0;
    for (int i = 0; i < triggers.getTriggerBoxCount(); i++) {
        if (!triggers.isInsideTrigger(i)) continue;
        lua.pushNumber(i);
        found++;
    }
    return found;
}

int LuaAPI::Trigger_SetEnabled(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isBoolean(2)) return 0;
    s_sceneManager->collisionSystem().setTriggerEnabled(triggerArg(lua, 1), lua.toBoolean(2),
                                                        !lua.isBoolean(3) || lua.toBoolean(3));
    return 0;
}

int LuaAPI::Trigger_IsEnabled(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(s_sceneManager && s_sceneManager->collisionSystem().isTriggerEnabled(triggerArg(lua, 1)));
    return 1;
}

// ============================================================================
// COLLISION API IMPLEMENTATION
// ============================================================================

// The hit box of the object at `idx`, -1 for none and for anything else.
static int hitBoxArg(psyqo::Lua& lua, int idx, SceneManager* scene) {
    if (!scene || !lua.isTable(idx)) return -1;
    lua.getField(idx, "__cpp_ptr");
    auto* go = lua.toUserdata<GameObject>(-1);
    lua.pop();
    return go ? scene->collisionSystem().hitBoxes().find(uint32_t(go - scene->getGameObject(0))) : -1;
}

int LuaAPI::Collision_GetGroups(lua_State* L) {
    psyqo::Lua lua(L);
    const int box = hitBoxArg(lua, 1, s_sceneManager);
    lua.pushNumber(box < 0 ? 0 : s_sceneManager->collisionSystem().hitBoxes().box(box).groups);
    return 1;
}

int LuaAPI::Collision_SetGroups(lua_State* L) {
    psyqo::Lua lua(L);
    const int box = hitBoxArg(lua, 1, s_sceneManager);
    if (box < 0 || !lua.isNumber(2)) return 0;
    auto& boxes = s_sceneManager->collisionSystem().hitBoxes();
    boxes.setMasks(box, uint8_t(lua.toNumber(2)), boxes.box(box).hits);
    return 0;
}

int LuaAPI::Collision_GetHits(lua_State* L) {
    psyqo::Lua lua(L);
    const int box = hitBoxArg(lua, 1, s_sceneManager);
    lua.pushNumber(box < 0 ? 0 : s_sceneManager->collisionSystem().hitBoxes().box(box).hits);
    return 1;
}

int LuaAPI::Collision_SetHits(lua_State* L) {
    psyqo::Lua lua(L);
    const int box = hitBoxArg(lua, 1, s_sceneManager);
    if (box < 0 || !lua.isNumber(2)) return 0;
    auto& boxes = s_sceneManager->collisionSystem().hitBoxes();
    boxes.setMasks(box, boxes.box(box).groups, uint8_t(lua.toNumber(2)));
    return 0;
}

int LuaAPI::Collision_InGroup(lua_State* L) {
    psyqo::Lua lua(L);
    const int box = hitBoxArg(lua, 1, s_sceneManager);
    lua.push(box >= 0 && lua.isNumber(2) &&
             (s_sceneManager->collisionSystem().hitBoxes().box(box).groups & uint32_t(lua.toNumber(2))) != 0);
    return 1;
}

int LuaAPI::Collision_IsTouching(lua_State* L) {
    psyqo::Lua lua(L);
    const int a = hitBoxArg(lua, 1, s_sceneManager);
    const int b = hitBoxArg(lua, 2, s_sceneManager);
    lua.push(a >= 0 && b >= 0 && s_sceneManager->collisionSystem().hitBoxes().touching(a, b));
    return 1;
}
#endif

#if PSXSPLASH_FEATURE_UI
// ============================================================================
// UI API IMPLEMENTATION
// ============================================================================

int LuaAPI::UI_FindCanvas(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isString(1)) {
        lua.pushNumber(-1);
        return 1;
    }
    const char* name = lua.toString(1);
    int idx = s_uiSystem->findCanvas(name);
    lua.pushNumber(static_cast<lua_Number>(idx));
    return 1;
}

int LuaAPI::UI_SetCanvasVisible(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem) return 0;
    int idx;
    // Accept number (index) or string (name)
    if (lua.isNumber(1)) {
        idx = static_cast<int>(lua.toNumber(1));
    } else if (lua.isString(1)) {
        idx = s_uiSystem->findCanvas(lua.toString(1));
    } else {
        return 0;
    }
    bool visible = lua.toBoolean(2);
    s_uiSystem->setCanvasVisible(idx, visible);
    return 0;
}

int LuaAPI::UI_IsCanvasVisible(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem) {
        lua.push(false);
        return 1;
    }
    int idx;
    if (lua.isNumber(1)) {
        idx = static_cast<int>(lua.toNumber(1));
    } else if (lua.isString(1)) {
        idx = s_uiSystem->findCanvas(lua.toString(1));
    } else {
        lua.push(false);
        return 1;
    }
    lua.push(s_uiSystem->isCanvasVisible(idx));
    return 1;
}

int LuaAPI::UI_FindElement(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1) || !lua.isString(2)) {
        lua.pushNumber(-1);
        return 1;
    }
    int canvasIdx = static_cast<int>(lua.toNumber(1));
    const char* name = lua.toString(2);
    int handle = s_uiSystem->findElement(canvasIdx, name);
    lua.pushNumber(static_cast<lua_Number>(handle));
    return 1;
}

int LuaAPI::UI_SetVisible(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) return 0;
    int handle = static_cast<int>(lua.toNumber(1));
    bool visible = lua.toBoolean(2);
    s_uiSystem->setElementVisible(handle, visible);
    return 0;
}

int LuaAPI::UI_IsVisible(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) {
        lua.push(false);
        return 1;
    }
    int handle = static_cast<int>(lua.toNumber(1));
    lua.push(s_uiSystem->isElementVisible(handle));
    return 1;
}

int LuaAPI::UI_SetText(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) return 0;
    int handle = static_cast<int>(lua.toNumber(1));
    // nil empties it; a FixedPoint shows as its decimals.
    s_uiSystem->setText(handle, lua.isNoneOrNil(2) ? "" : luaL_tolstring(L, 2, nullptr));
    return 0;
}

int LuaAPI::UI_SetProgress(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) return 0;
    int handle = static_cast<int>(lua.toNumber(1));
    int value = static_cast<int>(toWhole(lua, 2));
    if (value < 0) value = 0;
    if (value > 100) value = 100;
    s_uiSystem->setProgress(handle, (uint8_t)value);
    return 0;
}

int LuaAPI::UI_GetProgress(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) {
        lua.pushNumber(0);
        return 1;
    }
    int handle = static_cast<int>(lua.toNumber(1));
    lua.pushNumber(static_cast<lua_Number>(s_uiSystem->getProgress(handle)));
    return 1;
}

int LuaAPI::UI_SetColor(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) return 0;
    int handle = static_cast<int>(lua.toNumber(1));
    uint8_t r = toByte(toWhole(lua, 2));
    uint8_t g = toByte(toWhole(lua, 3));
    uint8_t b = toByte(toWhole(lua, 4));
    s_uiSystem->setColor(handle, r, g, b);
    return 0;
}

int LuaAPI::UI_SetPosition(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) return 0;
    int handle = static_cast<int>(lua.toNumber(1));
    int16_t x = static_cast<int16_t>(toWhole(lua, 2));
    int16_t y = static_cast<int16_t>(toWhole(lua, 3));
    s_uiSystem->setPosition(handle, x, y);
    return 0;
}

int LuaAPI::UI_GetText(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) {
        lua.push("");
        return 1;
    }
    int handle = static_cast<int>(lua.toNumber(1));
    lua.push(eastl::string_view(s_uiSystem->getText(handle)));
    return 1;
}

int LuaAPI::UI_GetColor(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) {
        lua.pushNumber(0); lua.pushNumber(0); lua.pushNumber(0);
        return 3;
    }
    int handle = static_cast<int>(lua.toNumber(1));
    uint8_t r, g, b;
    s_uiSystem->getColor(handle, r, g, b);
    lua.pushNumber(r); lua.pushNumber(g); lua.pushNumber(b);
    return 3;
}

int LuaAPI::UI_GetPosition(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) {
        lua.pushNumber(0); lua.pushNumber(0);
        return 2;
    }
    int handle = static_cast<int>(lua.toNumber(1));
    int16_t x, y;
    s_uiSystem->getPosition(handle, x, y);
    lua.pushNumber(static_cast<lua_Number>(x));
    lua.pushNumber(static_cast<lua_Number>(y));
    return 2;
}

int LuaAPI::UI_SetSize(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) return 0;
    int handle = static_cast<int>(lua.toNumber(1));
    int16_t w = static_cast<int16_t>(toWhole(lua, 2));
    int16_t h = static_cast<int16_t>(toWhole(lua, 3));
    s_uiSystem->setSize(handle, w, h);
    return 0;
}

int LuaAPI::UI_GetSize(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) {
        lua.pushNumber(0); lua.pushNumber(0);
        return 2;
    }
    int handle = static_cast<int>(lua.toNumber(1));
    int16_t w, h;
    s_uiSystem->getSize(handle, w, h);
    lua.pushNumber(static_cast<lua_Number>(w));
    lua.pushNumber(static_cast<lua_Number>(h));
    return 2;
}

int LuaAPI::UI_SetProgressColors(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) return 0;
    int handle = static_cast<int>(lua.toNumber(1));
    uint8_t bgR = toByte(toWhole(lua, 2));
    uint8_t bgG = toByte(toWhole(lua, 3));
    uint8_t bgB = toByte(toWhole(lua, 4));
    uint8_t fR  = toByte(toWhole(lua, 5));
    uint8_t fG  = toByte(toWhole(lua, 6));
    uint8_t fB  = toByte(toWhole(lua, 7));
    s_uiSystem->setProgressColors(handle, bgR, bgG, bgB, fR, fG, fB);
    return 0;
}

int LuaAPI::UI_SetFrame(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1) || !lua.isNumber(2)) return 0;
    int handle = static_cast<int>(lua.toNumber(1));
    int frame = static_cast<int>(lua.toNumber(2));
    if (frame < 0) frame = 0;
    if (frame > 255) frame = 255;
    s_uiSystem->setFrame(handle, static_cast<uint8_t>(frame));
    return 0;
}

int LuaAPI::UI_GetFrame(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) {
        // pushNumber, not push: push(int) resolves to push(bool) - see the note
        // on every other integer return in this file.
        lua.pushNumber(-1);
        return 1;
    }
    int handle = static_cast<int>(lua.toNumber(1));
    lua.pushNumber(static_cast<lua_Number>(s_uiSystem->getFrame(handle)));
    return 1;
}

int LuaAPI::UI_GetElementType(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) {
        lua.pushNumber(-1);
        return 1;
    }
    int handle = static_cast<int>(lua.toNumber(1));
    lua.pushNumber(static_cast<lua_Number>(static_cast<uint8_t>(s_uiSystem->getElementType(handle))));
    return 1;
}

int LuaAPI::UI_GetElementCount(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1)) {
        lua.pushNumber(0);
        return 1;
    }
    int canvasIdx = static_cast<int>(lua.toNumber(1));
    lua.pushNumber(static_cast<lua_Number>(s_uiSystem->getCanvasElementCount(canvasIdx)));
    return 1;
}

int LuaAPI::UI_GetElementByIndex(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_uiSystem || !lua.isNumber(1) || !lua.isNumber(2)) {
        lua.pushNumber(-1);
        return 1;
    }
    int canvasIdx = static_cast<int>(lua.toNumber(1));
    int elemIdx = static_cast<int>(lua.toNumber(2));
    int handle = s_uiSystem->getCanvasElementHandle(canvasIdx, elemIdx);
    lua.pushNumber(static_cast<lua_Number>(handle));
    return 1;
}

/*void renderLine(Renderer::OT& ot,
    Renderer::Balloc& balloc)
{

}*/

// parameters: UI_DrawLine({x1, y1}, {x2, y2}, {r, g, b})
int LuaAPI::UI_DrawLine(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_uiSystem || !lua.isTable(1) || !lua.isTable(2) || !lua.isTable(3)) return 0;

    // lua.rawGetI always goes: (table, index)

    // x1, y1
    lua.rawGetI(1, 1);
    uint16_t x1 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    lua.rawGetI(1, 2);
    uint16_t y1 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    // x2, y2
    lua.rawGetI(2, 1);
    uint16_t x2 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    lua.rawGetI(2, 2);
    uint16_t y2 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    // r, g, b
    lua.rawGetI(3, 1);
    uint8_t r = toByte(lua.checkNumber(-1));
    lua.pop();

    lua.rawGetI(3, 2);
    uint8_t g = toByte(lua.checkNumber(-1));
    lua.pop();

    lua.rawGetI(3, 3);
    uint8_t b = toByte(lua.checkNumber(-1));
    lua.pop();

    /*auto& frag = balloc.allocateFragment<psyqo::Prim::Rectangle>();
    frag.primitive.setColor(psyqo::Color{ .r = r, .g = g, .b = b });
    frag.primitive.position = { .x = x1, .y = y1 };
    frag.primitive.size = { .x = x2, .y = y2 };
    frag.primitive.setOpaque();
    ot.insert(frag, 0);*/

    //renderLine(nullptr, nullptr);

    auto& gpu = Renderer::GetInstance().getGPU();

    psyqo::Prim::GouraudLine thisLine;

    thisLine.pointA.x = x1;
    thisLine.pointA.y = y1;

    thisLine.pointB.x = x2;
    thisLine.pointB.y = y2;

    thisLine.setColorA(psyqo::Color{ r, g, b });
    thisLine.setColorB(psyqo::Color{ r, g, b });

    gpu.sendPrimitive(thisLine);

    return 0;
}

// parameters: UI_DrawTriangle({x1, y1}, {x2, y2}, {x3, y3}, {r1, g1, b1}, {r2, g2, b2}, {r3, g3, b3})
int LuaAPI::UI_DrawTriangle(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_uiSystem || !lua.isTable(1) || !lua.isTable(2) || !lua.isTable(3) || !lua.isTable(4) ||
        !lua.isTable(5) || !lua.isTable(6))
        return 0;

    // lua.rawGetI always goes: (table, index)

    // x1, y1
    lua.rawGetI(1, 1);
    uint16_t x1 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    lua.rawGetI(1, 2);
    uint16_t y1 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    // x2, y2
    lua.rawGetI(2, 1);
    uint16_t x2 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    lua.rawGetI(2, 2);
    uint16_t y2 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    // x3, y3
    lua.rawGetI(3, 1);
    uint16_t x3 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    lua.rawGetI(3, 2);
    uint16_t y3 = (uint16_t)lua.checkNumber(-1);
    lua.pop();

    // r1, g1, b1
    lua.rawGetI(4, 1);
    uint8_t r1 = toByte(lua.checkNumber(-1));
    lua.pop();

    lua.rawGetI(4, 2);
    uint8_t g1 = toByte(lua.checkNumber(-1));
    lua.pop();

    lua.rawGetI(4, 3);
    uint8_t b1 = toByte(lua.checkNumber(-1));
    lua.pop();

    // r2, g2, b2
    lua.rawGetI(5, 1);
    uint8_t r2 = toByte(lua.checkNumber(-1));
    lua.pop();

    lua.rawGetI(5, 2);
    uint8_t g2 = toByte(lua.checkNumber(-1));
    lua.pop();

    lua.rawGetI(5, 3);
    uint8_t b2 = toByte(lua.checkNumber(-1));
    lua.pop();

    // r3, g3, b3
    lua.rawGetI(6, 1);
    uint8_t r3 = toByte(lua.checkNumber(-1));
    lua.pop();

    lua.rawGetI(6, 2);
    uint8_t g3 = toByte(lua.checkNumber(-1));
    lua.pop();

    lua.rawGetI(6, 3);
    uint8_t b3 = toByte(lua.checkNumber(-1));
    lua.pop();

    /*auto& frag = balloc.allocateFragment<psyqo::Prim::Rectangle>();
    frag.primitive.setColor(psyqo::Color{ .r = r, .g = g, .b = b });
    frag.primitive.position = { .x = x1, .y = y1 };
    frag.primitive.size = { .x = x2, .y = y2 };
    frag.primitive.setOpaque();
    ot.insert(frag, 0);*/

    //renderLine(nullptr, nullptr);

    auto& gpu = Renderer::GetInstance().getGPU();

    psyqo::Prim::GouraudTriangle thisTri;

    thisTri.pointA.x = x1;
    thisTri.pointA.y = y1;

    thisTri.pointB.x = x2;
    thisTri.pointB.y = y2;

    thisTri.pointC.x = x3;
    thisTri.pointC.y = y3;

    thisTri.setColorA(psyqo::Color{ r1, g1, b1 });
    thisTri.setColorB(psyqo::Color{ r2, g2, b2 });
    thisTri.setColorC(psyqo::Color{ r3, g3, b3 });

    gpu.sendPrimitive(thisTri);

    return 0;
}

namespace {

// t[1], t[2] (and t[3]) of the table at idx, as integers.
int32_t tableInt(psyqo::Lua& lua, int idx, int i) {
    lua.rawGetI(idx, i);
    int32_t v = (int32_t)lua.checkNumber(-1);
    lua.pop();
    return v;
}

psyqo::Color tableColor(psyqo::Lua& lua, int idx) {
    return psyqo::Color{.r = toByte(tableInt(lua, idx, 1)),
                        .g = toByte(tableInt(lua, idx, 2)),
                        .b = toByte(tableInt(lua, idx, 3))};
}

// Missing sheets already logged, so a script drawing one every frame prints
// its name once.
uitextri::ReportedNames s_missingSheets;

}  // namespace

// parameters: UI.DrawTexturedTriangle(sheet, p1, p2, p3, uv1, uv2, uv3 [, c1, c2, c3] [, blend])
// sheet is a sprite sheet's name or index. p* are {x, y} screen points, uv*
// {u, v} texels from the sheet texture's top-left, c* {r, g, b} tints (all
// three or none; none is 128, the plain texture). blend is "half", "add",
// "subtract", "addQuarter" or 1-4; omitted, "opaque" or 0 is opaque. A
// textured triangle blends only the texels with STP set: the editor's sprite
// sheet "Semi-transparent" option. An unknown sheet draws a flat magenta
// triangle and logs its name once.
int LuaAPI::UI_DrawTexturedTriangle(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_uiSystem || !lua.isTable(2) || !lua.isTable(3) || !lua.isTable(4) || !lua.isTable(5) || !lua.isTable(6) ||
        !lua.isTable(7))
        return 0;

    psyqo::Vertex p[3];
    uint8_t u[3], v[3];
    int32_t uvRel[3][2];
    for (int i = 0; i < 3; i++) {
        p[i].x = (int16_t)tableInt(lua, 2 + i, 1);
        p[i].y = (int16_t)tableInt(lua, 2 + i, 2);
        uvRel[i][0] = tableInt(lua, 5 + i, 1);
        uvRel[i][1] = tableInt(lua, 5 + i, 2);
    }

    // Colours are three tables or none; the blend follows them or the UVs.
    psyqo::Color c[3] = {{.r = 128, .g = 128, .b = 128}, {.r = 128, .g = 128, .b = 128}, {.r = 128, .g = 128, .b = 128}};
    int blendArg = 8;
    if (lua.isTable(8)) {
        if (!lua.isTable(9) || !lua.isTable(10)) return luaL_error(L, "UI.DrawTexturedTriangle: give all three colours or none");
        for (int i = 0; i < 3; i++) c[i] = tableColor(lua, 8 + i);
        blendArg = 11;
    }
    UIBlend blend = UIBlend::Opaque;
    if (lua_type(L, blendArg) == LUA_TSTRING) blend = uitextri::blendFromName(lua.toString(blendArg));
    else if (lua_type(L, blendArg) == LUA_TNUMBER) blend = uitextri::blendFromCode((int32_t)lua.toNumber(blendArg));

    // The sheet, by name or index. lua_type, not isString: a number is a
    // string to lua_isstring.
    const SpriteSheet* sheet = nullptr;
    const char* name = nullptr;
    int32_t index = -1;
    if (lua_type(L, 1) == LUA_TSTRING) {
        name = lua.toString(1);
#if PSXSPLASH_FEATURE_SPRITES
        if (s_spriteSystem) index = s_spriteSystem->sheetIndex(name);
#endif
    } else {
        index = (int32_t)lua.toNumber(1);
    }
#if PSXSPLASH_FEATURE_SPRITES
    if (s_spriteSystem) sheet = s_spriteSystem->sheet(index);
#endif

    auto& gpu = Renderer::GetInstance().getGPU();

    if (!sheet) {
        // Untextured, the primitive takes its blend from the draw mode: set it.
        if (name ? s_missingSheets.first(uitextri::nameKey(name)) : s_missingSheets.first(uitextri::indexKey(index))) {
            if (name) printf("UI.DrawTexturedTriangle: no sprite sheet named '%s', drawing magenta\n", name);
            else printf("UI.DrawTexturedTriangle: no sprite sheet %d, drawing magenta\n", (int)index);
        }
        psyqo::Prim::Triangle tri(psyqo::Color{.r = 255, .g = 0, .b = 255});
        tri.pointA = p[0];
        tri.pointB = p[1];
        tri.pointC = p[2];
        if (blend == UIBlend::Opaque) {
            tri.setOpaque();
        } else {
            psyqo::Prim::TPage tp;
            tp.attr.set(static_cast<psyqo::Prim::TPageAttr::SemiTrans>(uiblend::gpuMode(blend)));
            gpu.sendPrimitive(tp);
            tri.setSemiTrans();
        }
        gpu.sendPrimitive(tri);
        return 0;
    }

    for (int i = 0; i < 3; i++) {
        u[i] = uitextri::texCoord(sheet->u0, uvRel[i][0]);
        v[i] = uitextri::texCoord(sheet->v0, uvRel[i][1]);
    }

    psyqo::PrimPieces::TPageAttr tpage = SpriteSystem::makeTPage(*sheet);
    if (blend != UIBlend::Opaque)
        tpage.set(static_cast<psyqo::Prim::TPageAttr::SemiTrans>(uiblend::gpuMode(blend)));

    psyqo::Prim::GouraudTexturedTriangle tri;
    tri.pointA = p[0];
    tri.pointB = p[1];
    tri.pointC = p[2];
    tri.uvA.u = u[0]; tri.uvA.v = v[0];
    tri.uvB.u = u[1]; tri.uvB.v = v[1];
    tri.uvC.u = u[2]; tri.uvC.v = v[2];
    tri.tpage = tpage;
    tri.clutIndex = psyqo::PrimPieces::ClutIndex(sheet->clutX, sheet->clutY);
    tri.setColorA(c[0]);
    tri.setColorB(c[1]);
    tri.setColorC(c[2]);
    if (blend == UIBlend::Opaque) tri.setOpaque();
    else tri.setSemiTrans();
    gpu.sendPrimitive(tri);

    return 0;
}

#endif
// ============================================================================
// PLAYER API IMPLEMENTATION
// ============================================================================

int LuaAPI::Player_SetPosition(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_sceneManager) return 0;
    
    // vec3
    if (lua.isTable(1) && !IsFixedPointSafe(lua, 1)) {
        psyqo::FixedPoint<12> x, y, z;
        ReadVec3(lua, 1, x, y, z);
        s_sceneManager->setPlayerPosition(x,y,z);
        return 0;
    }
    
    // Each a FixedPoint in world units, or a whole number of 1/4096ths of one,
    // as a position's _raw is: games written before FixedPoints were taken
    // here count on that.
    psyqo::FixedPoint<12> p[3];
    for (int i = 0; i < 3; i++) {
        if (IsFixedPointSafe(lua, i + 1)) p[i] = lua.toFixedPoint(i + 1);
        else if (lua.isNumber(i + 1)) p[i].value = static_cast<int32_t>(lua.toNumber(i + 1));
        else return 0;
    }
    s_sceneManager->setPlayerPosition(p[0], p[1], p[2]);

    return 0;
}

int LuaAPI::Player_GetPosition(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (s_sceneManager) {
        psyqo::Vec3 pos = s_sceneManager->getPlayerPosition();
        PushVec3(lua, pos.x, pos.y, pos.z);
    } else {
        PushVec3(lua, psyqo::FixedPoint<12>(0), psyqo::FixedPoint<12>(0), psyqo::FixedPoint<12>(0));
    }
    return 1;
}

int LuaAPI::Player_SetRotation(lua_State* L) {
    psyqo::Lua lua(L);

    if (!s_sceneManager || !lua.isTable(1)) return 0;
    
    psyqo::FixedPoint<12> x, y, z;
    ReadVec3(lua, 1, x, y, z);

    s_sceneManager->setPlayerRotation(x,y,z);
    
    return 0;
}

int LuaAPI::Player_GetRotation(lua_State* L) {
    psyqo::Lua lua(L);
    
    if (s_sceneManager) {
        psyqo::Vec3 pos = s_sceneManager->getPlayerRotation();
        PushVec3(lua, pos.x, pos.y, pos.z);
    } else {
        PushVec3(lua, psyqo::FixedPoint<12>(0), psyqo::FixedPoint<12>(0), psyqo::FixedPoint<12>(0));
    }
    return 1;
}

int LuaAPI::Player_SetMoveYaw(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager) return 0;
    if (lua.isNumber(1) || IsFixedPointSafe(lua, 1)) {
        s_sceneManager->setPlayerMoveYaw(psyqo::FixedPoint<10>(readFP(lua, 1)));
    } else {
        s_sceneManager->clearPlayerMoveYaw();
    }
    return 0;
}

int LuaAPI::Player_GetMoveDirection(lua_State* L) {
    psyqo::Lua lua(L);
    psyqo::Angle yaw;
    if (s_sceneManager && s_sceneManager->getPlayerMoveDirection(yaw)) {
        lua.push(LuaUtility::ToFp12(yaw));
    } else {
        lua.push();
    }
    return 1;
}

int LuaAPI::Player_IsGrounded(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(s_sceneManager && s_sceneManager->isPlayerGrounded());
    return 1;
}

int LuaAPI::Player_GetVerticalSpeed(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(psyqo::FixedPoint<12>(s_sceneManager ? s_sceneManager->getPlayerVerticalSpeed() : 0,
                                   psyqo::FixedPoint<12>::RAW));
    return 1;
}

int LuaAPI::Player_SetVerticalSpeed(lua_State* L) {
    psyqo::Lua lua(L);
    if (s_sceneManager && (lua.isNumber(1) || IsFixedPointSafe(lua, 1))) {
        s_sceneManager->setPlayerVerticalSpeed(readFP(lua, 1).value);
    }
    return 0;
}

// Player.SetAction(action, inputs): inputs is a list of Input constants, one
// Input constant, or nil to switch the action off.
int LuaAPI::Player_SetAction(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isNumber(1)) return 0;
    int action = static_cast<int>(lua.toNumber(1));
    if (action < 0 || action >= playeractions::ACTION_COUNT) return 0;
    uint32_t mask = 0;
    auto add = [&mask](lua_Number n) {
        if (n >= 0 && n < playeractions::INPUT_COUNT) mask |= playeractions::bit(static_cast<int>(n));
    };
    if (lua.isTable(2)) {
        size_t n = lua.rawLen(2);
        for (size_t i = 1; i <= n; i++) {
            lua.rawGetI(2, static_cast<int>(i));
            if (lua.isNumber(-1)) add(lua.toNumber(-1));
            lua.pop();
        }
    } else if (lua.isNumber(2)) {
        add(lua.toNumber(2));
    }
    s_sceneManager->playerBindings().set(static_cast<playeractions::Action>(action), mask);
    return 0;
}

// The inputs an action reads on player 1's pad, as a list (empty when off).
// Interact before any SetAction returns nil: each Interactable uses its own button.
int LuaAPI::Player_GetAction(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isNumber(1)) {
        lua.push();
        return 1;
    }
    int action = static_cast<int>(lua.toNumber(1));
    if (action < 0 || action >= playeractions::ACTION_COUNT) {
        lua.push();
        return 1;
    }
    if (action == playeractions::Interact && !s_sceneManager->playerBindings().isSet(playeractions::Interact)) {
        lua.push();
        return 1;
    }
    bool analog = inputmap::hasSticks(s_sceneManager->getControlsPlayer1().device());
    uint32_t mask = s_sceneManager->playerBindings().get(static_cast<playeractions::Action>(action), analog);
    lua.newTable();
    int n = 0;
    for (int in = 0; in < playeractions::INPUT_COUNT; in++) {
        if (!((mask >> in) & 1)) continue;
        lua.pushNumber(in);
        lua.rawSetI(-2, ++n);
    }
    return 1;
}

int LuaAPI::Player_ResetActions(lua_State* L) {
    if (s_sceneManager) s_sceneManager->playerBindings().reset();
    return 0;
}

// Player.SetProperty(property, value). MoveSpeed and SprintSpeed are engine
// units per 30fps frame (as Actor.SetMoveSpeed), TurnSpeed pi-units per frame at
// full stick, JumpVelocity units per second, Gravity units per second squared,
// SprintMode a PlayerSprint value. Every controller gets it, as the scene's
// settings do at load.
int LuaAPI::Player_SetProperty(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isNumber(1) || lua.isNoneOrNil(2)) return 0;
    int prop = static_cast<int>(lua.toNumber(1));
    if (prop == kPlayerJumpVelocity || prop == kPlayerGravity) {
        int32_t v = readFP(lua, 2).value;
        if (prop == kPlayerJumpVelocity) s_sceneManager->setPlayerJump(v, s_sceneManager->getPlayerGravity());
        else s_sceneManager->setPlayerJump(s_sceneManager->getPlayerJumpVelocity(), v);
        return 0;
    }
    for (int p = 1; p <= inputmap::MAX_PLAYERS; p++) {
        Controls* c = s_sceneManager->getControls(p);
        switch (prop) {
            case kPlayerMoveSpeed:
            case kPlayerSprintSpeed: {
                int32_t v = eastl::clamp<int32_t>(readFP(lua, 2).value, 0, 65535);
                psyqo::FixedPoint<12, uint16_t> fp(static_cast<uint16_t>(v), psyqo::FixedPoint<12, uint16_t>::RAW);
                if (prop == kPlayerMoveSpeed) c->setMoveSpeed(fp);
                else c->setSprintSpeed(fp);
                break;
            }
            case kPlayerTurnSpeed:
                c->setTurnSpeed(readFP(lua, 2).value);
                break;
            case kPlayerSprintMode:
                c->setSprintMode(static_cast<int>(lua.toNumber(2)) == 1 ? playeractions::SprintMode::Toggle
                                                                        : playeractions::SprintMode::Hold);
                break;
            default:
                return 0;
        }
    }
    return 0;
}

int LuaAPI::Player_GetProperty(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isNumber(1)) {
        lua.push();
        return 1;
    }
    Controls& c = s_sceneManager->getControlsPlayer1();
    auto fp = [&lua](int32_t raw) { lua.push(psyqo::FixedPoint<12>(raw, psyqo::FixedPoint<12>::RAW)); };
    switch (static_cast<int>(lua.toNumber(1))) {
        case kPlayerMoveSpeed: fp(c.moveSpeed().value); break;
        case kPlayerSprintSpeed: fp(c.sprintSpeed().value); break;
        case kPlayerTurnSpeed: fp(c.turnSpeed()); break;
        case kPlayerSprintMode: lua.pushNumber(static_cast<lua_Number>(c.sprintMode())); break;
        case kPlayerJumpVelocity: fp(s_sceneManager->getPlayerJumpVelocity()); break;
        case kPlayerGravity: fp(s_sceneManager->getPlayerGravity()); break;
        default: lua.push(); break;
    }
    return 1;
}

#if PSXSPLASH_FEATURE_SPRITES
// ============================================================================
// SPRITE API
// ============================================================================
//
// Handles are ints into a fixed pool, not userdata: they survive being stashed
// in a Lua table across a scene tick and cost nothing to pass around.
//
// Sheets and animations are authored into the splashpack, so a script names them
// and gets an index. A name that does not exist returns -1 rather than raising -
// a missing sheet should show up as a missing sprite, not a dead scene script.

int LuaAPI::Sprite_SheetIndex(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem || !lua.isString(1)) {
        lua.pushNumber(-1);
        return 1;
    }
    lua.pushNumber(s_spriteSystem->sheetIndex(lua.toString(1)));
    return 1;
}

int LuaAPI::Sprite_AnimIndex(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem || !lua.isString(1)) {
        lua.pushNumber(-1);
        return 1;
    }
    lua.pushNumber(s_spriteSystem->animIndex(lua.toString(1)));
    return 1;
}

int LuaAPI::Sprite_Create(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) {
        lua.pushNumber(-1);
        return 1;
    }
    // Accept a sheet name or an index, so callers can skip the SheetIndex step.
    int sheet = lua_type(L, 1) == LUA_TSTRING ? s_spriteSystem->sheetIndex(lua.toString(1))
                                : static_cast<int>(lua.checkNumber(1));
    lua.pushNumber(s_spriteSystem->create(sheet));
    return 1;
}

int LuaAPI::Sprite_Destroy(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->destroy(static_cast<int>(lua.checkNumber(1)));
    return 0;
}

int LuaAPI::Sprite_SetPos(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->setPos(static_cast<int>(lua.checkNumber(1)),
                           static_cast<int16_t>(lua.checkNumber(2)),
                           static_cast<int16_t>(lua.checkNumber(3)));
    return 0;
}

int LuaAPI::Sprite_SetWorldPos(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    psyqo::Vec3 p;
    p.x = readFP(lua, 2);
    p.y = readFP(lua, 3);
    p.z = readFP(lua, 4);
    s_spriteSystem->setWorldPos(static_cast<int>(lua.checkNumber(1)), p);
    return 0;
}

int LuaAPI::Sprite_BindToActor(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    int id = static_cast<int>(lua.checkNumber(1));

    GameObject* go = nullptr;
    if (lua.isTable(2)) {
        // An entity handle carries __cpp_ptr; an Actor.Find handle carries only
        // __actor_id. Accept either - sprites are almost always bound to actors,
        // and reading __cpp_ptr off an actor table would (silently) bind to null,
        // leaving every sprite stacked at the origin and dragged only by the view
        // offset.
        lua.getField(2, "__cpp_ptr");
        go = lua.toUserdata<GameObject>(-1);
        lua.pop();
        if (!go && s_sceneManager) {
            go = s_sceneManager->getActorGameObject(ReadActorId(lua, 2));
        }
    }

    // Default to the screen plane: world-space sprites are carried through the
    // data model but not drawn yet.
    SpritePlane plane = SpritePlane::Screen;
    if (lua.isNumber(3) && static_cast<int>(lua.toNumber(3)) == 1) plane = SpritePlane::World;

    int16_t offX = lua.isNumber(4) ? static_cast<int16_t>(lua.toNumber(4)) : 0;
    int16_t offY = lua.isNumber(5) ? static_cast<int16_t>(lua.toNumber(5)) : 0;

    s_spriteSystem->bindToActor(id, go, plane, offX, offY);
    return 0;
}

int LuaAPI::Sprite_SetFrame(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->setFrame(static_cast<int>(lua.checkNumber(1)),
                             static_cast<uint8_t>(lua.checkNumber(2)));
    return 0;
}

int LuaAPI::Sprite_PlayAnim(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    int id = static_cast<int>(lua.checkNumber(1));
    int anim = lua_type(L, 2) == LUA_TSTRING ? s_spriteSystem->animIndex(lua.toString(2))
                               : static_cast<int>(lua.checkNumber(2));
    // Default to NOT restarting: re-issuing the same anim every frame (the
    // natural way to write a movement script) must not pin it to frame 0.
    bool restart = lua.isBoolean(3) ? lua.toBoolean(3) : false;
    s_spriteSystem->playAnim(id, anim, restart);
    return 0;
}

int LuaAPI::Sprite_StopAnim(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->stopAnim(static_cast<int>(lua.checkNumber(1)));
    return 0;
}

int LuaAPI::Sprite_SetFacingFromYaw(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    int id = static_cast<int>(lua.checkNumber(1));
    int animBase = lua_type(L, 2) == LUA_TSTRING ? s_spriteSystem->animIndex(lua.toString(2))
                                   : static_cast<int>(lua.checkNumber(2));
    uint8_t dirCount = static_cast<uint8_t>(lua.checkNumber(3));

    // Yaw arrives in the same units as Entity.SetRotationY: a Lua number where
    // 1.0 is 180 degrees. Convert to the raw Angle the math expects.
    psyqo::FixedPoint<12> fp12 = readFP(lua, 4);
    int32_t yawRaw = fp12.value >> 2;

    s_spriteSystem->setFacingFromYaw(id, animBase, dirCount, yawRaw);
    return 0;
}

int LuaAPI::Sprite_SetVisible(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->setVisible(static_cast<int>(lua.checkNumber(1)), lua.toBoolean(2));
    return 0;
}

int LuaAPI::Sprite_IsVisible(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) {
        lua.push(false);
        return 1;
    }
    lua.push(s_spriteSystem->isVisible(static_cast<int>(lua.checkNumber(1))));
    return 1;
}

int LuaAPI::Sprite_SetFlip(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->setFlip(static_cast<int>(lua.checkNumber(1)), lua.toBoolean(2),
                            lua.toBoolean(3));
    return 0;
}

int LuaAPI::Sprite_SetColor(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->setColor(static_cast<int>(lua.checkNumber(1)),
                             toByte(lua.checkNumber(2)),
                             toByte(lua.checkNumber(3)),
                             toByte(lua.checkNumber(4)));
    return 0;
}

int LuaAPI::Sprite_SetLayer(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->setLayer(static_cast<int>(lua.checkNumber(1)),
                             static_cast<uint8_t>(lua.checkNumber(2)));
    return 0;
}

int LuaAPI::Sprite_SetSize(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    // 0 means "the sheet's cell size", which is also the only size that takes
    // the cheap 1:1 blit instead of a quad.
    s_spriteSystem->setSize(static_cast<int>(lua.checkNumber(1)),
                            static_cast<int16_t>(lua.checkNumber(2)),
                            static_cast<int16_t>(lua.checkNumber(3)));
    return 0;
}

int LuaAPI::Sprite_SetIgnoreViewOffset(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->setIgnoreViewOffset(static_cast<int>(lua.checkNumber(1)), lua.toBoolean(2));
    return 0;
}

int LuaAPI::Sprite_SetViewOffset(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_spriteSystem) return 0;
    s_spriteSystem->setViewOffset(static_cast<int16_t>(lua.checkNumber(1)),
                                  static_cast<int16_t>(lua.checkNumber(2)));
    return 0;
}

int LuaAPI::Sprite_GetViewOffset(lua_State* L) {
    psyqo::Lua lua(L);
    int16_t x = 0, y = 0;
    if (s_spriteSystem) s_spriteSystem->getViewOffset(x, y);
    lua.pushNumber(static_cast<lua_Number>(x));
    lua.pushNumber(static_cast<lua_Number>(y));
    return 2;
}

int LuaAPI::Sprite_Count(lua_State* L) {
    psyqo::Lua lua(L);
    lua.pushNumber(s_spriteSystem ? s_spriteSystem->spriteCount() : 0);
    return 1;
}

// ============================================================================
// TILE
// ============================================================================

int LuaAPI::Tile_Walkable(lua_State* L) {
    psyqo::Lua lua(L);
    // No map means no walls: a scene without a tilemap keeps free movement, so
    // the collision check callers make is a no-op there rather than a wall
    // everywhere. Off the edge of a map that DOES exist is not walkable.
    if (!s_tileSystem || !s_tileSystem->active()) {
        lua.push(true);
        return 1;
    }
    const int32_t px = static_cast<int32_t>(lua.checkNumber(1));
    const int32_t pz = static_cast<int32_t>(lua.checkNumber(2));
    lua.push(s_tileSystem->walkableAtPixel(px, pz));
    return 1;
}

// Tile.RayClear(x0, z0, x1, z1) -> bool
//
// Is there an unobstructed straight line between two world pixels? This is the
// primitive a game needs for line-of-sight, and it is native for the same reason
// collision is: doing it in Lua costs one Tile.Walkable call per sample, which is
// hundreds of Lua-to-C++ transitions per frame on a 33MHz CPU.
//
// A scene with no tilemap reports true - nothing exists to block a view - which
// matches how Tile.Walkable and Tile.MoveActor degrade without a map.
int LuaAPI::Tile_RayClear(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_tileSystem || !s_tileSystem->active()) {
        lua.push(true);
        return 1;
    }
    const int32_t x0 = static_cast<int32_t>(lua.checkNumber(1));
    const int32_t z0 = static_cast<int32_t>(lua.checkNumber(2));
    const int32_t x1 = static_cast<int32_t>(lua.checkNumber(3));
    const int32_t z1 = static_cast<int32_t>(lua.checkNumber(4));
    lua.push(s_tileSystem->sightClear(x0, z0, x1, z1));
    return 1;
}

// Tile.MoveActor(actor, dx, dz) -> newX, newZ
//
// Move an actor by (dx, dz) pixels on the tile ground plane, clamped against the
// map's walls in NATIVE code - the collision resolution belongs here, not in a
// per-frame Lua walkability dance. Each axis is tested on its own so a wall stops
// that direction while the actor keeps sliding along it, and X is resolved before
// Z so corners read cleanly. With no tilemap the full move is applied, so a caller
// can always route movement through this and get free movement where there is no
// map and wall collision where there is. Returns the resulting pixel position.
int LuaAPI::Tile_MoveActor(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1)) {
        lua.push();
        return 1;
    }

    const uint16_t actorId = ReadActorId(lua, 1);
    psyqo::Vec3 pos;
    if (!s_sceneManager->getActorPosition(actorId, pos)) {
        lua.push();
        return 1;
    }

    const int32_t dx = static_cast<int32_t>(lua.checkNumber(2));
    const int32_t dz = static_cast<int32_t>(lua.checkNumber(3));

    // Tile.MoveActor(actor, dx, dz [, ignoreWalls])
    //
    // The optional fourth argument moves the actor without consulting the
    // tilemap at all. It exists because "solid to the world" is a property of
    // the MOVER, not of the map: a ghost, a spectator camera or anything else
    // that is present but not physical still wants the rest of this function -
    // the actor lookup, the integer-pixel semantics, the untouched y - and
    // reimplementing that in Lua to get around the collision check would mean
    // two movement paths that have to be kept in step.
    const bool ignoreWalls = lua.isBoolean(4) && lua.toBoolean(4);

    const int32_t px = pos.x.integer();
    const int32_t pz = pos.z.integer();
    int32_t nx = px, nz = pz;

    if (!ignoreWalls && s_tileSystem && s_tileSystem->active()) {
        if (dx != 0 && s_tileSystem->walkableAtPixel(px + dx, pz)) nx = px + dx;
        if (dz != 0 && s_tileSystem->walkableAtPixel(nx, pz + dz)) nz = pz + dz;
    } else {
        nx = px + dx;
        nz = pz + dz;
    }

    if (nx != px || nz != pz) {
        // Keep y untouched (a jumping/elevated actor must not be snapped down).
        pos.x = psyqo::FixedPoint<12>(nx * 4096, psyqo::FixedPoint<12>::RAW);
        pos.z = psyqo::FixedPoint<12>(nz * 4096, psyqo::FixedPoint<12>::RAW);
        s_sceneManager->setActorPosition(actorId, pos);
    }

    lua.pushNumber(nx);
    lua.pushNumber(nz);
    return 2;
}

int LuaAPI::Tile_Active(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(s_tileSystem && s_tileSystem->active());
    return 1;
}

int LuaAPI::Tile_MapSize(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_tileSystem || !s_tileSystem->active()) {
        lua.pushNumber(0);
        lua.pushNumber(0);
        lua.pushNumber(0);
        lua.pushNumber(0);
        return 4;
    }
    lua.pushNumber(s_tileSystem->width());
    lua.pushNumber(s_tileSystem->height());
    lua.pushNumber(s_tileSystem->tileW());
    lua.pushNumber(s_tileSystem->tileH());
    return 4;
}

int LuaAPI::Tile_ObjectCount(lua_State* L) {
    psyqo::Lua lua(L);
    lua.pushNumber(s_tileSystem ? s_tileSystem->objectCount() : 0);
    return 1;
}

// Tile.ObjectAt(i) -> kind, id, x, z  (1-based i; nil if out of range). The x/z
// are the object tile's CENTRE in world pixels, the natural point to stand on or
// to measure distance to.
int LuaAPI::Tile_ObjectAt(lua_State* L) {
    psyqo::Lua lua(L);
    const int idx = static_cast<int>(lua.checkNumber(1)) - 1;  // Lua is 1-based
    const TileObject* o = s_tileSystem ? s_tileSystem->object(idx) : nullptr;
    if (!o) {
        lua.push();
        return 1;
    }
    int32_t px = 0, pz = 0;
    s_tileSystem->objectCenterPixel(idx, &px, &pz);
    lua.pushNumber(o->kind);
    lua.pushNumber(o->id);
    lua.pushNumber(px);
    lua.pushNumber(pz);
    return 4;
}

#endif
#if PSXSPLASH_FEATURE_BACKGROUNDS
// ============================================================================
// BACKGROUND API IMPLEMENTATION
// ============================================================================

int LuaAPI::Background_Show(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(s_sceneManager && lua.isString(1) && s_sceneManager->showBackground(lua.toString(1)));
    return 1;
}

int LuaAPI::Background_Hide(lua_State* L) {
    if (s_sceneManager) s_sceneManager->hideBackground();
    return 0;
}

int LuaAPI::Background_Current(lua_State* L) {
    psyqo::Lua lua(L);
    const char* name = s_sceneManager ? s_sceneManager->currentBackground() : nullptr;
    if (name)
        lua.push(name);
    else
        lua.push();
    return 1;
}

#endif
#if PSXSPLASH_FEATURE_LIGHTS
// ============================================================================
// LIGHT API IMPLEMENTATION
// ============================================================================
//
// A light is addressed by the integer Light.Find returns. Positions and radius
// are in the same units as Entity positions.

int LuaAPI::Light_Find(lua_State* L) {
    psyqo::Lua lua(L);
    int idx = (s_sceneManager && lua.isString(1)) ? s_sceneManager->findPointLight(lua.toString(1)) : -1;
    if (idx < 0) {
        lua.push();
        return 1;
    }
    lua.pushNumber(idx);
    return 1;
}

static PointLight* checkLight(psyqo::Lua& lua, SceneManager* scene) {
    if (!scene || !lua.isNumber(1)) return nullptr;
    return scene->getPointLight(static_cast<int>(lua.toNumber(1)));
}

int LuaAPI::Light_SetPosition(lua_State* L) {
    psyqo::Lua lua(L);
    PointLight* l = checkLight(lua, s_sceneManager);
    if (!l || !lua.isTable(2)) return 0;
    psyqo::FixedPoint<12> x, y, z;
    ReadVec3(lua, 2, x, y, z);
    l->x = x.raw();
    l->y = y.raw();
    l->z = z.raw();
    return 0;
}

int LuaAPI::Light_SetColor(lua_State* L) {
    psyqo::Lua lua(L);
    PointLight* l = checkLight(lua, s_sceneManager);
    if (!l) return 0;
    auto byte = [&](int idx) -> uint8_t {
        int v = static_cast<int>(lua.checkNumber(idx));
        return v < 0 ? 0 : (v > 255 ? 255 : (uint8_t)v);
    };
    l->r = byte(2);
    l->g = byte(3);
    l->b = byte(4);
    return 0;
}

int LuaAPI::Light_SetRadius(lua_State* L) {
    psyqo::Lua lua(L);
    PointLight* l = checkLight(lua, s_sceneManager);
    if (!l) return 0;
    int32_t r = readFP(lua, 2).raw();
    l->radius = r < 0 ? 0 : r;
    return 0;
}

int LuaAPI::Light_SetIntensity(lua_State* L) {
    psyqo::Lua lua(L);
    PointLight* l = checkLight(lua, s_sceneManager);
    if (!l) return 0;
    int32_t v = readFP(lua, 2).raw();
    l->intensity = v < 0 ? 0 : (v > 0xFFFF ? 0xFFFF : (uint16_t)v);
    return 0;
}

int LuaAPI::Light_SetEnabled(lua_State* L) {
    psyqo::Lua lua(L);
    PointLight* l = checkLight(lua, s_sceneManager);
    if (!l) return 0;
    l->enabled = lua.toBoolean(2) ? 1 : 0;
    return 0;
}

#endif

#if PSXSPLASH_FEATURE_PARTICLES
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

int LuaAPI::Particles_Clear(lua_State* L) {
    psyqo::Lua lua(L);
    if (s_particleSystem) s_particleSystem->clear(particleEmitterArg(lua, s_particleSystem));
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
#endif
}  // namespace psxsplash
