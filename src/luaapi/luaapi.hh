#pragma once

#include <psyqo-lua/lua.hh>
#include <psyqo/fixed-point.hh>
#include <psyqo/vector.hh>

namespace psxsplash {

// A whole number in 4.12. From 524288 up it stays at the largest: the product
// would wrap in 32 bits.
constexpr int32_t wholeToFp12(lua_Number n) {
    return n > 0x7FFFF ? 0x7FFFFFFF : n < -0x80000 ? -0x7FFFFFFF - 1 : static_cast<int32_t>(n) * 4096;
}

/**
 * Whether the value at idx is a FixedPoint, for any kind of value.
 */
inline bool IsFixedPointSafe(psyqo::Lua& lua, int idx) { return lua.isFixedPoint(idx); }

class SceneManager;  // Forward declaration
class CutscenePlayer;  // Forward declaration
class AnimationPlayer;  // Forward declaration
class UISystem;  // Forward declaration
class SpriteSystem;  // Forward declaration
class TileSystem;    // Forward declaration
class ParticleSystem;  // Forward declaration

/**
 * Lua API - Provides game scripting functionality
 * 
 * Available namespaces:
 * - Entity: Object finding, spawning, destruction
 * - Vec3: Vector math operations  
 * - Input: Controller state queries
 * - Timer: Timer control
 * - Camera: Camera manipulation
 * - Audio: Sound playback (future)
 * - Scene: Scene management
 */
class LuaAPI {
public:
    // Initialize all API modules
    static void RegisterAll(psyqo::Lua& L, SceneManager* scene, CutscenePlayer* cutscenePlayer = nullptr, AnimationPlayer* animationPlayer = nullptr, UISystem* uiSystem = nullptr, SpriteSystem* spriteSystem = nullptr, TileSystem* tileSystem = nullptr, ParticleSystem* particleSystem = nullptr);
    
    // Called once per frame to advance the Lua frame counter
    static void IncrementFrameCount();
    
    // Reset frame counter (called on scene load)
    static void ResetFrameCount();

    // What Persist.Get(key) returns, or fallback where that is nil
    static int PersistNumber(const char* key, int fallback);

private:
    // Store scene manager for API access
    static SceneManager* s_sceneManager;
    
    // Cutscene player pointer (set during RegisterAll)
    static CutscenePlayer* s_cutscenePlayer;

    // Animation player pointer (set during RegisterAll)
    static AnimationPlayer* s_animationPlayer;
    
    // UI system pointer (set during RegisterAll)
    static UISystem* s_uiSystem;

    // Sprite system pointer (set during RegisterAll)
    static SpriteSystem* s_spriteSystem;

    // Tile system pointer (set during RegisterAll)
    static TileSystem* s_tileSystem;
    static ParticleSystem* s_particleSystem;

    // Frames since the scene was loaded
    static uint32_t s_frameCount;

    // What a Register function puts in the table on top of the stack
    struct Function {
        const char* name;
        int (*function)(lua_State*);
    };
    struct Constant {
        const char* name;
        lua_Number value;
    };
    static void Add(psyqo::Lua& L, const Function* fields, size_t count);
    static void Add(psyqo::Lua& L, const Constant* fields, size_t count);
    template <typename T, size_t N>
    static void Add(psyqo::Lua& L, const T (&fields)[N]) {
        Add(L, fields, N);
    }

    // One per namespace (src/luaapi/), called by RegisterAll
    static void RegisterActor(psyqo::Lua& L);
    static void RegisterAgent(psyqo::Lua& L);
    static void RegisterNet(psyqo::Lua& L);
    static void RegisterEntity(psyqo::Lua& L);
    static void RegisterVec3(psyqo::Lua& L);
    static void RegisterInput(psyqo::Lua& L);
    static void RegisterCamera(psyqo::Lua& L);
    static void RegisterScreen(psyqo::Lua& L);
    static void RegisterAudio(psyqo::Lua& L);
    static void RegisterDebug(psyqo::Lua& L);
    static void RegisterConvert(psyqo::Lua& L);
    static void RegisterMath(psyqo::Lua& L);
    static void RegisterRandom(psyqo::Lua& L);
    static void RegisterScene(psyqo::Lua& L);
    static void RegisterRoom(psyqo::Lua& L);
    static void RegisterPersist(psyqo::Lua& L);
    static void RegisterMemCard(psyqo::Lua& L);
    static void RegisterCutscene(psyqo::Lua& L);
    static void RegisterMusic(psyqo::Lua& L);
    static void RegisterMovie(psyqo::Lua& L);
    static void RegisterAnimation(psyqo::Lua& L);
    static void RegisterSkinnedAnim(psyqo::Lua& L);
    static void RegisterControls(psyqo::Lua& L);
    static void RegisterInteract(psyqo::Lua& L);
    static void RegisterCollision(psyqo::Lua& L);
    static void RegisterUI(psyqo::Lua& L);
    static void RegisterSprite(psyqo::Lua& L);
    static void RegisterParticles(psyqo::Lua& L);
    static void RegisterLight(psyqo::Lua& L);
    static void RegisterBackground(psyqo::Lua& L);
    static void RegisterTile(psyqo::Lua& L);
    static void RegisterPlayer(psyqo::Lua& L);

    // ========================================================================
    // SPRITE API - 2D sprites (screen-space), authored sheets + animations
    // ========================================================================

    static int Sprite_SheetIndex(lua_State* L);
    static int Sprite_AnimIndex(lua_State* L);
    static int Sprite_Create(lua_State* L);
    static int Sprite_Destroy(lua_State* L);
    static int Sprite_SetPos(lua_State* L);
    static int Sprite_SetWorldPos(lua_State* L);
    static int Sprite_BindToActor(lua_State* L);
    static int Sprite_SetFrame(lua_State* L);
    static int Sprite_PlayAnim(lua_State* L);
    static int Sprite_StopAnim(lua_State* L);
    static int Sprite_SetFacingFromYaw(lua_State* L);
    static int Sprite_SetVisible(lua_State* L);
    static int Sprite_IsVisible(lua_State* L);
    static int Sprite_SetFlip(lua_State* L);
    static int Sprite_SetColor(lua_State* L);
    static int Sprite_SetLayer(lua_State* L);
    static int Sprite_SetSize(lua_State* L);
    static int Sprite_SetIgnoreViewOffset(lua_State* L);
    static int Sprite_SetViewOffset(lua_State* L);
    static int Sprite_GetViewOffset(lua_State* L);
    static int Sprite_Count(lua_State* L);

