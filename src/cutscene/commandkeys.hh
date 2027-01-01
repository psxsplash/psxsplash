#pragma once

// Command tracks in cutscenes and animations: tracks whose keyframes are
// one-shot commands fired once when playback reaches their frame, instead of
// values interpolated along a curve. Interpolation bits are ignored.
//
//   ParticleEvent (24)  particleevent.hh: an emitter command
//   RoomVisible   (25)  values[0] room index (0-based), values[1] visible
//                       (non-zero), values[2] force (non-zero); no target, so
//                       one track can drive several rooms. A room out of range
//                       is ignored, as Room.SetVisible ignores it.
//   LuaEvent      (26)  values[0] id, values[1] arg: the scene script's
//                       onTimelineEvent(id, arg); no target.
//
// Free of psyqo so the firing rule compiles in tests/host.

#include <stdint.h>

#include "keyframe.hh"

namespace psxsplash {

/// Calls fire(key) for every keyframe whose frame lies in [from, to], in
/// keyframe order. A player passes the first frame it has not fired yet as
/// `from` and its current frame as `to`, so a tick that steps over several
/// frames still fires every key it passed, and applying the same frame twice
/// fires nothing the second time.
template <typename Fire>
void fireCommandKeys(const CutsceneKeyframe* keys, int count, uint16_t from, uint16_t to, Fire&& fire) {
    if (!keys || from > to) return;
    for (int i = 0; i < count; i++) {
        const uint16_t f = keys[i].getFrame();
        if (f < from || f > to) continue;
        fire(keys[i]);
    }
}

/// RoomVisible keys in [from, to]: fire(room, visible, force) for each key
/// whose room is in 0..roomCount-1. Others are skipped.
template <typename Fire>
void fireRoomKeys(const CutsceneKeyframe* keys, int count, uint16_t from, uint16_t to, int roomCount, Fire&& fire) {
    fireCommandKeys(keys, count, from, to, [&](const CutsceneKeyframe& k) {
        const int room = k.values[0];
        if (room < 0 || room >= roomCount) return;
        fire(room, k.values[1] != 0, k.values[2] != 0);
    });
}

/// LuaEvent keys in [from, to]: fire(id, arg) for each.
template <typename Fire>
void fireLuaEventKeys(const CutsceneKeyframe* keys, int count, uint16_t from, uint16_t to, Fire&& fire) {
    fireCommandKeys(keys, count, from, to,
                    [&](const CutsceneKeyframe& k) { fire(int(k.values[0]), int(k.values[1])); });
}

}  // namespace psxsplash
