#include "cutscene.hh"
#include "interpolation.hh"

#include <psyqo/fixed-point.hh>
#include <psyqo/gte-math.hh>
#include <psyqo/soft-math.hh>
#include <psyqo/trigonometry.hh>
#include "../core/usedfeatures.hh"
#include "../math/gtemath.hh"
#include "../core/streq.hh"
#include "../ui/uisystem.hh"
#include "../scene/scenemanager.hh"
#include "../mesh/skinmesh.hh"
#include "../input/controls.hh"
#include "../effects/screenfx.hh"
#include "particleevent.hh"
#include "../effects/particlesystem.hh"

namespace psxsplash {

void fireSkinEvents(const CutsceneSkinAnimEvent* events, uint8_t count, uint8_t& next, uint16_t frame,
                    SceneManager* sceneMgr) {
    for (; next < count && events[next].frame <= frame; next++) {
#if PSXSPLASH_FEATURE_SKIN
        const CutsceneSkinAnimEvent& evt = events[next];
        if (!sceneMgr || evt.skinMeshIndex >= sceneMgr->getSkinnedMeshCount()) continue;
        // A clip the skin does not have (past what this engine keeps) is ignored.
        if (evt.clipIndex >= sceneMgr->getSkinAnimSet(evt.skinMeshIndex).clipCount) continue;
        SkinAnimState& state = sceneMgr->getSkinAnimState(evt.skinMeshIndex);
        state.currentClip  = evt.clipIndex;
        state.currentFrame = 0;
        state.subFrame     = 0;
        state.playing      = true;
        state.paused       = false;
        state.loop         = (evt.loop != 0);
        state.fadeLength   = 0;  // events snap; drop any Lua crossfade
#endif
    }
}

void fireCommandTrack(const CutsceneTrack& track, uint16_t from, uint16_t to, SceneManager* sceneMgr) {
    if (!sceneMgr) return;
    switch (track.trackType) {
        case TrackType::ParticleEvent: {
#if PSXSPLASH_FEATURE_PARTICLES
            if (!features::used(Feature::Particles)) break;
            ParticleSystem* ps = sceneMgr->getParticleSystem();
            const int emitter = track.uiHandle;  // out of range (0xFF unresolved) is ignored by ParticleSystem
            fireParticleKeys(track.keyframes, track.keyframeCount, from, to, [&](ParticleAction action, uint32_t n) {
                switch (action) {
                    case ParticleAction::Stop:  ps->stop(emitter); break;
                    case ParticleAction::Play:  ps->play(emitter); break;
                    case ParticleAction::Burst: ps->burst(emitter, n); break;
                    case ParticleAction::Clear: ps->clear(emitter); break;
                }
            });
#endif
            break;
        }
        case TrackType::RoomVisible:
            // What Room.SetVisible does; a room out of range is ignored as there.
            fireRoomKeys(track.keyframes, track.keyframeCount, from, to, sceneMgr->roomCount(),
                         [&](int room, bool visible, bool force) { sceneMgr->setRoomVisible(room, visible, force); });
            break;
        default:
            break;
    }
}

void deliverLuaEvents(const CutsceneTrack* tracks, uint8_t count, uint16_t from, uint16_t to, SceneManager* sceneMgr) {
    if (!sceneMgr || !tracks || from > to) return;
    for (uint8_t i = 0; i < count; i++) {
        if (tracks[i].trackType != TrackType::LuaEvent) continue;
        fireLuaEventKeys(tracks[i].keyframes, tracks[i].keyframeCount, from, to,
                         [&](int id, int arg) { sceneMgr->getLua().OnTimelineEvent(id, arg); });
    }
}

void callLuaOnce(lua_State* luaState, int ref) {
    if (ref == LUA_NOREF || !luaState) return;
    psyqo::Lua L(luaState);
    L.rawGetI(LUA_REGISTRYINDEX, ref);
    if (L.isFunction(-1)) {
        if (L.pcall(0, 0) != LUA_OK) {
            L.pop();
        }
    } else {
        L.pop();
    }
    luaL_unref(luaState, LUA_REGISTRYINDEX, ref);
}

void CutscenePlayer::init(Cutscene* cutscenes, int count, Camera* camera, AudioManager* audio,
                          UISystem* uiSystem, SceneManager* sceneMgr, Controls* controls) {
    m_cutscenes     = cutscenes;
    m_count         = count;
    m_active        = nullptr;
    m_frame         = 0;
    m_subFrame      = 0;
    m_nextAudio     = 0;
    m_nextSkinAnim  = 0;
    m_loop          = false;
    m_camera        = camera;
    m_audio         = audio;
    m_uiSystem      = uiSystem;
    m_sceneMgr      = sceneMgr;
    m_controls      = controls;
    m_onCompleteRef = LUA_NOREF;
}

bool CutscenePlayer::play(const char* name, bool loop) {
    if (!name || !m_cutscenes) return false;

    for (int i = 0; i < m_count; i++) {
        if (m_cutscenes[i].name && streq(m_cutscenes[i].name, name)) {
            m_active    = &m_cutscenes[i];
            m_loop      = loop;
            m_paused    = false;
            m_frame     = 0;
            m_subFrame  = 0;
            m_nextAudio = 0;
            m_nextSkinAnim = 0;
            m_commandFrom = 0;

            // Capture initial state for pre-first-keyframe blending
            for (uint8_t ti = 0; ti < m_active->trackCount; ti++) {
                CutsceneTrack& track = m_active->tracks[ti];
                track.initialValues[0] = track.initialValues[1] = track.initialValues[2] = 0;
                switch (track.trackType) {
                    case TrackType::CameraPosition:
                        if (m_camera) {
                            auto& pos = m_camera->GetPosition();
                            track.initialValues[0] = (int16_t)pos.x.value;
                            track.initialValues[1] = (int16_t)pos.y.value;
                            track.initialValues[2] = (int16_t)pos.z.value;
                        }
                        break;
                    case TrackType::CameraRotation:
                        if (m_camera) {
                            track.initialValues[0] = m_camera->GetAngleX();
                            track.initialValues[1] = m_camera->GetAngleY();
                            track.initialValues[2] = m_camera->GetAngleZ();
                        }
                        break;
                    case TrackType::CameraH:
                        if (m_camera) {
                            track.initialValues[0] = (int16_t)m_camera->GetProjectionH();
                        }
                        break;
                    case TrackType::ScreenFade:
                    case TrackType::ScreenFadeColor:
                    case TrackType::Letterbox:
                    case TrackType::Shake:
                    case TrackType::Trail:
                        captureScreenTrack(track, ScreenFx::get().state());
                        break;
                    default:
                        captureSharedTrack(track, ui(), m_sceneMgr);
                        break;
                }
            }
            // Only what this cutscene drives is put back when it is stopped.
            ScreenFx::get().state().driven = 0;

            return true;
        }
    }
    return false;
}

void CutscenePlayer::stop() {
    if (!m_active) return;
    // Stop vibration motors when cutscene stops
    if (m_controls) {
        m_controls->stopMotors();
    }
    // And take off the screen effects it drove: no fade, bars, shake or trail.
    ScreenFx::get().state().resetDriven();
    m_active = nullptr;
    fireOnComplete();
}

bool CutscenePlayer::hasCameraTracks() const {
    if (!m_active) return false;
    for (uint8_t i = 0; i < m_active->trackCount; i++) {
        auto t = m_active->tracks[i].trackType;
        if (t == TrackType::CameraPosition || t == TrackType::CameraRotation || t == TrackType::CameraH)
            return true;
    }
    return false;
}

void CutscenePlayer::setPaused(bool paused) {
    const bool held = m_paused;
    m_paused = paused;
    if (!m_active || !paused || held) return;
    // Its tracks set both again once it goes on.
    if (m_controls) m_controls->stopMotors();
    ScreenFx::get().state().stopDrivenShake();
}

void CutscenePlayer::tick(int32_t dt12) {
    if (!m_active || m_paused) return;

    // Lua event keys reached this tick: [luaFrom, luaTo] of `seq`, delivered at
    // the end, once this player's state for the tick is settled.
    const Cutscene* seq = m_active;
    const uint16_t luaFrom = m_commandFrom;
    applyFrame();
    uint16_t luaTo = m_frame;
    int completeRef = LUA_NOREF;

    // Advance frame using dt12
    uint32_t accum = (uint32_t)m_subFrame + (uint32_t)dt12;
    uint16_t wholeFrames = (uint16_t)(accum >> 12);
    m_subFrame = (uint16_t)(accum & 0xFFF);
    m_frame += wholeFrames;

    if (m_frame > m_active->totalFrames) {
        if (m_loop) {
            m_frame = 0;
            m_subFrame = 0;
            m_nextAudio = 0;
            m_nextSkinAnim = 0;
            m_commandFrom = 0;
        } else {
            // A tick can step over the last frame (dt12 is wall-clock, more
            // than one frame when the game runs slow), which would drop the
            // keys and events placed on it. Land on it once before ending.
            m_frame = m_active->totalFrames;
            m_subFrame = 0;
            applyFrame();
            luaTo = m_frame;
            // Stop vibration when cutscene ends naturally
            if (m_controls) {
                m_controls->stopMotors();
            }
            // Screen effects keep their last value (a cutscene that ends faded
            // out stays faded until a FadeIn); nothing is put back later.
            ScreenFx::get().state().driven = 0;
            m_active = nullptr;
            // Detached before the events run: a Cutscene.Play from one of them
            // installs its own callback and must not free this one.
            completeRef = m_onCompleteRef;
            m_onCompleteRef = LUA_NOREF;
        }
    }

    // The events first, then onComplete: the last frame's events come before
    // the end. A callback may play or stop cutscenes; nothing below reads the
    // player's state.
    deliverLuaEvents(seq->tracks, seq->trackCount, luaFrom, luaTo, m_sceneMgr);
    if (completeRef != LUA_NOREF) callLuaOnce(m_luaState, completeRef);
}

void CutscenePlayer::applyFrame() {
    for (uint8_t i = 0; i < m_active->trackCount; i++) {
        applyTrack(m_active->tracks[i]);
        if (isCommandTrackType(m_active->tracks[i].trackType))
            fireCommandTrack(m_active->tracks[i], m_commandFrom, m_frame, m_sceneMgr);
    }
    m_commandFrom = m_frame + 1;

    while (m_nextAudio < m_active->audioEventCount) {
        CutsceneAudioEvent& evt = m_active->audioEvents[m_nextAudio];
        if (evt.frame <= m_frame) {
            if (m_audio) {
                m_audio->play(evt.clipIndex, evt.volume, evt.pan);
            }
            m_nextAudio++;
        } else {
            break;
        }
    }

    fireSkinEvents(m_active->skinAnimEvents, m_active->skinAnimEventCount, m_nextSkinAnim, m_frame, m_sceneMgr);
}

void CutscenePlayer::fireOnComplete() {
    if (m_onCompleteRef == LUA_NOREF || !m_luaState) return;
    // One-shot: detach the ref before calling, so a callback that starts
    // another cutscene installs its own callback instead of having it freed
    // here (Cutscene.Play would also free this ref as the "old" one).
    int ref = m_onCompleteRef;
    m_onCompleteRef = LUA_NOREF;
    callLuaOnce(m_luaState, ref);
}

void CutscenePlayer::applyTrack(CutsceneTrack& track) {
    if (track.keyframeCount == 0 || !track.keyframes) return;

    int16_t out[3];

    switch (track.trackType) {
        case TrackType::CameraPosition: {
            if (!m_camera) return;
            const psyqo::Vec3& pos = m_camera->GetPosition();
            const int32_t current[3] = {pos.x.value, pos.y.value, pos.z.value};
            int32_t to[3];
            psxsplash::transformTrackSub(track.keyframes, track.keyframeCount, m_frame, m_subFrame, track.axisFlags,
                                         false, track.initialValues, current, to);
            psyqo::FixedPoint<12> x, y, z;
            x.value = to[0];
            y.value = to[1];
            z.value = to[2];
            m_camera->SetPosition(x, y, z);
            break;
        }

        case TrackType::CameraRotation: {
            if (!m_camera) return;
            const int32_t current[3] = {m_camera->GetAngleX(), m_camera->GetAngleY(), m_camera->GetAngleZ()};
            int32_t to[3];
            psxsplash::transformTrackSub(track.keyframes, track.keyframeCount, m_frame, m_subFrame, track.axisFlags,
                                         true, track.initialValues, current, to);
            psyqo::Angle rx, ry, rz;
            rx.value = to[0];
            ry.value = to[1];
            rz.value = to[2];
            m_camera->SetRotation(rx, ry, rz);
            break;
        }

        case TrackType::CameraH: {
            if (!m_camera) return;
            psxsplash::lerpKeyframesSub(track.keyframes, track.keyframeCount, m_frame, m_subFrame, track.initialValues, out);
            int32_t h = (int32_t)out[0];
            if (h < 1) h = 1;           // Avoid zero/negative - GTE would divide-by-zero
            if (h > 1024) h = 1024;     // Practical upper limit (~13 deg vFOV)
            m_camera->SetProjectionH(h);
            break;
        }

        case TrackType::ScreenFade:
        case TrackType::ScreenFadeColor:
        case TrackType::Letterbox:
        case TrackType::Shake:
        case TrackType::Trail:
            applyScreenTrack(track, ScreenFx::get().state(), m_frame, m_subFrame, ScreenFx::get().height());
            break;

        default:
            applySharedTrack(track, m_frame, m_subFrame, ui(), m_controls, m_sceneMgr, m_trig);
            break;
    }
}

void captureSharedTrack(CutsceneTrack& track, UISystem* ui, SceneManager* sceneMgr) {
    if (!PSXSPLASH_FEATURE_UI) ui = nullptr;  // so the UI tracks fold away, as with ui()
    switch (track.trackType) {
        case TrackType::ObjectPosition:
            if (track.target) {
                track.initialValues[0] = (int16_t)track.target->position.x.value;
                track.initialValues[1] = (int16_t)track.target->position.y.value;
                track.initialValues[2] = (int16_t)track.target->position.z.value;
            }
            break;
        case TrackType::ObjectRotation:
            // Initial rotation angles: 0,0,0 (no way to extract Euler from matrix)
            break;
        case TrackType::ObjectActive:
            if (track.target) {
                track.initialValues[0] = track.target->isActive() ? 1 : 0;
            }
            break;
        case TrackType::ObjectUVOffset: {
            if (track.target) {
                track.initialValues[0] = track.target->uvOffset.u;
                track.initialValues[1] = track.target->uvOffset.v;
            }
            break;
        }
        case TrackType::UICanvasVisible:
            if (ui) {
                track.initialValues[0] = ui->isCanvasVisible(track.uiHandle) ? 1 : 0;
            }
            break;
        case TrackType::UIElementVisible:
            if (ui) {
                track.initialValues[0] = ui->isElementVisible(track.uiHandle) ? 1 : 0;
            }
            break;
        case TrackType::UIProgress:
            if (ui) {
                track.initialValues[0] = ui->getProgress(track.uiHandle);
            }
            break;
        case TrackType::UIPosition:
            if (ui) {
                int16_t px, py;
                ui->getPosition(track.uiHandle, px, py);
                track.initialValues[0] = px;
                track.initialValues[1] = py;
            }
            break;
        case TrackType::UIColor:
            if (ui) {
                uint8_t cr, cg, cb;
                ui->getColor(track.uiHandle, cr, cg, cb);
                track.initialValues[0] = cr;
                track.initialValues[1] = cg;
                track.initialValues[2] = cb;
            }
            break;
        case TrackType::RumbleSmall:
        case TrackType::RumbleLarge:
            // Motors always start at 0 (off)
            track.initialValues[0] = 0;
            break;
        case TrackType::LightPosition:
        case TrackType::LightColor:
        case TrackType::LightIntensity:
        case TrackType::LightRadius:
        case TrackType::LightEnabled:
            if (sceneMgr) captureLightTrack(track, sceneMgr->getPointLight(track.uiHandle));
            break;
        default:
            break;
    }
}

void applySharedTrack(CutsceneTrack& track, uint16_t frame, uint16_t subFrame, UISystem* ui,
                      Controls* controls, SceneManager* sceneMgr, const psyqo::Trig<>& trig) {
    if (!PSXSPLASH_FEATURE_UI) ui = nullptr;  // so the UI tracks fold away, as with ui()
    int16_t out[3];

    switch (track.trackType) {
        case TrackType::ObjectPosition: {
            if (!track.target) return;
            auto& pos = track.target->position;
            const int32_t current[3] = {pos.x.value, pos.y.value, pos.z.value};
            int32_t to[3];
            psxsplash::transformTrackSub(track.keyframes, track.keyframeCount, frame, subFrame, track.axisFlags,
                                         false, track.initialValues, current, to);
            // Compute delta and shift AABB for frustum culling
            int32_t dx = to[0] - pos.x.value;
            int32_t dy = to[1] - pos.y.value;
            int32_t dz = to[2] - pos.z.value;
            pos.x.value = to[0];
            pos.y.value = to[1];
            pos.z.value = to[2];
            track.target->aabbMinX += dx; track.target->aabbMaxX += dx;
            track.target->aabbMinY += dy; track.target->aabbMaxY += dy;
            track.target->aabbMinZ += dz; track.target->aabbMaxZ += dz;
            track.target->setDynamicMoved(true);
            break;
        }

        case TrackType::ObjectRotation: {
            if (!track.target) return;
            psxsplash::lerpKeyframesSub(track.keyframes, track.keyframeCount, frame, subFrame, track.initialValues, out);
            psyqo::Angle rx, ry, rz;
            rx.value = (int32_t)out[0];
            ry.value = (int32_t)out[1];
            rz.value = (int32_t)out[2];
            auto matY = psyqo::SoftMath::generateRotationMatrix33(ry, psyqo::SoftMath::Axis::Y, trig);
            auto matX = psyqo::SoftMath::generateRotationMatrix33(rx, psyqo::SoftMath::Axis::X, trig);
            auto matZ = psyqo::SoftMath::generateRotationMatrix33(rz, psyqo::SoftMath::Axis::Z, trig);
            psyqo::Matrix33 temp;
            psyqo::GteMath::multiplyMatrix33(matY, matX, &temp);
            // Aliasing out onto an input is explicitly supported.
            psyqo::GteMath::multiplyMatrix33(temp, matZ, &temp);
            track.target->rotation = psxsplash::transposeMatrix33(temp);
            break;
        }

        case TrackType::ObjectActive: {
            if (!track.target) return;
            CutsceneKeyframe* kf = track.keyframes;
            uint8_t count = track.keyframeCount;
            int16_t activeVal = (count > 0 && frame < kf[0].getFrame())
                ? track.initialValues[0]
                : kf[0].values[0];
            for (uint8_t i = 0; i < count; i++) {
                if (kf[i].getFrame() <= frame) {
                    activeVal = kf[i].values[0];
                } else {
                    break;
                }
            }
            track.target->setActive(activeVal != 0);
            break;
        }

        case TrackType::ObjectUVOffset: {
            if (!track.target) return;
            psxsplash::lerpKeyframesSub(track.keyframes, track.keyframeCount, frame, subFrame, track.initialValues, out);
            uint8_t u = (out[0] < 0) ? 0 : ((out[0] > 255) ? 255 : (uint8_t)out[0]);
            uint8_t v = (out[1] < 0) ? 0 : ((out[1] > 255) ? 255 : (uint8_t)out[1]);

            track.target->uvOffset = { u, v };
            break;
        }

        // -- UI track types --

        case TrackType::UICanvasVisible: {
            if (!ui) return;
            CutsceneKeyframe* kf = track.keyframes;
            uint8_t count = track.keyframeCount;
            int16_t val = (count > 0 && frame < kf[0].getFrame())
                ? track.initialValues[0] : kf[0].values[0];
            for (uint8_t i = 0; i < count; i++) {
                if (kf[i].getFrame() <= frame) val = kf[i].values[0];
                else break;
            }
            ui->setCanvasVisible(track.uiHandle, val != 0);
            break;
        }

        case TrackType::UIElementVisible: {
            if (!ui) return;
            CutsceneKeyframe* kf = track.keyframes;
            uint8_t count = track.keyframeCount;
            int16_t val = (count > 0 && frame < kf[0].getFrame())
                ? track.initialValues[0] : kf[0].values[0];
            for (uint8_t i = 0; i < count; i++) {
                if (kf[i].getFrame() <= frame) val = kf[i].values[0];
                else break;
            }
            ui->setElementVisible(track.uiHandle, val != 0);
            break;
        }

        case TrackType::UIProgress: {
            if (!ui) return;
            psxsplash::lerpKeyframesSub(track.keyframes, track.keyframeCount, frame, subFrame, track.initialValues, out);
            int16_t v = out[0];
            if (v < 0) v = 0;
            if (v > 100) v = 100;
            ui->setProgress(track.uiHandle, (uint8_t)v);
            break;
        }

        case TrackType::UIPosition: {
            if (!ui) return;
            psxsplash::lerpKeyframesSub(track.keyframes, track.keyframeCount, frame, subFrame, track.initialValues, out);
            ui->setPosition(track.uiHandle, out[0], out[1]);
            break;
        }

        case TrackType::UIColor: {
            if (!ui) return;
            psxsplash::lerpKeyframesSub(track.keyframes, track.keyframeCount, frame, subFrame, track.initialValues, out);
            uint8_t cr = (out[0] < 0) ? 0 : ((out[0] > 255) ? 255 : (uint8_t)out[0]);
            uint8_t cg = (out[1] < 0) ? 0 : ((out[1] > 255) ? 255 : (uint8_t)out[1]);
            uint8_t cb = (out[2] < 0) ? 0 : ((out[2] > 255) ? 255 : (uint8_t)out[2]);
            ui->setColor(track.uiHandle, cr, cg, cb);
            break;
        }

        // -- Vibration track types --

        case TrackType::RumbleSmall: {
            if (!controls) return;
            // Step semantics: on/off, no interpolation
            CutsceneKeyframe* kf = track.keyframes;
            uint8_t count = track.keyframeCount;
            int16_t val = (count > 0 && frame < kf[0].getFrame())
                ? track.initialValues[0] : kf[0].values[0];
            for (uint8_t i = 0; i < count; i++) {
                if (kf[i].getFrame() <= frame) val = kf[i].values[0];
                else break;
            }
            controls->setSmallMotor((uint8_t)(val != 0 ? 1 : 0));
            break;
        }

        case TrackType::RumbleLarge: {
            if (!controls) return;
            // Interpolated: 0-255 motor speed
            psxsplash::lerpKeyframesSub(track.keyframes, track.keyframeCount, frame, subFrame, track.initialValues, out);
            int16_t v = out[0];
            if (v < 0) v = 0;
            if (v > 255) v = 255;
            controls->setLargeMotor((uint8_t)v);
            break;
        }

        case TrackType::LightPosition:
        case TrackType::LightColor:
        case TrackType::LightIntensity:
        case TrackType::LightRadius:
        case TrackType::LightEnabled:
            if (sceneMgr) applyLightTrack(track, sceneMgr->getPointLight(track.uiHandle), frame, subFrame);
            break;

        default:
            break;
    }
}

void captureScreenTrack(CutsceneTrack& track, const screenfx::State& fx) {
    switch (track.trackType) {
        case TrackType::ScreenFade:
            track.initialValues[0] = fx.fade.value;
            break;
        case TrackType::ScreenFadeColor:
            track.initialValues[0] = fx.fadeR;
            track.initialValues[1] = fx.fadeG;
            track.initialValues[2] = fx.fadeB;
            break;
        case TrackType::Letterbox:
            track.initialValues[0] = fx.letterbox.value;
            break;
        case TrackType::Shake:
            track.initialValues[0] = fx.shake.value;
            break;
        case TrackType::Trail:
            track.initialValues[0] = fx.trail;
            break;
        default:
            break;
    }
}

void applyScreenTrack(CutsceneTrack& track, screenfx::State& fx, uint16_t frame, uint16_t subFrame,
                      int32_t screenH) {
    if (track.keyframeCount == 0 || !track.keyframes) return;
    const CutsceneKeyframe* kf = track.keyframes;
    if (track.trackType == TrackType::ScreenFadeColor || track.trackType == TrackType::Trail) {
        // Step: the last key at or before the frame, the initial value before the first.
        const int16_t* v = frame < kf[0].getFrame() ? track.initialValues : kf[0].values;
        for (uint8_t i = 0; i < track.keyframeCount; i++) {
            if (kf[i].getFrame() <= frame) v = kf[i].values;
            else break;
        }
        if (track.trackType == TrackType::Trail) fx.driveTrail(v[0]);
        else fx.driveFadeColor(v[0], v[1], v[2]);
        return;
    }
    int16_t out[3];
    psxsplash::lerpKeyframesSub(track.keyframes, track.keyframeCount, frame, subFrame, track.initialValues, out);
    switch (track.trackType) {
        case TrackType::ScreenFade:
            fx.driveFade(out[0]);
            break;
        case TrackType::Letterbox:
            fx.driveLetterbox(out[0], screenH);
            break;
        case TrackType::Shake:
            fx.driveShake(out[0]);
            break;
        default:
            break;
    }
}

static int16_t saturate16(int32_t v) {
    return v < -32768 ? -32768 : (v > 32767 ? 32767 : (int16_t)v);
}

static uint8_t clampByte(int16_t v) {
    return v < 0 ? 0 : (v > 255 ? 255 : (uint8_t)v);
}

void captureLightTrack(CutsceneTrack& track, const PointLight* light) {
    if (!light) return;
    switch (track.trackType) {
        case TrackType::LightPosition:
            track.initialValues[0] = saturate16(light->x);
            track.initialValues[1] = saturate16(light->y);
            track.initialValues[2] = saturate16(light->z);
            break;
        case TrackType::LightColor:
            track.initialValues[0] = light->r;
            track.initialValues[1] = light->g;
            track.initialValues[2] = light->b;
            break;
        case TrackType::LightIntensity:
            track.initialValues[0] = saturate16(light->intensity);
            break;
        case TrackType::LightRadius:
            track.initialValues[0] = saturate16(light->radius);
            break;
        case TrackType::LightEnabled:
            track.initialValues[0] = light->enabled ? 1 : 0;
            break;
        default:
            break;
    }
}

void applyLightTrack(CutsceneTrack& track, PointLight* light, uint16_t frame, uint16_t subFrame) {
    if (!light || track.keyframeCount == 0 || !track.keyframes) return;

    if (track.trackType == TrackType::LightEnabled) {
        CutsceneKeyframe* kf = track.keyframes;
        uint8_t count = track.keyframeCount;
        int16_t val = (frame < kf[0].getFrame()) ? track.initialValues[0] : kf[0].values[0];
        for (uint8_t i = 0; i < count; i++) {
            if (kf[i].getFrame() <= frame) val = kf[i].values[0];
            else break;
        }
        light->enabled = val != 0 ? 1 : 0;
        return;
    }

    int16_t out[3];
    psxsplash::lerpKeyframesSub(track.keyframes, track.keyframeCount, frame, subFrame, track.initialValues, out);
    switch (track.trackType) {
        case TrackType::LightPosition:
            light->x = out[0];
            light->y = out[1];
            light->z = out[2];
            break;
        case TrackType::LightColor:
            light->r = clampByte(out[0]);
            light->g = clampByte(out[1]);
            light->b = clampByte(out[2]);
            break;
        case TrackType::LightIntensity:
            light->intensity = out[0] < 0 ? 0 : (uint16_t)out[0];
            break;
        case TrackType::LightRadius:
            light->radius = out[0] < 0 ? 0 : out[0];
            break;
        default:
            break;
    }
}

}  // namespace psxsplash