    // ========================================================================
    // LIGHT API - dynamic point lights authored in the scene
    // ========================================================================

    static int Light_Find(lua_State* L);
    static int Light_SetPosition(lua_State* L);
    static int Light_SetColor(lua_State* L);
    static int Light_SetRadius(lua_State* L);
    static int Light_SetIntensity(lua_State* L);
    static int Light_SetEnabled(lua_State* L);

    // ========================================================================
    // BACKGROUND API - baked fixed-camera backgrounds
    // ========================================================================

    // Background.Show(name)
    // Shows the baked background of the Fixed camera named name: the camera jumps to its pose and stops following, and the objects baked into it are not drawn (they still collide). Returns true, or false when there is no such background.
    static int Background_Show(lua_State* L);
    // Background.Hide()
    // Back to the 3D scene: the baked objects draw again and the camera follows as it did before the first Show.
    static int Background_Hide(lua_State* L);
    // Background.Current()
    // The name of the background showing, or nil.
    static int Background_Current(lua_State* L);

    // Tile API
    static int Tile_Walkable(lua_State* L);
    static int Tile_RayClear(lua_State* L);
    static int Tile_MoveActor(lua_State* L);
    static int Tile_Active(lua_State* L);
    static int Tile_MapSize(lua_State* L);
    static int Tile_ObjectCount(lua_State* L);
    static int Tile_ObjectAt(lua_State* L);

    // ========================================================================
    // PARTICLES API - the scene's particle emitters, by their object's name
    // ========================================================================
    // An emitter is named by the object its Particle Emitter component is on:
    // pass that name, or the number Particles.Find returned. An unknown name
    // does nothing (and Find returns nil), like a missing sprite sheet.

    // Particles.Find(name) -> emitter or nil
    // The emitter's number, or nil when no emitter has that name.
    static int Particles_Find(lua_State* L);
    // Particles.Play(emitter)
    // Starts emitting from the beginning: the burst is spawned, the rate
    // carries on (a one-shot emitter for its duration) and the random spread
    // starts again from the emitter's seed. Live particles are kept.
    static int Particles_Play(lua_State* L);
    // Particles.Stop(emitter)
    // Stops spawning; the live particles finish their lives.
    static int Particles_Stop(lua_State* L);
    // Particles.StopAll()
    static int Particles_StopAll(lua_State* L);
    // Particles.Clear(emitter)
    // Removes every live particle at once; a playing emitter keeps spawning.
    static int Particles_Clear(lua_State* L);
    // Particles.ClearAll()
    static int Particles_ClearAll(lua_State* L);
    // Particles.Burst(emitter, count)
    // Spawns count particles at once, playing or not (as many as the pool has room for).
    static int Particles_Burst(lua_State* L);
    // Particles.IsPlaying(emitter) -> boolean
    // True while the emitter spawns: after Play until Stop, or until a one-shot emitter's duration ends.
    static int Particles_IsPlaying(lua_State* L);
    // Particles.Count(emitter) -> number
    // How many of its particles are alive.
    static int Particles_Count(lua_State* L);


    // ========================================================================
    // ACTOR API - Player + object-backed actor handles
    // ========================================================================

    // Actor.GetPlayer() -> actor
    static int Actor_GetPlayer(lua_State* L);

    // Actor.Find(name|index) -> actor or nil
    static int Actor_Find(lua_State* L);

    // Actor.FindByIndex(index) -> actor or nil
    static int Actor_FindByIndex(lua_State* L);

    // Actor.GetCount() -> number
    static int Actor_GetCount(lua_State* L);

    // Actor.IsPlayer(actor) -> boolean
    static int Actor_IsPlayer(lua_State* L);

    // Actor.GetName(actor) -> string or nil
    static int Actor_GetName(lua_State* L);

    // Actor.GetPosition(actor) -> {x,y,z}
    static int Actor_GetPosition(lua_State* L);

    // Actor.GetPositionXZ(actor) -> x, z (plain integer pixels; no allocation)
    static int Actor_GetPositionXZ(lua_State* L);

    // Actor.SetPosition(actor, {x,y,z})
    static int Actor_SetPosition(lua_State* L);

    // Actor.GetRotation(actor) -> {x,y,z}
    static int Actor_GetRotation(lua_State* L);

    // Actor.SetRotation(actor, {x,y,z})
    static int Actor_SetRotation(lua_State* L);

    // Actor.GetEntity(actor) -> entity or nil
    static int Actor_GetEntity(lua_State* L);

    // Actor.GetNavRegion(actor) -> number or nil
    static int Actor_GetNavRegion(lua_State* L);

    // Actor.FindPath(actor, targetActor|targetPos) -> {vec3, ...} or nil
    static int Actor_FindPath(lua_State* L);

    // ========================================================================
    // AGENT API - Native path-following on top of actors
    // ========================================================================

    static int Agent_IsAgent(lua_State* L);
    static int Agent_SetEnabled(lua_State* L);
    static int Agent_IsEnabled(lua_State* L);
    static int Agent_MoveTo(lua_State* L);
    static int Agent_SetTarget(lua_State* L);
    static int Agent_Stop(lua_State* L);
    static int Agent_IsMoving(lua_State* L);
    static int Agent_GetTarget(lua_State* L);
    static int Agent_SetSpeed(lua_State* L);
    static int Agent_GetSpeed(lua_State* L);
    // State machine
    static int Agent_GetState(lua_State* L);
    static int Agent_SetState(lua_State* L);
    // Vision / hearing
    static int Agent_CanSee(lua_State* L);
    static int Agent_CanHear(lua_State* L);
    static int Agent_SetVisionRange(lua_State* L);
    static int Agent_GetVisionRange(lua_State* L);
    static int Agent_SetVisionAngle(lua_State* L);
    static int Agent_SetHearingRange(lua_State* L);
    static int Agent_GetHearingRange(lua_State* L);
    static int Agent_SetAlertTimeout(lua_State* L);
    static int Agent_GetLastKnownPos(lua_State* L);
    // Patrol waypoints
    static int Agent_AddWaypoint(lua_State* L);
    static int Agent_ClearWaypoints(lua_State* L);
    static int Agent_SetPatrolEnabled(lua_State* L);

