#pragma once

#include <stdint.h>
#include <psyqo/trigonometry.hh>

#include "cutscene.hh"
#include "../features.hh"
#include <psyqo-lua/lua.hh>

namespace psxsplash {

class UISystem;
class SceneManager;
class Controls;

static constexpr int MAX_ANIMATIONS          = 16;
static constexpr int MAX_ANIM_TRACKS         = 8;
static constexpr int MAX_SIMULTANEOUS_ANIMS  = 8;

struct Animation {
    const char*            name;
    uint16_t               totalFrames;
    uint8_t                trackCount;
    uint8_t                skinAnimEventCount;
    CutsceneTrack          tracks[MAX_ANIM_TRACKS];
    CutsceneSkinAnimEvent* skinAnimEvents;  // Points into splashpack data
};

class AnimationPlayer {
public:
    void init(Animation* animations, int count, UISystem* uiSystem = nullptr,
              SceneManager* sceneMgr = nullptr, Controls* controls = nullptr);

    /// Play animation by name. Returns the slot it plays in, for setOnCompleteRef,
    /// or -1 if not found or no free slots.
    int play(const char* name, bool loop = false);

    /// Stop all instances of animation by name.
    void stop(const char* name);

    /// Stop all running animations.
    void stopAll();

    /// Hold the running instances of an animation where they are, or all of
    /// them for a null name, and let them go on. They keep their callback and loop.
    void setPaused(const char* name, bool paused);

    /// True if an instance of the named animation is held.
    bool isPaused(const char* name) const;

    /// True if any instance of the named animation is playing, or held.
    bool isPlaying(const char* name) const;

    /// The frame the first running (or held) instance of the named animation is
    /// at, -1 if there is none.
    int getFrame(const char* name) const;

    /// Moves the running instances of an animation to a frame, clamped to its
    /// length, and poses what they animate. Events before that frame are skipped,
    /// those on it still fire.
    void setFrame(const char* name, int frame);

    /// Set a Lua callback for the next play() call.
    void setOnCompleteRef(int slot, int ref) { m_slots[slot].onCompleteRef = ref; }

    /// Set the lua_State for callbacks.
    void setLuaState(lua_State* L) { m_luaState = L; }

    /// Advance all active animations by dt12 (time-based).
    /// dt12 is in 0.12 fixed-point (4096 = one 30fps frame).
    void tick(int32_t dt12);

private:
    struct ActiveSlot {
        Animation* anim     = nullptr;
        uint16_t   frame    = 0;
        uint16_t   subFrame = 0;       // 0..4095 (0.12 fp fraction)
        bool       loop     = false;
        bool       paused   = false;
        uint8_t    nextSkinAnim = 0;
        uint16_t   commandFrom = 0;    // First frame whose command keys have not fired
        int        onCompleteRef = LUA_NOREF;
    };

    Animation*    m_animations  = nullptr;
    int           m_animCount   = 0;
    ActiveSlot    m_slots[MAX_SIMULTANEOUS_ANIMS];
    UISystem*     m_uiSystem    = nullptr;
    // nullptr without the UI feature, so the UI track code folds away.
    UISystem* ui() const { return PSXSPLASH_FEATURE_UI ? m_uiSystem : nullptr; }
    SceneManager* m_sceneMgr    = nullptr;
    Controls*     m_controls    = nullptr;
    lua_State*    m_luaState    = nullptr;
    psyqo::Trig<> m_trig;

    Animation* findByName(const char* name) const;
    void applyTrack(CutsceneTrack& track, uint16_t frame, uint16_t subFrame);
    void applySlotFrame(ActiveSlot& slot);
    void captureInitialValues(Animation* anim);
    void fireSlotComplete(ActiveSlot& slot);
};

}  // namespace psxsplash
