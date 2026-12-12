#pragma once

// Particle tracks in cutscenes and animations (TrackType::ParticleEvent). The
// track's target is a particle emitter, by its index in the scene's particle
// table, carried in the track record's pad byte the way light tracks carry a
// light index. Each keyframe is a one-shot command fired once when playback
// reaches its frame: values[0] is the action, values[1] the particle count for
// a burst. Interpolation bits are ignored.
//
// Free of psyqo so the firing rule compiles in tests/host.

#include <stdint.h>

#include "keyframe.hh"

namespace psxsplash {

enum class ParticleAction : int16_t {
    Stop  = 0,
    Play  = 1,
    Burst = 2,
    Clear = 3,
};

/// Calls fire(action, count) for every keyframe whose frame lies in
/// [from, to], in keyframe order. A player passes the first frame it has not
/// fired yet as `from` and its current frame as `to`, so a tick that steps
/// over several frames still fires every key it passed, and applying the same
/// frame twice fires nothing the second time. Unknown actions are skipped.
template <typename Fire>
void fireParticleKeys(const CutsceneKeyframe* keys, int count, uint16_t from, uint16_t to, Fire&& fire) {
    if (!keys || from > to) return;
    for (int i = 0; i < count; i++) {
        const uint16_t f = keys[i].getFrame();
        if (f < from || f > to) continue;
        const int16_t action = keys[i].values[0];
        if (action < 0 || action > static_cast<int16_t>(ParticleAction::Clear)) continue;
        const int16_t n = keys[i].values[1];
        fire(static_cast<ParticleAction>(action), n > 0 ? static_cast<uint32_t>(n) : 0u);
    }
}

}  // namespace psxsplash
