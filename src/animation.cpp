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

bool AnimationPlayer::play(const char* name, bool loop) {
    Animation* anim = findByName(name);
    if (!anim) return false;

    // Find a free slot
    int freeSlot = -1;
    for (int i = 0; i < MAX_SIMULTANEOUS_ANIMS; i++) {
        if (!m_slots[i].anim) {
            freeSlot = i;
            break;
        }
    }
    if (freeSlot < 0) return false;

    ActiveSlot& slot = m_slots[freeSlot];
    slot.anim  = anim;
    slot.frame = 0;
    slot.subFrame = 0;
    slot.loop  = loop;
    slot.nextSkinAnim = 0;
    slot.particleFrom = 0;
    // onCompleteRef is set separately via setOnCompleteRef before play()

    captureInitialValues(anim);
    return true;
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

bool AnimationPlayer::isPlaying(const char* name) const {
    if (!name) return false;
    for (int i = 0; i < MAX_SIMULTANEOUS_ANIMS; i++) {
        if (m_slots[i].anim && m_slots[i].anim->name && streq(m_slots[i].anim->name, name))
            return true;
    }
    return false;
}

void AnimationPlayer::setOnCompleteRef(const char* name, int ref) {
    // Find the most recently started slot for this animation (highest index with frame 0)
    // Fallback: find first slot with this name
    for (int i = MAX_SIMULTANEOUS_ANIMS - 1; i >= 0; i--) {
        if (m_slots[i].anim && m_slots[i].anim->name && streq(m_slots[i].anim->name, name)) {
            m_slots[i].onCompleteRef = ref;
            return;
        }
    }
}

void AnimationPlayer::applySlotFrame(ActiveSlot& slot) {
    // Apply all tracks
    for (uint8_t ti = 0; ti < slot.anim->trackCount; ti++) {
        applyTrack(slot.anim->tracks[ti], slot.frame, slot.subFrame);
        if (isParticleTrackType(slot.anim->tracks[ti].trackType))
            fireParticleTrack(slot.anim->tracks[ti], slot.particleFrom, slot.frame, m_sceneMgr);
    }
    slot.particleFrom = slot.frame + 1;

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
        if (!slot.anim) continue;

        applySlotFrame(slot);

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
                slot.particleFrom = 0;
            } else {
                // A tick can step over the last frame on a slow frame; land
                // on it once so its keys and events still apply.
                slot.frame = slot.anim->totalFrames;
                slot.subFrame = 0;
                applySlotFrame(slot);
                Animation* finished = slot.anim;
                slot.anim = nullptr;
                // Stop vibration when animation ends naturally
                if (m_controls) m_controls->stopMotors();
                fireSlotComplete(slot);
                (void)finished;
            }
        }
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
    psyqo::Lua L(m_luaState);
    L.rawGetI(LUA_REGISTRYINDEX, ref);
    if (L.isFunction(-1)) {
        if (L.pcall(0, 0) != LUA_OK) {
            L.pop();
        }
    } else {
        L.pop();
    }
    luaL_unref(m_luaState, LUA_REGISTRYINDEX, ref);
}

}  // namespace psxsplash
