#include "animation.hh"
#include "interpolation.hh"

#include <psyqo/fixed-point.hh>
#include <psyqo/gte-math.hh>
#include <psyqo/soft-math.hh>
#include "gtemath.hh"
#include "streq.hh"
#include "uisystem.hh"
#include "scenemanager.hh"
#include "skinmesh.hh"
#include "controls.hh"

namespace psxsplash {

void AnimationPlayer::init(Animation* animations, int count, UISystem* uiSystem,
                           SceneManager* sceneMgr, Controls* controls) {
    m_animations = animations;
    m_animCount  = count;
    m_uiSystem   = uiSystem;
    m_sceneMgr   = sceneMgr;
    m_controls   = controls;
    for (int i = 0; i < MAX_SIMULTANEOUS_ANIMS; i++) {
        m_slots[i].anim = nullptr;
        m_slots[i].onCompleteRef = LUA_NOREF;
    }
}

Animation* AnimationPlayer::findByName(const char* name) const {
    if (!name || !m_animations) return nullptr;
    for (int i = 0; i < m_animCount; i++) {
        if (m_animations[i].name && streq(m_animations[i].name, name))
            return &m_animations[i];
    }
    return nullptr;
}

int AnimationPlayer::play(const char* name, bool loop) {
    Animation* anim = findByName(name);
    if (!anim) return -1;

    // Find a free slot
    int freeSlot = -1;
    for (int i = 0; i < MAX_SIMULTANEOUS_ANIMS; i++) {
        if (!m_slots[i].anim) {
            freeSlot = i;
            break;
        }
    }
    if (freeSlot < 0) return -1;

    ActiveSlot& slot = m_slots[freeSlot];
    slot.anim  = anim;
    slot.frame = 0;
    slot.subFrame = 0;
    slot.loop  = loop;
    slot.paused = false;
    slot.nextSkinAnim = 0;
    slot.commandFrom = 0;

    captureInitialValues(anim);
    return freeSlot;
}

void AnimationPlayer::stop(const char* name) {
    if (!name) return;
    for (int i = 0; i < MAX_SIMULTANEOUS_ANIMS; i++) {
        if (m_slots[i].anim && m_slots[i].anim->name && streq(m_slots[i].anim->name, name)) {
            // Free the slot first: setOnCompleteRef must not find it if the
            // callback plays this animation again.
            m_slots[i].anim = nullptr;
            fireSlotComplete(m_slots[i]);
        }
    }
    // Stop vibration in case any stopped animation was driving motors
    if (m_controls) m_controls->stopMotors();
}

void AnimationPlayer::stopAll() {
    for (int i = 0; i < MAX_SIMULTANEOUS_ANIMS; i++) {
        if (m_slots[i].anim) {
            m_slots[i].anim = nullptr;
            fireSlotComplete(m_slots[i]);
        }
    }
    // Stop vibration motors
    if (m_controls) m_controls->stopMotors();
}

void AnimationPlayer::setPaused(const char* name, bool paused) {
    for (ActiveSlot& slot : m_slots) {
        if (!slot.anim || (name && !(slot.anim->name && streq(slot.anim->name, name)))) continue;
        // Its vibration tracks set the motors again once it goes on.
        if (paused && !slot.paused && m_controls) m_controls->stopMotors();
        slot.paused = paused;
    }
}

bool AnimationPlayer::isPaused(const char* name) const {
    for (const ActiveSlot& slot : m_slots) {
        if (slot.anim && slot.paused && slot.anim->name && streq(slot.anim->name, name)) return true;
    }
    return false;
}

bool AnimationPlayer::isPlaying(const char* name) const {
    if (!name) return false;
    for (int i = 0; i < MAX_SIMULTANEOUS_ANIMS; i++) {
        if (m_slots[i].anim && m_slots[i].anim->name && streq(m_slots[i].anim->name, name))
            return true;
    }
    return false;
}

void AnimationPlayer::applySlotFrame(ActiveSlot& slot) {
    // Apply all tracks
    for (uint8_t ti = 0; ti < slot.anim->trackCount; ti++) {
        applyTrack(slot.anim->tracks[ti], slot.frame, slot.subFrame);
        if (isCommandTrackType(slot.anim->tracks[ti].trackType))
            fireCommandTrack(slot.anim->tracks[ti], slot.commandFrom, slot.frame, m_sceneMgr);
    }
    slot.commandFrom = slot.frame + 1;

    // Process skin animation events
    while (slot.nextSkinAnim < slot.anim->skinAnimEventCount) {
        CutsceneSkinAnimEvent& evt = slot.anim->skinAnimEvents[slot.nextSkinAnim];
        if (evt.frame <= slot.frame) {
#if PSXSPLASH_FEATURE_SKIN
            if (m_sceneMgr) {
                int skinIdx = (int)evt.skinMeshIndex;
                if (skinIdx < m_sceneMgr->getSkinnedMeshCount()) {
                    SkinAnimState& state = m_sceneMgr->getSkinAnimState(skinIdx);
                    // A clip the skin does not have (past what this engine keeps) is ignored.
                    if (evt.clipIndex < m_sceneMgr->getSkinAnimSet(skinIdx).clipCount) {
                        state.currentClip  = evt.clipIndex;
                        state.currentFrame = 0;
                        state.subFrame     = 0;
                        state.playing      = true;
                        state.paused       = false;
                        state.loop         = (evt.loop != 0);
                        state.fadeLength   = 0;  // events snap; drop any Lua crossfade
                    }
                }
            }
#endif
            slot.nextSkinAnim++;
        } else {
            break;
        }
    }
}

void AnimationPlayer::tick(int32_t dt12) {
    for (int i = 0; i < MAX_SIMULTANEOUS_ANIMS; i++) {
        ActiveSlot& slot = m_slots[i];
        if (!slot.anim || slot.paused) continue;

        // Lua event keys reached this tick: [luaFrom, luaTo] of `anim`,
        // delivered at the end of this slot's turn, once its state is settled.
        const Animation* anim = slot.anim;
        const uint16_t luaFrom = slot.commandFrom;
        applySlotFrame(slot);
        uint16_t luaTo = slot.frame;
        int completeRef = LUA_NOREF;

        // Advance frame using dt12
        uint32_t accum = (uint32_t)slot.subFrame + (uint32_t)dt12;
        uint16_t wholeFrames = (uint16_t)(accum >> 12);
        slot.subFrame = (uint16_t)(accum & 0xFFF);
        slot.frame += wholeFrames;

        if (slot.frame > slot.anim->totalFrames) {
            if (slot.loop) {
                slot.frame = 0;
                slot.subFrame = 0;
                slot.nextSkinAnim = 0;
                slot.commandFrom = 0;
            } else {
                // A tick can step over the last frame on a slow frame; land
                // on it once so its keys and events still apply.
                slot.frame = slot.anim->totalFrames;
                slot.subFrame = 0;
                applySlotFrame(slot);
                luaTo = slot.frame;
                slot.anim = nullptr;
                // Stop vibration when animation ends naturally
                if (m_controls) m_controls->stopMotors();
                // One-shot: detached before any Lua runs. A callback that plays
                // an animation can reuse this slot and set a new ref on it.
                completeRef = slot.onCompleteRef;
                slot.onCompleteRef = LUA_NOREF;
            }
        }

        // The events first, then onComplete. A callback may play or stop
        // animations (this slot too); nothing below reads the slot, and the
        // loop goes on with the next slot as the callback left it.
        deliverLuaEvents(anim->tracks, anim->trackCount, luaFrom, luaTo, m_sceneMgr);
        if (completeRef != LUA_NOREF) callLuaOnce(m_luaState, completeRef);
    }
}

void AnimationPlayer::captureInitialValues(Animation* anim) {
    for (uint8_t ti = 0; ti < anim->trackCount; ti++) {
        CutsceneTrack& track = anim->tracks[ti];
        track.initialValues[0] = track.initialValues[1] = track.initialValues[2] = 0;
        captureSharedTrack(track, ui(), m_sceneMgr);
    }
}

void AnimationPlayer::applyTrack(CutsceneTrack& track, uint16_t frame, uint16_t subFrame) {
    if (track.keyframeCount == 0 || !track.keyframes) return;
    applySharedTrack(track, frame, subFrame, ui(), m_controls, m_sceneMgr, m_trig);
}

void AnimationPlayer::fireSlotComplete(ActiveSlot& slot) {
    if (slot.onCompleteRef == LUA_NOREF || !m_luaState) return;
    // One-shot: detach the ref before calling. A callback that plays an
    // animation can reuse this slot and set a new ref on it.
    int ref = slot.onCompleteRef;
    slot.onCompleteRef = LUA_NOREF;
    callLuaOnce(m_luaState, ref);
}

}  // namespace psxsplash