    // ========================================================================
    // NET API (serial multiplayer)
    // ========================================================================
    static int Net_Connect(lua_State* L);
    static int Net_Disconnect(lua_State* L);
    static int Net_IsConnected(lua_State* L);
    static int Net_IsHost(lua_State* L);
    static int Net_State(lua_State* L);
    static int Net_Stats(lua_State* L);
    static int Net_LocalSlot(lua_State* L);
    static int Net_PlayerCount(lua_State* L);
    static int Net_SetLocalAvatar(lua_State* L);
    static int Net_SetReplicationEnabled(lua_State* L);
    static int Net_SetRemoteAvatar(lua_State* L);
    static int Net_RegisterActor(lua_State* L);
    static int Net_UnregisterActor(lua_State* L);
    static int Net_Send(lua_State* L);
    static int Net_SyncActor(lua_State* L);
    static int Net_SendData(lua_State* L);
    static int Net_ReliableQueueDepth(lua_State* L);
    static int Net_SetPersistent(lua_State* L);
    static int Net_IsPersistent(lua_State* L);

    // ========================================================================
    // ENTITY API
    // ========================================================================
    
    // Entity.FindByScriptIndex(index) -> object or nil
    // Finds first object with matching Lua script file index
    static int Entity_FindByScriptIndex(lua_State* L);
    
    // Entity.FindByIndex(index) -> object or nil
    // Gets object by its array index
    static int Entity_FindByIndex(lua_State* L);
    
    // Entity.Find(name) -> object or nil
    // Finds first object with matching name (user-friendly)
    static int Entity_Find(lua_State* L);
    
    // Entity.GetCount() -> number
    // Returns total number of game objects
    static int Entity_GetCount(lua_State* L);
    
    // Entity.SetActive(object, active)
    // Sets object active state (fires onEnable/onDisable)
    static int Entity_SetActive(lua_State* L);
    
    // Entity.IsActive(object) -> boolean
    static int Entity_IsActive(lua_State* L);
    
    // Entity.SetVisible(object, visible)
    // Hidden, an active object still collides, triggers and runs its script
    static int Entity_SetVisible(lua_State* L);
    
    // Entity.IsVisible(object) -> boolean
    // The switch alone: an inactive object can be visible
    static int Entity_IsVisible(lua_State* L);
    
    // Entity.GetPosition(object) -> {x, y, z}
    static int Entity_GetPosition(lua_State* L);
    
    // Entity.SetPosition(object, {x, y, z})
    static int Entity_SetPosition(lua_State* L);
    
    // Entity.GetRotationY(object) -> number in pi units (1 = 180 degrees)
    static int Entity_GetRotationY(lua_State* L);
    
    // Entity.SetRotationY(object, angle) -> nil
    static int Entity_SetRotationY(lua_State* L);

    // Entity.SetRotation(object, {x, y, z})
    static int Entity_SetRotation(lua_State* L);
    
    // Entity.GetForward(object) -> {x, y, z}
    static int Entity_GetForward(lua_State* L);

    // Entity.GetRight(object) -> {x, y, z}
    static int Entity_GetRight(lua_State* L);

    // Entity.GetUp(object) -> {x, y, z}
    static int Entity_GetUp(lua_State* L);

    // Entity.MoveForward(object,step) 
    static int Entity_MoveForward(lua_State* L);

    // Entity.MoveBackward(object,step) 
    static int Entity_MoveBackward(lua_State* L);

    // Entity.MoveLeft(object,step) 
    static int Entity_MoveLeft(lua_State* L);

    // Entity.MoveRight(object,step) 
    static int Entity_MoveRight(lua_State* L);

    // Entity.MoveUp(object,step) 
    static int Entity_MoveUp(lua_State* L);

    // Entity.MoveDown(object,step) 
    static int Entity_MoveDown(lua_State* L);

    // Entity.ForEach(callback) -> nil
    // Calls callback(object, index) for each active game object
    static int Entity_ForEach(lua_State* L);

    // Entity.SetUVOffset(object, u, v)
    static int Entity_SetUVOffset(lua_State* L);
    
    // Entity.SetUVs(object, {x, y})
    static int Entity_SetUVs(lua_State* L);

    // Entity.SetTPage(object, {x, y})
    static int Entity_SetTPage(lua_State* L);

    // Entity.SetParent(parent object, child object, Vec3 offset)
    static int Entity_SetParent(lua_State* L);

    // ========================================================================
    // VEC3 API - Vector math
    // ========================================================================
    
    // Vec3.new(x, y, z) -> {x, y, z}
    static int Vec3_New(lua_State* L);
    
    // Vec3.add(a, b) -> {x, y, z}
    static int Vec3_Add(lua_State* L);
    
    // Vec3.sub(a, b) -> {x, y, z}
    static int Vec3_Sub(lua_State* L);
    
    // Vec3.mul(v, scalar) -> {x, y, z}
    static int Vec3_Mul(lua_State* L);
    
    // Vec3.dot(a, b) -> number
    static int Vec3_Dot(lua_State* L);
    
    // Vec3.cross(a, b) -> {x, y, z}
    static int Vec3_Cross(lua_State* L);
    
    // Vec3.length(v) -> number  
    static int Vec3_Length(lua_State* L);
    
    // Vec3.lengthSq(v) -> number (faster, no sqrt)
    static int Vec3_LengthSq(lua_State* L);
    
    // Vec3.normalize(v) -> {x, y, z}
    static int Vec3_Normalize(lua_State* L);
    
    // Vec3.distance(a, b) -> number
    static int Vec3_Distance(lua_State* L);
    
    // Vec3.distanceSq(a, b) -> number (faster)
    static int Vec3_DistanceSq(lua_State* L);
    
    // Vec3.lerp(a, b, t) -> {x, y, z}
    static int Vec3_Lerp(lua_State* L);
    
    // ========================================================================
    // INPUT API - Controller state
    // ========================================================================
    
    // Input.IsPressed(button) -> boolean
    // True only on the frame the button was pressed
    static int Input_IsPressedPlayer1(lua_State* L);
    static int Input_IsPressedPlayer2(lua_State* L);
    
    // Input.IsReleased(button) -> boolean
    // True only on the frame the button was released
    static int Input_IsReleasedPlayer1(lua_State* L);
    static int Input_IsReleasedPlayer2(lua_State* L);
    
    // Input.IsHeld(button) -> boolean
    // True while the button is held down
    static int Input_IsHeldPlayer1(lua_State* L);
    static int Input_IsHeldPlayer2(lua_State* L);
    
