#pragma once

#include <stdint.h>
#include "keyframe.hh"

namespace psxsplash {

int32_t applyCurve(int32_t t, InterpMode mode);

bool findKfPair(CutsceneKeyframe* kf, uint8_t count, uint16_t frame,
                uint8_t& a, uint8_t& b, int32_t& t, int16_t out[3]);

void lerpKeyframes(CutsceneKeyframe* kf, uint8_t count, uint16_t frame,
                   const int16_t initial[3], int16_t out[3]);

void lerpAngles(CutsceneKeyframe* kf, uint8_t count, uint16_t frame,
                const int16_t initial[3], int16_t out[3]);

/// Sub-frame precision overloads (frame = whole frame, subFrame = 0..4095 fraction)
bool findKfPairSub(CutsceneKeyframe* kf, uint8_t count, uint16_t frame, uint16_t subFrame,
                   uint8_t& a, uint8_t& b, int32_t& t, int16_t out[3]);

void lerpKeyframesSub(CutsceneKeyframe* kf, uint8_t count, uint16_t frame, uint16_t subFrame,
                      const int16_t initial[3], int16_t out[3]);

void lerpAnglesSub(CutsceneKeyframe* kf, uint8_t count, uint16_t frame, uint16_t subFrame,
                   const int16_t initial[3], int16_t out[3]);

/// How a camera or object transform track uses its three values: byte 3 of the
/// track record, 0 for a track that writes all three as they are.
enum TrackAxisFlags : uint8_t {
    TRACK_KEEP_X = 1,    ///< The track leaves this axis alone
    TRACK_KEEP_Y = 2,
    TRACK_KEEP_Z = 4,
    TRACK_RELATIVE = 8,  ///< The keys are offsets from where the track started
};

/// The values a transform track writes at frame/subFrame: `current` on the axes
/// it leaves alone, and offsets added to `initial` when it is relative. `angles`
/// blends absolute keys the short way round; an offset turns as far as it says.
void transformTrackSub(CutsceneKeyframe* kf, uint8_t count, uint16_t frame, uint16_t subFrame, uint8_t flags,
                       bool angles, const int16_t initial[3], const int32_t current[3], int32_t out[3]);

/// The CameraRotation track's blend (raw psyqo::Angle units, 2048 = 360 deg),
/// wrapped so each step takes the short way round.
void lerpCameraRotationSub(CutsceneKeyframe* kf, uint8_t count, uint16_t frame, uint16_t subFrame,
                           const int16_t initial[3], int16_t out[3]);

}  // namespace psxsplash
