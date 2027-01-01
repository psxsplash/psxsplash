#pragma once

#include <stdint.h>
#include <psyqo/fixed-point.hh>
#include <psyqo/trigonometry.hh>
#include <psyqo/soft-math.hh>

#include "../features.hh"
#include "../scene/camera.hh"
#include "../core/gameobject.hh"
#include "../audio/audiomanager.hh"
#include "../input/controls.hh"
#include "../math/lightmath.hh"
#include "keyframe.hh"

#include <psyqo-lua/lua.hh>

namespace psxsplash {

class UISystem;  // Forward declaration

// Forward declarations for skinned mesh animation triggers
struct SkinAnimState;
class SceneManager;

static constexpr int MAX_CUTSCENES         = 16;
static constexpr int MAX_TRACKS            = 16;
static constexpr int MAX_KEYFRAMES         = 64;
static constexpr int MAX_AUDIO_EVENTS      = 64;
static constexpr int MAX_SKIN_ANIM_EVENTS  = 16;

enum class TrackType : uint8_t {
    CameraPosition  = 0,
    CameraRotation  = 1,
    ObjectPosition  = 2,
    ObjectRotation  = 3,
    ObjectActive    = 4,
    UICanvasVisible = 5, 
    UIElementVisible= 6,   
    UIProgress      = 7,   
    UIPosition      = 8,   
    UIColor         = 9,  
    CameraH         = 10,
    RumbleSmall     = 11,
    RumbleLarge     = 12,
    ObjectUVOffset  = 13,
    LightPosition   = 14,
    LightColor      = 15,
    LightIntensity  = 16,
    LightRadius     = 17,
    LightEnabled    = 18,
    // Screen effects (screenfx.hh): cutscenes only, no target.
    ScreenFade      = 19,  // amount 0-255, interpolated
    ScreenFadeColor = 20,  // r, g, b, step
    Letterbox       = 21,  // bar height in pixels, interpolated
    Shake           = 22,  // amplitude in pixels, interpolated
    Trail           = 23,  // 0 off, 1 on, step
    // Particle emitter commands (particleevent.hh): the emitter's index is in
    // CutsceneTrack::uiHandle, each keyframe fires once.
    ParticleEvent   = 24,
    // Room visibility commands (commandkeys.hh): no target, each keyframe
    // fires once: room index, visible, force (Room.SetVisible).
    RoomVisible     = 25,
    // Scene script events (commandkeys.hh): no target, each keyframe fires
    // once: onTimelineEvent(id, arg).
    LuaEvent        = 26,
};

/// Helper: true if a TrackType fires particle emitter commands.
inline bool isParticleTrackType(TrackType t) { return t == TrackType::ParticleEvent; }

/// Helper: true if a TrackType's keyframes are one-shot commands fired once
/// each (commandkeys.hh) rather than values along a curve.
inline bool isCommandTrackType(TrackType t) {
    uint8_t v = static_cast<uint8_t>(t);
    return v >= 24 && v <= 26;
}

/// Helper: true if a TrackType drives a screen effect.
inline bool isScreenTrackType(TrackType t) {
    uint8_t v = static_cast<uint8_t>(t);
    return v >= 19 && v <= 23;
}

/// Helper: true if a TrackType drives a UI property (canvas or element).
inline bool isUITrackType(TrackType t) {
    uint8_t v = static_cast<uint8_t>(t);
    return v >= 5 && v <= 9;
}

/// Helper: true if a TrackType drives a point light. Its target is the light's
/// index in the scene's light table, held in CutsceneTrack::uiHandle.
inline bool isLightTrackType(TrackType t) {
    uint8_t v = static_cast<uint8_t>(t);
    return v >= 14 && v <= 18;
}

/// Helper: true if a TrackType's target is an index carried in the track
/// record's pad byte (light tracks, particle tracks) rather than a name.
inline bool isIndexedTrackType(TrackType t) { return isLightTrackType(t) || isParticleTrackType(t); }

/// Helper: true if a TrackType takes TrackAxisFlags in the track record's pad
/// byte. Object rotation does not: an object keeps no angles to start from, so
/// the exporter works its keys out from the object's rotation in the scene.
inline bool isTransformTrackType(TrackType t) {
    return t == TrackType::CameraPosition || t == TrackType::CameraRotation || t == TrackType::ObjectPosition;
}

/// Helper: true if a TrackType drives a vibration motor.
inline bool isVibrationTrackType(TrackType t) {
    return t == TrackType::RumbleSmall || t == TrackType::RumbleLarge;
}

// InterpMode and CutsceneKeyframe live in keyframe.hh (no psyqo dependency,
// so the interpolation math builds in the host tests).

struct CutsceneAudioEvent {
    uint16_t frame;
    uint8_t  clipIndex;
    uint8_t  volume;
    uint8_t  pan;
    uint8_t  pad[3];
};
static_assert(sizeof(CutsceneAudioEvent) == 8, "CutsceneAudioEvent must be 8 bytes");

/// Skinned-mesh animation trigger within a cutscene or animation.
struct CutsceneSkinAnimEvent {
    uint16_t frame;         // Trigger frame
    uint8_t  skinMeshIndex; // Index into SceneManager::m_skinAnimSets
    uint8_t  clipIndex;     // Index into the skinned mesh's clips
    uint8_t  loop;          // 0 = one-shot, 1 = looping
    uint8_t  pad[3];
};
static_assert(sizeof(CutsceneSkinAnimEvent) == 8, "CutsceneSkinAnimEvent must be 8 bytes");

struct CutsceneTrack {
    TrackType         trackType;
    uint8_t           keyframeCount;
    uint8_t           axisFlags;  // TrackAxisFlags, transform tracks only
    uint8_t           pad;
    CutsceneKeyframe* keyframes;  
    GameObject*       target; 
    int16_t uiHandle;   // UI canvas/element handle, point light index for light tracks,
                        // particle emitter index for particle tracks
    int16_t initialValues[3];
};

struct Cutscene {
    const char*              name;        // Points into splashpack data
    uint16_t                 totalFrames;
    uint8_t                  trackCount;
    uint8_t                  audioEventCount;
    uint8_t                  skinAnimEventCount;
    uint8_t                  _pad[3];
    CutsceneTrack            tracks[MAX_TRACKS];
    CutsceneAudioEvent*      audioEvents;     // Points into splashpack data
    CutsceneSkinAnimEvent*   skinAnimEvents;   // Points into splashpack data
};


/// Light tracks, shared by cutscenes and animations. They write the same
/// PointLight fields Lua's Light.Set* functions do.
void captureLightTrack(CutsceneTrack& track, const PointLight* light);
void applyLightTrack(CutsceneTrack& track, PointLight* light, uint16_t frame, uint16_t subFrame);

/// Object, UI, rumble and light tracks: the ones cutscenes and animations both
/// play. Capture reads the current state into initialValues; apply writes the
/// state at frame/subFrame, for a track with keyframes. Other track types are
/// left alone. ui, controls and sceneMgr may be null.
void captureSharedTrack(CutsceneTrack& track, UISystem* ui, SceneManager* sceneMgr);
void applySharedTrack(CutsceneTrack& track, uint16_t frame, uint16_t subFrame, UISystem* ui,
                      Controls* controls, SceneManager* sceneMgr, const psyqo::Trig<>& trig);

/// Command tracks, shared by cutscenes and animations: fires the keys with a
/// frame in [from, to] of a particle or room track (on the track's emitter, on
/// the key's room). Lua event tracks are left to deliverLuaEvents. sceneMgr may
/// be null.
void fireCommandTrack(const CutsceneTrack& track, uint16_t from, uint16_t to, SceneManager* sceneMgr);

/// Starts the clips of the skin events due by `frame`, shared by cutscenes and
/// animations; `next` is the first event that has not fired.
void fireSkinEvents(const CutsceneSkinAnimEvent* events, uint8_t count, uint8_t& next, uint16_t frame,
                    SceneManager* sceneMgr);

/// Calls the scene script's onTimelineEvent(id, arg) for the keys with a frame
/// in [from, to] of every Lua event track in tracks[0..count), track by track.
/// The players call it once per tick after their own state for the tick is
/// settled, so a callback that plays or stops a cutscene or an animation does
/// not pull the player out from under a loop. The keys live in the splashpack
/// (scene loads are deferred), so they outlive anything the callback does.
void deliverLuaEvents(const CutsceneTrack* tracks, uint8_t count, uint16_t from, uint16_t to, SceneManager* sceneMgr);

/// Runs the Lua function behind a registry ref, if there is one, and frees the ref.
void callLuaOnce(lua_State* luaState, int ref);

/// Screen effect tracks (cutscenes only). Capture reads the current effect
/// state into initialValues; apply writes the state at frame/subFrame.
namespace screenfx { struct State; }
void captureScreenTrack(CutsceneTrack& track, const screenfx::State& fx);
void applyScreenTrack(CutsceneTrack& track, screenfx::State& fx, uint16_t frame, uint16_t subFrame, int32_t screenH);

class CutscenePlayer {
public:
    /// Initialize with loaded cutscene data. Safe to pass nullptr/0 if no cutscenes.
    void init(Cutscene* cutscenes, int count, Camera* camera, AudioManager* audio,
              UISystem* uiSystem = nullptr, SceneManager* sceneMgr = nullptr,
              Controls* controls = nullptr);