    // Input.GetAnalogPlayer1([stick]) -> x, y
    // Player 1's analog stick. stick 0 = left, 1 = right. Fixed-point, about
    // -1.0 to 1.0 (0 = centered).
    static int Input_GetAnalogPlayer1(lua_State* L);

    // Input.GetAnalogPlayer2([stick]) -> x, y
    // Player 2's analog stick, same values as Input.GetAnalogPlayer1.
    static int Input_GetAnalogPlayer2(lua_State* L);

    // Input.IsPressed(player, button) -> boolean
    // True only on the frame the button was pressed. player is 1..8: 1 and 2 are
    // ports 1 and 2, 3-5 port 1's multitap slots B-D, 6-8 port 2's. An unknown
    // player gives false.
    static int Input_IsPressed(lua_State* L);

    // Input.IsReleased(player, button) -> boolean
    // True only on the frame the button was released. player is 1..8, as in
    // Input.IsPressed; an unknown player gives false.
    static int Input_IsReleased(lua_State* L);

    // Input.IsHeld(player, button) -> boolean
    // True while the button is held down. player is 1..8, as in Input.IsPressed;
    // an unknown player gives false. On a mouse use Input.MOUSE_LEFT and
    // Input.MOUSE_RIGHT.
    static int Input_IsHeld(lua_State* L);

    // Input.GetAnalog(player, [stick]) -> x, y
    // Stick 0 (left, the default) or 1 (right), about -1.0 to 1.0 per axis. Only
    // an analog pad has sticks; a digital pad's D-pad stands in for the left
    // stick and L1/R1 for the right stick's x; a mouse gives 0, 0.
    static int Input_GetAnalog(lua_State* L);

    // Input.GetDevice(player) -> string
    // What is plugged in for the player: "none", "pad" (digital), "analog",
    // "mouse" or "other" (a gun, a NegCon...). An unknown player gives "none".
    static int Input_GetDevice(lua_State* L);

    // Input.GetMouse(player) -> dx, dy
    // The mouse's motion over the last frame in its own counts (integers, right
    // and down positive), every report since the previous frame summed. 0, 0
    // when the player has no mouse.
    static int Input_GetMouse(lua_State* L);

    static int Input_BindToActor(lua_State* L);
    static int Input_GetBoundActor(lua_State* L);
    
    // Button constants (registered as Input.CROSS, Input.CIRCLE, etc.)
    static void RegisterInputConstants(psyqo::Lua& L);
    static int Input_SetAnalogDeadZone(lua_State* L);
    static int Input_GetAnalogDeadZone(lua_State* L);

    // Stand-in for the namespace of a feature this build left out: every field
    // access raises an error naming the feature.
    static void RegisterCompiledOut(psyqo::Lua& L, const char* name, const char* feature);
    
    // ========================================================================
    // TIMER API - Frame counter
    // ========================================================================
    
    // Timer.GetFrameCount() -> number
    // Returns total frames since scene start
    static int Timer_GetFrameCount(lua_State* L);
    
    // ========================================================================
    // CAMERA API - Camera control
    // ========================================================================
    
    // Camera.GetPosition() -> {x, y, z}
    static int Camera_GetPosition(lua_State* L);
    
    // Camera.SetPosition({x, y, z})
    static int Camera_SetPosition(lua_State* L);
    
    // Camera.GetRotation() -> {x, y, z}
    static int Camera_GetRotation(lua_State* L);
    
    // Camera.SetRotation({x, y, z})
    // In pi units (1 = 180 degrees).
    static int Camera_SetRotation(lua_State* L);
    
    // Camera.GetForward() 
    static int Camera_GetForward(lua_State* L);

    // Camera.MoveForward(step) 
    static int Camera_MoveForward(lua_State* L);

    // Camera.MoveBackward(step) 
    static int Camera_MoveBackward(lua_State* L);

    // Camera.MoveLeft(step) 
    static int Camera_MoveLeft(lua_State* L);

    // Camera.MoveRight(step) 
    static int Camera_MoveRight(lua_State* L);

    // Camera.FollowPsxPlayer(follow)
    static int Camera_FollowPsxPlayer(lua_State* L);

    // Camera.SetFollowTarget(actor)
    static int Camera_SetFollowTarget(lua_State* L);

    // Camera.GetFollowTarget() -> actor or nil
    static int Camera_GetFollowTarget(lua_State* L);

    // Camera.ClearFollowTarget()
    static int Camera_ClearFollowTarget(lua_State* L);

    // Camera.LookAt(target) or Camera.LookAt(x, y, z)
    static int Camera_LookAt(lua_State* L);

    // Camera.GetH() -> number (current projection H register value)
    static int Camera_GetH(lua_State* L);

    // Camera.SetH(h) -> nil (set projection H register, clamped 1-1024)
    static int Camera_SetH(lua_State* L);

    // ========================================================================
    // SCREEN API - fades, flash, shake, letterbox and trail
    // ========================================================================

    // Screen.FadeOut(r, g, b, frames)
    // Fades the whole screen, UI and text included, to the colour r, g, b (0-255 each) over frames
    // (30 per second; 0 is at once). The screen stays that colour until Screen.FadeIn.
    static int Screen_FadeOut(lua_State* L);

    // Screen.FadeIn(frames)
    // Fades back from the fade colour to the picture over frames (30 per second; 0 is at once).
    static int Screen_FadeIn(lua_State* L);

    // Screen.Flash(r, g, b, frames)
    // Adds the colour r, g, b (0-255 each) to the whole screen and lets it die away over frames.
    static int Screen_Flash(lua_State* L);

    // Screen.Shake(amplitude, frames)
    // Shakes the 3D view by up to amplitude pixels (0-64), dying away over frames. The camera does not move.
    static int Screen_Shake(lua_State* L);

    // Screen.Letterbox(height, frames)
    // Slides black bars height pixels tall over the top and bottom of the 3D view over frames.
    // Letterbox(0, frames) removes them. The UI stays above the bars.
    static int Screen_Letterbox(lua_State* L);

    // Screen.Trail(strength)
    // Motion trail: blends the previous frame back in, half and half. Any nonzero strength turns it on
    // (the blend is fixed; the value only says on or off), 0 turns it off. Not available in
    // single-buffer display modes.
    static int Screen_Trail(lua_State* L);

    // Screen.IsFading() -> boolean
    // True while a FadeOut or FadeIn is still running.
    static int Screen_IsFading(lua_State* L);
    
    // ========================================================================
    // AUDIO API - Sound playback (placeholder for SPU)
    // ========================================================================
    
    // Audio.Play(soundId, volume, pan) -> channelId
    // soundId is a handle from Audio.Find (a scene clip's handle is its index) or
    // a name: "clip" (the scene's clips, then the loaded banks') or "bank/clip".
    // A clip whose bank is not loaded plays nothing and returns -1.
    static int Audio_Play(lua_State* L);
    
    // Audio.PlayAt(soundId, where [, options]) -> channelId
    // Plays a clip from a place in the scene, as heard from the camera: soundId as for Audio.Play,
    // where is an entity or the player's actor, which the sound then follows, or a Vec3. options:
    // near, full volume up to this
    // distance, and far, silent from this one, both in world units; without them the clip's own, or
    // 2 m and 12 m at a GTE scaling of 100 when it has none. One alone that leaves the other no room
    // moves it, far being 6 times near. volume, 0-128 (100); falloff, "linear" (default) or
    // "squared"; pan, false to keep it in the middle (true). -1 when all voices are busy, or for a
    // clip that does not loop when it starts out of earshot.
    static int Audio_PlayAt(lua_State* L);

    // Audio.Attach(channelId, where)
    // Moves the source of a sound Audio.PlayAt started to an entity, the player's actor or a Vec3.
    static int Audio_Attach(lua_State* L);

    // Audio.Detach(channelId)
    // The sound no longer follows its source or the camera, and keeps the volume it has.
    static int Audio_Detach(lua_State* L);

    // Audio.Find(name[, bank]) -> handle or nil
    // The handle for Play; with `bank`, only that bank's clip of that name.
    static int Audio_Find(lua_State* L);

    // Audio.LoadBank(name) -> boolean
    // Reads BANKS/<NAME>.SPB off the disc into sound RAM, now (bank names
    // ignore case). It cannot while CD music plays, a movie streams or a
    // streaming scene is reading; a bank the scene preloads avoids all three. False (with the reason printed) when it
    // cannot load; true if it is loaded, including already.
    static int Audio_LoadBank(lua_State* L);

    // Audio.UnloadBank(name) -> boolean
    // Stops its voices and frees its sound RAM; its handles play nothing after.
    static int Audio_UnloadBank(lua_State* L);

    // Audio.IsBankLoaded(name) -> boolean
    static int Audio_IsBankLoaded(lua_State* L);
    
    // Audio.Stop(channelId)
    static int Audio_Stop(lua_State* L);
    
    // Audio.SetVolume(channelId, volume [, pan])
    // Changes a sound while it plays; without pan it goes back to the center.
    // For a sound of Audio.PlayAt, volume is the loudest it gets, and pan is not used.
    static int Audio_SetVolume(lua_State* L);
    
    // Audio.StopAll()
    static int Audio_StopAll(lua_State* L);

    // Audio.PlayCDDA(trackNo[, loop])
    // Plays CD audio track trackNo once. With loop true, the track starts again
    // each time it reaches its end, until Audio.PauseCDDA, Audio.StopCDDA,
    // another Audio.PlayCDDA, a scene load or a movie. A track already playing
    // is paused first and the new one starts on the next frame.
    static int Audio_PlayCDDA(lua_State* L);

    // Audio.ResumeCDDA()
    static int Audio_ResumeCDDA(lua_State* L);

    // Audio.PauseCDDA()
    static int Audio_PauseCDDA(lua_State* L);

    // Audio.StopCDDA()
    static int Audio_StopCDDA(lua_State* L);

    // Audio.TellCDDA(callback)
    // Calls callback(seconds), a FixedPoint, once the drive has answered; not when no track plays.
    static int Audio_TellCDDA(lua_State* L);

    // Audio.SetCDDAVolume(left, right)
    static int Audio_SetCDDAVolume(lua_State* L);
    
    // ========================================================================
    // DEBUG API - Development helpers
    // ========================================================================
    
    // Debug.Log(message)
    // Takes any value, as print does.
    static int Debug_Log(lua_State* L);
    
    // Debug.DrawLine(start, end, color) - draws debug line next frame
    static int Debug_DrawLine(lua_State* L);
    
    // Debug.DrawBox(center, size, color)
    static int Debug_DrawBox(lua_State* L);
    
    // ========================================================================
    // CONVERT API - Extra functions for working with fixed point numbers 
    // ========================================================================

    // Convert.IntToFp(intValue) - Returns fp value
    static int Convert_IntToFp(lua_State* L);

    // Convert.FpToInt(fpValue) - Returns int value
    static int Convert_FpToInt(lua_State* L);

    // ========================================================================
    // MATH API - Additional math functions
    // ========================================================================
    
    // Clamp, Lerp, Abs, Min and Max take whole numbers and give a whole number;
    // with a FixedPoint among the arguments they give a FixedPoint.

    // Math.Clamp(value, min, max)
    static int Math_Clamp(lua_State* L);
    
    // Math.Lerp(a, b, t)
    static int Math_Lerp(lua_State* L);
    
    // Math.Sign(value)
    static int Math_Sign(lua_State* L);
    
    // Math.Abs(value)
    static int Math_Abs(lua_State* L);
    
    // Math.Min(a, b)
    static int Math_Min(lua_State* L);
    
    // Math.Max(a, b)  
    static int Math_Max(lua_State* L);
    
    // Math.Cos(degrees)
    static int Math_Cos(lua_State* L);

    // Math.Sin(degrees)
    static int Math_Sin(lua_State* L);

    // Math.Convert3DTo2D({x, y, z}) -> screenX, screenY, visible
    static int Math_Convert3DTo2D(lua_State* L);

    // ========================================================================
    // RANDOM API - Get random numbers
    // ========================================================================

    // Random.Number(max) returns from 1 to max inclusive
    static int Random_Number(lua_State* L);

    // Random.GeneratorNumber(max) returns from 1 to max inclusive
    static int Random_GeneratorNumber(lua_State* L);

    // Random.Range(min,max) returns from min inclusive to max inclusive 
    static int Random_Range(lua_State* L);

    // Random.GeneratorRange(min,max) returns from min inclusive to max inclusive
    static int Random_GeneratorRange(lua_State* L);

    // Random.Seed(newSeed) sets the seed for the random number generator 
    static int Random_GeneratorSeed(lua_State* L);

    // ========================================================================
    // SCENE API - Scene management
    // ========================================================================
    