    /// Play cutscene by name. Returns false if not found.
    /// If loop is true, the cutscene replays from the start when it ends.
    bool play(const char* name, bool loop = false);

    /// Stop the current cutscene immediately.
    void stop();

    /// Hold the running cutscene where it is, and let it go on. It keeps its
    /// callback and loop, and the camera stays with it.
    void setPaused(bool paused);
    bool isPaused() const { return m_active != nullptr && m_paused; }

    /// True if a cutscene is currently active, held or not.
    bool isPlaying() const { return m_active != nullptr; }

    /// True if the active cutscene has camera tracks (position or rotation).
    /// Use this to decide whether to suppress player camera follow.
    bool hasCameraTracks() const;

    /// Set a Lua registry reference to call when the cutscene finishes.
    /// Pass LUA_NOREF to clear. The callback is called ONCE when the
    /// cutscene ends (not on each loop iteration - only when it truly stops).
    void setOnCompleteRef(int ref) { m_onCompleteRef = ref; }
    int  getOnCompleteRef() const  { return m_onCompleteRef; }

    /// Set the lua_State for callbacks. Must be called before play().
    void setLuaState(lua_State* L) { m_luaState = L; }

    /// Advance by dt12 (time-based). dt12 is in 0.12 fixed-point
    /// (4096 = one 30fps frame). Call once per frame.
    void tick(int32_t dt12);

private:
    Cutscene*      m_cutscenes  = nullptr;
    int            m_count      = 0;
    Cutscene*      m_active     = nullptr;
    uint16_t       m_frame      = 0;       // Current whole frame
    uint16_t       m_subFrame   = 0;       // 0..4095 (0.12 fp fraction within frame)
    uint8_t        m_nextAudio  = 0;
    uint8_t        m_nextSkinAnim = 0;
    uint16_t       m_commandFrom = 0;      // First frame whose command keys have not fired
    bool           m_loop       = false;
    bool           m_paused     = false;
    Camera*        m_camera     = nullptr;
    AudioManager*  m_audio      = nullptr;
    UISystem*      m_uiSystem   = nullptr;
    // nullptr without the UI feature, so the UI track code folds away.
    UISystem* ui() const { return PSXSPLASH_FEATURE_UI ? m_uiSystem : nullptr; }
    SceneManager*  m_sceneMgr   = nullptr;
    Controls*      m_controls   = nullptr;
    lua_State*     m_luaState   = nullptr;
    int            m_onCompleteRef = LUA_NOREF;

    psyqo::Trig<> m_trig;

    /// Apply every track at m_frame/m_subFrame and fire the audio and skin
    /// events due by m_frame.
    void applyFrame();
    void applyTrack(CutsceneTrack& track);
    void fireOnComplete();
};

}  // namespace psxsplash