    // Scene.Load(sceneIndex)
    // Requests a scene transition to the given index (0-based).
    // The actual load happens at the end of the current frame.
    static int Scene_Load(lua_State* L);
    
    // Scene.GetIndex() -> number
    // Returns the index of the currently loaded scene.
    static int Scene_GetIndex(lua_State* L);

    // Scene.Spawn(poolName, x, y, z [, rotationY]) -> object or nil
    // Takes the lowest-indexed inactive copy of the spawn pool, moves it like
    // Entity.SetPosition (and Entity.SetRotationY when given), and activates it
    // like Entity.SetActive(obj, true). nil when every copy is active or there
    // is no such pool.
    static int Scene_Spawn(lua_State* L);

    // Scene.Despawn(obj) -> boolean
    // Entity.SetActive(obj, false) for a pool copy that is active: true. Any
    // other argument: false, and nothing happens.
    static int Scene_Despawn(lua_State* L);

    // Scene.PoolCount(poolName) -> active, capacity (0, 0 for an unknown name)
    static int Scene_PoolCount(lua_State* L);
    
    // ========================================================================
    // ROOM API - Interior rooms, numbered from 0
    // ========================================================================

    // Room.SetVisible(room, visible [, force])
    // A hidden room's geometry is not drawn and no portal leads into it, so
    // rooms seen only through it are not drawn either. Collision is unchanged.
    // visible = true puts the room back to portal culling (drawn when the
    // camera is in it or a portal leads there). With force = true a visible
    // room is drawn every frame whatever the portals say, frustum culling
    // still applied: rooms can be driven from Lua alone, e.g.
    // Room.SetVisible(i, a == b, true). A forced room is not entered through
    // portals, so unless the camera is in it, rooms seen only through it are
    // not drawn. force with visible = false hides the room, as without it.
    static int Room_SetVisible(lua_State* L);

    // Room.IsVisible(room) -> bool, or nil when there is no such room.
    // True unless the room is hidden (a forced room is visible).
    static int Room_IsVisible(lua_State* L);

    // Room.GetCurrent() -> number or nil
    // The room the camera is in, nil outside every room or in a scene without rooms.
    static int Room_GetCurrent(lua_State* L);

    // Room.Count() -> number
    static int Room_Count(lua_State* L);

    // ========================================================================
    // PERSIST API - Data that survives scene loads
    // ========================================================================
    
    // Persist.Get(key) -> number or nil
    static int Persist_Get(lua_State* L);
    
    // Persist.Set(key, value)
    // A whole number, or true (read back as 1), under a key of up to 31 characters, 16 keys at most. nil and false take the key out.
    static int Persist_Set(lua_State* L);
    
    // Reset all persistent data
    static void PersistClear();

    // ========================================================================
    // MEMCARD API - Persistent saves on a physical memory card
    // ========================================================================

    // MemCard.IsPresent(port) -> present(bool), err(string|nil)
    static int MemCard_IsPresent(lua_State* L);

    // MemCard.Format(port) -> ok(bool), err(string|nil)
    static int MemCard_Format(lua_State* L);

    // MemCard.Save(port, key, table[, title]) -> ok(bool), err(string|nil)
    static int MemCard_Save(lua_State* L);

    // MemCard.Load(port, key) -> table|nil, err(string|nil)
    static int MemCard_Load(lua_State* L);

    // MemCard.Delete(port, key) -> ok(bool), err(string|nil)
    static int MemCard_Delete(lua_State* L);

    // MemCard.List(port) -> {names...}|nil, err(string|nil)
    static int MemCard_List(lua_State* L);

    // MemCard.FreeBlocks(port) -> n|nil, err(string|nil)
    static int MemCard_FreeBlocks(lua_State* L);

    // ========================================================================
    // CUTSCENE API - Cutscene playback control
    // ========================================================================
    
    // Music.Play(name) -> asked
    // Plays the song MUSIC/<name> (.XMP and .SMP, from xmconv) on the sound chip, from the start of the
    // next frame. It repeats, and plays on through Scene.Load until Music.Stop or another Music.Play;
    // asking for the song that already plays changes nothing, so every scene can ask for its own. It
    // reads the disc first: ask at scene creation, where the short pause is part of the load. A CD audio
    // track stops for it. The song takes one voice per channel, from 0 up, and Audio.Play the rest, from 23 down.
    static int Music_Play(lua_State* L);

    // Music.Stop() -> nil
    static int Music_Stop(lua_State* L);

    // Music.SetVolume(volume) -> nil
    // 0 to 128, kept from song to song.
    static int Music_SetVolume(lua_State* L);

    // Music.IsPlaying() or Music.IsPlaying(name) -> boolean
    static int Music_IsPlaying(lua_State* L);

    // Music.Position() -> order, row
    // Where the song is, to time things to it. Nothing when no song plays.
    static int Music_Position(lua_State* L);

    // Movie.Play(name) or Movie.Play(name, {skip=bool, loop=bool, overlay=bool, x=n, y=n, speed=1|2, behind=element, onComplete=fn(result, shown, dropped), onUpdate=fn(frame), thenScene=n, rgb24=bool}) -> queued
    // With thenScene, onComplete and onUpdate are not called: the scene and its script are freed as the movie starts, to make room for it.
    static int Movie_Play(lua_State* L);

    // Movie.Stop() -> stopped
    static int Movie_Stop(lua_State* L);

    // Movie.IsPlaying() -> boolean
    static int Movie_IsPlaying(lua_State* L);

    // Movie.Frame() -> frames shown
    static int Movie_Frame(lua_State* L);

    // Movie.ReadSpeed() -> 1|2, the drive's speed now (0 without one)
    static int Movie_ReadSpeed(lua_State* L);

    // Movie.PlayOn(entity or UI image, name) or Movie.PlayOn(entity or UI image, name, {fps=n, loop=bool, onComplete=fn}) -> started
    static int Movie_PlayOn(lua_State* L);

    // Movie.StopOn() -> nil
    static int Movie_StopOn(lua_State* L);

    // Cutscene.Play(name) or Cutscene.Play(name, {loop=bool, onComplete=fn})
    static int Cutscene_Play(lua_State* L);

    // Cutscene.Stop() -> nil
    static int Cutscene_Stop(lua_State* L);

    // Cutscene.IsPlaying() -> boolean, true while paused too
    static int Cutscene_IsPlaying(lua_State* L);

    // Cutscene.Pause() -> nil
    // Holds it where it is, with its onComplete and loop.
    static int Cutscene_Pause(lua_State* L);

    // Cutscene.Resume() -> nil
    static int Cutscene_Resume(lua_State* L);

    // Cutscene.IsPaused() -> boolean
    static int Cutscene_IsPaused(lua_State* L);

    // ========================================================================
    // ANIMATION API - Multi-instance animation playback
    // ========================================================================

    // Animation.Play(name) or Animation.Play(name, {loop=bool, onComplete=fn})
    static int Animation_Play(lua_State* L);

    // Animation.Stop(name) -> nil
    static int Animation_Stop(lua_State* L);

    // Animation.IsPlaying(name) -> boolean, true while paused too
    static int Animation_IsPlaying(lua_State* L);

    // Animation.Pause([name]) -> nil
    // Holds every running instance of it, or all animations, with their
    // onComplete and loop.
    static int Animation_Pause(lua_State* L);

    // Animation.Resume([name]) -> nil
    static int Animation_Resume(lua_State* L);

    // Animation.IsPaused(name) -> boolean
    static int Animation_IsPaused(lua_State* L);

    // Animation.GetFrame(name) -> number
    // The frame it is at, 30 a second, or -1 when it isn't playing.
    static int Animation_GetFrame(lua_State* L);

    // Animation.SetFrame(name, frame) -> nil
    // It goes on from that frame, without the events before it.
    static int Animation_SetFrame(lua_State* L);

    // ========================================================================
    // SKINNED ANIMATION API - Bone-based mesh animation
    // ========================================================================

    // SkinnedAnim.Play(object, clipName) or (object, clipName, {loop, fade, onComplete})
    // object is its handle, or its name (then the first one with it).
    static int SkinnedAnim_Play(lua_State* L);

    // SkinnedAnim.Stop(object) -> nil
    static int SkinnedAnim_Stop(lua_State* L);

    // SkinnedAnim.IsPlaying(object) -> boolean
    static int SkinnedAnim_IsPlaying(lua_State* L);

    // SkinnedAnim.Pause([object]) -> nil
    // Holds the object's clip, or every object's, with its onComplete.
    static int SkinnedAnim_Pause(lua_State* L);

    // SkinnedAnim.Resume([object]) -> nil
    static int SkinnedAnim_Resume(lua_State* L);

    // SkinnedAnim.IsPaused(object) -> boolean
    static int SkinnedAnim_IsPaused(lua_State* L);

    // SkinnedAnim.GetClip(object) -> string or nil
    static int SkinnedAnim_GetClip(lua_State* L);

    // SkinnedAnim.GetBone(object, bone[, offset[, rotation]]) -> position, rotation or nil
    // bone is a joint name or a 0-based joint index. position is in world
    // units like Entity.GetPosition; rotation is in the units and order
    // Entity.SetRotation takes. nil if the pack predates bone data (v26).
    // offset (Vec3, world units) is a point in the bone's own frame, the frame
    // the returned rotation describes: position is then that point as the bone
    // carries it, e.g. a muzzle or a grip. rotation (Vec3, Entity.SetRotation
    // units) turns the returned rotation within the bone's frame, so an item
    // can sit at an angle to the hand. Both default to zero.
    static int SkinnedAnim_GetBone(lua_State* L);

    // Controls.SetEnabled(bool) - enable/disable all player input
    static int Controls_SetEnabledPlayer1(lua_State* L);
    static int Controls_SetEnabledPlayer2(lua_State* L);

    // Controls.IsEnabled() -> boolean
    static int Controls_IsEnabledPlayer1(lua_State* L);
    static int Controls_IsEnabledPlayer2(lua_State* L);

    // Interact.SetEnabled(entity, bool) - enable/disable interaction + prompt for an object
    static int Interact_SetEnabled(lua_State* L);

    // Interact.IsEnabled(entity) -> boolean
    static int Interact_IsEnabled(lua_State* L);

    // Interact.SetRadius(entity, radius) - interaction radius in world units,
    // the units of Entity.GetPosition. Applies from the next interaction check.
    // Kept squared at 1/4096 of a square unit, so the reach can be a little
    // longer than the radius, never shorter (interactmath.hh).
    static int Interact_SetRadius(lua_State* L);

    // Interact.GetRadius(entity) -> the reach the check uses, in world units
    static int Interact_GetRadius(lua_State* L);

    // Interact.SetFacingAngle(entity, angle) - how far either side of straight
    // ahead the player may face and still interact, in the units of
    // Entity.SetRotationY (1 = 180 degrees). Below 1 this turns the facing
    // check on; 1 or more turns it off (any direction).
    static int Interact_SetFacingAngle(lua_State* L);

    // Interact.GetFacingAngle(entity) -> angle, 1 when facing is not checked
    static int Interact_GetFacingAngle(lua_State* L);

    // Interact.IsInside(entity) -> boolean
    // The player is within the radius, whichever way they face.
    // onInteractEnter and onInteractExit are called when it changes.
    static int Interact_IsInside(lua_State* L);

    // Interact.GetTarget() -> entity or nil
    // The object a press of the interact button uses now: the closest in range,
    // faced if it asks for that, with its cooldown over.
    static int Interact_GetTarget(lua_State* L);

#if PSXSPLASH_FEATURE_COLLISION
    // ========================================================================
    // TRIGGER API - trigger boxes by index, the one onTriggerEnter gets
    // ========================================================================

    // Trigger.IsInside(index) -> boolean
    // The player is in the box. False for a box that is off.
    static int Trigger_IsInside(lua_State* L);

    // Trigger.GetInside() -> index, ...
    // The index of every box the player is in, lowest first, as separate
    // values; nothing when in no box.
    static int Trigger_GetInside(lua_State* L);

    // Trigger.SetEnabled(index, enabled [, fireEvents])
    // Turns the box off or on. A box that is off has no events, no player inside
    // and no reverb. With the player in it, the change calls onTriggerExit or
    // onTriggerEnter, unless fireEvents is false.
    static int Trigger_SetEnabled(lua_State* L);

    // Trigger.IsEnabled(index) -> boolean
    // False for a box turned off, or an index the scene does not have.
    static int Trigger_IsEnabled(lua_State* L);

    // ========================================================================
    // COLLISION API - hit boxes: which objects touch which
    // ========================================================================

    // CollisionGroup.A to CollisionGroup.G, and CollisionGroup.Player for the
    // groups an object hits. Add them up to name several.

    // Collision.GetGroups(object) -> groups
    // The groups the object's hit box is in, 0 without a hit box.
    static int Collision_GetGroups(lua_State* L);

    // Collision.SetGroups(object, groups)
    // What the object touches now is forgotten without an onCollisionEnd, and
    // starts again with an onCollision if it still matches. 0 = nothing hits it.
    static int Collision_SetGroups(lua_State* L);

    // Collision.GetHits(object) -> groups
    // The groups the object hits: it gets onCollision for objects in them.
    static int Collision_GetHits(lua_State* L);

    // Collision.SetHits(object, groups)
    // As Collision.SetGroups. 0 = it hits nothing.
    static int Collision_SetHits(lua_State* L);

    // Collision.InGroup(object, groups) -> boolean
    // Whether the object is in one of these groups.
    static int Collision_InGroup(lua_State* L);

    // Collision.IsTouching(object, other) -> boolean
    // Whether the two hit boxes touch, with one of them hitting the other.
    static int Collision_IsTouching(lua_State* L);
#endif

    // ========================================================================
    // UI API - Canvas and element control
    // ========================================================================
    
    static int UI_FindCanvas(lua_State* L);
    static int UI_SetCanvasVisible(lua_State* L);
    static int UI_IsCanvasVisible(lua_State* L);
    static int UI_FindElement(lua_State* L);
    static int UI_SetVisible(lua_State* L);
    static int UI_IsVisible(lua_State* L);
    static int UI_SetText(lua_State* L);
    static int UI_GetText(lua_State* L);
    static int UI_SetProgress(lua_State* L);
    static int UI_GetProgress(lua_State* L);
    static int UI_SetColor(lua_State* L);
    static int UI_GetColor(lua_State* L);
    static int UI_SetPosition(lua_State* L);
    static int UI_GetPosition(lua_State* L);
    static int UI_SetSize(lua_State* L);
    static int UI_GetSize(lua_State* L);
    static int UI_SetProgressColors(lua_State* L);
    static int UI_SetFrame(lua_State* L);
    static int UI_GetFrame(lua_State* L);
    static int UI_PlayAnim(lua_State* L);
    static int UI_StopAnim(lua_State* L);
    static int UI_IsAnimPlaying(lua_State* L);
    static int UI_GetElementType(lua_State* L);
    static int UI_GetElementCount(lua_State* L);
    static int UI_GetElementByIndex(lua_State* L);
    
    // Draw directly to the GPU with these functions in Lua scripts.
    // We should probably add code to add them to an OT,
    // then have the user call another function to render them all.
    static int UI_DrawLine(lua_State* L);
    static int UI_DrawTriangle(lua_State* L);
    // UI.DrawTexturedTriangle(sheet, p1, p2, p3, uv1, uv2, uv3 [, c1, c2, c3] [, blend])
    // sheet: a sprite sheet's name or index. uv* are {u, v} texels from the
    // sheet texture's top-left; c* {r, g, b} tints, all three or none (128 is
    // the plain texture); blend "half", "add", "subtract", "addQuarter" or 1-4
    // (omitted is opaque; textured blending needs the sheet's Semi-transparent
    // option). An unknown sheet draws magenta and logs its name once.
    static int UI_DrawTexturedTriangle(lua_State* L);
    
    // ========================================================================
    // PLAYER API - Controlling the PsxPlayer
    // ========================================================================
    
    // Player.SetPosition({x, y, z}) or Player.SetPosition(x, y, z)
    // Of the three, a FixedPoint is in world units as the table's are, a whole number in 1/4096ths of one.
    static int Player_SetPosition(lua_State* L);
    static int Player_GetPosition(lua_State* L);
    static int Player_SetRotation(lua_State* L);
    static int Player_GetRotation(lua_State* L);

    // Player.SetMoveYaw(yaw)
    // Walk by this yaw instead of the way the player faces: Forward goes that
    // way, StrafeRight to the right of it. In the units of Player.SetRotation (1
    // is 180 degrees). nil goes back to the way the player faces, and so does the
    // next scene.
    static int Player_SetMoveYaw(lua_State* L);

    // Player.GetMoveDirection() -> yaw or nil
    // The yaw, from -1 to 1, the controls walked the player toward in the last
    // frame, for a body to turn to; nil when nothing was held. Walls do not change it.
    static int Player_GetMoveDirection(lua_State* L);

    // Player.IsGrounded() -> boolean
    // False in a jump or a fall. Always true in a scene without navigation.
    static int Player_IsGrounded(lua_State* L);

    // Player.GetVerticalSpeed() -> speed
    // In units per second, up positive. 0 on the ground.
    static int Player_GetVerticalSpeed(lua_State* L);

    // Player.SetVerticalSpeed(speed)
    // A positive speed takes the player off the ground, in the air too: a double
    // jump is Player.SetVerticalSpeed(Player.GetProperty(PlayerProperty.JumpVelocity)).
    // Does nothing in a scene without navigation, where the player cannot fall.
    static int Player_SetVerticalSpeed(lua_State* L);

    static int Player_SetAction(lua_State* L);
    static int Player_GetAction(lua_State* L);
    static int Player_ResetActions(lua_State* L);
    static int Player_SetProperty(lua_State* L);
    static int Player_GetProperty(lua_State* L);
    
    // ========================================================================
    // HELPERS
    // ========================================================================
    
    // Push a Vec3 table onto the stack
    static void PushVec3(psyqo::Lua& L, psyqo::FixedPoint<12> x, 
                         psyqo::FixedPoint<12> y, psyqo::FixedPoint<12> z);

    // Push an actor handle table onto the stack
    static void PushActor(psyqo::Lua& L, uint16_t actorId);

    // Read an actor id from a handle table. Returns 0xFFFF if invalid.
    static uint16_t ReadActorId(psyqo::Lua& L, int idx);

    // Reads where a sound comes from, for as long as point lasts when it is one. Null for no place.
    static const psyqo::Vec3* soundSourceArg(psyqo::Lua& L, int idx, psyqo::Vec3& point, bool& follow);
    static int ReadSkin(psyqo::Lua& L, int idx);
    static void PauseSkins(psyqo::Lua lua, bool paused);
    
    // Read a Vec3 table from the stack
    static void ReadVec3(psyqo::Lua& L, int idx, 
                         psyqo::FixedPoint<12>& x, 
                         psyqo::FixedPoint<12>& y, 
                         psyqo::FixedPoint<12>& z);
};

}  // namespace psxsplash
